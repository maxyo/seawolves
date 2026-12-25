// The texts of a model (scene_data::TextLocator) and the paint a hull gives its loose parts.
#include "geom.h"
#include "string_compare.hpp"

#include <spdlog/spdlog.h>

#include <algorithm>
#include <cstring>

void GEOM::MakeTextSlots(std::map<std::string, storm::scene_data::TextLocator> &&locators)
{
    for (auto &[name, locator] : locators)
    {
        const auto found = std::find_if(label, label + rhead.nlabels, [&](const LABEL &l) {
            return l.group_name && l.name && std::strcmp(l.group_name, "text") == 0 && name == l.name;
        });
        if (found == label + rhead.nlabels)
        {
            spdlog::error("model texts: {} describes the text '{}' and has no such locator in the group 'text'",
                          material_file_, name);
            continue;
        }
        static bool reported = false;
        if (locator.parallax && !std::exchange(reported, true))
            spdlog::warn("model texts: the parallax (pom) of the letters is not drawn (first in {})", material_file_);
        texts_.push_back({.name = name, .locator = std::move(locator), .place = found->m});
    }
}

bool GEOM::SetText(const std::string &locator, const std::string &text)
{
    bool taken = false;
    for (TextSlot &slot : texts_)
        if (slot.name == locator)
        {
            slot.explicit_text = true;
            ChangeText(slot, text);
            taken = true;
        }
    return taken;
}

bool GEOM::SetTextFrom(const std::string &source, const std::string &value)
{
    bool taken = false;
    for (TextSlot &slot : texts_)
        if (slot.locator.source == source && !slot.explicit_text)
        {
            ChangeText(slot, value);
            taken = true;
        }
    return taken;
}

void GEOM::ChangeText(TextSlot &slot, const std::string &text)
{
    if (slot.text == text)
        return;
    slot.text = text;
    ReleaseText(slot);
}

void GEOM::ReleaseText(TextSlot &slot) const
{
    for (ID *texture : {&slot.colour, &slot.normal})
        if (*texture >= 0)
            srv.ReleaseTexture(std::exchange(*texture, -1));
    if (slot.vertices >= 0)
        srv.ReleaseVertexBuffer(std::exchange(slot.vertices, -1));
    slot.made = false;
}

void GEOM::ReleaseTexts()
{
    for (TextSlot &slot : texts_)
        ReleaseText(slot);
    if (text_indices_ >= 0)
        srv.ReleaseIndexBuffer(std::exchange(text_indices_, -1));
}

std::vector<GEOS::TEXT> GEOM::GetTexts() const
{
    std::vector<TEXT> texts;
    for (const TextSlot &slot : texts_)
        texts.push_back({slot.name, slot.text, slot.explicit_text});
    return texts;
}

void GEOM::SetTexts(const std::vector<TEXT> &texts)
{
    for (const TEXT &text : texts)
        for (TextSlot &slot : texts_)
            if (slot.name == text.locator)
            {
                slot.explicit_text = text.is_explicit;
                ChangeText(slot, text.text);
            }
}

void GEOM::SetDecor(const storm::scene_data::HullDecor &decor)
{
    for (TextSlot &slot : texts_)
        if (const auto color = decor.text_colors.find(slot.name); color != decor.text_colors.end())
        {
            slot.locator.color = color->second;
            ReleaseText(slot);
        }
    if (!decor.color)
        return;
    if (decor_paint_atlas_.empty())
    {
        spdlog::error("model paint: a hull's paint colours {}, whose material file names no decor_paint_atlas",
                      material_file_);
        return;
    }
    const ID painted = srv.CreatePaintedDecor(decor_paint_atlas_, *decor.color, material_file_.c_str());
    if (painted < 0)
        return; // logged: the part keeps its own colours
    surface_textures_.push_back(painted);
    for (SURFACE &surface : surface_)
        surface.albedo = painted;
}

// The quad in the model's space, its text read from the locator's +z side.
void GEOM::MakeTextQuad(TextSlot &slot) const
{
    const storm::scene_data::TextLocator &text = slot.locator;
    const auto place = [&](float x, float y, float z, float w) {
        const float (*m)[4] = slot.place;
        return VERTEX{x * m[0][0] + y * m[1][0] + z * m[2][0] + w * m[3][0],
                      x * m[0][1] + y * m[1][1] + z * m[2][1] + w * m[3][1],
                      x * m[0][2] + y * m[1][2] + z * m[2][2] + w * m[3][2]};
    };
    const VERTEX normal = place(0.0f, 0.0f, 1.0f, 0.0f);
    const auto corner = [&](float u, float v) {
        return VERTEX0{place((0.5f - u) * text.width, (0.5f - v) * text.height, text.offset, 1.0f), normal,
                       int32_t(0xFFFFFFFF), u, v};
    };
    const VERTEX0 vertices[] = {corner(0.0f, 0.0f), corner(1.0f, 0.0f), corner(1.0f, 1.0f), corner(0.0f, 1.0f)};
    slot.vertices = srv.CreateVertexBuffer(0, sizeof(vertices));
    if (void *data = srv.LockVertexBuffer(slot.vertices))
    {
        std::memcpy(data, vertices, sizeof(vertices));
        srv.UnlockVertexBuffer(slot.vertices);
    }
    if (text_indices_ >= 0)
        return;
    constexpr uint16_t kIndices[] = {0, 1, 2, 0, 2, 3};
    text_indices_ = srv.CreateIndexBuffer(sizeof(kIndices), false);
    if (void *data = srv.LockIndexBuffer(text_indices_))
    {
        std::memcpy(data, kIndices, sizeof(kIndices));
        srv.UnlockIndexBuffer(text_indices_);
    }
}

void GEOM::DrawTexts() const
{
    for (TextSlot &slot : texts_)
    {
        if (slot.text.empty())
            continue;
        const glm::vec3 to_eye = srv.EyeInModel() - glm::vec3(slot.place[3][0], slot.place[3][1], slot.place[3][2]);
        const glm::vec3 facing(slot.place[2][0], slot.place[2][1], slot.place[2][2]);
        if (glm::dot(to_eye, facing) <= 0.0f || glm::length(to_eye) > slot.locator.max_distance)
            continue;
        if (!slot.made)
        {
            if (!srv.MakeText(slot.locator, slot.text, material_file_.c_str(), slot.colour, slot.normal))
                continue; // another text was made this frame: this one comes in the next
            slot.made = true;
            if (slot.colour >= 0)
                MakeTextQuad(slot);
        }
        if (slot.colour < 0 || slot.vertices < 0 || text_indices_ < 0)
            continue; // could not be made (logged)
        MATERIAL material{};
        material.diffuse = 1.0f;
        material.texture_type[0] = TEXTURE_BASE;
        material.texture[0] = slot.colour;
        SURFACE surface;
        surface.normal = slot.normal;
        surface.roughness = slot.locator.roughness;
        surface.metallic = slot.locator.metallic;
        surface.blended = true;
        srv.SetIndexBuffer(text_indices_);
        srv.SetVertexBuffer(sizeof(VERTEX0), slot.vertices);
        srv.SetMaterial(material);
        srv.SetSurface(&surface);
        srv.DrawIndexedPrimitive(0, 4, sizeof(VERTEX0), 0, 2);
        srv.SetSurface(nullptr);
    }
}
