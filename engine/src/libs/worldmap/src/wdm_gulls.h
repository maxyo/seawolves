// Gulls over the world map: a few small flocks that circle near the player's ship.
#pragma once

#include "wdm_render_object.h"

#include <array>

class WdmGulls : public WdmRenderObject
{
  public:
    WdmGulls();
    ~WdmGulls() override;

    void Update(float dltTime) override;
    void LRender(VRenderer *rs) override;

  private:
    static constexpr int kFlocks = 3, kFlock = 5;
    struct Gull
    {
        glm::vec3 pos{0.0f};
        glm::vec3 way{0.0f, 0.0f, 1.0f};
        float shown = 0.0f; // 0..1
        uint32_t pose = 0;  // of the wings
    };

    int32_t texture_ = -1;
    float time_ = 0.0f;
    std::array<Gull, kFlocks * kFlock> gulls_;
};
