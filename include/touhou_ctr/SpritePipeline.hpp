#pragma once
#include <3ds.h>
#include <citro3d.h>
#include <touhou_ctr/QuadBatch.hpp>
#include <touhou_ctr/SceneRaster.hpp>
#include <touhou_ctr/SpriteVertex.hpp>
#include <touhou_ctr/StateCache.hpp>

namespace TouhouCtr
{
// The sprite shader program with its vertex arena, quad indices and cached
// fixed-function state. Each game translates its own graphics interface onto it.
template <class Vertex> class SpritePipeline
{
    static_assert(IsSpriteVertex<Vertex>());
    DVLB_s *shader = nullptr;
    shaderProgram_s program{};
    Vertex *arena = nullptr;
    unsigned worldCapacity = 0, screenCapacity = 0;
    unsigned capacity = 0, cursor = 0, flushed = 0;
    int clipLocation = -1, textureLocation = -1;

  public:
    QuadBatch quads;
    StateCache state;

    SpritePipeline() = default;
    SpritePipeline(const SpritePipeline &) = delete;
    SpritePipeline &operator=(const SpritePipeline &) = delete;
    ~SpritePipeline() { Shutdown(); }

    // shaderBinary is the touhou_ctr_sprite_shader array.
    bool Initialize(const void *shaderBinary, u32 shaderSize, unsigned vertexCapacity, unsigned screenVertices = 0)
    {
        shader = DVLB_ParseFile((u32 *)shaderBinary, shaderSize);
        if (!shader)
            return false;
        shaderProgramInit(&program);
        shaderProgramSetVsh(&program, &shader->DVLE[0]);
        clipLocation = shaderInstanceGetUniformLocation(program.vertexShader, "clipRows");
        textureLocation = shaderInstanceGetUniformLocation(program.vertexShader, "textureRows");
        arena = static_cast<Vertex *>(linearAlloc((vertexCapacity + screenVertices) * sizeof(Vertex)));
        worldCapacity = capacity = arena ? vertexCapacity : 0;
        screenCapacity = arena ? screenVertices : 0;
        return clipLocation >= 0 && textureLocation >= 0 && arena && quads.Initialize(arena);
    }
    void Shutdown()
    {
        quads.Shutdown();
        if (arena)
            linearFree(arena);
        arena = nullptr;
        worldCapacity = screenCapacity = capacity = cursor = flushed = 0;
        if (shader)
        {
            shaderProgramFree(&program);
            DVLB_Free(shader);
        }
        shader = nullptr;
    }

    Vertex *Arena() const { return arena; }
    unsigned Capacity() const { return capacity; }

    // Takes count vertices from the arena, or returns nullptr when they do not
    // fit. The vertices stay valid until ResetArena. Write them before the next
    // FlushArena.
    Vertex *Reserve(unsigned count)
    {
        if (count > capacity - cursor)
            return nullptr;
        auto *vertices = arena + cursor;
        cursor += count;
        return vertices;
    }
    // Vertices reserved since the last reset.
    unsigned Used() const { return cursor; }
    // Call only after the GPU has finished reading this frame's vertices.
    void ResetArena()
    {
        cursor = flushed = 0;
        capacity = worldCapacity;
    }
    // World geometry cannot consume the space reserved for the two screens.
    void BeginComposition() { capacity = worldCapacity + screenCapacity; }
    // Writes the vertices reserved since the last flush back to memory, for
    // command lists the GPU starts before FrameEnd flushes linear memory.
    bool FlushArena()
    {
        if (cursor > flushed && !FlushRange(arena + flushed, (cursor - flushed) * sizeof(Vertex)))
            return false;
        flushed = cursor;
        return true;
    }

  private:
    // GSP cache maintenance works on cache lines. Aligning the small range
    // avoids flushing unrelated arena data and keeps repeated composition
    // flushes from falling back to the whole linear heap.
    static bool FlushRange(const void *address, std::size_t bytes)
    {
        constexpr std::uintptr_t line = 32;
        const auto begin = reinterpret_cast<std::uintptr_t>(address) & ~(line - 1);
        const auto end = (reinterpret_cast<std::uintptr_t>(address) + bytes + line - 1) & ~(line - 1);
        return end <= begin || !R_FAILED(GSPGPU_FlushDataCache(reinterpret_cast<void *>(begin), end - begin));
    }

  public:
    int ClipLocation() const { return clipLocation; }
    int TextureLocation() const { return textureLocation; }
    int UniformLocation(const char *name) { return shaderInstanceGetUniformLocation(program.vertexShader, name); }

    // Rebinds the program, vertex layout and first combiner stages and forgets
    // cached state. Call after a target switch or an applet resume.
    void Bind()
    {
        state.Invalidate();
        quads.Invalidate();
        C3D_BindProgram(&program);
        // Procedural texture is unused, including by the optional eye-fog shader.
        C3D_ProcTexBind(0, nullptr);
        // A solid first draw must not sample the previous pass's texture.
        state.SetTexture(nullptr);
        auto *attributes = C3D_GetAttrInfo();
        AttrInfo_Init(attributes);
        AttrInfo_AddLoader(attributes, 0, GPU_FLOAT, 3);
        AttrInfo_AddLoader(attributes, 1, GPU_FLOAT, 2);
        AttrInfo_AddLoader(attributes, 2, GPU_UNSIGNED_BYTE, 4);
        C3D_CullFace(GPU_CULL_NONE);
        for (int i = 0; i < 6; i++)
            C3D_TexEnvInit(C3D_GetTexEnv(i));
    }

    // Loads clipRows from a D3D row-vector matrix (m[row][column]). When fold is
    // set, x and y fold the rounded viewport back into clip space (see
    // RasterizeAxis). depth(z, w) returns PICA's clip z for one matrix row.
    template <class Depth>
    void SetClip(const float (&m)[4][4], const Axis &x, const Axis &y, bool fold, Depth depth)
    {
        float rows[4][4];
        for (int column = 0; column < 4; column++)
        {
            const float *row = m[column];
            rows[0][column] = fold ? row[0] * x.clipScale + row[3] * x.clipOffset : row[0];
            rows[1][column] = fold ? row[1] * y.clipScale + row[3] * y.clipOffset : row[1];
            rows[2][column] = depth(row[2], row[3]);
            rows[3][column] = row[3];
        }
        for (int row = 0; row < 4; row++)
            state.SetClipRow(clipLocation, row, FVec4_New(rows[row][0], rows[row][1], rows[row][2], rows[row][3]));
    }
};
} // namespace TouhouCtr
