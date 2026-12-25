#pragma once

#include "renderer.h"
#include "storm/render/effects.hpp"
#include "storm/render/effects_halo.hpp"
#include "vma.hpp"
#include "painting.hpp"
#include "text_surface.hpp"
#include <geometry.h>

#include <storm/scene_data/scene_data.hpp>

#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

// animated vertices
class DeferredGeometry;

// The files GEOMETRY::CreateGeometry reads for a model: the .gm, and its vertex colours of a light set (empty: none).
std::string ModelFile(const char *file_name);
std::string ModelColoursFile(const char *file_name, const char *light_file_name);
// The folder of the model's lightmap (GEOM_SERVICE_R::TextureFile of shadow.tga), set by CreateGeometry.
extern char lightPath[256];
void SetModelLightPath(const char *file_name, const char *lmPath);

class GEOMETRY final : public VGEOMETRY
{
    VRenderer *RenderService;
    std::vector<DeferredGeometry *> deferred_; // alive, in the order asked

  public:
    GEOMETRY();
    bool Init();
    bool LoadState(ENTITY_STATE *state);
    void RunStart() override;
    GEOS *CreateGeometry(const char *file_name, const char *light_file_name, int32_t flags, const char *lmPath);
    GEOS *CreateGeometryDeferred(const char *file_name, const char *light_file_name, int32_t flags,
                                 const char *lmPath) override;
    VRenderer *Renderer() const
    {
        return RenderService;
    }
    void Forget(DeferredGeometry *geometry);
    void DeleteGeometry(GEOS *);
    std::string ComposeModel(const std::string &name, std::vector<storm::geometry::ModelPart> parts,
                             float nearest) override;
    void ForgetComposed(const std::string &name) override;
    ANIMATION *LoadAnimation(const char *anim);
    void SetTechnique(const char *name);
    void SetVBConvertFunc(VERTEX_TRANSFORM _transform_func, void *context = nullptr);
    ANIMATION_VB GetAnimationVBDesc(int32_t avb);

    const ModelTextures &GetTextures() const override;
    void SetTextures(ModelTextures textures) override;

    void SetCausticMode(bool bSet = false);

    const storm::scene_data::TextureLibrary &TextureLibrary() override;
    int32_t CreateLibraryTexture(const std::string &path, bool map, const char *requester) override;

  private:
    std::optional<storm::scene_data::TextureLibrary> texture_library_;
};

class GEOM_SERVICE_R final : public GEOM_SERVICE
{
    storm::render::VertexDeclarationId vertexDecl_;

    VRenderer *RenderService;
    GEOS::ID CurentIndexBuffer;
    GEOS::ID CurentVertexBuffer;
    uint32_t CurentVertexBufferSize;
    bool bCaustic;
    storm::render::EffectsSurfaceMaterial surface_{}; // SetSurface's, for the renderer
    enum class CullOverride : uint8_t
    {
        None,
        TwoSided,
        Reversed,
    };
    bool blended_ = false; // the surface drawing now
    CullOverride cull_override_ = CullOverride::None; // of the surface drawing now
    std::optional<uint32_t> cull_before_override_;      // the cull mode before it
    // The game's mesh LOD profiles, read at the first model with LOD chains; the names reported missing.
    std::optional<storm::scene_data::MeshLodProfiles> lod_profiles_;
    std::set<std::string> lod_missing_;
    struct ComposedParts
    {
        std::vector<storm::geometry::ModelPart> parts;
        float nearest; // metres
        std::map<std::string, float> uv_density; // ComposedModel's, once it is loaded
    };
    GEOM_FILE Compose(const std::string &file, ComposedParts &composed);
    // The texture `file` for the model `requester`: whole, or as sharp as a composed model shows it.
    int32_t LoadTexture(const char *file, const char *requester);
    std::map<std::string, ComposedParts> composed_;
    // The materials of the composed model opened last, until it asks for them.
    std::pair<std::string, storm::scene_data::ModelSidecar> composed_materials_;
    // The folder PaintingOf was asked for last and its painting: a place's models are loaded one after another.
    std::string painting_folder_;
    std::optional<storm::geometry::Painting> painting_;

    bool text_made_ = false; // MakeText made one this frame
    // The letters of the font the last text was drawn in (a font's texture is megabytes to read, and a game's ship
    // names share one).
    std::string font_sheet_name_;
    storm::geometry::Coverage font_sheet_;

  public:
    void SetRenderService(VRenderer *render_service);

    GEOM_FILE OpenFile(const char *fname) override;
    bool ReadFile(GEOM_FILE &file, void *data, int32_t bytes) override;
    void CloseFile(GEOM_FILE &file) override;
    void *malloc(int32_t bytes);
    void free(void *ptr);

    GEOS::ID CreateTexture(const char *fname, const char *requester) override;
    std::string TextureFile(const char *fname) const override;
    GEOS::ID MissingTexture() override;
    void SetMaterial(const GEOS::MATERIAL &mt);
    bool ModelMaterials() const override;
    storm::scene_data::ModelSidecar ReadMaterials(const char *model, storm::scene_data::Report &report) override;
    // The composed models by their files' names (VGEOMETRY::ComposeModel).
    void SetComposed(const std::string &file, std::vector<storm::geometry::ModelPart> parts, float nearest);
    void ForgetComposed(const std::string &file);
    bool Composed(const std::string &file) const;
    const storm::scene_data::MeshLodProfile *MeshLodProfile(const std::string &name) override;
    GEOS::ID CreateMaterialTexture(const char *name, bool map, const char *requester) override;
    const char *PlaceholderDrawnAs(const char *model, const char *object, const char *texture) const override;
    bool MakeText(const storm::scene_data::TextLocator &locator, const std::string &text, const char *requester,
                  GEOS::ID &colour, GEOS::ID &normal) override;
    GEOS::ID CreatePaintedDecor(const std::string &atlas, const std::array<uint8_t, 3> &color,
                                const char *requester) override;
    glm::vec3 EyeInModel() const override;
    void NewFrame()
    {
        text_made_ = false;
    }
    void DeclareEmissionMap(GEOS::ID texture) override;
    std::optional<storm::fx::HaloEmitter> MeasureHaloEmitter(GEOS::ID texture,
                                                             std::span<const storm::fx::HaloTriangle> triangles,
                                                             float strength) override;
    std::shared_ptr<storm::render::EffectsLayerSet> CreateLayerSet(const std::array<std::array<std::string, 3>, 3> &names,
                                                                   const char *requester) override;
    const storm::geometry::Painting *PaintingOf(const char *model) override;
    bool CreatePaintedMaps(storm::render::EffectsPaintedGround &ground, const char *requester) override;
    void SetSurface(const GEOS::SURFACE *surface) override;
    void SetSway(const storm::render::EffectsSway *sway) override
    {
        storm::render::SetEffectsSway(sway);
    }
    void SetLodFade(float progress, bool incoming) override
    {
        storm::render::SetEffectsLodFade(progress, incoming);
    }
    void ReleaseTexture(GEOS::ID tex);

    GEOS::ID CreateVertexBuffer(int32_t type, int32_t size);
    GEOS::ID CreatePaintedVertexBuffer(int32_t size) override;
    void *LockVertexBuffer(GEOS::ID vb);
    const void *ReadVertexBuffer(GEOS::ID vb) override;
    const void *ReadIndexBuffer(GEOS::ID ib) override;
    void UnlockVertexBuffer(GEOS::ID vb);
    void ReleaseVertexBuffer(GEOS::ID vb);

    GEOS::ID CreateIndexBuffer(int32_t size, bool progress = true);
    void *LockIndexBuffer(GEOS::ID ib);
    void UnlockIndexBuffer(GEOS::ID ib);
    void ReleaseIndexBuffer(GEOS::ID ib);

    void SetIndexBuffer(GEOS::ID ibuff);
    void SetVertexBuffer(int32_t vsize, GEOS::ID vbuff);
    void DrawIndexedPrimitive(int32_t minv, int32_t numv, int32_t vrtsize, int32_t startidx, int32_t numtrg);

    GEOS::ID CreateLight(const GEOS::LIGHT);
    void ActivateLight(GEOS::ID n);

    void SetCausticMode(bool bSet = false);
};
