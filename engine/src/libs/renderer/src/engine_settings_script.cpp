// The script library of engine.ini's settings that are not graphics options, listed for a settings screen in the shape
// of Graphics_ListOptions (README.md, "Graphics options"): the window's size, the game in the background and
// «Частота пиратов на карте». The desktop only: on Android the app's settings screen decides them.
#ifndef __ANDROID__
#include "script_graphics.hpp"

#include "core.h"
#include "s_import_func.h"
#include "script_libriary.h"
#include "v_s_stack.h"
#include "vma.hpp"

#include <platform/pirate_frequency.hpp>

#include <fmt/format.h>
#include <spdlog/spdlog.h>

#include <algorithm>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace storm::render
{
namespace
{
constexpr int kToggle[] = {0, 1};

struct Setting
{
    const char *name;
    std::span<const int> values;
    int fallback; // the one engine.ini's reader takes without the key
    bool start;   // read once, when the game starts
};
constexpr Setting kSettings[] = {
    {"run_in_background", kToggle, 0, true},
    {"sound_in_background", kToggle, 1, true},
    {"pirate_frequency", storm::game::kPirateFrequencies, storm::game::kPirateFrequencyDefault, false},
};
constexpr char kScreenSize[] = "screen_size"; // engine.ini screen_x and screen_y, as "1920x1080"

std::string SizeText(std::pair<int, int> size)
{
    return fmt::format("{}x{}", size.first, size.second);
}

// The display's sizes, and the kept one when it is none of them.
std::vector<std::pair<int, int>> ScreenSizes(std::pair<int, int> kept)
{
    auto sizes = ScriptDisplaySizes(core.GetWindow()->DisplayModes());
    if (std::ranges::find(sizes, kept) == sizes.end())
        sizes.insert(std::ranges::upper_bound(sizes, kept), kept);
    return sizes;
}

std::pair<int, int> KeptSize(INIFILE &ini)
{
    return {ini.GetInt(nullptr, "screen_x", 1024), ini.GetInt(nullptr, "screen_y", 768)};
}

ATTRIBUTES &AddRow(ATTRIBUTES &list, const char *name, const char *kind, const std::string &kept, bool start,
                   const std::vector<std::string> &choices)
{
    ATTRIBUTES &row = list.CreateAttribute(name);
    row.SetAttribute("kind", std::string_view(kind));
    row.SetAttribute("kept", kept);
    row.SetAttribute("start", std::string_view(start ? "1" : "0"));
    row.SetAttribute("engine_ini", std::string_view("1"));
    ATTRIBUTES &values = row.CreateAttribute("choices");
    for (size_t i = 0; i < choices.size(); ++i)
        values.SetAttribute(("v" + std::to_string(i)).c_str(), choices[i]);
    return row;
}

// EngineIni_ListSettings(&object): adds <setting>: engine_ini ("1"), kind ("toggle" or "choice"), kept, default (not
// the screen size), start (1: taken at the next start; else what is kept runs) and its values, choices.v0, v1, ...
uint32_t ListSettings(VS_STACK *stack)
{
    auto *reference = (VDATA *)static_cast<VDATA *>(stack->Pop())->GetReference();
    ATTRIBUTES *list = reference ? reference->GetAClass() : nullptr;
    const auto ini = fio->OpenIniFile(core.EngineIniFileName());
    if (!list || !ini)
    {
        spdlog::error("EngineIni_ListSettings: {}", list ? "cannot open engine.ini" : "the argument is not an object");
        return IFUNCRESULT_FAILED;
    }
    std::vector<std::string> choices;
    const auto size = KeptSize(*ini);
    for (const auto &each : ScreenSizes(size))
        choices.push_back(SizeText(each));
    AddRow(*list, kScreenSize, "choice", SizeText(size), true, choices);
    for (const Setting &setting : kSettings)
    {
        choices.clear();
        for (const int value : setting.values)
            choices.push_back(std::to_string(value));
        AddRow(*list, setting.name, setting.values.data() == kToggle ? "toggle" : "choice",
               std::to_string(ini->GetInt(nullptr, setting.name, setting.fallback)), setting.start, choices)
            .SetAttribute("default", std::to_string(setting.fallback));
    }
    return IFUNCRESULT_OK;
}

bool KeepSetting(INIFILE &ini, std::string_view name, const std::string &value)
{
    if (name == kScreenSize)
    {
        for (const auto &size : ScreenSizes(KeptSize(ini)))
            if (value == SizeText(size))
            {
                ini.WriteLong(nullptr, "screen_x", size.first);
                ini.WriteLong(nullptr, "screen_y", size.second);
                return true;
            }
        return false;
    }
    const auto setting = std::ranges::find_if(kSettings, [&](const Setting &each) { return name == each.name; });
    if (setting == std::end(kSettings))
        return false;
    const auto known = std::ranges::find_if(setting->values, [&](int each) { return value == std::to_string(each); });
    if (known == setting->values.end())
        return false;
    ini.WriteLong(nullptr, setting->name, *known);
    return true;
}

// EngineIni_SetSetting(name, value): 1 kept, 0 refused (logged as an error).
uint32_t SetSetting(VS_STACK *stack)
{
    const char *value = nullptr, *name = nullptr;
    static_cast<VDATA *>(stack->Pop())->Get(value);
    static_cast<VDATA *>(stack->Pop())->Get(name);
    const auto ini = fio->OpenIniFile(core.EngineIniFileName());
    const bool kept = ini && name && value && KeepSetting(*ini, name, value);
    if (kept)
        spdlog::info("engine.ini: {} = {}", name, value);
    else
        spdlog::error("EngineIni_SetSetting: '{}' = '{}' is not kept: {}", name ? name : "", value ? value : "",
                      ini ? "no such setting or value" : "cannot open engine.ini");
    static_cast<VDATA *>(stack->Push())->Set(int32_t{kept});
    return IFUNCRESULT_OK;
}

class EngineIniScriptLib : public SCRIPT_LIBRIARY
{
  public:
    bool Init() override
    {
        IFUNCINFO info;
        info.pFuncName = "EngineIni_ListSettings";
        info.nArguments = 1;
        info.pReturnValueName = nullptr;
        info.pFuncAddress = ListSettings;
        core.SetScriptFunction(&info);
        info.pFuncName = "EngineIni_SetSetting";
        info.nArguments = 2;
        info.pReturnValueName = "int";
        info.pFuncAddress = SetSetting;
        core.SetScriptFunction(&info);
        return true;
    }
};
} // namespace

CREATE_SCRIPTLIBRIARY(EngineIniScriptLib)
} // namespace storm::render
#endif
