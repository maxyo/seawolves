#pragma once

#include <string>

#include "animation.h"
#include "renderer.h"
#include "geometry.h"
#include "model.h"
#include "gpu_skinning.hpp"
#include "skinning_stream_cache.hpp"
#include <storm/render/motion.hpp>
#include "skinned_bounds.hpp"
#include <storm/scene_data/scene_data.hpp>
#include <optional>

class NODER : public NODE
{
    std::string sys_modelName_base;
    std::string sys_modelName_full;
    std::string sys_LightPath;
    ModelTextures textures_;
    std::string texturePath_;
    std::string sys_lmPath;
    bool isReleased;

    static int32_t depth, node;
    uintptr_t idGeoGroup; // id of "geometry" string
    char technique[256], name[256];

    // local radius and center of geometry
    float geo_radius;
    glm::vec3 geo_center;

    float max_view_dist;
    float distance_blend;

    storm::render::MotionHistory motion_; // the world matrix of the frame before, for the motion vectors
    std::vector<GEOS::TEXT> texts_;                            // of a released geometry, for the restored one
    std::optional<storm::scene_data::HullDecor> decor_; // SetDecor's
    bool deferLoad_ = false; // InitDeferred
    bool deferred_ = false;  // the geometry is pending: no size or child nodes taken from it yet
    bool AttachGeometry(const char *lightPath, const char *pname, const char *lmPath);
    GEOS *LoadAgain() const; // its geometry with its paths, decor and texts; null: it cannot be loaded
    void FinishDeferred();

  public:
    // local radius and center of whole node with children
    float radius;
    glm::vec3 center;

    static VGEOMETRY *gs;
    static VRenderer *rs;

    bool Init(const char *lightPath, const char *pname, const char *oname, const glm::mat4 &m, const glm::mat4 &globm,
              NODER *par, const char *lmPath) override;
    // A model's root loaded while the game is played (VGEOMETRY::CreateGeometryDeferred): its geometry is empty
    // (GEOS::Pending) until it is built in a later frame; Update then takes its size and child nodes.
    bool InitDeferred(const char *lightPath, const char *pname, const glm::mat4 &m, const glm::mat4 &globm,
                      const char *lmPath);
    // Ends a pending load now (a loading screen is up).
    void LoadNow();
    NODER();
    ~NODER() override;
    void Draw();
    void SetLodView() const;
    float Trace(const glm::vec3 &src, const glm::vec3 &dst) override;
    NODER *GetNode(int32_t n);
    NODER *FindNode(const char *cNodeName);
    float Update(glm::mat4 &mtx, glm::vec3 &cnt);
    // A skinned node's geometry bounds in the current pose (skinned_bounds.hpp), before Update().
    void SetPoseBounds(const glm::vec3 &center, float radius)
    {
        geo_center = center;
        geo_radius = radius;
    }
    const char *GetName() override;
    bool Clip();
    void AppendObstacles(std::vector<glm::vec3> &corners) const;

    // unlink node to model
    entid_t Unlink2Model() override;

    void SetTechnique(const char *name) override;
    const char *GetTechnique() override;
    
    NODE *AddChild(const char *model, const char *name, const glm::mat4 &transform) override;

    // replace only this node model without touching anything else
    void SubstituteGeometry(const std::string &new_model) override;

    const ModelTextures &Textures() const override
    {
        return textures_;
    }
    const std::string &TexturePath() const override
    {
        return texturePath_;
    }
    void SetDecor(const storm::scene_data::HullDecor &decor) override;
    const std::string &ModelName() const override
    {
        return sys_modelName_base;
    }
    bool Repaint(ModelTextures textures, std::string texturePath, const storm::scene_data::HullDecor &decor) override;

    void ReleaseGeometry();
    void RestoreGeometry();

    void SetMaxViewDist(float fDist);

};

#define MODEL_ANI_MAXBUFFERS 16

class MODELR : public MODEL
{
    std::string LightPath, lmPath;

    struct ANIBUFFER
    {
        FVF_VERTEX *v;
        int32_t num;
        int32_t vb;
    };

    VRenderer *rs;
    VGEOMETRY *GeometyService;
    Animation *ani;
    float aniPos[ANI_MAX_ACTIONS];

    bool bSetupFog;
    bool bFogEnable;
    float fFogDensity;

    storm::model::GpuSkinning gpuSkinning_;
    storm::model::SkinningStreamCache<GEOS::VERTEX0> skinnedStreams_; // CPU skinning: the caustic pass only
    static storm::render::VertexBufferId VBTransform(void*, const void*, const std::shared_ptr<storm::render::VertexSourceLifetime>&, int32_t, int32_t, int32_t, bool);

    ANIBUFFER aniVerts[MODEL_ANI_MAXBUFFERS];
    NODE *colideNode;
    void FindPlanes(const glm::mat4 &view, const glm::mat4 &proj);

    unsigned short *idxBuff;

    storm::model::BoneBoxes boneBoxes_{0}; // of the root's skinned geometry, made once it is loaded
    uint32_t poseBuilds_ = 0;              // the animation's pose builds when the root's bounds were last set
    bool poseStatic_ = false;              // the root also has vertices that are not animated (within the file's bounds)
    glm::vec3 fileCenter_{0.0f};
    float fileRadius_ = 0.0f;
    void UpdatePoseBounds();
    // The geometry or the animation changed, or the node's bounds were read from its file again.
    void ForgetPoseBounds()
    {
        boneBoxes_ = storm::model::BoneBoxes(0);
        poseBuilds_ = 0;
    }

  public:
    NODER *root;

    MODELR();
    ~MODELR() override;
    bool Init() override;
    void Realize(uint32_t Delta_Time);
    uint64_t ProcessMessage(MESSAGE &message) override;
    void LostRender();
    void RestoreRender();

    void ProcessStage(Stage stage, uint32_t delta) override
    {
        switch (stage)
        {
        case Stage::loading_realize:
            if (root)
                root->LoadNow(); // the loading screen hides the wait
            Realize(0);
            break;
        case Stage::realize:
            Realize(delta);
            break;
        case Stage::lost_render:
            LostRender();
            break;
        case Stage::restore_render:
            RestoreRender();
            break;
        }
    }

    NODE *GetNode(int32_t n) override;
    NODE *FindNode(const char *cNodeName) override;
    void Update() override;
    void AppendObstacles(std::vector<glm::vec3> &corners) const override;
    Animation *GetAnimation() override;

    float Trace(const glm::vec3 &src, const glm::vec3 &dst) override;
    const char *GetCollideMaterialName() override;
    bool GetCollideTriangle(TRIANGLE &triangle) override;
    bool Clip(const PLANE *planes, int32_t nplanes, const glm::vec3 &center, float radius,
              ADD_POLYGON_FUNC addpoly) override;

    NODE *GetCollideNode() override;

  protected:
    bool useBlend;
    uint32_t blendTime, passedTime;
    std::string blendTechnique;
    float alpha1, alpha2;
};
