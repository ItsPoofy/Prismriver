// Original retail inputs are verified before the first output is created.
#include <algorithm>
#include <array>
#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <jpeglib.h>
#include <map>
#include <memory>
#include <png.h>
#include <set>
#include <setjmp.h>
#include <string>
#include <sys/stat.h>
#include <vector>
#include <zlib.h>
#ifdef __3DS__
#include <3ds.h>
#include <bunbunmaru.hpp>
#include <touhou_ctr/AssetConversion.hpp>
#include <unistd.h>
#else
#include <filesystem>
#endif
#if CONVERT_GAME == 6
#include <zstd.h>
namespace TouhouCtr
{
bool ClassicSheet(const std::vector<uint8_t> &, unsigned, unsigned, const std::vector<uint8_t> &,
                  const std::vector<std::array<int, 8>> &, std::vector<uint8_t> &);
}
#elif CONVERT_GAME == 8
#include "Archive.hpp"
#endif

namespace TouhouCtr
{
namespace
{
using Byte = uint8_t;
using Bytes = std::vector<Byte>;
using Path = std::string;
using Line = std::vector<std::string>;
using File = std::unique_ptr<FILE, decltype(&fclose)>;
constexpr int game = CONVERT_GAME;
File openFile(const Path &name, const char *mode = "rb")
{
#ifdef _WIN32
    return File(_wfopen(std::filesystem::u8path(name).c_str(), std::wstring(mode, mode + strlen(mode)).c_str()),
                fclose);
#else
    return File(fopen(name.c_str(), mode), fclose);
#endif
}
bool exists(const Path &path)
{
#ifdef _WIN32
    return std::filesystem::exists(std::filesystem::u8path(path));
#else
    struct stat info{};
    return stat(path.c_str(), &info) == 0;
#endif
}
bool directory(const Path &path)
{
#ifdef __3DS__
    return exists(path) || mkdir(path.c_str(), 0755) == 0;
#else
    return std::filesystem::create_directory(std::filesystem::u8path(path)) || exists(path);
#endif
}
bool parents(const Path &path)
{
    size_t start = path.find(":/");
    start = start == Path::npos ? 0 : start + 2;
    for (auto pos = path.find('/', start); pos != Path::npos; pos = path.find('/', pos + 1))
        if (pos && !directory(path.substr(0, pos)))
            return false;
    return true;
}
bool readData(FILE *f, void *data, size_t n)
{
    return f && fread(data, 1, n, f) == n;
}
bool writeData(FILE *f, const void *data, size_t n)
{
    return f && fwrite(data, 1, n, f) == n;
}
bool finish(File &f)
{
    return f && fclose(f.release()) == 0;
}
bool save(const Path &file, const void *bytes, size_t n)
{
    if (!parents(file))
        return false;
    auto f = openFile(file, "wb");
    return writeData(f.get(), bytes, n) && finish(f);
}
bool save(const Path &file, const Bytes &data)
{
    return save(file, data.data(), data.size());
}
unsigned num(const Path &token)
{
    return strtoul(token.c_str(), nullptr, 10);
}
template <class T> T get(const Byte *p)
{
    T x;
    memcpy(&x, p, sizeof(x));
    return x;
}
template <class T> void put(Byte *p, T x)
{
    memcpy(p, &x, sizeof(x));
}
bool ends(const Path &s, const char *suffix)
{
    return s.size() >= strlen(suffix) && s.compare(s.size() - strlen(suffix), strlen(suffix), suffix) == 0;
}
bool line(FILE *f, Line &fields)
{
    fields.clear();
    fields.emplace_back();
    for (unsigned i = 0; i < 16384; i++)
    {
        int ch = fgetc(f);
        if (ch == EOF)
            return false;
        if (ch == '\n')
            return true;
        if (ch == '\t')
            fields.emplace_back();
        else
            fields.back().push_back(char(ch));
    }
    return false;
}
bool tick(const Path &label, unsigned value = 0, unsigned max = 0)
{
#ifdef __3DS__
    if (!aptMainLoop())
        return false;
    hidScanInput();
    if (hidKeysDown() & KEY_B)
        return false;
    printf("\x1b[5;1H\x1b[J%.38s\n", label.c_str());
    if (max)
        printf("%u%%", unsigned(uint64_t(value) * 100 / max));
#else
    (void)label;
    (void)value;
    (void)max;
#endif
    return true;
}
struct Input
{
    Path name;
    unsigned size, crc;
    bool valid(const Path &root) const
    {
        auto file = openFile(root + name);
        if (!file || fseek(file.get(), 0, SEEK_END) || ftell(file.get()) != long(size))
            return false;
        rewind(file.get());
        Bytes buffer(65536);
        unsigned checksum = 0;
        for (unsigned pos = 0; pos < size;)
        {
            unsigned n = std::min<unsigned>(buffer.size(), size - pos);
            if (!readData(file.get(), buffer.data(), n))
                return false;
            checksum = crc32(checksum, buffer.data(), n);
            pos += n;
            if (!(pos % 1048576) && !tick(name, pos, size))
                return false;
        }
        return checksum == crc;
    }
};
struct Entry
{
    unsigned input, offset, length, size;
#if CONVERT_GAME == 6
    unsigned flags = 0;
    std::array<Byte, 16> mask{};
#endif
};
struct Installer
#if CONVERT_GAME == 8
    : th08::ArchiveSource
#endif
{
    Path source, dest;
    bool classic = false;
    File common{nullptr, fclose};
    std::vector<Input> inputs, checks;
    std::set<Path> outputs;
    uint64_t required = 0;
    std::map<Path, Entry> entries;
#if CONVERT_GAME == 8
    th08::Archive archive;
    unsigned size() const override
    {
        return inputs[0].size;
    }
    bool read(unsigned offset, Byte *out, unsigned count) override
    {
        auto f = openFile(source + inputs[0].name);
        return f && !fseek(f.get(), offset, SEEK_SET) && readData(f.get(), out, count);
    }
#endif
    bool member(const Path &name, Bytes &out)
    {
#if CONVERT_GAME == 8
        return archive.read(name.c_str(), out);
#else
        auto it = entries.find(name);
        if (it == entries.end())
            return false;
        const auto &e = it->second;
        auto f = openFile(source + inputs.at(e.input).name);
        Bytes packed(e.length);
        if (!f || fseek(f.get(), e.offset, SEEK_SET) || !readData(f.get(), packed.data(), packed.size()))
            return false;
        out.resize(e.size);
#if CONVERT_GAME == 6
        if (classic)
        {
            for (size_t i = 0; i < packed.size(); i++)
                packed[i] ^= e.mask[i % 16];
            if (e.flags & 1)
                return ZSTD_decompress(out.data(), out.size(), packed.data(), packed.size()) == out.size();
            out.swap(packed);
            return out.size() == e.size;
        }
#endif
        size_t bit = 0, used = 0;
        auto bits = [&](int count) {
            unsigned value = 0;
            while (count--)
            {
                value = (value << 1) | ((packed[bit / 8] >> (7 - (bit & 7))) & 1);
                ++bit;
            }
            return value;
        };
        while (used < e.size)
        {
            if (bit + 9 > packed.size() * 8)
                return false;
            if (bits(1))
            {
                out[used++] = bits(8);
                continue;
            }
            if (bit + 17 > packed.size() * 8)
                return false;
            unsigned start = bits(13), length = bits(4) + 3;
            if (!start || length > e.size - used)
                return false;
            for (unsigned j = 0; j < length; j++)
            {
                unsigned distance = ((used - start - j) & 8191) + 1;
                out[used] = used >= distance ? out[used - distance] : 0;
                used++;
            }
        }
        return true;
#endif
    }
    bool effect(const Path &);
    bool texture(const Path &);
    bool pack();
    bool animation(const Line &);
    bool track(FILE *, const Line &);
    bool convert(FILE *);
    bool index(FILE *);
};

bool Installer::index(FILE *plan)
{
    Line row;
    if (!line(plan, row) || row.size() != 2 || row[0] != "CTR1" || num(row[1]) != game)
        return false;
    while (line(plan, row))
    {
        if (row[0] == "input" && row.size() == 4)
            inputs.push_back({row[1], num(row[2]), num(row[3])});
        else if (row[0] == "check" && row.size() == 4)
            checks.push_back({row[1], num(row[2]), num(row[3])});
        else if (row[0] == "output" && row.size() == 3)
        {
            outputs.insert(row[1]);
            required += num(row[2]);
        }
#if CONVERT_GAME == 6
        else if (row[0] == "classic" && row.size() == 8 && row[7].size() == 32)
        {
            classic = true;
            auto &entry = entries[row[1]];
            entry = {num(row[2]), num(row[3]), num(row[4]), num(row[5]), num(row[6])};
            for (unsigned j = 0; j < 16; j++)
                entry.mask[j] = strtoul(row[7].substr(j * 2, 2).c_str(), nullptr, 16);
        }
#endif
        else if (row[0] == "entry" && row.size() == 6)
            entries[row[1]] = {num(row[2]), num(row[3]), num(row[4]), num(row[5])};
        else
            return row[0] == "begin" && inputs.size() == (game == 6 ? (classic ? 24 : 23) : 2);
    }
    return false;
}
// DSP-ADPCM predictor search, following the VGAudio encoder used by PrepareAudio.
struct History
{
    int prev = 0, older = 0;
};
bool encodeFrame(const int16_t *samples, unsigned count, const int16_t *coef, History &history, Byte *output)
{
    int pcm[16] = {history.older, history.prev};
    for (unsigned i = 0; i < count; i++)
        pcm[i + 2] = samples[i];
    uint64_t best = UINT64_MAX;
    History next;
    for (int p = 0; p < 8; p++)
    {
        int a = coef[2 * p], b = coef[2 * p + 1], peak = 0;
        for (int i = 0; i < 14; i++)
        {
            int delta = std::clamp(pcm[i + 2] - (pcm[i + 1] * a + pcm[i] * b) / 2048, -32768, 32767);
            if (std::abs(delta) > std::abs(peak))
                peak = delta;
        }
        int power = 0;
        while (power <= 12 && (peak > 7 || peak < -8))
        {
            peak /= 2;
            power++;
        }
        power = std::max(-1, power - 2);
        int decoded[16] = {history.older, history.prev};
        int codes[14], overflow;
        uint64_t error;
        do
        {
            int scale = 2048 << ++power;
            overflow = 0;
            error = 0;
            for (int i = 0; i < 14; i++)
            {
                int prediction = decoded[i + 1] * a + decoded[i] * b;
                int delta = pcm[i + 2] * 2048 - prediction;
                int raw = int(double(float(delta) / scale) + (delta > 0 ? 0.4999999f : -0.4999999f));
                int code = std::clamp(raw, -8, 7);
                overflow = std::max(overflow, std::abs(raw - code));
                codes[i] = code & 15;
                decoded[i + 2] = std::clamp((prediction + code * scale + 1024) >> 11, -32768, 32767);
                int64_t diff = pcm[i + 2] - decoded[i + 2];
                error += diff * diff;
            }
            for (int x = overflow + 8; x > 256; x >>= 1)
                power = std::min(11, power + 1);
        } while (power < 12 && overflow > 1);
        if (error >= best)
            continue;
        best = error;
        output[0] = Byte(p * 16 + power);
        for (unsigned i = 0; i < 7; i++)
            output[1 + i] = Byte(2 * i < count ? codes[i * 2] * 16 + codes[i * 2 + 1] : 0);
        next = {decoded[count + 1], decoded[count]};
    }
    history = next;
    return best != UINT64_MAX;
}
bool Installer::track(FILE *plan, const Line &row)
{
    const auto &name = row[1];
    auto input = openFile(source + inputs.at(num(row[2])).name);
    unsigned start = num(row[3]), loop = num(row[4]);
    int gain = num(row[5]);
    Byte header[92];
    if (!readData(plan, header, sizeof(header)) || !input || fseek(input.get(), start, SEEK_SET) ||
        !parents(dest + name))
        return false;
    unsigned total = get<unsigned>(header + 24), blocks = get<unsigned>(header + 16);
    Bytes table(blocks * 24);
    auto output = openFile(dest + name, "wb");
    if (!writeData(output.get(), header, sizeof(header)) || !writeData(output.get(), table.data(), table.size()))
        return false;
    History histories[2];
    constexpr unsigned chunk = 14336;
    std::vector<int16_t> raw(2 * chunk);
    Bytes encoded(8192);
    unsigned pos = 0;
    for (unsigned block = 0; block < blocks; block++)
    {
        if (block % 8 == 0 && !tick(name, pos, total))
            return false;
        unsigned frames = std::min(chunk, (pos < loop ? loop : total) - pos), bytes = (frames + 13) / 14 * 8;
        if (!frames || !readData(input.get(), raw.data(), frames * 4))
            return false;
        auto record = table.data() + 24 * block;
        put(record, frames);
        put(record + 4, bytes);
        put(record + 8, unsigned(ftell(output.get())));
        for (unsigned channel = 0; channel < 2; channel++)
        {
            auto &h = histories[channel];
            int16_t coefficients[16];
            memcpy(coefficients, header + 28 + 32 * channel, 32);
            put(record + 14 + channel * 6, int16_t(h.prev));
            put(record + 16 + channel * 6, int16_t(h.older));
            for (unsigned i = 0; i < frames; i += 14)
            {
                int16_t pcm[14];
                unsigned count = std::min(14u, frames - i);
                for (unsigned j = 0; j < count; j++)
                {
                    int scaled = int(raw[2 * (i + j) + channel]) * gain;
                    pcm[j] = (scaled + (scaled < 0 ? -50 : 50)) / 100;
                }
                if (!encodeFrame(pcm, count, coefficients, h, encoded.data() + i / 14 * 8))
                    return false;
            }
            put(record + 12 + channel * 6, uint16_t(encoded[0]));
            if (!writeData(output.get(), encoded.data(), bytes))
                return false;
        }
        pos += frames;
    }
    return pos == total && !fseek(output.get(), 92, SEEK_SET) && writeData(output.get(), table.data(), table.size()) &&
           finish(output);
}

bool Installer::effect(const Path &stem)
{
    Bytes wav;
    if (!member(stem + ".wav", wav) || wav.size() < 44)
        return false;
    unsigned rate = 0, channels = 0, depth = 0, size = 0;
    const Byte *pcm = nullptr;
    for (size_t pos = 12; pos + 8 <= wav.size();)
    {
        auto p = wav.data() + pos;
        unsigned n = get<unsigned>(p + 4);
        if (n > wav.size() - pos - 8)
            return false;
        if (!memcmp(p, "fmt ", 4) && n >= 16)
        {
            channels = get<uint16_t>(p + 10);
            rate = get<unsigned>(p + 12);
            depth = get<uint16_t>(p + 22);
        }
        if (!memcmp(p, "data", 4))
        {
            pcm = p + 8;
            size = n;
            break;
        }
        pos += 8 + n + (n & 1);
    }
    if (!pcm || !channels || channels > 2 || rate < 8000 || rate > 48000 || (depth != 8 && depth != 16))
        return false;
    int count = size / (channels * (depth / 8));
    if (count <= 0 || count > int(rate * 30))
        return false;
    unsigned frames = (uint64_t(count) * 44100 + rate - 1) / rate;
    Bytes result(16 + frames * channels * 2);
    memcpy(result.data(), "PCM3", 4);
    put(result.data() + 4, 44100u);
    put(result.data() + 8, channels);
    put(result.data() + 12, frames);
    std::vector<double> filter(16 * 256);
    constexpr double pi = 3.141592653589793;
    double cutoff = std::min(1., 44100. / rate);
    for (int phase = 0; phase < 256; phase++)
    {
        double sum = 0;
        for (int j = 0; j < 16; j++)
        {
            double x = j - 7 - phase / 256.;
            double y = pi * x * cutoff;
            sum += filter[phase * 16 + j] = cutoff * (y ? sin(y) / y : 1) * (.5 + .5 * cos(pi * x / 8));
        }
        for (int j = 0; j < 16; j++)
            filter[phase * 16 + j] /= sum;
    }
    std::vector<double> values(frames * channels);
    double peak = 0;
    for (unsigned i = 0; i < frames; i++)
    {
        uint64_t at = uint64_t(i) * rate;
        unsigned phase = (at % 44100) * 256 / 44100;
        for (unsigned ch = 0; ch < channels; ch++)
        {
            double value = 0;
            float products[16]{};
            for (int j = 0; j < 16; j++)
            {
                int frame = int(at / 44100) + j - 7;
                if (frame < 0 || frame >= count)
                    continue;
                unsigned k = frame * channels + ch;
                int sample = depth == 8 ? (int(pcm[k]) - 128) * 256 : get<int16_t>(pcm + k * 2);
                double weight = filter[phase * 16 + j];
                if (rate == 44100)
                {
                    if (j == 7)
                        value = sample;
                }
                else if (game == 8)
                    value += sample * weight;
                else
                    products[j] = sample * float(weight);
            }
            if (game != 8 && rate != 44100)
            {
                if (channels == 1)
                {
                    // NumPy reduces a contiguous 16-element float row through eight partial sums.
                    for (int j = 0; j < 8; j++)
                        products[j] += products[j + 8];
                    for (int width = 1; width < 8; width *= 2)
                        for (int j = 0; j < 8; j += width * 2)
                            products[j] += products[j + width];
                    value = products[0];
                }
                else
                    for (float term : products)
                        value = float(value) + term;
            }
            values[i * channels + ch] = value;
            peak = std::max(peak, std::abs(value));
        }
    }
    double gain = game == 8 && rate != 44100 && peak > 32766 ? 32766 / peak : 1;
    for (unsigned i = 0; i < values.size(); i++)
    {
        double sample = values[i] * gain;
        double tie = floor(sample) + .5;
        if (std::abs(sample - tie) < 1e-10)
            sample = tie;
        double v = game == 8 ? nearbyint(sample) : copysign(floor(std::abs(float(sample)) + .5f), sample);
        put(result.data() + 16 + i * 2, int16_t(std::clamp(v, -32768., 32767.)));
    }
    Path file = stem + ".pcm";
    if (game == 6 && !save(dest + "variants/sound-Original/audio/" + file, result))
        return false;
    return save(dest + (game == 8 ? "" : "audio/") + file, result);
}
struct Image
{
    unsigned w = 0, h = 0;
    Bytes rgba;
};
struct JpegError
{
    jpeg_error_mgr mgr;
    jmp_buf jump;
};
bool decode(const Bytes &file, Image &img)
{
    if (file.size() < 8)
        return false;
    if (!png_sig_cmp(file.data(), 0, 8))
    {
        png_image info{};
        info.version = PNG_IMAGE_VERSION;
        if (!png_image_begin_read_from_memory(&info, file.data(), file.size()))
            return false;
        img.w = info.width;
        img.h = info.height;
        info.format = PNG_FORMAT_RGBA;
        bool ok = false;
        if (img.w <= 1024 && img.h <= 1024)
        {
            img.rgba.resize(PNG_IMAGE_SIZE(info));
            ok = png_image_finish_read(&info, nullptr, img.rgba.data(), 0, nullptr);
        }
        png_image_free(&info);
        return ok;
    }
    jpeg_decompress_struct jpeg{};
    JpegError error{};
    jpeg.err = jpeg_std_error(&error.mgr);
    error.mgr.error_exit = [](j_common_ptr c) { longjmp(reinterpret_cast<JpegError *>(c->err)->jump, 1); };
    if (setjmp(error.jump))
    {
        jpeg_destroy_decompress(&jpeg);
        return false;
    }
    jpeg_create_decompress(&jpeg);
    jpeg_mem_src(&jpeg, file.data(), file.size());
    jpeg_read_header(&jpeg, TRUE);
    jpeg.out_color_space = JCS_EXT_RGBA;
    jpeg_start_decompress(&jpeg);
    img.w = jpeg.output_width;
    img.h = jpeg.output_height;
    if (img.w > 1024 || img.h > 1024)
    {
        jpeg_destroy_decompress(&jpeg);
        return false;
    }
    img.rgba.resize(img.w * img.h * 4);
    while (jpeg.output_scanline < img.h)
    {
        JSAMPROW row = img.rgba.data() + jpeg.output_scanline * img.w * 4;
        jpeg_read_scanlines(&jpeg, &row, 1);
    }
    jpeg_finish_decompress(&jpeg);
    jpeg_destroy_decompress(&jpeg);
    return true;
}
unsigned padded(unsigned size)
{
    unsigned n = 8;
    while (n < size)
        n *= 2;
    return n;
}
unsigned tiled(unsigned x, unsigned y, unsigned w)
{
    constexpr unsigned spread[] = {0, 1, 4, 5, 16, 17, 20, 21};
    return (y & ~7u) * w + (x & ~7u) * 8 + spread[x & 7] + 2 * spread[y & 7];
}
Bytes surface(const Image &image, unsigned fmt = 0)
{
    unsigned w = image.w, h = image.h, pw = padded(w), ph = padded(h), offset = game == 7 ? 8 : 28;
    unsigned stride = fmt == 0 ? 4 : fmt == 1 ? 3 : 2;
    Bytes result(offset + pw * ph * stride);
    if (game == 7)
    {
        memcpy(result.data(), "GPU1", 4);
        put(result.data() + 4, uint16_t(w));
        put(result.data() + 6, uint16_t(h));
    }
    else
    {
        memcpy(result.data(), game == 6 ? "TXN2" : "P8TX", 4);
        unsigned fields[] = {w, h, game == 6 ? pw : 21, game == 6 ? ph : pw, game == 6 ? fmt : ph, 0};
        memcpy(result.data() + 4, fields, 24);
    }
    for (unsigned y = 0; y < h; y++)
        for (unsigned x = 0; x < w; x++)
        {
            auto src = image.rgba.data() + 4 * (y * w + x);
            auto dst = result.data() + offset + stride * tiled(x, y, pw);
            unsigned r = src[0], g = src[1], b = src[2], a = src[3];
            if (fmt == 0)
                put(dst, (r << 24) | (g << 16) | (b << 8) | a);
            else if (fmt == 1)
            {
                dst[0] = b;
                dst[1] = g;
                dst[2] = r;
            }
            else if (fmt == 2)
                put(dst, uint16_t((r >> 3) << 11 | (g >> 3) << 6 | (b >> 3) << 1 | (a >> 7)));
            else if (fmt == 3)
                put(dst, uint16_t((r >> 3) << 11 | (g >> 2) << 5 | (b >> 3)));
            else
                put(dst, uint16_t((r >> 4) << 12 | (g >> 4) << 8 | (b >> 4) << 4 | (a >> 4)));
        }
    return result;
}
// Pillow's separable Lanczos-3 kernel for sheets with a different authored size.
void resizeAxis(Image &img, unsigned target, bool vertical)
{
    unsigned n = vertical ? img.h : img.w;
    if (n == target)
        return;
    unsigned w = vertical ? img.w : target, h = vertical ? target : img.h;
    Bytes dst(w * h * 4);
    const double scale = double(n) / target, filter = std::max(1., scale);
    for (unsigned i = 0; i < target; i++)
    {
        double center = (i + .5) * scale;
        int first = std::max(0, int(center - 3 * filter + .5)), last = std::min(int(n), int(center + 3 * filter + .5));
        std::vector<double> coeffs;
        double sum = 0;
        for (int j = first; j < last; j++)
        {
            double x = (j + .5 - center) / filter * 3.141592653589793;
            double v = x == 0 ? 1 : sin(x) / x * sin(x / 3) / (x / 3);
            coeffs.push_back(v);
            sum += v;
        }
        for (unsigned k = 0; k < (vertical ? w : h); k++)
            for (unsigned ch = 0; ch < 4; ch++)
            {
                int value = 1 << 21;
                for (int j = first; j < last; j++)
                {
                    int coeff = lround(coeffs[j - first] * (1 << 22) / sum);
                    value += coeff * img.rgba[4 * (vertical ? j * w + k : k * n + j) + ch];
                }
                dst[4 * (vertical ? i * w + k : k * w + i) + ch] = std::clamp(value >> 22, 0, 255);
            }
    }
    img = {w, h, std::move(dst)};
}
bool Installer::texture(const Path &name)
{
    auto normalized = [&](const Path &file, Bytes &out) {
        if (!classic)
            return member(file, out);
        auto input = openFile(dest + "data/" + file);
        if (!input || fseek(input.get(), 0, SEEK_END))
            return false;
        long size = ftell(input.get());
        if (size <= 0)
            return false;
        rewind(input.get());
        out.resize(size);
        return readData(input.get(), out.data(), out.size());
    };
    Bytes data;
    if (!normalized(name, data))
        return false;
    Image image;
    unsigned format = 0;
    if (ends(name, ".anm"))
    {
        if (data.size() < 64)
            return false;
        unsigned w = get<unsigned>(&data[12]), h = get<unsigned>(&data[16]), fmt = get<unsigned>(&data[20]);
        if (!w || !h || w > 1024 || h > 1024 || fmt > 5)
            return false;
        auto load = [&](unsigned offset, Image &result) {
            if (offset >= data.size() || !memchr(data.data() + offset, 0, data.size() - offset))
                return false;
            Path path(reinterpret_cast<const char *>(&data[offset]));
            path.erase(0, path.find_last_of("/\\") + 1);
            Bytes file;
            if (!normalized(path, file) || !decode(file, result))
                return false;
            resizeAxis(result, w, false);
            resizeAxis(result, h, true);
            return true;
        };
        if (!load(get<unsigned>(&data[28]), image))
            return false;
        unsigned alpha = get<unsigned>(&data[36]);
        if (alpha)
        {
            Image mask;
            if (!load(alpha, mask))
                return false;
            for (unsigned i = 0; i < w * h; i++)
                image.rgba[i * 4 + 3] = mask.rgba[i * 4];
        }
        constexpr unsigned formats[] = {0, 0, 2, 3, 1, 4};
        format = formats[fmt];
    }
    else if (!decode(data, image))
        return false;
    return save(dest + (game == 6 ? "textures/" : "") + name + (game == 6 ? ".bin" : ".p8t"), surface(image, format));
}

uint32_t rotatePixel(uint32_t color, unsigned format)
{
    if (format == 1)
        return (color << 8) | (color >> 24);
    if (format == 5)
        return uint16_t((color << 4) | (color >> 12));
    return color;
}
bool tile7(Bytes &data, bool player)
{
    for (unsigned pos = 0; pos + 64 <= data.size();)
    {
        auto p = data.data() + pos;
        unsigned relative = get<unsigned>(p + 48), next = get<unsigned>(p + 56);
        if (relative && get<unsigned>(p + 52))
        {
            if (relative > data.size() - pos - 16)
                return false;
            auto t = p + relative;
            unsigned fmt = get<uint16_t>(t + 6), w = get<uint16_t>(t + 8), h = get<uint16_t>(t + 10),
                     stride = fmt == 1 ? 4 : 2;
            if (!w || !h || w > 1024 || h > 1024 || w % 8 || h % 8 ||
                w * h * stride > data.size() - pos - relative - 16)
                return false;
            Bytes src(t + 16, t + 16 + w * h * stride);
            for (unsigned y = 0; y < h; y++)
                for (unsigned x = 0; x < w; x++)
                {
                    auto from = &src[(y * w + x) * stride];
                    unsigned value = stride == 4 ? get<unsigned>(from) : get<uint16_t>(from);
                    if (player && !pos && !(value >> (stride * 6)))
                        value = 0;
                    value = rotatePixel(value, fmt);
                    memcpy(t + 16 + tiled(x, y, w) * stride, &value, stride);
                }
            put(t + 6, uint16_t(fmt | 0x8000));
        }
        if (!next)
            break;
        if (next > data.size() - pos)
            return false;
        pos += next;
    }
    return true;
}
bool Installer::pack()
{
    unsigned count = 0;
    for (const auto &[name, e] : entries)
        if (!ends(name, ".wav"))
            count++;
    auto file = openFile(dest + "th07.pack", "wb");
    Bytes table(8 + 40 * count);
    memcpy(table.data(), "PCB1", 4);
    put(&table[4], count);
    if (!writeData(file.get(), table.data(), table.size()))
        return false;
    unsigned index = 0;
    for (const auto &[name, e] : entries)
    {
        if (ends(name, ".wav"))
            continue;
        Bytes bytes;
        if (!tick(name) || !member(name, bytes) || name.size() >= 32)
            return false;
        if (ends(name, ".anm") && !tile7(bytes, name.starts_with("player")))
            return false;
        if (ends(name, ".jpg"))
        {
            Image image;
            if (!decode(bytes, image))
                return false;
            bytes = surface(image);
        }
        auto record = table.data() + 8 + 40 * index++;
        memcpy(record, name.c_str(), name.size());
        put(record + 32, unsigned(ftell(file.get())));
        put(record + 36, unsigned(bytes.size()));
        if (!writeData(file.get(), bytes.data(), bytes.size()))
            return false;
    }
    return !fseek(file.get(), 0, SEEK_SET) && writeData(file.get(), table.data(), table.size()) && finish(file);
}
bool writeAtlas(const Path &file, const Byte *src, unsigned w, unsigned h, unsigned fmt, bool retain, bool reduce)
{
    unsigned factor = std::max(1u, std::max(w, h) / 1024);
    if (factor > 1 && fmt != 5)
        return false;
    w /= factor;
    h /= factor;
    unsigned pw = padded(w), ph = padded(h), stride = fmt == 1 && !reduce ? 4 : 2;
    unsigned cpu = retain ? w * h * stride : 0;
    unsigned header[] = {0x58543850, w, h, reduce || fmt == 5 ? 26u : fmt == 1 ? 21u : 23u, pw, ph, cpu};
    Bytes data(28 + pw * ph * stride + cpu);
    memcpy(data.data(), header, sizeof(header));
    for (unsigned y = 0; y < h; y++)
        for (unsigned x = 0; x < w; x++)
        {
            unsigned index = y * w + x;
            unsigned value = 0;
            if (factor > 1)
            {
                for (unsigned ch = 0; ch < 4; ch++)
                {
                    auto avg = [&](unsigned row, unsigned shift) {
                        unsigned sum = 0;
                        for (unsigned col = 0; col < factor; col++)
                        {
                            unsigned pixel =
                                get<uint16_t>(src + 2 * ((y * factor + row) * w * factor + x * factor + col));
                            unsigned component = ((pixel >> shift) & 15) * 17, alpha = (pixel >> 12) * 17;
                            sum += shift == 12 ? alpha : (component * alpha + 127) / 255;
                        }
                        return (sum + factor / 2) / factor;
                    };
                    auto channel = [&](unsigned shift) {
                        unsigned sum = 0;
                        for (unsigned row = 0; row < factor; row++)
                            sum += avg(row, shift);
                        return (sum + factor / 2) / factor;
                    };
                    unsigned c = channel(ch * 4), a = channel(12);
                    if (ch != 3 && a)
                        c = std::min(255u, c * 255 / a);
                    value |= ((c * 15 + 127) / 255) << (ch * 4);
                }
            }
            else if (fmt == 1)
            {
                unsigned original = get<unsigned>(src + index * 4);
                if (!reduce)
                    value = original;
                else
                    for (unsigned c = 0; c < 4; c++)
                        value |= ((((original >> (c * 8)) & 255) * 15 + 127) / 255) << (c * 4);
            }
            else
                value = get<uint16_t>(src + index * 2);
            if (cpu)
                memcpy(data.data() + 28 + (pw * ph + index) * stride, &value, stride);
            value = rotatePixel(value, reduce ? 5 : fmt);
            memcpy(data.data() + 28 + tiled(x, y, pw) * stride, &value, stride);
        }
    return save(file, data);
}
bool Installer::animation(const Line &row)
{
    Bytes data, result;
    if (!member(row[1], data))
        return false;
    unsigned offset = 0;
    for (size_t i = 2; i < row.size(); i++)
    {
        if (offset + 64 > data.size())
            return false;
        auto start = data.data() + offset;
        unsigned next = get<unsigned>(start + 56), length = next ? next : data.size() - offset;
        if (length > data.size() - offset || length < 64)
            return false;
        if (start[52])
        {
            unsigned relative = get<unsigned>(start + 48);
            if (relative > length - 16 || relative < 64)
                return false;
            auto header = start + relative;
            unsigned fmt = get<uint16_t>(header + 6), w = get<uint16_t>(header + 8), h = get<uint16_t>(header + 10);
            if (w < 1 || h < 1 || w > 4096 || h > 4096 || w * h * (fmt == 1 ? 4 : 2) > length - relative - 16 ||
                row[i].size() != 16)
                return false;
            Path key = dest + "textures/" + row[i];
            bool cpu = row[1] == "front.anm";
            if (!writeAtlas(key + ".p8t", header + 16, w, h, fmt, cpu, false))
                return false;
            if (fmt == 1 && !writeAtlas(key + "s.p8t", header + 16, w, h, fmt, cpu, true))
                return false;
            unsigned scale = std::max(1u, std::max(w, h) / 1024);
            put(header + 4, uint16_t(0x3843));
            put(header + 8, uint16_t(w / scale));
            put(header + 10, uint16_t(h / scale));
            put(header + 12, 16u);
            put(start + 56, next ? relative + 32 : 0u);
            result.insert(result.end(), start, header + 16);
            result.insert(result.end(), row[i].begin(), row[i].end());
        }
        else
            result.insert(result.end(), start, start + length);
        offset += length;
    }
    return offset == data.size() && save(dest + row[1], result);
}
bool unpackResource(FILE *plan, unsigned length, unsigned packed, Bytes &data, const Bytes &dict = {})
{
    Bytes compressed(packed);
    if (!readData(plan, compressed.data(), packed))
        return false;
    data.resize(length);
    z_stream stream{};
    stream.next_in = compressed.data();
    stream.avail_in = packed;
    stream.next_out = data.data();
    stream.avail_out = length;
    if (inflateInit(&stream) != Z_OK)
        return false;
    int code = inflate(&stream, Z_FINISH);
    if (code == Z_NEED_DICT && inflateSetDictionary(&stream, dict.data(), dict.size()) == Z_OK)
        code = inflate(&stream, Z_FINISH);
    inflateEnd(&stream);
    return code == Z_STREAM_END && stream.total_out == length;
}
bool Installer::convert(FILE *plan)
{
#if CONVERT_GAME == 8
    if (!archive.open(*this))
        return false;
#endif
    Line row;
    while (line(plan, row))
    {
        auto &op = row[0];
        Path name = row.size() > 1 ? row[1] : op;
        if (!tick(name))
            return false;
        Bytes data;
        bool ok = false;
        if (op == "raw")
            ok = member(name, data) && save(dest + (game == 6 ? "data/" : "") + name, data);
#if CONVERT_GAME == 6
        else if (op == "dds" && row.size() == 5)
        {
            Bytes dds, filters(num(row[3]));
            std::vector<std::array<int, 8>> moves(num(row[4]));
            ok = member(name.substr(0, name.size() - 4) + ".dds", dds) &&
                 readData(plan, filters.data(), filters.size()) &&
                 (moves.empty() || readData(plan, moves.data(), moves.size() * sizeof(moves[0]))) &&
                 ClassicSheet(dds, num(row[2]), num(row[3]), filters, moves, data) && save(dest + "data/" + name, data);
        }
        else if (op == "shared" && row.size() == 5)
        {
            ok = common && !fseek(common.get(), num(row[4]), SEEK_SET) &&
                 unpackResource(common.get(), num(row[2]), num(row[3]), data) && save(dest + name, data);
        }
#endif
        else if (op == "stage")
        {
            Bytes old;
            ok = member(name, old) && unpackResource(plan, num(row[2]), num(row[3]), data, old) &&
                 save(dest + "data/" + name, data);
        }
        else if (op == "texture" || op == "image")
            ok = texture(name);
        else if (op == "effect")
            ok = effect(name);
        else if (op == "track")
            ok = track(plan, row);
        else if (op == "animation")
            ok = animation(row);
        else if (op == "pack")
            ok = pack();
        else if (op == "player")
        {
            Bytes extra;
            if (!member(name, data) || !tile7(data, true) || data.size() < 131072 || !save(dest + row[2], data) ||
                !unpackResource(plan, num(row[5]), num(row[6]), extra) || num(row[4]) > extra.size())
                return false;
            extra.insert(extra.begin() + num(row[4]), data.end() - 131072, data.end());
            ok = save(dest + row[3], extra);
        }
        else if (op == "resource")
            ok = unpackResource(plan, num(row[2]), num(row[3]), data) && save(dest + name, data);
        else if (op == "soundtrack")
        {
            auto file = openFile(source + "thbgm.dat");
            Byte first[16];
            ok = readData(file.get(), first, 16) && save(dest + "soundtrack-header.bin", first, 16) &&
                 save(dest + "music/gain.txt", "93\n", 3);
        }
        else if (op == "version")
        {
            if (checks.empty())
                return false;
            for (const auto &file : checks)
            {
                if (!file.valid(dest))
                {
                    printf("Check failed: %.34s\n", file.name.c_str());
                    return false;
                }
            }
            name += '\n';
            return save(dest + "asset-version.txt", name.data(), name.size());
        }
        if (!ok)
        {
            printf("Failed: %s %s\n", op.c_str(), name.c_str());
            return false;
        }
    }
    return false;
}
} // namespace
} // namespace TouhouCtr
#ifndef __3DS__
int main(int argc, char **argv)
{
    using namespace TouhouCtr;
    if (argc != 4)
        return 2;
    auto plan = openFile(argv[1]);
    auto setup = std::make_unique<Installer>();
    setup->source = Path(argv[2]) + "/";
    setup->dest = Path(argv[3]) + "/";
    if (game == 6)
        setup->common = openFile(Path(argv[1]).substr(0, Path(argv[1]).find_last_of("/\\") + 1) + "converter.bin");
    if (!plan || !setup->index(plan.get()) || !directory(argv[3]))
        return 3;
    for (auto &file : setup->inputs)
        if (!file.valid(setup->source))
        {
            printf("Bad input %s\n", file.name.c_str());
            return 4;
        }
    return setup->convert(plan.get()) ? 0 : 5;
}
#endif
#ifdef __3DS__
namespace TouhouCtr
{
namespace
{
bool prompt(const char *message, unsigned accept = KEY_A)
{
    consoleClear();
    printf("Touhou %d  |  Asset conversion\n\n%s\n", game, message);
    while (aptMainLoop())
    {
        gspWaitForVBlank();
        hidScanInput();
        auto keys = hidKeysDown();
        if ((keys & (KEY_B | KEY_START)) || (accept == KEY_X && (keys & KEY_A)))
            return false;
        if (keys & accept)
            return true;
    }
    return false;
}
bool moveFile(const Path &from, const Path &to)
{
    return !exists(to) && parents(to) && rename(from.c_str(), to.c_str()) == 0;
}
bool install(Installer &setup, FILE *plan, const Path &root)
{
    const auto &src = setup.source;
    const auto &temp = setup.dest;
    const Path backup = root + "backup/";
    const Path marker = temp + (setup.classic ? "classic-ready" : "ready");
    const Path owned = temp + "converting";
    const Path version = "asset-version.txt";
    const bool resume = exists(marker);
    consoleClear();
    if (resume)
    {
        puts("Checking interrupted installation...");
        if (setup.checks.empty())
            return false;
        for (const auto &file : setup.checks)
            if (!file.valid(exists(temp + file.name) ? temp : src))
                return false;
        for (const auto &file : setup.inputs)
            if (!file.valid(exists(src + file.name) ? src : backup))
                return false;
    }
    else
    {
        if (exists(backup) || (exists(temp) && !exists(owned)))
        {
            prompt("Backup or working folder in use.\nKeep those files safe and move the\nfolder before "
                   "retrying.\n\nSTART  Exit",
                   0);
            return false;
        }
        for (auto &name : setup.outputs)
            if (exists(src + name))
            {
                prompt("An output file already exists.\nConversion stopped to protect it.\n\nSTART  Exit", 0);
                return false;
            }
        FS_ArchiveResource sd{};
        if (!exists(owned) && R_SUCCEEDED(FSUSER_GetSdmcArchiveResource(&sd)) &&
            uint64_t(sd.clusterSize) * sd.freeClusters <
                setup.required + uint64_t(sd.clusterSize) * (setup.checks.size() + setup.outputs.size() + 8))
        {
            prompt("Insufficient free space on the SD.\n\nSTART  Exit", 0);
            return false;
        }
        puts("Checking original files...   B: cancel");
        for (auto &file : setup.inputs)
            if (!file.valid(src))
            {
                prompt("Cancelled or original files differ.\nUse the complete original PC files.\nNo originals were "
                       "moved.\n\nSTART  Exit",
                       0);
                return false;
            }
        consoleClear();
        puts("Converting and checking...  B: cancel");
        if (!save(owned, "1", 1) || !setup.convert(plan) || rename(owned.c_str(), marker.c_str()))
        {
            prompt("Conversion stopped.\nNo originals were moved.\nLaunch again to retry.\n\nSTART  Exit", 0);
            return false;
        }
    }
    consoleClear();
    puts("Installing verified output...");
    auto moveError = [] {
        prompt("Install interrupted. Keep both folders.\nLaunch again to resume.\n\nSTART  Exit", 0);
        return false;
    };
    auto promote = [&](const Path &name) {
        if (!exists(temp + name))
            return exists(src + name);
        return moveFile(temp + name, src + name);
    };
    for (auto &name : setup.outputs)
        if (name != version && !promote(name))
            return moveError();
    for (const auto &file : setup.inputs)
    {
        if (!exists(src + file.name))
        {
            if (!exists(backup + file.name))
                return moveError();
            continue;
        }
        if (!moveFile(src + file.name, backup + file.name))
            return moveError();
    }
    if (!promote(version))
        return moveError();
    remove(marker.c_str());
    rmdir(temp.c_str());
    if (prompt("Conversion complete.\nOriginals are in the backup folder.\n\nA  Keep backup and play\nX  Delete backup "
               "files",
               KEY_X))
    {
        if (prompt("Permanently delete the original\ngame files from backup?\n\nX  Confirm deletion\nB  Keep backup",
                   KEY_X))
        {
            consoleClear();
            puts("Checking backup before deletion...");
            for (auto &file : setup.inputs)
                if (!file.valid(backup))
                {
                    prompt("Backup check cancelled or failed.\nNothing deleted.\n\nA  Continue");
                    return true;
                }
            for (auto &file : setup.inputs)
                if (remove((backup + file.name).c_str()))
                {
                    prompt("Could not remove every backup file.\n\nA  Continue");
                    return true;
                }
            if (game == 6)
                rmdir((backup + "bgm").c_str());
            rmdir(backup.c_str());
        }
    }
    return true;
}
} // namespace
bool ConvertOriginalAssets(const char *folder)
{
    Path root = Path(folder) + "/";
    auto setup = std::make_unique<Installer>();
    setup->source = root + "assets/";
    setup->dest = root + "conversion.tmp/";
    if (exists(setup->source + "asset-version.txt"))
        return true;
    const bool steam = game == 6 && (exists(setup->source + "th06CM.dat") || exists(setup->dest + "classic-ready"));
    const bool resume = exists(setup->dest + (steam ? "classic-ready" : "ready"));
    const char *first = game == 6 ? "紅魔郷CM.DAT" : game == 7 ? "th07.dat" : "th08.dat";
    if (!resume && !steam && !exists(setup->source + first))
        return true;

    if (game != 8)
        gfxInitDefault();
    consoleInit(GFX_BOTTOM, nullptr);
    const Path cache = root + "converter-" + Path(RESOURCE_HASH).substr(0, 16) + ".bin";
    const Path name = "th0" + std::to_string(game) + "-converter.bin";
    char question[256];
    snprintf(question, sizeof(question), "%s\n%s\n\nA  Continue\nB  Exit",
             resume ? "Resume the interrupted installation?" : "Convert the original game files?",
             exists(cache) ? "Check cached resources first." : "Download converter resources via Wi-Fi.");
    bool ok = false;
    if (prompt(question))
    {
        consoleClear();
        printf("Converter resources  (%u KiB)\nB  Cancel\n\nChecking files...\n", (RESOURCE_BYTES + 1023) / 1024);
        auto progress = [](unsigned bytes, unsigned total) {
            if (!aptMainLoop())
                return false;
            hidScanInput();
            if (bytes)
                printf("\x1b[4;1H%u / %u KiB       ", (bytes + 1023) / 1024, (total + 1023) / 1024);
            return !(hidKeysDown() & (KEY_B | KEY_START));
        };
        const char *error = Bunbunmaru::FetchResource(name.c_str(), cache.c_str(), RESOURCE_BYTES, RESOURCE_HASH, progress);
        if (error)
        {
            char message[200];
            snprintf(message, sizeof(message), "%s\nLaunch again to retry.\n\nSTART  Exit", error);
            if (strcmp(error, "Cancelled"))
                prompt(message, 0);
        }
        else
        {
            auto plan = openFile(cache);
            if (steam)
                setup->common = openFile(cache);
            if (plan && (!steam || (setup->common && !fseek(plan.get(), CLASSIC_OFFSET, SEEK_SET))) &&
                setup->index(plan.get()))
                ok = install(*setup, plan.get(), root);
            else
                prompt("Cannot read converter resources.\n\nSTART  Exit", 0);
            setup->common.reset();
            plan.reset();
            if (ok)
                remove(cache.c_str());
        }
    }
    consoleClear();
    if (game != 8)
        gfxExit();
    return ok;
}
} // namespace TouhouCtr
#endif
