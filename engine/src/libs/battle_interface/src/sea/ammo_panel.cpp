#include "ammo_panel.h"

#include "battle_navigator.h"
#include "bi_utils.h"
#include "core.h"
#include "v_data.h"

#include <string>

namespace
{
// In the order of GetCurrentCharge's answer.
constexpr std::array<const char *, 9> kIcons{"Balls",  "Grapes", "Knippels",  "Bombs",   "powder",
                                             "Weapon", "Planks", "Sailcloth", "CannonsG"};

void ReadPair(ATTRIBUTES *a, const std::string &name, POINT &p)
{
    if (const char *value = a->GetAttribute(name.c_str()))
        sscanf(value, "%d,%d", &p.x, &p.y);
}
} // namespace

BIAmmoPanel::BIAmmoPanel(VRenderer *rs, ATTRIBUTES *ammo) : rs_(rs)
{
    for (size_t i = 0; i < kIcons.size(); ++i)
    {
        const std::string name = kIcons[i];
        Icon &icon = icons_[i];
        icon.texture = BIUtils::GetTextureFromAttr(rs_, ammo, (name + "Texture").c_str());
        ReadPair(ammo, name + "TextureGreed", icon.grid);
        icon.grid.x = std::max<int32_t>(icon.grid.x, 1);
        icon.grid.y = std::max<int32_t>(icon.grid.y, 1);
        ReadPair(ammo, name + "Pos", icon.pos);
        ReadPair(ammo, name + "PictureSize", icon.size);
    }
}

BIAmmoPanel::~BIAmmoPanel()
{
    for (Icon &icon : icons_)
        TEXTURE_RELEASE(rs_, icon.texture);
}

void BIAmmoPanel::SetPictures(VDATA &answer)
{
    for (size_t i = 0; i < icons_.size(); ++i)
    {
        int32_t picture = -1;
        answer.Get(picture, static_cast<uint32_t>(i));
        icons_[i].picture = picture;
    }
}

void BIAmmoPanel::Draw() const
{
    for (const Icon &icon : icons_)
    {
        if (icon.picture < 0 || icon.texture < 0)
            continue;
        FRECT uv;
        BATTLE_NAVIGATOR::CalculateTextureRect(uv, icon.picture, icon.grid.x, icon.grid.y);
        const float l = static_cast<float>(icon.pos.x) - icon.size.x * 0.5f;
        const float t = static_cast<float>(icon.pos.y) - icon.size.y * 0.5f;
        const float r = l + icon.size.x, b = t + icon.size.y;
        const BI_ONETEXTURE_VERTEX v[4]{{{l, t, 1.f}, 0.5f, uv.left, uv.top},
                                        {{l, b, 1.f}, 0.5f, uv.left, uv.bottom},
                                        {{r, t, 1.f}, 0.5f, uv.right, uv.top},
                                        {{r, b, 1.f}, 0.5f, uv.right, uv.bottom}};
        rs_->TextureSet(0, icon.texture);
        rs_->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, BI_ONETEX_VERTEX_FORMAT, 2, v, sizeof(BI_ONETEXTURE_VERTEX),
                             "battle_rectangle");
    }
}
