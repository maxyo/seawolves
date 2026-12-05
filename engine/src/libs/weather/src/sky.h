#pragma once

#include "entity.h"

// The sky: drawn by the renderer (storm/render/effects.hpp DrawSky) in the layers WEATHER places it in and in the sea's
// reflection. WEATHER creates the one that draws (Draw); a sky the scripts create themselves («Каждому своё» makes one
// and gives it its painted skies' folders) stands in their layers and draws nothing, so the sky is drawn once.
class SKY : public Entity
{
  public:
    bool Init() override
    {
        return true;
    }
    uint64_t ProcessMessage(MESSAGE &message) override;
    void ProcessStage(Stage stage, uint32_t delta) override;

    // This sky is WEATHER's: it draws.
    void Draw()
    {
        draws_ = true;
    }

  private:
    bool draws_ = false;
};
