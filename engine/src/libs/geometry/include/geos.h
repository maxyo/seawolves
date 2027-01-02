/******************************************************************************
File:  geos.h

Author:   Nick Chirkov
Copyright (C) 2000, 2001 Nick Chirkov

Comments:
Import library main header
******************************************************************************/

#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "storm_glm.h"

namespace storm::render
{
class EffectsLayerSet;
struct EffectsSway;
struct EffectsHalo;
struct EffectsTerrainBlending;
struct EffectsPaintedGround;
}
namespace storm::fx
{
struct HaloSurface;
struct HaloTriangle;
}
namespace storm::scene_data
{
struct MeshLodProfile;
struct TextLocator;
struct HullDecor;
struct ModelSidecar;
struct Report;
}
namespace storm::geometry
{
struct Painting;
}

class GEOS
{
  public:
    using ID = int32_t; // this used w/o any checking

    struct VERTEX
    {
        float x, y, z;
    };

    // vertex
    struct VERTEX0
    {
        VERTEX pos, nrm;
        int32_t color;
        float tu, tv;
    };

    struct VERTEX1
    {
        VERTEX pos, nrm;
        int32_t color;
        float tu, tv;
        float tu1, tv1;
    };

    struct VERTEX2
    {
        VERTEX pos, nrm;
        int32_t color;
        float tu, tv;
        float tu1, tv1;
        float tu2, tv2;
    };

    struct VERTEX3
    {
        VERTEX pos, nrm;
        int32_t color;
        float tu, tv;
        float tu1, tv1;
        float tu2, tv2;
        float tu3, tv3;
    };

    // Animated vertex: up to four bones, one byte each in boneid (lowest first); weight holds the first three bones'
    // weights, the fourth bone has the rest (1 - their sum). A vertex of fewer bones has 0 for the others. skin is 0
    // here: the GPU skinning copy keeps its skin and torso shares there (storm/render/skinned_vertex.hpp).
    struct AVERTEX0
    {
        VERTEX pos;
        float weight[3];
        float skin;
        uint32_t boneid;
        VERTEX nrm;
        int32_t color;
        float tu0, tv0;
    };

    virtual int32_t FindName(const char *name) const = 0;

    // get info of entire object
    struct INFO
    {
        int32_t ntextures;
        int32_t nmaterials;
        int32_t nlights;
        int32_t nobjects;
        int32_t ntriangles;
        int32_t nvrtbuffs;
        int32_t nlabels;
        VERTEX boxcenter, boxsize;
        float radius;
    };

    virtual void GetInfo(INFO &i) const = 0;

    // label
    enum LABEL_FLAGS
    {
        LABLE_FORCEDWORD = 0x7FFFFFFF
    };

    struct LABEL
    {
        alignas(16) float m[4][4];
        int32_t flags; // combination of LABEL_FLAG
        char *group_name;
        char *name;
        int32_t bones[4];
        float weight[4];
    };

    virtual int32_t FindLabelN(int32_t start_index, int32_t name_id) = 0;
    virtual int32_t FindLabelG(int32_t start_index, int32_t group_name_id) = 0;
    virtual void GetLabel(int32_t l, LABEL &lb) const = 0;
    virtual void SetLabel(int32_t l, const LABEL &lb) = 0;

    // materials
    enum TEXTURE_TYPE
    {
        TEXTURE_NONE = 0,
        TEXTURE_BASE,
        TEXTURE_NORMAL,
        TEXTURE_LIGHTMAP,
        TEXTURE_FORCEDWORD = 0x7FFFFFFF
    };

    struct MATERIAL
    {
        float diffuse;                // 0 - no diffuse material
        float specular, gloss;        // spec=0 - no specular, gloss is a power of cosine
        float selfIllum;              // for area light sources
        TEXTURE_TYPE texture_type[4]; // type of texture
        int32_t texture[4];
        char *group_name;
        char *name;
    };

    // A game's own material of an object, from the material file beside its model (scene_data::ModelMaterial): its
    // maps' textures (-1: none) and the values without them. A game whose models draw with materials gives every object
    // one, the default (matte, no metal) where the file names none.
    struct SURFACE
    {
        ID normal = -1, rma = -1, emission = -1;
        bool packed_normal = false; // no rma map: EffectsSurfaceMaterial::packed_normal
        ID albedo = -1; // in place of the material's own colour texture (stage 0); -1: the material's
        ID occlusion = -1; // in place of the material's second texture (stage 1, with occlusion_uv1); -1: the material's
        std::array<float, 4> albedo_uv{1.0f, 1.0f, 0.0f, 0.0f}; // the colour texture's coordinates: uv * xy + zw
        float roughness = 1.0f, metallic = 0.0f;
        float emission_strength = 0.0f;
        bool occlusion_uv1 = false; // the material's second texture is the occlusion on the second uv set
        bool blended = false;       // drawn alpha-blended, without depth writes
        bool river = false;         // running water (renderer_bgfx README, "Rivers")
        float river_flow = 0.0f;    // the flow of a plain strip (0: its vertices carry it)
        bool two_sided = false;     // drawn from both sides, a back face lit as the side it shows (an animated object)
        bool reversed_cull = false; // the faces the model's winding calls back are drawn, the front ones culled
        bool shore_wetness = false; // wetted by the sea where it reaches
        bool point_shadow = true;   // casts the lamps' shadows (a lamp's own fixture does not)
        bool characters_wetness = false; // a character's: wet up to where it waded
        bool terrain_source = false;     // ground the blending objects take their material from
        std::shared_ptr<const storm::render::EffectsTerrainBlending> terrain_blending; // blends into the ground
        // A layered material: its layers (null: none), the mask of their weights, the tiling of the base and of the
        // layers r, g, b, the strength of the normal maps.
        std::shared_ptr<storm::render::EffectsLayerSet> layers;
        ID layer_mask = -1;
        std::array<float, 4> layer_tiling{1.0f, 1.0f, 1.0f, 1.0f};
        float normal_strength = 1.0f;
        ID puddle_mask = -1, puddle_normal = -1; // a puddle (both set) or none
        std::shared_ptr<const storm::render::EffectsPaintedGround> painted; // a painted ground (null: none)
        std::shared_ptr<const storm::render::EffectsHalo> halo; // a lamp's glow (null: none)
    };

    virtual int32_t FindMaterialN(int32_t start_index, int32_t name_id) = 0;
    virtual int32_t FindMaterialG(int32_t start_index, int32_t group_name_id) = 0;
    virtual void GetMaterial(int32_t m, MATERIAL &mt) const = 0;
    virtual void SetMaterial(int32_t m, const MATERIAL &mt) = 0;
    using MATERIAL_FUNC = void (*)(const MATERIAL &mt);

    // object
    enum OBJECT_FLAGS
    {
        VISIBLE = (1 << 0),
        STATIC_LIGHT_ENABLE = (1 << 1),
        // if no - object will not be lited
        DINAMIC_LIGHT_ENABLE = (1 << 2),
        // if no - no dynamic lighting perfomed
        CAST_SHADOWS_ENABLE = (1 << 3),
        // if material makes shadows
        COLLISION_ENABLE = (1 << 4),
        // if yes - object will be stored to BSP
        VERTEX_WEIGHT = (1 << 5),
        MERGE = (1 << 6),
        // object is "merged"-type
        CULLENABLE = (1 << 7),
        // single-sided object
        OBJECT_FORCEDWORD = 0x7FFFFFFF
    };

    struct OBJECT
    {
        int32_t flags; // combination of OBJECT_FLAGSS
        VERTEX center;
        float radius;
        int32_t material;
        char *group_name;
        char *name;

        int32_t ntriangles, striangle;
        ID vertex_buff;
        int32_t start_vertex, num_vertices;
        int32_t bones[4];
    };

    virtual int32_t FindObjN(int32_t start_index, int32_t name_id) = 0;
    virtual int32_t FindObjG(int32_t start_index, int32_t group_name_id) = 0;
    virtual void GetObj(int32_t o, OBJECT &ob) const = 0;
    virtual void SetObj(int32_t o, const OBJECT &ob) = 0;

    // light sources
    enum LIGHT_TYPE
    {
        LIGHT_POINT = 0,
        LIGHT_SPOT,
        LIGHT_DIRECTIONAL,
        LIGHT_FORCE_DWORD = 0x7FFFFFFF
    };

    enum LIGHT_FLAGS
    {
        LIGHT_SHADOW = 1,
        LIGHT_FORCEDWORD = 0x7FFFFFFF
    };

    struct LIGHT
    {
        int32_t flags; // combination of LIGHT_FLAGS
        LIGHT_TYPE type;
        int32_t id;
        char *group_name;
        char *name;
        float r, g, b;
        float range;
        VERTEX pos;
        float atten[3];
        float inner, outer, falloff;
        VERTEX dir;
    };

    virtual int32_t FindLightN(int32_t start_index, int32_t name_id) = 0;
    virtual int32_t FindLightG(int32_t start_index, int32_t group_name_id) = 0;
    virtual void GetLight(int32_t l, LIGHT &lt) const = 0;
    virtual void SetLight(int32_t l, const LIGHT &lt) = 0;

    struct PLANE
    {
        VERTEX nrm;
        float d;
    };

    virtual void Draw(const PLANE *pl, int32_t np, MATERIAL_FUNC mtf) const = 0;

    // Whether the geometry draws far LODs (src/libs/geometry/far_lod), which need the view (storm/render/far_lod.hpp).
    virtual bool HasFarLods() const
    {
        return false;
    }
    // Whether it has mesh LOD chains (objects <name>_lodN, src/mesh_lods.hpp), chosen by the same view.
    virtual bool HasMeshLods() const
    {
        return false;
    }
    // Draws its objects with the look `id` of its material file's "texture_presets" (Caribbean Legend's prefab variants,
    // the one a placement names), once, over the default look.
    virtual void SetTexturePreset(const std::string &id) = 0;

    // Texts written on the model at the locators its material file describes (scene_data::TextLocator). SetText writes
    // the text of a locator; SetTextFrom gives the value of a source ("Ship.Name") to the locators that show it and
    // that no SetText wrote. An empty text shows nothing. False: no locator took it.
    struct TEXT
    {
        std::string locator, text;
        bool is_explicit = false;
    };
    virtual bool SetText(const std::string &locator, const std::string &text) = 0;
    virtual bool SetTextFrom(const std::string &source, const std::string &value) = 0;
    // All of them, to carry over to the same model loaded again.
    virtual std::vector<TEXT> GetTexts() const = 0;
    virtual void SetTexts(const std::vector<TEXT> &texts) = 0;
    // The paint of the hull this model hangs on.
    virtual void SetDecor(const storm::scene_data::HullDecor &decor) = 0;

    // collision, ray shooting
    struct TRACE_INFO
    {
        float a, b; // valid only for ray tracing
        int32_t obj, trg;
        PLANE plane;
        VERTEX vrt[3];
    };

    // Trace a ray in local coord-system
    virtual float Trace(VERTEX &src, VERTEX &dst) = 0;

    // clip in local coord-system
    using ADD_POLYGON_FUNC = bool (*)(const VERTEX *v, int32_t nv);
    virtual bool Clip(const PLANE *planes, int32_t nplanes, const VERTEX &center, float radius,
                      ADD_POLYGON_FUNC addpoly) = 0;

    // The collision triangles that block a character, three corners each, appended in the local coord-system: all but
    // those of the objects whose material file calls their collision a floor ("collision_class": "terrain").
    virtual void AppendObstacles(std::vector<glm::vec3> &corners) const = 0;

    // Get detail info on last ray hit or clip
    virtual bool GetCollisionDetails(TRACE_INFO &ti) const = 0;

    // all other

    // Get ID of texture
    virtual int32_t FindTexture(int32_t start_index, int32_t name_id) = 0;
    virtual int32_t GetTexture(int32_t tx) const = 0;
    virtual const char *GetTextureName(int32_t tx) const = 0;

    // GetVertexBuffer
    virtual int32_t GetVertexBuffer(int32_t vb) const = 0;

    // GetIndexBuffer
    virtual int32_t GetIndexBuffer() const = 0;

    // Positions (model space) and triangle list of the visible objects, appended to `positions` / `indices` (the
    // indices are offset by the positions already there). With `surface`, appended alongside: the vertices' colours
    // (the baked lighting of a location model, D3DCOLOR) and first texture coordinates, and the runs of the appended
    // indices that are drawn with one texture (the renderer's texture id of the material's first texture, -1: none).
    // Reads the static vertex and index buffers back read-only (the renderer keeps CPU copies of them). False, with
    // nothing appended, when a buffer cannot be read.
    struct TextureRun
    {
        uint32_t first_index, index_count;
        int32_t texture;
    };
    struct SurfaceData
    {
        std::vector<uint32_t> colors;
        std::vector<glm::vec2> uvs;
        std::vector<TextureRun> runs;
    };
    virtual bool AppendTriangles(std::vector<glm::vec3> &positions, std::vector<uint32_t> &indices,
                                 SurfaceData *surface = nullptr) const = 0;
    // The objects a material file marks: as the place's sea floor ("seabed": true), or as wetted by the sea where it
    // reaches ("shore_wetness": true).
    enum class MarkedObjects
    {
        Seabed,
        ShoreWetness,
    };
    // The same of the objects marked `which`; none appended without such objects.
    virtual bool AppendMarkedTriangles(MarkedObjects which, std::vector<glm::vec3> &positions,
                                       std::vector<uint32_t> &indices) const = 0;
    // True when the file carries collision data (the BSP the location walks and traces on).
    virtual bool HasCollision() const = 0;
    // True when the game baked this model's lighting for other light sets (hours, weather) but not for the one it was
    // loaded with: it carries no light of the place it stands in (its own vertex colours are drawn). The furniture
    // models of houses have no bake from 21:00 on, though the scripts show them until 23:00.
    virtual bool LostBakedLight() const = 0;
    // The model's lightmap (its texture shadow.tga, from the location's lighting folder of the time of day): its file
    // ("resource\textures\lighting\...\shadow.tga.tx"), empty when the model has none. AppendLightmapTriangles
    // appends, like AppendTriangles, the visible objects that the lightmap covers with their lightmap texture
    // coordinates; false, with nothing appended, when a buffer cannot be read or the model has no lightmap.
    virtual const std::string &LightmapFile() const = 0;
    // The renderer's id of that lightmap's texture (-1: none).
    virtual int32_t LightmapTexture() const = 0;
    virtual bool AppendLightmapTriangles(std::vector<glm::vec3> &positions, std::vector<glm::vec2> &uvs,
                                         std::vector<uint32_t> &indices) const = 0;

    // A model loaded while the game is played (VGEOMETRY::CreateGeometryDeferred) whose files are still being read:
    // it has no names, labels, objects or textures yet, draws nothing and is hit by no ray.
    virtual bool Pending() const
    {
        return false;
    }
    // Ends a pending load now, on this thread (waits for the files): a loading screen is up.
    virtual void LoadNow()
    {
    }

    // unused
    virtual ~GEOS(){};
};

// A model file's bytes, read whole by GEOM_SERVICE::OpenFile (or handed over by a background read) and parsed in place.
struct GEOM_FILE
{
    std::shared_ptr<const std::vector<char>> bytes;
    size_t position = 0;
    bool is_open() const
    {
        return bytes != nullptr;
    }
    size_t size() const
    {
        return bytes ? bytes->size() : 0;
    }
};

class GEOM_SERVICE
{
  public:
    virtual ~GEOM_SERVICE(){};
    virtual GEOM_FILE OpenFile(const char *fname) = 0;
    // Copies the next `bytes` bytes of the file; false (and zeroes for what the file does not hold) past its end.
    virtual bool ReadFile(GEOM_FILE &file, void *data, int32_t bytes) = 0;
    virtual void CloseFile(GEOM_FILE &file) = 0;
    virtual void *malloc(int32_t bytes) = 0;
    virtual void free(void *ptr) = 0;

    // `requester`: the model file that needs the texture, named when it cannot be created.
    virtual GEOS::ID CreateTexture(const char *fname, const char *requester) = 0;
    // The file CreateTexture loads for `fname` (relative to resource\textures, without the .tx); empty for the lightmap
    // (shadow.tga) of a place that names no light set, which has none.
    virtual std::string TextureFile(const char *fname) const = 0;
    // The stand-in a model's base texture draws with when CreateTexture failed (storm/render/missing_texture.hpp),
    // with a reference for the caller (ReleaseTexture); -1 when there is none.
    virtual GEOS::ID MissingTexture() = 0;
    virtual void ReleaseTexture(GEOS::ID tex) = 0;
    virtual void SetMaterial(const GEOS::MATERIAL &mt) = 0;
    // The game's models draw with their own materials (core's game profile: a game that ships its texture maps).
    virtual bool ModelMaterials() const = 0;
    // The material file beside the model `model` (its .gm name with .json), its problems in `report`; nothing in it when
    // there is none.
    virtual storm::scene_data::ModelSidecar ReadMaterials(const char *model, storm::scene_data::Report &report) = 0;
    // The game's mesh LOD profile `name` (resource\ini\mesh_lod_profiles.json); null when the game has none of that
    // name (logged once): the model's chains then draw their finest level.
    virtual const storm::scene_data::MeshLodProfile *MeshLodProfile(const std::string &name) = 0;
    // A texture a material file names, relative to resource\textures (without the model's texture path); `map`: a
    // normal or rma map, whose texels are numbers. -1 when it cannot be created (named in the log).
    virtual GEOS::ID CreateMaterialTexture(const char *name, bool map, const char *requester) = 0;
    // The texture an object draws instead of its colour texture `texture` (as the model names it) when that is a
    // placeholder the game's data left on it (storm/render/pipelines.hpp GamePlaceholderDrawnAs); null: none.
    virtual const char *PlaceholderDrawnAs(const char *model, const char *object, const char *texture) const = 0;
    // The colour and normal textures of a text (-1, logged: it cannot be drawn); false: one text was made this frame
    // already, ask again in the next.
    virtual bool MakeText(const storm::scene_data::TextLocator &locator, const std::string &text, const char *requester,
                          GEOS::ID &colour, GEOS::ID &normal) = 0;
    // The colour texture `atlas` (as a material file names it) in a paint, r, g, b; -1 (logged) when it cannot be made.
    virtual GEOS::ID CreatePaintedDecor(const std::string &atlas, const std::array<uint8_t, 3> &color,
                                        const char *requester) = 0;
    // The eye of the view being drawn, in the space of the model being drawn.
    virtual glm::vec3 EyeInModel() const = 0;
    // An emission map just made: a lamp's shining surface is measured on it (MeasureHaloSurface; false: its colours
    // cannot be read).
    virtual void DeclareEmissionMap(GEOS::ID texture) = 0;
    // A colour texture whose alpha is the material's occlusion (render::DeclareOcclusionAlpha).
    virtual void DeclareOcclusionAlpha(GEOS::ID texture) = 0;
    virtual bool MeasureHaloSurface(GEOS::ID texture, std::span<const storm::fx::HaloTriangle> triangles,
                                    std::optional<storm::fx::HaloSurface> &surface) = 0;
    // The layers of a layered material from the textures a material file names ([kind albedo, rma, normal][layer r, g,
    // b], relative to resource\textures; empty: none). A texture the game does not have is named once in the log and
    // its layer drawn from the base. Null without a renderer.
    virtual std::shared_ptr<storm::render::EffectsLayerSet> CreateLayerSet(
        const std::array<std::array<std::string, 3>, 3> &names, const char *requester) = 0;
    // The painting of the folder of the model `model` (null: none), until another folder's is asked for.
    virtual const storm::geometry::Painting *PaintingOf(const char *model) = 0;
    // Finds the files of the ground's colour and normal layers, named as a material file names its textures, and makes
    // its maps; false when the game lacks one (named in the log).
    virtual bool CreatePaintedMaps(storm::render::EffectsPaintedGround &ground, const char *requester) = 0;
    // The draws that follow take this material (null: none).
    virtual void SetSurface(const GEOS::SURFACE *surface) = 0;
    // The draws that follow bend in the wind so (null: they stand still).
    virtual void SetSway(const storm::render::EffectsSway *sway) = 0;
    // The draws that follow are one level of a mesh LOD cross-fade, `progress` 0..1, coming in or going out
    // (progress < 0: whole).
    virtual void SetLodFade(float progress, bool incoming) = 0;

    virtual GEOS::ID CreateVertexBuffer(int32_t type, int32_t size) = 0;
    virtual GEOS::ID CreatePaintedVertexBuffer(int32_t size) = 0; // of storm::render::PaintedVertex
    virtual void *LockVertexBuffer(GEOS::ID vb) = 0;
    // Read-only access to a static buffer's contents (no upload follows); Unlock*Buffer ends it.
    virtual const void *ReadVertexBuffer(GEOS::ID vb) = 0;
    virtual const void *ReadIndexBuffer(GEOS::ID ib) = 0;
    virtual void UnlockVertexBuffer(GEOS::ID vb) = 0;
    virtual void ReleaseVertexBuffer(GEOS::ID vb) = 0;

    // Background results installed at frame begin pass false: a progress frame would interrupt submission.
    virtual GEOS::ID CreateIndexBuffer(int32_t size, bool progress = true) = 0;
    virtual void *LockIndexBuffer(GEOS::ID ib) = 0;
    virtual void UnlockIndexBuffer(GEOS::ID ib) = 0;
    virtual void ReleaseIndexBuffer(GEOS::ID ib) = 0;

    virtual void SetIndexBuffer(GEOS::ID ibuff) = 0;
    virtual void SetVertexBuffer(int32_t vsize, GEOS::ID vbuff) = 0;
    virtual void DrawIndexedPrimitive(int32_t minv, int32_t numv, int32_t vrtsize, int32_t startidx, int32_t numtrg) = 0;

    virtual GEOS::ID CreateLight(GEOS::LIGHT) = 0;
    virtual void ActivateLight(GEOS::ID n) = 0;

    virtual void SetCausticMode(bool bSet = false) = 0;
};

enum GEOS_LOADING_FLAGS
{
    LOAD_VISIBLE = 1,
    LOAD_COLLIDE = 2,
    LOAD_GEOACCESS = 4,
    LOAD_LABELS_ONLY = 8, // the caller reads the labels only: no device buffers, no repair, no far LODs, no Draw
    LOAD_FORCEDWORD = 0x7FFFFFFF
};

GEOS *CreateGeometry(const char *fname, const char *lightname, GEOM_SERVICE &srv, int32_t flags);
