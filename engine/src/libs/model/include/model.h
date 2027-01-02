#pragma once

#include <memory>
#include <string>
#include <vector>

#include "storm_glm.h"
#include "geos.h"
#include "model_textures.hpp"
#include "object.h"

class Animation;
class NODER;

class NODE
{
  public:
    glm::mat4 loc_mtx;
    glm::mat4 glob_mtx;

    enum FLAGS
    {
        VISIBLE = (1 << 0),
        VISIBLE_TREE = (1 << 1),
        CLIP_ENABLE = (1 << 2),
        CLIP_ENABLE_TREE = (1 << 3),
        TRACE_ENABLE = (1 << 4),
        TRACE_ENABLE_TREE = (1 << 5)
    };

    int32_t flags;

    GEOS *geo;
    GEOS::MATERIAL_FUNC geoMaterialFunc;
    // The owner whose still geometry this node's is (storm/render/shadow_casters.hpp: the location's nodes of
    // SetEffectsLocationGeometry, or its other still models); 0: it moves. Its draws are inside a render::ShadowCasterStill of it.
    uint64_t shadow_still = 0;
    // children, owned: a node frees its subtree. Unlink2Model hands a child to a model of its own.
    std::vector<std::unique_ptr<NODE>> next;
    // the node this one hangs from; nullptr for a model's root
    NODE *parent;

    virtual ~NODE(){};
    // name of this node - locator's name
    virtual const char *GetName() = 0;

    // unlink node to model: the node and its subtree become the root of a new model entity
    virtual entid_t Unlink2Model() = 0;

    virtual void SetTechnique(const char *name) = 0;
    virtual const char *GetTechnique() = 0;
    virtual bool Init(const char *lightPath, const char *pname, const char *oname, const glm::mat4 &m,
                      const glm::mat4 &globm, NODER *par, const char *lmPath) = 0;

    virtual float Trace(const glm::vec3 &src, const glm::vec3 &dst) = 0;

    // Hangs another model on this node, `name` its node's name: it moves, breaks off and is drawn with the node.
    // nullptr: the model could not be loaded.
    virtual NODE *AddChild(const char *model, const char *name, const glm::mat4 &transform) = 0;

    virtual void SubstituteGeometry(const std::string& new_model) = 0;

    // What its geometry was loaded with (VGEOMETRY::SetTextures).
    virtual const ModelTextures &Textures() const = 0;
    // The renderer's texture path 0 it was loaded under: a ship's paint, which the script sets before it is loaded.
    virtual const std::string &TexturePath() const = 0;
    // GEOS::SetDecor, kept for a geometry released and restored.
    virtual void SetDecor(const storm::scene_data::HullDecor &decor) = 0;
    // The model it was made of, under resource\models.
    virtual const std::string &ModelName() const = 0;
    // Loads this node's own geometry again with other textures, under a texture path and with a decor; its texts stay.
    // False: it cannot be loaded, the node stays as it was.
    virtual bool Repaint(ModelTextures textures, std::string texturePath,
                         const storm::scene_data::HullDecor &decor) = 0;
};

class VRenderer;

class MODEL : public COLLISION_OBJECT
{
  public:
    class RenderTuner
    {
        friend MODEL;

      public:
        RenderTuner(){};

        virtual ~RenderTuner(){};

        virtual void Set(MODEL *model, VRenderer *rs){};

        virtual void Restore(MODEL *model, VRenderer *rs){};
    };

    void SetRenderTuner(RenderTuner *rt)
    {
        renderTuner = rt;
    };

    RenderTuner *GetRenderTuner(RenderTuner *rt) const
    {
        return renderTuner;
    };

  protected:
    RenderTuner *renderTuner;

  public:
  public:
    MODEL()
    {
        renderTuner = nullptr;
    };

    ~MODEL() override
    {
        renderTuner = nullptr;
    };

    virtual NODE *GetNode(int32_t n) = 0;
    virtual NODE *FindNode(const char *cNodeName) = 0;
    virtual void Update() = 0;
    // The world positions of the collision triangles that block a character (GEOS::AppendObstacles), appended.
    virtual void AppendObstacles(std::vector<glm::vec3> &corners) const = 0;
    virtual Animation *GetAnimation() = 0;

    float Trace(const glm::vec3 &src, const glm::vec3 &dst) override = 0;
    bool Clip(const PLANE *planes, int32_t nplanes, const glm::vec3 &center, float radius,
              ADD_POLYGON_FUNC addpoly) override = 0;

    const char *GetCollideMaterialName() override = 0;
    bool GetCollideTriangle(TRIANGLE &triangle) override = 0;

    virtual NODE *GetCollideNode() = 0;
};
