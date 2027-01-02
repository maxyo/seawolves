/******************************************************************************
File:  geom.h

Author:   Nick Chirkov
Copyright (C) 2000-2002 Nick Chirkov

Comments:
Import library class
******************************************************************************/
#pragma once

#include "rdf.h"
#include "geos.h"
#include "geom_far_lod.hpp"
#include "mesh_lods.hpp"

#include <storm/render/far_lod.hpp>
#include <storm/render/sway.hpp>
#include <storm/scene_data/scene_data.hpp>

#include <array>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>


#define EPSILON 4e-7

struct SAVAGE
{
    double dist, dise;
    BSP_NODE *node, *second;
};

class GEOM : public GEOS
{
    static SAVAGE _stack[256];
    std::vector<glm::vec3> vrt{};
    std::vector<RDF_BSPTRIANGLE> btrg{};
    std::vector<BSP_NODE> sroot{};
    bool lostBakedLight_ = false;

    glm::vec3 res_norm;
    float res_pldist;
    float res_dist;

    struct VERTEX_BUFFER
    {
        int32_t type;
        int32_t size;
        int32_t stride;
        int32_t nverts;
        int32_t dev_buff;
    };

    GEOM_SERVICE &srv;

    RDF_HEAD rhead;
    char *globname = nullptr;
    int32_t *names = nullptr;
    int32_t *tname = nullptr;
    int32_t *tlookup = nullptr;
    MATERIAL *material = nullptr;
    LIGHT *light = nullptr;
    LABEL *label = nullptr;
    OBJECT *object = nullptr;
    int32_t idx_buff = -1;
    bool labels_only_ = false; // LOAD_LABELS_ONLY
    VERTEX_BUFFER *vbuff = nullptr;

    int32_t *atriangles = nullptr;
    std::string lightmap_file_;   // see LightmapFile()
    int32_t lightmap_id_ = -1;    // the renderer's id of that texture
    int32_t traceid;
    glm::dvec3 src, dst;
    std::unique_ptr<GeomFarLod> far_lod_; // islands, ships, outdoor locations (GeomFarLod::Wanted)
    // Per object: its material (GEOM_SERVICE::ModelMaterials; empty when the game's models draw without), and the
    // textures their maps hold.
    std::vector<SURFACE> surface_;
    std::vector<bool> floor_; // per object: its collision is walked on, not an obstacle (empty: none is)
    std::vector<bool> seabed_; // per object: the material file marks it as the sea floor (empty: none is)
    bool Marked(MarkedObjects which, int32_t object) const;
    bool AppendObjects(std::vector<glm::vec3> &positions, std::vector<uint32_t> &indices, SurfaceData *surface,
                       std::optional<MarkedObjects> only) const;
    std::vector<storm::fx::HaloTriangle> HaloTriangles(int32_t object) const; // of a lamp, for its glow
    std::vector<ID> surface_textures_;
    // Per object how it bends in the wind (empty: no object does): a game's marks, or for a game without them a
    // plant told by its material's textures (`plants`, VegetationTexture), bent by height over `heights` (each
    // object's lowest and highest vertex y).
    std::vector<std::optional<storm::render::EffectsSway>> sway_;
    // The mesh LOD chains (empty: none), their profile (null: each draws its level 0), and per chain the level chosen
    // last in each pass and the one this draw shows; per chain and pass the cross-fade from the level shown before
    // (the profile's transition_ms: both levels draw, dithered).
    storm::geometry::MeshLods mesh_lods_;
    std::string lod_profile_name_; // the material file's "lod" profile
    std::string material_file_;    // the model the material file belongs to (named in errors)
    std::map<std::string, std::map<std::string, storm::scene_data::PresetMaterial>> texture_presets_;
    // The model's texts (geom_text.cpp): each made at its first draw in sight.
    struct TextSlot
    {
        std::string name;
        storm::scene_data::TextLocator locator;
        const float (*place)[4] = nullptr; // the label's matrix
        std::string text;
        bool explicit_text = false; // written by a script: its source no longer changes it
        bool made = false;
        ID colour = -1, normal = -1, vertices = -1;
    };
    mutable std::vector<TextSlot> texts_;
    mutable ID text_indices_ = -1;
    std::string decor_paint_atlas_;
    void MakeTextSlots(std::map<std::string, storm::scene_data::TextLocator> &&locators);
    void ChangeText(TextSlot &slot, const std::string &text);
    void ReleaseText(TextSlot &slot) const;
    void ReleaseTexts();
    void MakeTextQuad(TextSlot &slot) const;
    void DrawTexts() const;
    const storm::scene_data::MeshLodProfile *lod_profile_ = nullptr;
    mutable std::vector<std::array<int8_t, storm::render::far_lod::kPasses>> lod_chosen_;
    mutable std::vector<uint8_t> lod_drawn_;
    struct LodFade
    {
        uint8_t from = 0, to = 0;
        double start = 0.0; // seconds (steady clock) when `to` was chosen
    };
    mutable std::vector<std::array<LodFade, storm::render::far_lod::kPasses>> lod_fade_;
    mutable std::vector<float> lod_progress_; // this draw's fade per chain: 0..1, 1 or more = only lod_drawn_ shows
    void CloseOpenEdges(const char *fname, std::vector<uint16_t> &triangles, std::vector<std::vector<uint8_t>> &vertices);
    void MakeDeviceBuffers(const char *fname, const std::vector<uint16_t> &triangles,
                           const std::vector<std::vector<uint8_t>> &vertices);
    void ChooseMeshLods() const;
    // The objects the place's painting covers (geom_painted.cpp; empty: none), and the painting while they are made.
    struct PaintedPart
    {
        ID vertex_buffer = -1, index_buffer = -1;
        int32_t vertices = 0, triangles = 0;
    };
    struct PaintedObject
    {
        const storm::scene_data::PaintSurface *surface = nullptr;
        std::shared_ptr<const storm::render::EffectsPaintedGround> ground;
        std::vector<PaintedPart> parts; // empty: drawn as the model has it
    };
    std::vector<PaintedObject> painted_;
    const storm::geometry::Painting *painting_ = nullptr;
    std::array<uint8_t, storm::scene_data::kPaintSlots> paint_layers_{};
    std::vector<uint8_t> road_materials_;
    void StartPainting(const char *fname);
    void PaintObjects(const char *fname, int32_t v, const std::vector<uint16_t> &triangles,
                      const std::vector<uint8_t> &vertices);
    // What each object draws in place of a placeholder the game's data left as its colour; null: nothing. Its vertex
    // colours are the numbers of a painting the game does not ship, so it is whitened as a painted one is.
    std::vector<const char *> drawn_as_;
    void WhitenPainted(int32_t v, std::vector<uint8_t> &vertices) const;
    void DrawPainted(const PaintedObject &painted) const;
    void ReleasePainted();
    void GuessSway(const std::vector<glm::vec2> &heights, const std::vector<bool> &plants);
    void LoadSurfaces(const char *fname, const std::vector<bool> &bare); // bare: the materials without a colour texture
    void LoadLayers(const storm::scene_data::ModelMaterial &entry, SURFACE &surface,
                    const std::function<ID(const std::string &, bool)> &texture, const char *fname);

  public:
    GEOM(const char *fname, const char *lightname, GEOM_SERVICE &srv, int32_t flags);
    virtual ~GEOM();

    virtual int32_t FindName(const char *name) const;
    bool HasFarLods() const override
    {
        return far_lod_ != nullptr;
    }
    bool HasMeshLods() const override
    {
        return !mesh_lods_.measured.empty();
    }
    void SetTexturePreset(const std::string &id) override;
    bool SetText(const std::string &locator, const std::string &text) override;
    bool SetTextFrom(const std::string &source, const std::string &value) override;
    std::vector<TEXT> GetTexts() const override;
    void SetTexts(const std::vector<TEXT> &texts) override;
    void SetDecor(const storm::scene_data::HullDecor &decor) override;

    virtual int32_t FindLabelN(int32_t start_index, int32_t name_id);
    virtual int32_t FindLabelG(int32_t start_index, int32_t group_name_id);
    virtual void GetLabel(int32_t l, LABEL &lb) const;
    virtual void SetLabel(int32_t l, const LABEL &lb);

    virtual int32_t FindObjN(int32_t start_index, int32_t name_id);
    virtual int32_t FindObjG(int32_t start_index, int32_t group_name_id);
    virtual void GetObj(int32_t o, OBJECT &ob) const;
    virtual void SetObj(int32_t o, const OBJECT &ob);

    virtual int32_t FindMaterialN(int32_t start_index, int32_t name_id);
    virtual int32_t FindMaterialG(int32_t start_index, int32_t group_name_id);
    virtual void GetMaterial(int32_t m, MATERIAL &mt) const;
    virtual void SetMaterial(int32_t m, const MATERIAL &mt);

    virtual int32_t FindLightN(int32_t start_index, int32_t name_id);
    virtual int32_t FindLightG(int32_t start_index, int32_t group_name_id);
    virtual void GetLight(int32_t l, LIGHT &lt) const;
    virtual void SetLight(int32_t l, const LIGHT &lt);

    virtual void GetInfo(INFO &i) const;
    virtual void Draw(const PLANE *pl, int32_t np, MATERIAL_FUNC mtf) const;

    virtual float Trace(VERTEX &src, VERTEX &dst);
    virtual bool Clip(const PLANE *planes, int32_t nplanes, const VERTEX &center, float radius, ADD_POLYGON_FUNC addpoly);
    void AppendObstacles(std::vector<glm::vec3> &corners) const override;
    virtual bool GetCollisionDetails(TRACE_INFO &ti) const;

    virtual int32_t FindTexture(int32_t start_index, int32_t name_id);
    virtual int32_t GetTexture(int32_t tx) const;
    virtual const char *GetTextureName(int32_t tx) const;

    virtual int32_t GetVertexBuffer(int32_t vb) const;

    virtual int32_t GetIndexBuffer() const;

    bool AppendTriangles(std::vector<glm::vec3> &positions, std::vector<uint32_t> &indices,
                         SurfaceData *surface) const override;
    bool AppendMarkedTriangles(MarkedObjects which, std::vector<glm::vec3> &positions,
                               std::vector<uint32_t> &indices) const override;
    bool HasCollision() const override;
    bool LostBakedLight() const override
    {
        return lostBakedLight_;
    }
    const std::string &LightmapFile() const override;
    int32_t LightmapTexture() const override
    {
        return lightmap_id_;
    }
    bool AppendLightmapTriangles(std::vector<glm::vec3> &positions, std::vector<glm::vec2> &uvs,
                                 std::vector<uint32_t> &indices) const override;
};
