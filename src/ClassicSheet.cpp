#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <zlib-ng.h>

namespace TouhouCtr
{
using Bytes = std::vector<uint8_t>;
namespace
{
void word(Bytes &out, uint32_t n)
{
    for (int shift = 24; shift >= 0; shift -= 8)
        out.push_back(uint8_t(n >> shift));
}
void chunk(Bytes &out, const char *type, const uint8_t *data, unsigned length)
{
    word(out, length);
    auto start = out.size();
    out.insert(out.end(), type, type + 4);
    if (length)
        out.insert(out.end(), data, data + length);
    word(out, zng_crc32(0, out.data() + start, length + 4));
}
int paeth(int a, int b, int c)
{
    int x = std::abs(b - c), y = std::abs(a - c), z = std::abs(a + b - 2 * c);
    return x <= y && x <= z ? a : y <= z ? b : c;
}
} // namespace
// Each authored rectangle uses Pillow's half-pixel nearest-neighbour sampling.
bool ClassicSheet(const Bytes &dds, unsigned width, unsigned height, const Bytes &filters,
                  const std::vector<std::array<int, 8>> &moves, Bytes &png)
{
    if (dds.size() < 128 || memcmp(dds.data(), "DDS ", 4) || !width || !height || width > 1024 || height > 1024)
        return false;
    unsigned sw, sh;
    memcpy(&sh, dds.data() + 12, 4);
    memcpy(&sw, dds.data() + 16, 4);
    if (!sw || !sh || sw > 2048 || sh > 2048 || dds.size() < 128 + sw * sh * 4)
        return false;
    Bytes rgba(width * height * 4);
    auto copy = [&](int x, int y, int sx, int sy) {
        if (unsigned(x) >= width || unsigned(y) >= height)
            return;
        auto dst = rgba.data() + 4 * (y * width + x);
        if (unsigned(sx) >= sw || unsigned(sy) >= sh)
        {
            memset(dst, 0, 4);
            return;
        }
        auto src = dds.data() + 128 + 4 * (sy * sw + sx);
        dst[0] = src[2];
        dst[1] = src[1];
        dst[2] = src[0];
        dst[3] = src[3];
    };
    for (unsigned y = 0; y < height; y++)
        for (unsigned x = 0; x < width; x++)
            copy(x, y, x, y);
    for (auto [left, top, right, bottom, x, y, w, h] : moves)
    {
        if (w <= 0 || h <= 0)
            continue;
        double dx = double(right - left) / w, dy = double(bottom - top) / h;
        double sy = dy / 2;
        for (int j = 0; j < h; j++, sy += dy)
        {
            double sx = dx / 2;
            for (int i = 0; i < w; i++, sx += dx)
                copy(x + i, y + j, left + int(sx), top + int(sy));
        }
    }
    const unsigned stride = width * 4;
    Bytes rows((stride + 1) * height);
    for (unsigned y = 0; y < height; y++)
    {
        auto out = rows.data() + (stride + 1) * y;
        *out++ = filters[y];
        for (unsigned x = 0; x < stride; x++)
        {
            unsigned i = y * stride + x;
            int a = x >= 4 ? rgba[i - 4] : 0, b = y ? rgba[i - stride] : 0, c = y && x >= 4 ? rgba[i - stride - 4] : 0;
            int predictor = 0;
            switch (filters[y])
            {
            case 0:
                break;
            case 1:
                predictor = a;
                break;
            case 2:
                predictor = b;
                break;
            case 3:
                predictor = (a + b) / 2;
                break;
            case 4:
                predictor = paeth(a, b, c);
                break;
            default:
                return false;
            }
            out[x] = uint8_t(rgba[i] - predictor);
        }
    }
    png = {137, 80, 78, 71, 13, 10, 26, 10};
    Bytes header;
    word(header, width);
    word(header, height);
    header.insert(header.end(), {8, 6, 0, 0, 0});
    chunk(png, "IHDR", header.data(), header.size());
    zng_stream stream{};
    if (zng_deflateInit2(&stream, -1, Z_DEFLATED, 15, 9, Z_FILTERED) != Z_OK)
        return false;
    // Pillow feeds one filtered row at a time. A whole-image deflate call
    // changes the match boundaries even with the same compressor settings.
    Bytes buffer(65536);
    stream.next_out = buffer.data();
    stream.avail_out = buffer.size();
    int result = Z_OK;
    for (unsigned y = 0; y <= height && result == Z_OK; y++)
    {
        stream.next_in = rows.data() + y * (stride + 1);
        stream.avail_in = y < height ? stride + 1 : 0;
        do
        {
            result = zng_deflate(&stream, y == height ? Z_FINISH : Z_NO_FLUSH);
            if (!stream.avail_out || result == Z_STREAM_END)
            {
                if (stream.avail_out < buffer.size())
                    chunk(png, "IDAT", buffer.data(), buffer.size() - stream.avail_out);
                stream.next_out = buffer.data();
                stream.avail_out = buffer.size();
            }
        } while (result == Z_OK && (stream.avail_in || y == height));
    }
    zng_deflateEnd(&stream);
    chunk(png, "IEND", nullptr, 0);
    return result == Z_STREAM_END;
}
} // namespace TouhouCtr
