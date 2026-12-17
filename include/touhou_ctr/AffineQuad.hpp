#pragma once

namespace TouhouCtr
{
// Model-space quads use a separate GPU projection. For affine models w is
// exactly one at every corner. Keep the original order of the XYZ sums so
// adjacent tiles share the same edges after translation.
template <class Vertex, class Source>
inline bool WriteAffineQuad(Vertex *out, const Source *quad, const float (&m)[4][4])
{
    if (m[0][3] != 0 || m[1][3] != 0 || m[2][3] != 0 || m[3][3] != 1)
        return false;

    for (unsigned i = 0; i < 4; ++i)
    {
        const auto &p = quad[i].pos;
        const auto component = [&](unsigned axis) {
            return p.x * m[0][axis] + p.y * m[1][axis] + p.z * m[2][axis] + m[3][axis];
        };
        out[i] = {{component(0), component(1), component(2)}, quad[i].textureUV, quad[i].diffuse};
    }
    return true;
}

// A stage run has one local shape and many translations. Compute each
// dot product once, before adding translation, to retain the rounding order.
struct StageCorners
{
    float local[4][3];

    template <class Source> bool Prepare(const Source *quad, const float (&m)[4][4])
    {
        if (m[0][3] != 0 || m[1][3] != 0 || m[2][3] != 0 || m[3][3] != 1)
            return false;
        for (unsigned i = 0; i < 4; ++i)
        {
            const auto &p = quad[i].pos;
            for (unsigned axis = 0; axis < 3; ++axis)
                local[i][axis] = p.x * m[0][axis] + p.y * m[1][axis] + p.z * m[2][axis];
        }
        return true;
    }

    template <class Vertex, class Source>
    void Write(Vertex *out, const Source *quad, const float *translation) const
    {
        for (unsigned i = 0; i < 4; ++i)
        {
            const auto &p = local[i];
            out[i] = {{p[0] + translation[0], p[1] + translation[1], p[2] + translation[2]},
                      quad[i].textureUV, quad[i].diffuse};
        }
    }
};

// Triangles, strips and fans retain their original vertex order. Perspective
// models divide each component separately to preserve the game's rounding.
template <class Vertex, class Source>
inline void WriteProjectedVertices(Vertex *out, const Source *vertices, unsigned count, const float (&m)[4][4])
{
    if (count == 4 && WriteAffineQuad(out, vertices, m))
        return;
    for (unsigned i = 0; i < count; ++i)
    {
        const auto &v = vertices[i];
        const auto component = [&](unsigned axis) {
            return v.pos.x * m[0][axis] + v.pos.y * m[1][axis] + v.pos.z * m[2][axis] + m[3][axis];
        };
        const float w = component(3);
        out[i] = {{component(0) / w, component(1) / w, component(2) / w}, v.textureUV, v.diffuse};
    }
}
} // namespace TouhouCtr
