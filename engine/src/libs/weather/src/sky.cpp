#include "sky.h"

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
    if (draws_ && (stage == Stage::realize || stage == Stage::loading_realize))
        storm::render::DrawSky();
}
