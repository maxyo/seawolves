#include "dynamic_interface.h"

#include "bi_utils.h"
#include "core.h"
#include "string_compare.hpp"
#include "vma.hpp"

#include <spdlog/spdlog.h>

#include <algorithm>

CREATE_CLASS(DynamicInterfaceService)

DynamicInterfaceService *DynamicInterfaceService::instance_ = nullptr;

DynamicInterfaceService::~DynamicInterfaceService()
{
    if (instance_ == this)
        instance_ = nullptr;
    groups_.clear();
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
    fonts_ = std::make_unique<BIFonts>(rs_);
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
        for (const BIRichText &text : group->rich_texts)
            text.Draw(*rs_, *fonts_);
    }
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
        text.font = fonts_->Get(font ? font : "");
        if (text.text.empty() || text.font < 0)
            return;
        text.scale = element->GetAttributeAsFloat("scale", 1.0f);
        text.color = element->GetAttributeAsDword("color", 0xFFFFFFFF);
        BIUtils::ReadPosFromAttr(element, "pos", text.x, text.y, 0, 0);
        text.align = BIUtils::GetAlignmentFromAttr(element, "align", PR_ALIGN_LEFT);
        group.texts.push_back(std::move(text));
    });
    each("richtexts", [&](ATTRIBUTES *element) {
        BIRichText text;
        if (!text.Build(*rs_, *fonts_, element, element->GetAttribute("text")))
            return;
        text.AddIcons(*group.images);
        group.rich_texts.push_back(std::move(text));
    });
}
