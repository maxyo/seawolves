#pragma once

#include "cannon_aim.hpp"
#include "entity.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

class AIShip;
class ATTRIBUTES;
class SEA_BASE;

// The broadside aim of games whose scripts drive the aiming camera (FIRE_CAMERA, AI_MESSAGE_FIRE_CAMERA_RESET): the
// aim point follows the camera's heading at a distance the player sets with FireCamera_Turn_V, snaps to a ship or a
// fort cannon in its line, and one crosshair ball per cannon chases its place in the volley; the volley fires each
// cannon at its ball.
class AICannonAim
{
  public:
    AICannonAim(AIShip *ship, ATTRIBUTES *crosshair);
    ~AICannonAim();
    AICannonAim(const AICannonAim &) = delete;
    AICannonAim &operator=(const AICannonAim &) = delete;

    // The board the scripts name (GetCurBort) becomes the aimed one; the camera learns its turn limits.
    void Enter();
    // The same for a save made in the aiming camera, which keeps neither the camera nor its aim: the camera looks along
    // the board the scripts name. False, said in the log, for a ship without that board.
    bool Resume();
    // The aiming camera is left: its reticle off, the target dropped.
    void Leave();
    // The character of the ship or fort the aim is on, nullptr outside the aiming camera.
    ATTRIBUTES *Target() const
    {
        return board_.empty() ? nullptr : target_;
    }
    // CannonTargetSwitch: the locked target is let go and passed over until the aim leaves it.
    void SwitchTarget()
    {
        switchTarget_ = true;
    }

    void Execute(float dt);
    void Realize();
    bool Fire();

  private:
    // What the scripts answer to GetCurBort: the board and the camera's locator on the ship.
    struct Aimed
    {
        std::string board, locator;
    };
    static Aimed CurrentBoard();

    struct Ball
    {
        glm::vec3 pos{};
        float cameraDistance = 0.0f;
        float swell = 1.0f;
        float swellTime = -1.0f; // seconds since its cannon fired, -1 when not swelling
        bool alive = true;
        bool charged = true;
        uint32_t color = 0;
    };
    // The chase of one board's balls: the shown point and the first stage's, per cannon, from the ship.
    struct BoardChase
    {
        std::vector<storm::sea_ai::aim::Polar> shown, staged;
        std::vector<bool> reachable;
    };

    void ReadAttributes();
    entid_t FireCamera();
    float ShipAy() const;
    float AxisAy() const;
    glm::vec3 ClampToBoard(const glm::vec3 &p) const;
    bool InBoardZone(const glm::vec3 &p) const;
    bool ProjectToScreen(const glm::vec3 &p, glm::vec2 &screen, float &w) const;
    bool OnShipScreen(const AIShip &ship, const glm::vec3 &p) const;
    AIShip *FindTargetShip(float azimuth, float aimHeight, const glm::vec3 &camera, float &nearSide);
    bool FindTargetFort(float azimuth, const glm::vec3 &camera, int32_t &fort, uint32_t &cannon);
    bool OnFortScreen(int32_t fort, const glm::vec3 &p) const;
    bool HeldFort(float azimuth, float aimHeight, const glm::vec3 &camera, float dt, bool &release);
    BoardChase &Chase(const std::string &board);
    void ChaseBoard(const std::string &board, const glm::vec3 &aim, bool locked, float dt);
    bool Reach(size_t cannon, glm::vec3 &target) const;
    void DrawCrosshair();
    void DrawRangefinder();

    AIShip *ship_;
    ATTRIBUTES *crosshair_;
    SEA_BASE *sea_ = nullptr;
    entid_t fireCamera_{};
    std::string board_; // the aimed board, empty outside the aiming camera

    // the board's geometry this frame: its origin and half width across its axis
    glm::vec3 origin_{};
    float halfWidth_ = 0.0f;

    float range_ = 26.0f;
    float distance_ = 25.0f;
    float slider_ = 0.0f;       // distance slider, ±200
    float heightSlider_ = 0.0f; // height slider of a locked aim, -100..300
    float ay_ = 0.0f;           // the aim's azimuth from the board's axis
    float seaHeight_ = 0.0f;    // the sea under the aim, smoothed
    bool firstFrame_ = true;
    bool moved_ = false; // the player has moved the aim since entering: targets are taken from then on
    bool switchTarget_ = false;
    bool locked_ = false;
    float lockHold_ = 0.0f;  // the lock outlives the target's loss this long
    float lockGrace_ = 0.0f; // after a new lock the distance control rests this long
    ATTRIBUTES *target_ = nullptr;
    ATTRIBUTES *passedOver_ = nullptr;
    AIShip *targetShip_ = nullptr;
    bool keepPassedOver_ = false; // the passed-over target is still on the aim's line this frame
    // a fort cannon the aim holds: the fort's index, the cannon, where it stood when taken
    int32_t fort_ = -1;
    uint32_t fortCannon_ = 0;
    glm::vec3 fortCannonPos_{};
    float fortLost_ = 0.0f; // seconds the held fort has been off the aim's line
    float fortLift_ = 0.0f; // the aim's lift towards the held cannon's height, eased
    uint32_t targetRelation_ = 0;
    glm::vec3 aim_{};
    bool aimValid_ = false;
    int32_t fireOrder_ = 0;

    std::vector<Ball> balls_;
    std::map<std::string, BoardChase> chases_;

    // attributes
    float density_ = 0.25f, distSpeed_ = 36.0f, aySpeed_ = 0.064f, heightSpeed_ = 2.8f;
    float boxWidth_ = 1.0f, boxLength_ = 1.0f;
    float swellTime_ = 0.3f, swellMax_ = 0.2f;
    float sizeMin_ = 0.85f, sizeMax_ = 2.05f, targetSize_ = 1.0f;
    bool rangefinder_ = true; // the game's own setting; a game without it always shows the chart
    uint32_t colorNormal_ = 0xFFFFFFFF, colorUncharged_ = 0xFFFF0000, colorDamaged_ = 0xFF404040,
             colorCenter_ = 0xFFFF0000;
    uint32_t targetNeutral_ = 0xFF808080, targetFriend_ = 0xFF00FF00, targetEnemy_ = 0xFFFF0000;
    int32_t texture_ = -1;
    uint32_t subTexX_ = 1, subTexY_ = 1;
};
