// Caribbean Legend's portraits of painted ships: the engine renders a painted ship into a portrait and keeps it under
// the ship's portrait id. This engine has no such rendering: no portrait is ever stored, so the game shows the ship
// type's own portrait; asking for one is said once.

#include "ship_portraits.hpp"

#include "core.h"
#include "hex.hpp"
#include "s_import_func.h"
#include "v_s_stack.h"

#include <spdlog/spdlog.h>

#include <random>
#include <string>
#include <utility>

namespace
{
uint32_t PushString(VS_STACK *stack, const std::string &value)
{
    static_cast<VDATA *>(stack->Push())->Set(value);
    return IFUNCRESULT_OK;
}

uint32_t PushFalse(VS_STACK *stack)
{
    static_cast<VDATA *>(stack->Push())->Set(int32_t{0});
    return IFUNCRESULT_OK;
}

// NewShipPortraitId(): a new id for a ship's portrait, unique across sessions and saves.
uint32_t NewShipPortraitId(VS_STACK *stack)
{
    static std::mt19937_64 generator{std::random_device{}()};
    std::string bytes(16, '\0');
    for (size_t i = 0; i < bytes.size(); i += 8)
    {
        const uint64_t word = generator();
        for (size_t k = 0; k < 8; ++k)
            bytes[i + k] = static_cast<char>(word >> (8 * k));
    }
    return PushString(stack, storm::ToHex(bytes));
}

// GetStoredShipPortrait(ship, battle): the stored portrait's texture; none here.
uint32_t GetStoredShipPortrait(VS_STACK *stack)
{
    stack->Pop();
    stack->Pop();
    return PushString(stack, {});
}

uint32_t RequestShipPortrait(VS_STACK *stack)
{
    stack->Pop();
    static bool said = false;
    if (!std::exchange(said, true))
        spdlog::error("not implemented: RequestShipPortrait; painted ships keep their type's portrait");
    return PushFalse(stack);
}

// GetShipPortraitFrame(&bounds): the frame of the portrait being rendered; never one here.
uint32_t GetShipPortraitFrame(VS_STACK *stack)
{
    stack->Pop();
    return PushFalse(stack);
}
} // namespace

void RegisterShipPortraits()
{
    struct Native
    {
        const char *name;
        int32_t arguments;
        const char *returns;
        uint32_t (*function)(VS_STACK *);
    };
    constexpr Native kNatives[] = {
        {"NewShipPortraitId", 0, "string", NewShipPortraitId},
        {"GetStoredShipPortrait", 2, "string", GetStoredShipPortrait},
        {"RequestShipPortrait", 1, "int", RequestShipPortrait},
        {"GetShipPortraitFrame", 1, "int", GetShipPortraitFrame},
    };
    for (const Native &native : kNatives)
    {
        IFUNCINFO info;
        info.pFuncName = native.name;
        info.nArguments = native.arguments;
        info.pReturnValueName = native.returns;
        info.pFuncAddress = native.function;
        core.SetScriptFunction(&info);
    }
}
