#pragma once

#include "rigging_vertices.hpp"

#include <storm/render/effects.hpp>
#include <storm/scene_data/scene_data.hpp>

namespace storm::rigging
{
// How the game lights ropes and shrouds. A game with materials of its own (no generated texture maps) lights them as
// one: matte, by the sun, the sky and the lamps, with its texture library's maps. The others draw them in the ambient
// light alone, as their techniques do.
class Material
{
  public:
    Material();
    ~Material();
    Material(const Material &) = delete;
    Material &operator=(const Material &) = delete;

    const VertexFormat &format() const
    {
        return format_;
    }
    // Takes the maps of the library's default preset; its albedo texture is the caller's to draw and release. -1 where
    // the game does not light its rigging or the library names no such texture.
    int32_t Load(scene_data::TextureKind kind, const char *requester);

    // The draws of its scope are lit so.
    class Drawing
    {
      public:
        explicit Drawing(const Material &material);
        ~Drawing();
        Drawing(const Drawing &) = delete;
        Drawing &operator=(const Drawing &) = delete;

      private:
        render::EffectsSurfaceMaterial surface_;
        bool lit_;
    };

  private:
    VertexFormat format_;
    int32_t normal_ = -1, rma_ = -1;
};
} // namespace storm::rigging
