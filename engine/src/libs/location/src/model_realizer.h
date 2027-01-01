#pragma once

#include "renderer.h"
#include "geometry.h"
#include "vma.hpp"

class LocModelRealizer : public Entity
{
    entid_t eid_model{};
    entid_t lights_{}; // the lights the model is lit by; none: its own colours
    VRenderer *rs;
    VGEOMETRY *gs;
    bool bShow;

  public:
    LocModelRealizer();
    ~LocModelRealizer() override;

    bool Init() override;
    void Execute(uint32_t delta_time);
    void Realize(uint32_t delta_time) const;
    bool Shown() const
    {
        return bShow;
    }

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

    uint64_t ProcessMessage(MESSAGE &message) override;
};
