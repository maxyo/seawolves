// "Effects": the entity of a game's Effekseer effects (README.md).
#pragma once

#include "effect_table.hpp"

#include "entity.h"
#include "storm/render/effekseer.hpp"

class VRenderer;

namespace storm::effects
{
// The game's effects.json, read on first use; errors are logged once.
const EffectTable &Table();

// Plays an Effekseer entry of the table at `position`, turned by `angles`, at the table's speed; kNoInstance when it
// cannot be played (logged).
render::effekseer::InstanceId PlayEntry(const EffectEntry &entry, const render::effekseer::Vec3 &position,
                                        const render::effekseer::Vec3 &angles = {},
                                        const render::effekseer::Vec3 &scale = {1, 1, 1}, int32_t start_frame = 0);

// The Effekseer frames a game frame advances the effects, as Caribbean Legend's engine counts them: 100 a second of
// real time (at most 100 ms of it) times the game's time scale, at most 25. Its effects table's speeds are set for
// this clock (the chimney smoke's 0.6 plays it at the editor's 60 a second).
float EffectFrames(uint32_t real_ms, float time_scale);

// The particles entity's creation capture: effects played while it is on are noted (a new capture forgets the last
// one's); StopCaptured stops the noted ones that still play.
void SetCapture(bool on);
void StopCaptured();

// Ties a played effect to a point light group (a light type: "torchlight"): it is shown and runs only while the
// place's lighting preset has the group lit (environment::PointLightGroupLit); an empty group unties it.
void TieToLightGroup(render::effekseer::InstanceId instance, std::string group);
} // namespace storm::effects

class Effects final : public Entity
{
  public:
    ~Effects() override;
    bool Init() override;
    void ProcessStage(Stage stage, uint32_t delta) override;
    uint64_t ProcessMessage(MESSAGE &message) override;

  private:
    VRenderer *renderer_ = nullptr;
};
