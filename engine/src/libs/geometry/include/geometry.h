#pragma once

#include "geos.h"
#include "model_part.hpp"
#include "model_textures.hpp"
#include "dynamic_vertex_stream.hpp"
#include "vertex_source_lifetime.hpp"
#include "service.h"
#include "vma.hpp"

namespace storm::scene_data
{
struct TextureLibrary;
}

class ANIMATION
{
  public:
    virtual ~ANIMATION(){};
    virtual float SetTime(float time) = 0;
    virtual void SetMatrix() = 0;
};

// Animated (GEOS::AVERTEX0) vertices. gpuSkinning: return a buffer of the AVERTEX0 sources for the
// renderer's skinned vertex shader (stride sizeof(AVERTEX0), the pose bound by the callee);
// otherwise skin on the CPU into GEOS::VERTEX0 (the caustic pass, whose shader port has no skinning).
using VERTEX_TRANSFORM = storm::render::VertexBufferId (*)(void *context, const void *vb, const std::shared_ptr<storm::render::VertexSourceLifetime>& lifetime, int32_t startVrt, int32_t nVerts, int32_t totVerts, bool gpuSkinning);

class VGEOMETRY : public SERVICE
{
  public:
    class ANIMATION_VB
    {
      public:
        int32_t nvertices;
        int32_t fvf;
        int32_t stride;
        void *buff;
        std::shared_ptr<storm::render::VertexSourceLifetime> lifetime;
    };

    ~VGEOMETRY() override{};
    virtual GEOS *CreateGeometry(const char *file_name, const char *light_file_name, int32_t flags,
                                 const char *lmPath = nullptr) = 0;
    // The same model for a load the game starts while it is played (a character walking in): its files (the model,
    // its vertex colours, the textures not loaded yet) are read on the background reader thread and the model is
    // built from them in a later frame (RunStart). Until then the returned geometry is Pending(). Its textures are
    // the ones set now. nullptr when the model file does not exist (as CreateGeometry, reported).
    virtual GEOS *CreateGeometryDeferred(const char *file_name, const char *light_file_name, int32_t flags,
                                         const char *lmPath = nullptr) = 0;
    virtual void DeleteGeometry(GEOS *) = 0;
    // Models that stand still against each other as one (composed_model.hpp): the returned name loads it like any model
    // (CreateGeometry, a MODELR) until ForgetComposed(name). What cannot be placed is logged when it loads. `nearest`:
    // how near it comes to the camera, metres; its textures come without the mip levels finer than the screen there.
    virtual std::string ComposeModel(const std::string &name, std::vector<storm::geometry::ModelPart> parts,
                                     float nearest) = 0;
    virtual void ForgetComposed(const std::string &name) = 0;
    virtual ANIMATION *LoadAnimation(const char *anim) = 0;
    virtual void SetTechnique(const char *name) = 0;
    virtual void SetVBConvertFunc(VERTEX_TRANSFORM _transform_func, void *context = nullptr) = 0;
    // The animated (skinned) vertices of a vertex buffer; no vertices (nvertices 0, buff nullptr) for a buffer whose
    // vertices are not animated.
    virtual ANIMATION_VB GetAnimationVBDesc(int32_t avb) = 0;

    // Of the models created from now on.
    virtual const ModelTextures &GetTextures() const = 0;
    virtual void SetTextures(ModelTextures textures) = 0;
    void SetTexturePath(const char *folder)
    {
        SetTextures({folder, {}});
    }

    virtual void SetCausticMode(bool bSet = false) = 0;

    // The game's texture library (resource\texture_library.json), read at the first call; empty without the file.
    virtual const storm::scene_data::TextureLibrary &TextureLibrary() = 0;
    // The renderer's texture of a library map (a game path; `map`: a normal or rma map, whose texels are numbers); -1
    // when the path is not under resource\textures or the file cannot be loaded (logged).
    virtual int32_t CreateLibraryTexture(const std::string &path, bool map, const char *requester) = 0;
};
