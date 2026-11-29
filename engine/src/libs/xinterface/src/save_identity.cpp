#include "save_identity.hpp"

#include "core.h"
#include "v_data.h"

#include <spdlog/spdlog.h>

#include <set>
#include <utility>
#include <string_view>

namespace storm::save
{
namespace
{
// Reported once per function: the game has no such function, or its answer is not of the kind asked.
void Report(std::string_view function, const std::optional<VDATA *> &answer, std::string_view kind)
{
    static std::set<std::string, std::less<>> reported;
    if (reported.emplace(function).second)
        spdlog::error("save identity: the game's {} {}; records lose hero and location", function,
                      answer ? fmt::format("answered no {}", kind) : std::string("is missing"));
}

std::optional<std::string> Text(std::string_view function, const std::optional<VDATA *> &answer)
{
    const char *text = nullptr;
    if (answer && *answer && (*answer)->Get(text) && text)
        return std::string(text);
    Report(function, answer, "text");
    return std::nullopt;
}

template <typename T> std::optional<T> Number(std::string_view function)
{
    const auto answer = core.CallFunction(function, "");
    T value{};
    if (answer && *answer && (*answer)->Get(value))
        return value;
    Report(function, answer, "number");
    return std::nullopt;
}
} // namespace

std::optional<SaveIdentity> CurrentSaveIdentity()
{
    auto *index = static_cast<VDATA *>(core.GetScriptVariable("nMainCharacterIndex"));
    auto *hero = static_cast<VDATA *>(core.GetScriptVariable("pchar"));
    if (!index || !hero)
    {
        static bool reported = false;
        if (!std::exchange(reported, true))
            spdlog::error(
                "save identity: the game has no nMainCharacterIndex or pchar; records lose hero and location");
        return std::nullopt;
    }
    if (index->GetInt() < 0)
        return std::nullopt;
    const auto name =
        Text("GetFullName", core.CallFunction("GetFullName", "e", reinterpret_cast<VDATA *>(hero->GetVarPointer())));
    const auto location = Text("GetCurLocationName", core.CallFunction("GetCurLocationName", ""));
    const auto playTime = Text("GetPlayTime", core.CallFunction("GetPlayTime", ""));
    const auto now = Number<float>("GetTime");
    const auto time = now ? Text("GetStringTime", core.CallFunction("GetStringTime", "f", *now)) : std::nullopt;
    const auto day = Number<int32_t>("GetDataDay"), month = Number<int32_t>("GetDataMonth"),
               year = Number<int32_t>("GetDataYear");
    const auto date = day && month && year
                          ? Text("GetStringDate", core.CallFunction("GetStringDate", "lll", *day, *month, *year))
                          : std::nullopt;
    if (!name || name->empty() || !location || !playTime || !time || !date)
        return std::nullopt;
    return SaveIdentity{*name, *location, *playTime, *time + "  " + *date};
}

std::string DescribeSave(const std::string &gameFields)
{
    const auto identity = CurrentSaveIdentity();
    return identity ? gameFields + "@" + identity->hero + "@" + identity->location : gameFields;
}
} // namespace storm::save
