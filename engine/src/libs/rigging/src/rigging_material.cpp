#include "rigging_material.hpp"

#include "core.h"
#include "game_profile.hpp"
#include "geometry.h"
#include "renderer.h"

namespace storm::rigging
{
namespace
{
VRenderer *Renderer()
{
    return static_cast<VRenderer *>(core.GetService("renderer"));
}
} // namespace

Material::Material() : format_(!gameProfileFacts().generates_texture_maps)
{
}

Material::~Material()
{
    if (normal_ < 0 && rma_ < 0)
        return;
    VRenderer *renderer = Renderer();
    TEXTURE_RELEASE(renderer, normal_);
    TEXTURE_RELEASE(renderer, rma_);
}

int32_t Material::Load(scene_data::TextureKind kind, const char *requester)
{
    if (!format_.lit())
        return -1;
    auto *geometry = static_cast<VGEOMETRY *>(core.GetService("geometry"));
    Assert(geometry);
    const scene_data::TexturePreset *preset = scene_data::DefaultPreset(geometry->TextureLibrary(), kind);
    if (!preset || preset->albedo.empty())
        return -1;
    if (!preset->normal.empty())
        normal_ = geometry->CreateLibraryTexture(preset->normal, true, requester);
    if (!preset->rma.empty())
        rma_ = geometry->CreateLibraryTexture(preset->rma, true, requester);
    return geometry->CreateLibraryTexture(preset->albedo, false, requester);
}

Material::Drawing::Drawing(const Material &material) : lit_(material.format_.lit())
{
    if (!lit_)
        return;
    VRenderer *renderer = Renderer();
    const auto texture = [renderer](int32_t id) { return id >= 0 ? renderer->GetTextureFromID(id) : nullptr; };
    surface_.normal = texture(material.normal_);
    surface_.rma = texture(material.rma_);
    surface_.two_sided = true;
    render::SetEffectsSurfaceMaterial(&surface_);
}

Material::Drawing::~Drawing()
{
    if (lit_)
        render::SetEffectsSurfaceMaterial(nullptr);
}
} // namespace storm::rigging
