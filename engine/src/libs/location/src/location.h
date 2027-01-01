//    Spirenkov Maxim, 2003
//
//    Location

#pragma once

#include "storm/foliage/place_drawer.hpp"
#include "storm_glm.h"
#include "vma.hpp"
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "deck_rocking.hpp"
#include "locator_array.h"
#include "model_array.h"

#include <map>
#include <tuple>
#include "fight_rules.hpp"
#include "npc_navigation.hpp"
#include "object_container.hpp"
#include "overhead_hud.hpp"
#include "still_models.hpp"
#include "prop_collision.hpp"
#include "shot_effects.hpp"
#include "ptc_data.h"
#include "supervisor.h"

class MODEL;
class Lights;

class Location : public Entity
{
    struct SphVertex
    {
        glm::vec3 v;
        uint32_t c;
    };

    struct BarVertex
    {
        glm::vec3 p;
        float rhw;
        uint32_t c;
        float u, v;
    };

    struct DmgMessage
    {
        glm::vec3 p;
        float alpha;
        float hit, hp;
        uint32_t c;
        std::string text; // shown instead of the hit when not empty
    };

    struct EnemyBar
    {
        glm::vec3 p;
        float hp;
        float energy;
        float alpha;
    };

  public:
    Location();
    ~Location() override;

    bool Init() override;
    void Execute(uint32_t delta_time);
    void Realize(uint32_t delta_time);
    uint64_t ProcessMessage(MESSAGE &message) override;

    void ProcessStage(Stage stage, uint32_t delta) override
    {
        switch (stage)
        {
        case Stage::execute:
            Execute(delta);
            break;
        case Stage::loading_realize:
            Realize(0);
            break;
        case Stage::realize:
            Realize(delta);
            break;
        }
    }

    // Location
  public:
    // Find locator group
    LocatorArray *FindLocatorsGroup(const char *gName);
    // Find locator
    bool CheckIfLocatorExists(const char *lName);

    // Get a character patch
    PtcData &GetPtcData();
    // Get the model of the jump patch
    MODEL *JmpPatch();

    // Check the visibility of 2 points
    bool VisibleTest(const glm::vec3 &p1, const glm::vec3 &p2);

    // Trace the ray through the location
    float Trace(const glm::vec3 &src, const glm::vec3 &dst);
    // The placed props characters collide with (empty without object containers)
    const storm::location::PropCollision &Props();
    // The patch and the props as a character with this cylinder plans its route in them.
    storm::location::RouteWorld RouteWorldFor(float radius, float height);
    // Route search work left to this frame's characters.
    storm::location::RouteBudget &RouteBudget()
    {
        return routeBudget_;
    }
    void Clip(PLANE *p, int32_t numPlanes, glm::vec3 &cnt, float rad, bool (*fnc)(const glm::vec3 *vtx, int32_t num),
              ModelArray::ClipModels which);
    uint64_t StillSignature()
    {
        return model.StillSignature();
    }

    // The location's lights, looked up by id at every use
    Lights *GetLights() const;

    VRenderer *GetRS() const;
    void DrawLine(const glm::vec3 &s, uint32_t cs, const glm::vec3 &d, uint32_t cd, bool useZ = true) const;
    // Write text
    void Print(const glm::vec3 &pos3D, float rad, int32_t line, float alpha, uint32_t color, float scale, const char *format,
               ...) const;
    // Write a text in a font over a point of the world, as Print does
    void PrintText(int32_t font, const glm::vec3 &pos3D, float rad, int32_t line, float alpha, uint32_t color,
                   float scale, const char *text) const;

    bool IsDebugView();
    bool IsExDebugView();

    bool IsPaused() const;

    bool IsSwimming() const;

    // Add a damage message
    void AddDamageMessage(const glm::vec3 &pos3D, float hit, float curhp, float maxhp);
    // The NPC fight constants of the game's resource/ini/npc_ai_tuning.json, the defaults without it
    const storm::location::NpcTuning &GetNpcTuning() const
    {
        return npcTuning;
    }
    // The game's shooting_effects.json and shooting_ignition.json (shot_effects.hpp), read at the first shot
    const storm::location::ShotEffects &GetShotEffects();
    // Add a text over a character (MSG_CHARACTER_VIEWSTRPOS), colour 0xRRGGBB
    void AddTextMessage(const glm::vec3 &pos3D, const std::string &text, uint32_t color);
    // A character's bars over its head in this frame, `alpha` their visibility
    void SubmitOverheadBars(const Character &chr, float alpha);
    storm::location::OverheadHud &GetOverheadHud()
    {
        return overheadHud;
    }

  public:
    // The object that controls the repulsion of characters
    Supervisor supervisor;

  private:
    void Update(uint32_t delta_time);
    int32_t LoadStaticModel(const char *modelName, const char *tech, int32_t level, bool useDynamicLights);
    void AddModelLocators(int32_t im);
    void LoadNpcTuning();
    bool AddObjectContainer(const std::string &name, const char *tech, int32_t level, bool useDynamicLights);
    void DeleteObjectContainer(const std::string &name);
    // The lights and flames a placed prop carries (prop_lights.hpp), and their removal with it
    void AddPropLighting(entid_t prop, const storm::location::ObjectInstance &placement);
    void RemovePropLighting(entid_t prop);
    // Caribbean Legend's dynamic objects (location_dynamic_objects.cpp, dynamic_objects.hpp), from the first object
    // container on
    void StartDynamicObjects();
    void AddDynamicObject(const std::string &container, const storm::location::ObjectInstance &placement,
                          entid_t model, const nlohmann::json *state);
    // Its placements the game's hour leaves out (storm::location::AbsentPlacements).
    std::set<std::string> AbsentPlacements(const std::string &containerPath, const nlohmann::json &state);
    uint64_t DynamicObjectMessage(MESSAGE &message);
    void UpdateDynamicObjects(float seconds);
    void RemoveDynamicObjects(const std::vector<entid_t> &models);
    // A prop the scripts create at run time, loaded as the containers' props are
    std::optional<entid_t> CreateDynamicObjectModel(const std::string &prefab, const std::string &modelName,
                                                    const glm::mat4 &transform);
    bool LoadCharacterPatch(const char *ptcName);
    void LoadCaustic() const;
    bool LoadJumpPatch(const char *modelName);
    bool LoadGrass(const char *modelName, const char *texture);
    bool MessageEx(const char *name, MESSAGE &message);
    bool LoadWorldPickups(MESSAGE &message);
    void UpdateLocators();
    void DrawLocators(LocatorArray *la);
    void CreateSphere();
    void TestLocatorsInPatch(MESSAGE &message);
    // The older bars over characters, for scripts that answer only NpcEvtHP / NpcEvtEny
    void DrawEnemyBars(const glm::vec3 &pos, float hp, float energy, float alpha);
    void DrawEnemyBars();
    void DrawBar(const storm::math::ProjectedPoint &vrt, uint32_t color, float hp, float energy);
    void CorrectBar(float v, float start, float end, BarVertex *vrt);
    // Tells the renderer the still, collidable geometry of the place for its probes (visibility, ambient occlusion) and whether it is an interior.
    void ReportGeometry();
    // Marks the draws of the still models outside that geometry (without collision, or loaded since) as still, so the
    // lights keep their shadows.
    void MarkStillModels();
    void ReportShoreObjects();
    float RoofedShare();
    // A place is an interior when at least this share of where one walks lies under a roof.
    static constexpr float kInteriorRoofedShare = 0.7f;
    void ReportLightmaps();

  private:
    PtcData ptc;
    int32_t patchJump;

    int32_t lastLoadStaticModel;

    // All locators
    std::vector<LocatorArray *> locators;
    int32_t numLocators;
    int32_t maxLocators;

    bool isPause;
    bool isDebugView;
    bool geometryReported_ = false;
    bool interior_ = false; // ReportGeometry: one walks under a roof
    bool lightmapsReported_ = false;
    storm::location::StillModels stillModels_; // MarkStillModels
    bool lampFlys_ = false; // EnableLampFlys: each scripts' light of the lamp type gets a swarm (until DelFlys)

    VRenderer *rs;

    // All models
    ModelArray model;
    storm::location::NpcTuning npcTuning;
    std::optional<storm::location::ShotEffects> shotEffects;
    // The game's object library, read at the first object container
    std::optional<storm::location::ObjectLibrary> objectLibrary;
    // Folded models path + container name -> the props it placed
    std::unordered_map<std::string, std::vector<entid_t>> objectContainers;
    // How the containers' props are drawn (MSG_LOCATION_ADD_OBJECT_CONTAINER), which created props share
    struct PropLook
    {
        std::string tech;
        int32_t level = 0;
        bool dynamicLights = false;
    } propLook_;
    std::vector<entid_t> createdProps_; // the props of dynamic objects the scripts created
    std::unordered_map<entid_t, std::vector<int32_t>> propFlames_; // a prop's playing flames (Effekseer instances)
    storm::location::PropCollision props_;
    bool propsDirty_ = false; // a container came or went: Props() rebuilds
    storm::location::RouteBudget routeBudget_;
    // Route grids by cylinder (radius and height in 2.5 cm) and retry, and whether a full one was reported; dropped
    // when the props change (a search under way keeps the grid it began on).
    std::map<std::tuple<int32_t, int32_t, int>, std::pair<std::shared_ptr<storm::location::RouteGraph>, bool>>
        routeGraphs_;
    void BuildProps();
    class DynamicObjectsLink;
    std::unique_ptr<DynamicObjectsLink> dynamicObjects; // at the first object container
    std::unique_ptr<storm::foliage::PlaceDrawer> foliage_, farFoliage_; // the trees of the models folder, near and far
    std::string foliageFolder_;                                         // the folder they were read for
    std::vector<std::string> foliageVariants_; // the loaded models that bring trees of their own

    // Grass
    entid_t grass{};
    // Eagle
    entid_t eagle{};
    // Lizards
    entid_t lizards{};
    // Rats
    entid_t rats{};
    // Crabs
    entid_t crabs{};
    // Blood
    entid_t blood{};

    entid_t lightsid{};

    entid_t loceffectsid{};

    SphVertex *sphereVertex;
    int32_t sphereNumTrgs;

    float locationTimeUpdate;

    entid_t lighter{};

    DmgMessage message[32];
    int32_t curMessage;

    EnemyBar enemyBar[32];
    int32_t enemyBarsCount;
    int32_t enemyBarsTexture;
    bool bDrawBars;
    storm::location::OverheadHud overheadHud;
    std::optional<storm::location::DeckRocking> rocking_; // the attribute deckRocking.enabled
    void RockDeck(float seconds);

    bool bSwimming;
};

// Get a character patch
inline PtcData &Location::GetPtcData()
{
    return ptc;
}

// Get the model of the jump patch
inline MODEL *Location::JmpPatch()
{
    if (patchJump < 0)
        return nullptr;
    return model[patchJump];
}

inline VRenderer *Location::GetRS() const
{
    return rs;
}

// Check the visibility of 2 points
inline bool Location::VisibleTest(const glm::vec3 &p1, const glm::vec3 &p2)
{
    return model.VisibleTest(p1, p2);
}

// Trace the ray through the location
inline float Location::Trace(const glm::vec3 &src, const glm::vec3 &dst)
{
    return model.Trace(src, dst);
}

inline void Location::Clip(PLANE *p, int32_t numPlanes, glm::vec3 &cnt, float rad, bool (*fnc)(const glm::vec3 *vtx, int32_t num),
                           ModelArray::ClipModels which)
{
    model.Clip(p, numPlanes, cnt, rad, fnc, which);
}

inline bool Location::IsPaused() const
{
    return isPause;
}
