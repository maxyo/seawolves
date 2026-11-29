// The world map's sea of a game that ships its own sea model and light (Caribbean Legend): the object its material
// file marks with "wdm_material", drawn by the ports vs_port_wdmsea / fs_port_wdmsea under the map's lighting preset.
#pragma once

#include "wdm_render_object.h"

#include "storm/environment/state.hpp"
#include "storm/scene_data/scene_data.hpp"
#include "storm_glm.h"

#include <array>
#include <optional>
#include <string>

class GEOS;

namespace storm::worldmap
{
// A model among the islands whose material file marks an object of it as the map's sea.
struct MapSeaModel
{
    std::string model;  // islands\<model>.gm
    std::string object; // its object that is the sea
    glm::mat4 mtx;      // where the islands model places it
    scene_data::ModelMaterial material;
};

// The index of the object `name` (any case) of `geo`; -1: none.
int32_t FindObject(const GEOS &geo, const std::string &name);

// The sea object of the model `name` of the islands folder, from its material file; nullopt: the model is not a sea
// (an island, or a game without material files).
std::optional<MapSeaModel> FindMapSea(const std::string &name, const glm::mat4 &mtx);

// The light of the map in a game lit by its hours: its lighting preset that lists the location "WorldMap" (its sun,
// fill and exposure), the sun on its arc at the hour the game's engine fixes for the map; the sea's colours of that
// preset. A preset of four hours gives the four seasons' light (Caribbean Legend's): the season's own, by the image
// its hour names and the preset's sun angles, through the game's own camera. Set as the scene's environment.
// nullopt: the game lights its scenes by its scripts' weather (its map keeps the light it has).
struct MapLight
{
    environment::State state;
    std::optional<std::array<scene_data::Rgb, 2>> sea; // deep, shallow; none: the preset gives no sea colours
};
// Whether the map's preset gives the seasons' light (then EvaluateMapLight takes a season).
bool MapLitBySeasons();
std::optional<MapLight> EvaluateMapLight(int season);
// The season (0..3, the preset's hours in order) of the seasons ring's angle (WorldMap_GetSeasonsRingAngle, radians),
// as that game's map interface counts it: a quarter turn a season, backwards from the fourth.
int SeasonOfRingAngle(float angle);
} // namespace storm::worldmap

class WdmMapSea : public WdmRenderObject
{
  public:
    WdmMapSea(const storm::worldmap::MapSeaModel &model, const std::optional<storm::worldmap::MapLight> &light);
    ~WdmMapSea() override;

    void Update(float dltTime) override;
    void LRender(VRenderer *rs) override;
    // The light of the map changed (a new season); its sea takes it.
    void SetLight(const storm::worldmap::MapLight &light);

  private:
    bool Load(const storm::worldmap::MapSeaModel &model);

    glm::mat4 mtx_;
    int32_t vb_ = -1, ib_ = -1, stride_ = 0;
    int32_t start_vertex_ = 0, num_vertices_ = 0, start_index_ = 0, triangles_ = 0;
    std::array<int32_t, 4> textures_{-1, -1, -1, -1}; // mask, medium and small normal maps, foam noise
    bool drawable_ = false;
    float time_ = 0.0f;
    // The constants of fs_port_wdmsea that do not change while the map is open.
    glm::vec3 deep_{0.0f}, shallow_{0.0f}, towards_sun_{0.0f, 1.0f, 0.0f}, sun_{0.0f}, fill_{0.0f},
        ambient_{0.0f};
};
