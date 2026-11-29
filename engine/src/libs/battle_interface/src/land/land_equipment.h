#pragma once

// The equipment panel of a land interface whose scripts describe one in its attribute "equipment" (Caribbean
// Legend): icons of the blade, gun, bullet and potion around the point BIequipmentPos, the lantern, rush, antidote
// and musket icons while their flags are on, the gun, musket and potion charge as a part of an overlay, and the
// potion's description and quantity and the bullet quantity as texts. The layout is read once; the textures of the
// equipped items, the flags, the charges and the texts are followed every frame.

#include "../image/img_render.h"

#include <array>
#include <string>

class ATTRIBUTES;

class BILandEquipment
{
  public:
    BILandEquipment(VRenderer *rs, ATTRIBUTES *equipment);
    ~BILandEquipment();
    BILandEquipment(const BILandEquipment &) = delete;
    BILandEquipment &operator=(const BILandEquipment &) = delete;

    void Draw(ATTRIBUTES *equipment);

  private:
    struct Icon
    {
        std::string texture;
        uint32_t color = 0xFF808080;
        FRECT uv{0.f, 0.f, 1.f, 1.f};
        float x = 0.f, y = 0.f; // offset of the centre from BIequipmentPos
        float width = 128.f, height = 128.f;
        float cut = 0.f; // a charge overlay: the part cut off its top
        IBIImage *image = nullptr;
    };
    struct Text
    {
        int32_t font = -1;
        uint32_t color = 0xFF404040;
        float scale = 1.f;
        int32_t x = -14, y = 18;
        std::string text;
    };

    void Update(ATTRIBUTES *equipment);
    void Build();

    VRenderer *rs_;
    BIImageRender images_;
    float x_ = 20.f, y_ = 1000.f;
    std::array<Icon, 13> icons_;
    bool lantern_ = false, rush_ = false, antidote_ = false, musket_ = false;
    std::array<Text, 3> texts_;
    bool rebuild_ = true;
};
