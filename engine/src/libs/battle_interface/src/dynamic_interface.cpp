#include "dynamic_interface.h"

#include "bi_utils.h"
#include "core.h"
#include "string_compare.hpp"
#include "vma.hpp"

#include <spdlog/spdlog.h>

#include <algorithm>
#include <numeric>

CREATE_CLASS(DynamicInterfaceService)

DynamicInterfaceService *DynamicInterfaceService::instance_ = nullptr;

namespace
{
uint32_t WithOpacity(uint32_t color, uint32_t opacity)
{
    const uint32_t alpha = (color >> 24) * std::min(opacity, 255u) / 255u;
    return (color & 0x00FFFFFF) | (alpha << 24);
}
} // namespace

DynamicInterfaceService::~DynamicInterfaceService()
{
    if (instance_ == this)
        instance_ = nullptr;
    groups_.clear();
    for (const auto &[name, id] : fonts_)
        if (id >= 0)
            rs_->UnloadFont(id);
}

bool DynamicInterfaceService::Init()
{
    if (instance_)
    {
        spdlog::error("DynamicInterfaceService: a second service is created");
        return false;
    }
    rs_ = static_cast<VRenderer *>(core.GetService("renderer"));
    if (!rs_)
        throw std::runtime_error("Can`t create render service");
    const auto define = [](const char *name, auto &value) {
        const auto found = core.GetScriptIntegerDefine(name);
        if (!found)
            spdlog::error("DynamicInterfaceService: the scripts define no {}", name);
        value = static_cast<std::remove_reference_t<decltype(value)>>(found.value_or(-1));
        return found.has_value();
    };
    const bool ids = define("UI_GROUP_REGISTER", register_) & define("UI_GROUP_REFRESH", refresh_) &
                     define("UI_GROUP_REMOVE", remove_) & define("UI_GROUP_EXISTS", exists_);
    const bool hosts = define("UI_GROUP_LAND", host_bits_[0]) & define("UI_GROUP_SEA", host_bits_[1]) &
                       define("UI_GROUP_WM", host_bits_[2]) & define("UI_GROUP_LOG", host_bits_[3]);
    if (!ids || !hosts)
        return false;
    instance_ = this;
    return true;
}

uint64_t DynamicInterfaceService::ProcessMessage(MESSAGE &message)
{
    const int32_t code = message.Long();
    std::string name = message.String();
    std::ranges::transform(name, name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (code == register_)
    {
        ATTRIBUTES *root = message.AttributePointer();
        uint32_t hosts = static_cast<uint32_t>(message.Long());
        const int32_t mode = message.Long();
        if (name.empty())
        {
            spdlog::error("DynamicInterface: cannot register group with an empty name");
            return 0;
        }
        if (!root)
        {
            spdlog::error("DynamicInterface: cannot register group '{}' without an attribute root", name);
            return 0;
        }
        if (groups_.contains(name))
        {
            spdlog::error("DynamicInterface: group '{}' is already registered", name);
            return 0;
        }
        // The log host exists in every mode, so it is the one a group with no valid host is given.
        const uint32_t all = host_bits_[0] | host_bits_[1] | host_bits_[2] | host_bits_[3];
        if (hosts == 0 || (hosts & ~all) != 0 || ((hosts & host_bits_[3]) != 0 && hosts != host_bits_[3]))
        {
            spdlog::error("DynamicInterface: invalid targets {} for group '{}'; using Log", hosts, name);
            hosts = host_bits_[3];
        }
        if (mode != 0 && mode != 1)
        {
            spdlog::error("DynamicInterface: invalid update mode {} for group '{}'", mode, name);
            return 0;
        }
        Group &group = groups_[name];
        group.root = root;
        group.hosts = hosts;
        group.every_frame = mode == 1;
        group.images = std::make_unique<BIImageRender>(rs_);
        return 1;
    }
    const auto found = groups_.find(name);
    if (code == exists_)
        return found != groups_.end();
    if (code == refresh_)
    {
        if (found != groups_.end())
            found->second.refresh = true;
        return found != groups_.end();
    }
    if (code == remove_)
    {
        if (found != groups_.end())
            groups_.erase(found);
        return 1;
    }
    spdlog::error("DynamicInterfaceService: unknown message {}", code);
    return 0;
}

void DynamicInterfaceService::Draw(Host host, const char *except)
{
    if (instance_)
        instance_->DrawHost(instance_->host_bits_[static_cast<int>(host)], except);
}

void DynamicInterfaceService::DrawHost(uint32_t host, const char *except)
{
    std::vector<std::pair<int32_t, Group *>> drawn;
    for (auto &[name, group] : groups_)
        if ((group.hosts & host) != 0 && !(except && storm::iEquals(name, except)))
            drawn.emplace_back(static_cast<int32_t>(group.root->GetAttributeAsDword("layer", 0)), &group);
    std::ranges::stable_sort(drawn, {}, &std::pair<int32_t, Group *>::first);
    for (auto &[layer, group] : drawn)
    {
        if (group->root->GetAttributeAsDword("visible", 1) == 0)
            continue;
        if (group->every_frame || group->refresh)
            Build(*group);
        group->images->Render();
        for (const Text &text : group->texts)
            rs_->ExtPrint(text.font, text.color, 0, text.align, false, text.scale, 0, 0, text.x, text.y, "%s",
                          text.text.c_str());
        for (const RichText &text : group->rich_texts)
            DrawRichText(text);
    }
}

int32_t DynamicInterfaceService::Font(const std::string &name)
{
    auto found = fonts_.find(name);
    if (found == fonts_.end())
    {
        found = fonts_.emplace(name, name.empty() ? -1 : rs_->LoadFont(name.c_str())).first;
        if (found->second < 0)
            spdlog::error("DynamicInterface: no font '{}'", name);
    }
    return found->second;
}

void DynamicInterfaceService::Build(Group &group)
{
    group.refresh = false;
    group.images->ReleaseAllImages();
    group.texts.clear();
    group.rich_texts.clear();
    const auto each = [&](const char *kind, auto &&read) {
        if (ATTRIBUTES *list = group.root->GetAttributeClass(kind))
            for (uint32_t i = 0; i < list->GetAttributesNum(); ++i)
                if (ATTRIBUTES *element = list->GetAttributeClass(i))
                    read(element);
    };
    each("images", [&](ATTRIBUTES *element) { BIUtils::CreateImageElement(*group.images, element); });
    each("texts", [&](ATTRIBUTES *element) {
        Text text;
        const char *value = element->GetAttribute("text");
        text.text = value ? value : "";
        const char *font = element->GetAttribute("font");
        text.font = Font(font ? font : "");
        if (text.text.empty() || text.font < 0)
            return;
        text.scale = element->GetAttributeAsFloat("scale", 1.0f);
        text.color = element->GetAttributeAsDword("color", 0xFFFFFFFF);
        BIUtils::ReadPosFromAttr(element, "pos", text.x, text.y, 0, 0);
        text.align = BIUtils::GetAlignmentFromAttr(element, "align", PR_ALIGN_LEFT);
        group.texts.push_back(std::move(text));
    });
    each("richtexts", [&](ATTRIBUTES *element) {
        RichText text;
        BuildRichText(text, element);
        if (text.lines.empty())
            return;
        // The icons are images of the group: drawn under the text, which they share no room with.
        const float total =
            std::accumulate(text.lines.begin(), text.lines.end(), 0.0f,
                            [](float sum, const storm::xi::RichLine &line) { return sum + line.height; });
        const uint32_t opacity = element->GetAttributeAsDword("opacity", 255);
        float y = static_cast<float>(text.pos.top);
        const float height = static_cast<float>(text.pos.bottom - text.pos.top);
        y += text.valign == 1 ? (height - total) / 2 : text.valign == 2 ? height - total : 0.0f;
        for (const auto &line : text.lines)
        {
            const float left = text.align == PR_ALIGN_CENTER
                                   ? text.pos.left + (text.pos.right - text.pos.left - line.width) / 2
                               : text.align == PR_ALIGN_RIGHT ? text.pos.right - line.width
                                                              : static_cast<float>(text.pos.left);
            for (const auto &piece : line.pieces)
                if (const auto *icon = std::get_if<storm::xi::RichIcon>(&text.items[piece.item]))
                {
                    std::string texture;
                    FRECT uv;
                    if (!BIUtils::ResolvePicture(icon->group.c_str(), icon->picture.c_str(), texture, uv))
                        continue;
                    const float x = left + piece.x;
                    const float top = y + (line.height - icon->height) / 2 + icon->voffset;
                    const RECT pos{static_cast<int32_t>(x), static_cast<int32_t>(top),
                                   static_cast<int32_t>(x + icon->width), static_cast<int32_t>(top + icon->height)};
                    group.images->CreateImage(BIType_square, texture.c_str(), WithOpacity(icon->color, opacity), uv,
                                              pos, ImagePrioritet_DefaultValue + (icon->back ? -1 : 1));
                }
            y += line.height;
        }
        text.color = WithOpacity(text.color, opacity);
        group.rich_texts.push_back(std::move(text));
    });
}

void DynamicInterfaceService::BuildRichText(RichText &out, ATTRIBUTES *element)
{
    const char *value = element->GetAttribute("text");
    const char *font = element->GetAttribute("font");
    out.font = font ? font : "";
    if (!value || !*value || Font(out.font) < 0)
        return;
    out.items = storm::xi::ParseRichText(value, [this](std::string_view tag) {
        if (reported_.emplace(tag).second)
            spdlog::warn("richtext: unknown tag [{}]", tag);
    });
    out.scale = element->GetAttributeAsFloat("scale", 1.0f);
    out.color = element->GetAttributeAsDword("color", 0xFFFFFFFF);
    BIUtils::ReadRectFromAttr(element, "pos", out.pos, out.pos);
    out.align = BIUtils::GetAlignmentFromAttr(element, "align", PR_ALIGN_LEFT);
    const char *valign = element->GetAttribute("valign");
    out.valign = valign && storm::iEquals(valign, "center") ? 1 : valign && storm::iEquals(valign, "bottom") ? 2 : 0;
    const auto scale = [&](const storm::xi::RichStyle &style) { return style.scale.value_or(out.scale); };
    const auto font_of = [&](const storm::xi::RichStyle &style) {
        const int32_t id = style.font.empty() ? -1 : Font(style.font);
        return id >= 0 ? id : Font(out.font);
    };
    const storm::xi::RichMeasure measure{
        [&](std::string_view text, const storm::xi::RichStyle &style) {
            return static_cast<float>(rs_->StringWidth(text, font_of(style), scale(style)));
        },
        [&](const storm::xi::RichStyle &style) { return rs_->CharHeight(font_of(style)) * scale(style); }};
    const float step = element->GetAttributeAsFloat("lineStep", 0.0f);
    const float width = static_cast<float>(out.pos.right - out.pos.left);
    out.lines = storm::xi::LayoutRichText(out.items, width > 0 ? width : 1e9f, measure,
                                          step > 0 ? step : rs_->CharHeight(Font(out.font)) * out.scale,
                                          element->GetAttributeAsDword("adaptive", 0) != 0);
}

void DynamicInterfaceService::DrawRichText(const RichText &text) const
{
    const float total = std::accumulate(text.lines.begin(), text.lines.end(), 0.0f,
                                        [](float sum, const storm::xi::RichLine &line) { return sum + line.height; });
    const float height = static_cast<float>(text.pos.bottom - text.pos.top);
    float y = static_cast<float>(text.pos.top);
    y += text.valign == 1 ? (height - total) / 2 : text.valign == 2 ? height - total : 0.0f;
    const uint32_t alpha = text.color >> 24;
    for (const auto &line : text.lines)
    {
        const float left = text.align == PR_ALIGN_CENTER
                               ? text.pos.left + (text.pos.right - text.pos.left - line.width) / 2
                           : text.align == PR_ALIGN_RIGHT ? text.pos.right - line.width
                                                          : static_cast<float>(text.pos.left);
        for (const auto &piece : line.pieces)
        {
            const auto *run = std::get_if<storm::xi::RichText>(&text.items[piece.item]);
            if (!run)
                continue;
            const auto it = fonts_.find(run->style.font.empty() ? text.font : run->style.font);
            const int32_t font = it != fonts_.end() && it->second >= 0 ? it->second : fonts_.at(text.font);
            const float scale = run->style.scale.value_or(text.scale);
            const float glyphs = rs_->CharHeight(font) * scale;
            const uint32_t color =
                WithOpacity(run->style.color_set ? run->style.color : text.color | 0xFF000000, alpha);
            rs_->ExtPrint(font, color, 0, PR_ALIGN_LEFT, false, scale, 0, 0, static_cast<int32_t>(left + piece.x),
                          static_cast<int32_t>(y + line.height - glyphs + run->style.voffset), "%s",
                          piece.text.c_str());
        }
        y += line.height;
    }
}
