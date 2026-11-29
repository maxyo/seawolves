#include "land_equipment.h"

#include "bi_utils.h"
#include "../image/image_defines.h"

#include <spdlog/spdlog.h>

#include <algorithm>
#include <cmath>

namespace
{
enum class Shown
{
    Always,
    Lantern,
    Rush,
    Antidote,
    Musket
};

struct Slot
{
    const char *name;
    Shown shown;
    bool followed;        // its texture follows the equipped item
    const char *charge;   // a charge overlay: the attribute of the charge, 0..1
    bool charge_inverted; // the charge is the part shown, not the part cut off
};

// In the order they are drawn.
constexpr std::array<Slot, 13> kSlots{{
    {"Back", Shown::Always, false, nullptr, false},
    {"gunreload", Shown::Always, false, "gunprogress", true},
    {"potionstatus", Shown::Always, false, "potionprogress", false},
    {"Blade", Shown::Always, true, nullptr, false},
    {"Gun", Shown::Always, true, nullptr, false},
    {"Potion", Shown::Always, true, nullptr, false},
    {"Bullet", Shown::Always, true, nullptr, false},
    {"Lantern", Shown::Lantern, false, nullptr, false},
    {"Rush", Shown::Rush, false, nullptr, false},
    {"Antidote", Shown::Antidote, true, nullptr, false},
    {"Backmus", Shown::Musket, false, nullptr, false},
    {"musreload", Shown::Musket, false, "musprogress", true},
    {"Mus", Shown::Musket, true, nullptr, false},
}};

struct TextSlot
{
    const char *name;
    const char *text;
};
constexpr std::array<TextSlot, 3> kTexts{{
    {"PotionDes", "PotionDescribe"},
    {"PotionQty", "PotionQty"},
    {"BulletQty", "BulletQty"},
}};

std::string Name(const char *slot, const char *field)
{
    return std::string(slot) + field;
}

float Cut(const Slot &slot, float charge)
{
    return slot.charge_inverted ? 1.f - charge : charge;
}
} // namespace

BILandEquipment::BILandEquipment(VRenderer *rs, ATTRIBUTES *equipment) : rs_(rs), images_(rs)
{
    BIUtils::ReadPosFromAttr(equipment, "BIequipmentPos", x_, y_, x_, y_);
    for (size_t i = 0; i < kSlots.size(); ++i)
    {
        const Slot &slot = kSlots[i];
        Icon &icon = icons_[i];
        if (slot.charge)
            icon.width = icon.height = 0.f;
        if (const char *texture = equipment->GetAttribute(Name(slot.name, "texturename").c_str()))
            icon.texture = texture;
        // A charge overlay is drawn in its back colour.
        icon.color =
            equipment->GetAttributeAsDword(Name(slot.name, slot.charge ? "backcolor" : "color").c_str(), icon.color);
        BIUtils::ReadRectFromAttr(equipment, Name(slot.name, "uv").c_str(), icon.uv, icon.uv);
        BIUtils::ReadPosFromAttr(equipment, Name(slot.name, "offset").c_str(), icon.x, icon.y, icon.x, icon.y);
        BIUtils::ReadPosFromAttr(equipment, Name(slot.name, "iconsize").c_str(), icon.width, icon.height, icon.width,
                                 icon.height);
    }
    for (size_t i = 0; i < kTexts.size(); ++i)
    {
        Text &text = texts_[i];
        if (const char *font = equipment->GetAttribute(Name(kTexts[i].name, "fontid").c_str()))
        {
            text.font = rs_->LoadFont(font);
            if (text.font < 0)
                spdlog::error("land equipment: no font '{}'", font);
        }
        text.color = equipment->GetAttributeAsDword(Name(kTexts[i].name, "fontcolor").c_str(), text.color);
        text.scale = equipment->GetAttributeAsFloat(Name(kTexts[i].name, "fontscale").c_str(), text.scale);
        BIUtils::ReadPosFromAttr(equipment, Name(kTexts[i].name, "fontoffset").c_str(), text.x, text.y, text.x, text.y);
    }
    Update(equipment);
}

BILandEquipment::~BILandEquipment()
{
    for (const Text &text : texts_)
        if (text.font >= 0)
            rs_->UnloadFont(text.font);
}

void BILandEquipment::Update(ATTRIBUTES *equipment)
{
    for (size_t i = 0; i < kSlots.size(); ++i)
    {
        const Slot &slot = kSlots[i];
        Icon &icon = icons_[i];
        if (slot.followed)
            if (const char *texture = equipment->GetAttribute(Name(slot.name, "texturename").c_str());
                texture && icon.texture != texture)
            {
                icon.texture = texture;
                rebuild_ = true;
            }
        if (slot.charge)
        {
            const float cut = Cut(slot, equipment->GetAttributeAsFloat(slot.charge, 0.f));
            if (cut != icon.cut)
            {
                icon.cut = cut;
                if (icon.image)
                    icon.image->CutSide(0.f, 0.f, icon.cut, 0.f);
            }
        }
    }
    const auto flag = [&](const char *name, bool &value) {
        const bool now = equipment->GetAttributeAsDword(name, value) != 0;
        rebuild_ |= now != value;
        value = now;
    };
    flag("LanternOn", lantern_);
    flag("RushOn", rush_);
    flag("AntidoteOn", antidote_);
    flag("MusketOn", musket_);
    for (size_t i = 0; i < kTexts.size(); ++i)
    {
        const char *text = equipment->GetAttribute(kTexts[i].text);
        texts_[i].text = text ? text : "";
    }
}

void BILandEquipment::Build()
{
    rebuild_ = false;
    images_.ReleaseAllImages();
    for (size_t i = 0; i < kSlots.size(); ++i)
    {
        const Slot &slot = kSlots[i];
        Icon &icon = icons_[i];
        icon.image = nullptr;
        const bool shown = slot.shown == Shown::Always || (slot.shown == Shown::Lantern && lantern_) ||
                           (slot.shown == Shown::Rush && rush_) || (slot.shown == Shown::Antidote && antidote_) ||
                           (slot.shown == Shown::Musket && musket_);
        if (!shown || icon.texture.empty())
            continue;
        const float cx = x_ + icon.x, cy = y_ + icon.y;
        const auto round = [](float v) { return static_cast<int32_t>(std::lround(v)); };
        const RECT pos{round(cx - icon.width * 0.5f), round(cy - icon.height * 0.5f), round(cx + icon.width * 0.5f),
                       round(cy + icon.height * 0.5f)};
        // The colour's alpha is not used; a charge overlay is drawn twice as bright.
        uint32_t color = 0xFF000000 | (icon.color & 0x00FFFFFF);
        if (slot.charge)
        {
            color = 0xFF000000;
            for (const int shift : {0, 8, 16})
                color |= std::min<uint32_t>(((icon.color >> shift) & 0xFF) * 2, 0xFF) << shift;
        }
        icon.image = images_.CreateImage(BIType_square, icon.texture.c_str(), color, icon.uv, pos,
                                         ImagePrioritet_DefaultValue + static_cast<int32_t>(i));
        if (icon.image && slot.charge)
            icon.image->CutSide(0.f, 0.f, icon.cut, 0.f);
    }
}

void BILandEquipment::Draw(ATTRIBUTES *equipment)
{
    Update(equipment);
    if (rebuild_)
        Build();
    images_.Render();
    for (const Text &text : texts_)
        if (!text.text.empty())
            rs_->ExtPrint(text.font, text.color, 0, PR_ALIGN_CENTER, true, text.scale, 0, 0,
                          static_cast<int32_t>(x_) + text.x, static_cast<int32_t>(y_) + text.y, "%s",
                          text.text.c_str());
}
