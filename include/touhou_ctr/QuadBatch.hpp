#pragma once
#include <3ds.h>
#include <citro3d.h>
#include <algorithm>
#include <cstring>
#include <iterator>
#include <touhou_ctr/Profiler.hpp>

// Optional Citro3D hook. Without it the public draw call handles all submission.
extern "C" void C3Di_UpdateContext(void) __attribute__((weak));

namespace TouhouCtr
{
// Sprite and immediate draws share one linear vertex arena and one PICA buffer binding.
class QuadBatch
{
    static constexpr unsigned VertexStride = 24;
    const u8 *arena = nullptr;
    const void *current = nullptr;

    bool Bind(const void *vertices)
    {
        if (!vertices)
            return false;
        if (current == vertices)
            return true;
        // BufInfo_Add can change the descriptor even when it fails.
        C3D_BufInfo info;
        BufInfo_Init(&info);
        if (BufInfo_Add(&info, vertices, VertexStride, 3, 0x210) < 0)
            return false;
        C3D_SetBufInfo(&info);
        current = vertices;
        return true;
    }

    // Larger batches reuse this 48 KiB index table in consecutive chunks.
    static constexpr unsigned BatchQuads = 4096;
    static_assert(BatchQuads * 4 <= 65536);
    u16 *indices = nullptr;

    // Learn only the indexed triangle command sequence from the linked
    // Citro3D. State changes, including shader and buffer binds, always go
    // through its context updater before this packet can be submitted.
    enum class Submission { Standard, Probe, Packet };
    Submission submission = Submission::Standard;
    u32 indexAddress = 0;
    u32 packet[30]{};
    const u32 *drawList = nullptr;

    void DrawIndexed(unsigned offset, unsigned quads)
    {
        const unsigned count = quads * 6;
        const u16 *first = indices + offset * 6;
        if (submission == Submission::Standard)
        {
            C3D_DrawElements(GPU_TRIANGLES, count, C3D_UNSIGNED_SHORT, first);
            return;
        }

        const unsigned before = gpuCmdBufOffset;
        C3Di_UpdateContext();
        const unsigned start = gpuCmdBufOffset;
        const u32 address = indexAddress + offset * 6 * sizeof(u16);
        if (submission == Submission::Probe)
        {
            submission = Submission::Standard;
            C3D_DrawElements(GPU_TRIANGLES, count, C3D_UNSIGNED_SHORT, first);
            if (start > gpuCmdBufSize || gpuCmdBufSize - start < std::size(packet) ||
                gpuCmdBufOffset != start + std::size(packet))
                return;
            const auto *words = gpuCmdBuf + start;
            if (words[1] != GPUCMD_HEADER(0, 2, GPUREG_PRIMITIVE_CONFIG) ||
                words[5] != GPUCMD_HEADER(0, 15, GPUREG_INDEXBUFFER_CONFIG) || words[4] != address ||
                words[7] != GPUCMD_HEADER(0, 15, GPUREG_NUMVERTICES) || words[6] != count)
                return;
            std::memcpy(packet, words, sizeof(packet));
            submission = Submission::Packet;
            drawList = gpuCmdBuf;
            return;
        }

        // Citro3D clears DrawUsed on a list split or framebuffer bind. Its
        // context update starts a bind with FLUSH (old draws) or INVALIDATE.
        // Let the first draw set DrawUsed again so the next bind or transfer
        // writes the framebuffer back. Only subsequent draws reuse packets.
        const unsigned firstReg = start > before ? gpuCmdBuf[before + 1] & 0xffff : 0;
        if (drawList != gpuCmdBuf || !before || firstReg == GPUREG_FRAMEBUFFER_FLUSH ||
            firstReg == GPUREG_FRAMEBUFFER_INVALIDATE || start > gpuCmdBufSize ||
            gpuCmdBufSize - start < std::size(packet))
        {
            C3D_DrawElements(GPU_TRIANGLES, count, C3D_UNSIGNED_SHORT, first);
            drawList = gpuCmdBuf;
            return;
        }
        packet[4] = address;
        packet[6] = count;
        GPUCMD_AddRawCommands(packet, std::size(packet));
    }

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
        EnableIndexedPackets();
        return true;
    }

  private:
    void EnableIndexedPackets()
    {
        if (!indices || !C3Di_UpdateContext)
            return;
        C3D_BufInfo info;
        BufInfo_Init(&info);
        const u32 physical = osConvertVirtToPhys(indices);
        if (physical < info.base_paddr)
            return;
        indexAddress = (physical - info.base_paddr) | 0x80000000u;
        submission = Submission::Probe;
    }

  public:
    void Shutdown()
    {
        if (indices)
            linearFree(indices);
        submission = Submission::Standard;
        drawList = nullptr;
        indices = nullptr;
        arena = nullptr;
        current = nullptr;
    }

    // External rendering can replace the buffer descriptor even if the address is unchanged.
    void Invalidate()
    {
        current = nullptr;
        drawList = nullptr;
    }

    void DrawArrays(GPU_Primitive_t primitive, unsigned firstVertex, unsigned count)
    {
        Profiler::SectionScope timing(Profiler::FrameSection::Submit);
        if (Bind(arena))
            C3D_DrawArrays(primitive, firstVertex, count);
    }

    void Draw(unsigned firstVertex, unsigned quads)
    {
        if (!quads || !indices)
            return;
        Profiler::SectionScope timing(Profiler::FrameSection::Submit);
        // Slide the index table over the arena. Reuse the same buffer descriptor
        // within each window, including runs following an immediate triangle.
        const unsigned offset = firstVertex / 4 % BatchQuads;
        if (quads <= BatchQuads - offset)
        {
            const unsigned base = firstVertex - offset * 4;
            if (Bind(arena + base * VertexStride))
                DrawIndexed(offset, quads);
            return;
        }
        auto *bytes = arena + firstVertex * VertexStride;
        while (quads)
        {
            const unsigned count = std::min(quads, BatchQuads);
            if (!Bind(bytes))
                return;
            DrawIndexed(0, count);
            bytes += count * 4 * VertexStride;
            quads -= count;
        }
    }
};
} // namespace TouhouCtr
