#pragma once

#include "common_camera.h"
#include "fire_camera_view.hpp"
#include "renderer.h"

#include <string>

// The aiming camera of games whose scripts create FIRE_CAMERA: the view from a camera locator of the ship model
// ("cam_r" ...), turned by the player within the aimed board's zone; its elevation eases towards the aim point the
// sea AI's broadside aim reports (MSG_FIRE_CAMERA_SET_RETICLE).
class FIRE_CAMERA : public COMMON_CAMERA
{
  public:
    bool Init() override;
    uint64_t ProcessMessage(MESSAGE &message) override;
    void SetPlace(const std::string &locator, float shipAy, ATTRIBUTES *seaCameras) override;
    void ProcessStage(Stage stage, uint32_t delta) override
    {
        if (stage == Stage::execute)
            Execute(delta);
    }
    void Save(CSaveLoad *) override
    {
    }
    void Load(CSaveLoad *) override
    {
    }

  private:
    void Execute(uint32_t delta);
    bool Place(); // on the ship FindShip found
    // The aim point in the locator's frame: its azimuth from the bow and its elevation (ax, positive down).
    bool LocalAngles(const glm::vec3 &world, float &ay, float &ax) const;

    VRenderer *renderer_ = nullptr;
    ATTRIBUTES *seaCameras_ = nullptr;
    std::string locator_;
    bool placed_ = false;
    glm::vec3 eye_{}; // the locator's position on the ship
    float ay_ = 0.0f; // the view's azimuth from the ship's bow
    float ax_ = 0.0f; // the view's elevation
    float minAy_ = storm::sea_cameras::kDefaultMinAy, maxAy_ = storm::sea_cameras::kDefaultMaxAy;
    bool limitBypass_ = false; // the view returns into the limits by itself after the spyglass looked outside them
    bool followSuspended_ = false;
    bool followAim_ = false; // MSG_FIRE_CAMERA_SET_AIM_PITCH: the elevation is the aim's
    float aimAx_ = 0.0f;
    bool reticle_ = false; // MSG_FIRE_CAMERA_SET_RETICLE: the aim point the elevation follows
    glm::vec3 reticlePoint_{};
};
