// Effects the engine plays for a place's lights (a prop's flame), outside the scripts.
#pragma once

#include "storm/render/effekseer.hpp"

#include <string>
#include <string_view>

namespace storm::effects
{
// Plays the Effekseer entry `id` of the game's effects.json at `position`, shown only while the place's lighting
// preset has the light type `group` lit (as SetEffectPointLightGroup); kNoInstance when it cannot be played (logged).
render::effekseer::InstanceId PlayLitEffect(std::string_view id, const render::effekseer::Vec3 &position,
                                            std::string group);
} // namespace storm::effects
