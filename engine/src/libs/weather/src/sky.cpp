#include "sky.h"

#include "core.h"
#include "environment_view.hpp"
#include "message.h"
#include "shared/messages.h"
#include "storm/render/effects.hpp"

uint64_t SKY::ProcessMessage(MESSAGE &message)
{
    if (draws_ && message.Long() == MSG_SEA_REFLECTION_DRAW)
        storm::render::DrawSky();
    return 0;
}

void SKY::ProcessStage(Stage stage, uint32_t)
{
    if (!draws_ || (stage != Stage::realize && stage != Stage::loading_realize))
        return;
    const storm::render::EnvironmentView view(*static_cast<VRenderer *>(core.GetService("renderer")));
    storm::render::DrawSky();
}
