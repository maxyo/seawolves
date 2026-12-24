#pragma once

#include "math_inlines.h"
#include "storm_render_types.h"
#include "storm_glm.h"

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace storm::rigging
{
// The vertices of ropes and shrouds: position, normal, texture coordinates. The normal is there only where the game
// lights its rigging as a material of its own; elsewhere the rigging takes the ambient light alone, and a normal in
// its vertices would light it.
class VertexFormat
{
  public:
    explicit VertexFormat(bool lit = false) : lit_(lit)
    {
    }

    bool lit() const
    {
        return lit_;
    }
    uint32_t fvf() const
    {
        return D3DFVF_XYZ | (lit_ ? D3DFVF_NORMAL : 0u) | D3DFVF_TEX1 | D3DFVF_TEXTUREFORMAT2;
    }
    uint32_t stride() const
    {
        return static_cast<uint32_t>(uv_offset() + sizeof(glm::vec2));
    }
    size_t uv_offset() const
    {
        return sizeof(glm::vec3) * (lit_ ? 2 : 1);
    }

  private:
    bool lit_;
};

// A locked vertex buffer of that format; false when the lock failed.
class Vertices
{
  public:
    Vertices() = default;
    Vertices(void *data, const VertexFormat &format) : data_(static_cast<std::byte *>(data)), format_(format)
    {
    }
    explicit operator bool() const
    {
        return data_ != nullptr;
    }

    void SetPosition(uint32_t vertex, const glm::vec3 &position) const
    {
        Write(vertex, 0, position);
    }
    // `outward` of any length; nothing in the format without normals.
    void SetNormal(uint32_t vertex, const glm::vec3 &outward) const
    {
        if (format_.lit())
            Write(vertex, sizeof(glm::vec3), storm::math::normalizeOrZero(outward));
    }
    void SetUv(uint32_t vertex, float u, float v) const
    {
        Write(vertex, format_.uv_offset(), glm::vec2(u, v));
    }

  private:
    template <typename T> void Write(uint32_t vertex, size_t offset, const T &value) const
    {
        std::memcpy(data_ + size_t(vertex) * format_.stride() + offset, &value, sizeof(value));
    }

    std::byte *data_ = nullptr;
    VertexFormat format_;
};
} // namespace storm::rigging
