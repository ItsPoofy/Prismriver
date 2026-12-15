#pragma once
#include <3ds.h>
#include <citro3d.h>
#include <algorithm>

namespace TouhouCtr
{
// Sprite and immediate draws share one linear vertex arena and one PICA buffer binding.
class QuadBatch
{
    static constexpr unsigned VertexStride = 24;
    const u8 *arena = nullptr;
    const void *current = nullptr;

    void Bind(const void *vertices)
    {
        if (current == vertices)
            return;
        auto *info = C3D_GetBufInfo();
        BufInfo_Init(info);
        BufInfo_Add(info, vertices, VertexStride, 3, 0x210);
        current = vertices;
    }

    // Larger batches reuse this 48 KiB index table in consecutive chunks.
    static constexpr unsigned BatchQuads = 4096;
    static_assert(BatchQuads * 4 <= 65536);
    u16 *indices = nullptr;

  public:
    QuadBatch() = default;
    QuadBatch(const QuadBatch &) = delete;
    QuadBatch &operator=(const QuadBatch &) = delete;
    ~QuadBatch() { Shutdown(); }
    // The caller keeps the arena alive until Shutdown.
    bool Initialize(const void *vertices)
    {
        arena = static_cast<const u8 *>(vertices);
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
        arena = nullptr;
        current = nullptr;
    }

    // External rendering can replace the buffer descriptor even if the address is unchanged.
    void Invalidate() { current = nullptr; }

    void DrawArrays(GPU_Primitive_t primitive, unsigned firstVertex, unsigned count)
    {
        Bind(arena);
        C3D_DrawArrays(primitive, firstVertex, count);
    }

    void Draw(unsigned firstVertex, unsigned quads)
    {
        if (!quads)
            return;
        // Offset into the existing index table so consecutive batches share one buffer binding.
        // Immediate triangles can leave the next batch off a four-vertex boundary.
        if (firstVertex % 4 == 0 && firstVertex / 4 <= BatchQuads && quads <= BatchQuads - firstVertex / 4)
        {
            Bind(arena);
            C3D_DrawElements(GPU_TRIANGLES, quads * 6, C3D_UNSIGNED_SHORT, indices + firstVertex / 4 * 6);
            return;
        }
        auto *bytes = arena + firstVertex * VertexStride;
        while (quads)
        {
            const unsigned count = std::min(quads, BatchQuads);
            Bind(bytes);
            C3D_DrawElements(GPU_TRIANGLES, count * 6, C3D_UNSIGNED_SHORT, indices);
            bytes += count * 4 * VertexStride;
            quads -= count;
        }
    }
};
} // namespace TouhouCtr
