#include "ai_ship.h"
#include "ai_ship_camera_controller.h"
#include "ai_ship_cannon_controller.h"
#include "shared/layers.h"

// The player's marks on the water (range outlines, the locked target's arc). They are drawn after the sea: the sea
// draws its surface over whatever was drawn before it.
class SeaWaterMarks : public Entity
{
  public:
    bool Init() override
    {
        // the games' scripts realize the sea at 65530 and the ships' wakes on it at 65531
        core.AddToLayer(SEA_REALIZE, GetId(), 65531);
        return true;
    }

    void ProcessStage(Stage stage, uint32_t delta) override
    {
        if (stage != Stage::realize)
            return;
        const float dt = 0.001f * static_cast<float>(delta);
        for (AIShip *ship : AIShip::AIShips)
        {
            if (!ship->isMainCharacter())
                continue;
            ship->GetCannonController()->RealizeOverWater(dt);
            if (auto *camera = ship->GetCameraController())
                camera->RealizeOverWater();
        }
    }
};

CREATE_CLASS(SeaWaterMarks)
