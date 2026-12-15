#pragma once
#include <3ds.h>
#include <citro3d.h>
#include <algorithm>

namespace TouhouCtr
{
// All sprite vertices share one 24-byte layout with three attributes.
constexpr unsigned VertexStride = 24;

// Skips BufInfo rebuilds while consecutive draws read the same vertex base.
class VertexBinding
{
    const void *current = nullptr;

  public:
    void Invalidate() { current = nullptr; }
    void Bind(const void *vertices)
    {
        if (current == vertices)
            return;
        auto *info = C3D_GetBufInfo();
        BufInfo_Init(info);
        BufInfo_Add(info, vertices, VertexStride, 3, 0x210);
        current = vertices;
    }
};

// Draws runs of four-vertex quads as indexed triangle pairs.
class QuadBatch
{
    // Larger batches reuse this 48 KiB index table in consecutive chunks.
    static constexpr unsigned BatchQuads = 4096;
    static_assert(BatchQuads * 4 <= 65536);
    u16 *indices = nullptr;

  public:
    QuadBatch() = default;
    QuadBatch(const QuadBatch &) = delete;
    QuadBatch &operator=(const QuadBatch &) = delete;
    ~QuadBatch() { Shutdown(); }
    bool Initialize()
    {
        indices = static_cast<u16 *>(linearAlloc(BatchQuads * 6 * sizeof(u16)));
        if (!indices)
            return false;
        constexpr unsigned corners[] = {0, 1, 2, 1, 2, 3};
        for (unsigned quad = 0; quad < BatchQuads; quad++)
            for (unsigned corner = 0; corner < 6; corner++)
                indices[quad * 6 + corner] = u16(quad * 4 + corners[corner]);
        GSPGPU_FlushDataCache(indices, BatchQuads * 6 * sizeof(u16));
        return true;
    }
    void Shutdown()
    {
        if (indices)
            linearFree(indices);
        indices = nullptr;
    }
    // vertices points at the first quad's first vertex in the linear arena.
    void Draw(const void *vertices, unsigned quads, VertexBinding &binding) const
    {
        auto *bytes = static_cast<const u8 *>(vertices);
        while (quads)
        {
            const unsigned count = std::min(quads, BatchQuads);
            binding.Bind(bytes);
            C3D_DrawElements(GPU_TRIANGLES, count * 6, C3D_UNSIGNED_SHORT, indices);
            bytes += count * 4 * VertexStride;
            quads -= count;
        }
    }
};
} // namespace TouhouCtr
