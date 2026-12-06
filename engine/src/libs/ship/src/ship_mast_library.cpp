// Ship_ApplyMastDamage(character, ship model, mast number) of Caribbean Legend's scripts: marks the mast broken in the
// character's Ship.Masts, the attributes a ship reads as it realizes; the ship then brings the mast down with the
// topmasts above it and marks those (SHIP::MastFall). Number 0 adds no damage: the topmast marks of the masts already
// broken are completed by the ship itself, so nothing is left to do.

#include "ship_mast_library.hpp"
#include "ship.h"

#include "core.h"
#include "s_import_func.h"
#include "v_s_stack.h"

#include <fmt/format.h>
#include <spdlog/spdlog.h>

CREATE_SCRIPTLIBRIARY(ScriptShipMastLibrary)

namespace
{
uint32_t ApplyMastDamage(VS_STACK *stack)
{
    int32_t mast = 0;
    static_cast<VDATA *>(stack->Pop())->Get(mast);
    stack->Pop(); // the ship model: the ship finds the topmasts of the mast in its own model
    auto *character = (VDATA *)static_cast<VDATA *>(stack->Pop())->GetReference();
    ATTRIBUTES *attributes = character ? character->GetAClass() : nullptr;
    if (attributes == nullptr || mast < 0)
    {
        spdlog::error("Ship_ApplyMastDamage: needs a character and a mast number from 0");
        static_cast<VDATA *>(stack->Push())->Set(int32_t{0});
        return IFUNCRESULT_OK;
    }
    if (mast > 0)
    {
        ATTRIBUTES *masts = attributes->FindAClass(attributes, "Ship.Masts");
        if (masts == nullptr)
            masts = attributes->CreateSubAClass(attributes, "Ship.Masts");
        masts->SetAttributeUseFloat(fmt::format("{}{}", MAST_IDENTIFY, mast).c_str(), 1.0f);
    }
    static_cast<VDATA *>(stack->Push())->Set(int32_t{1});
    return IFUNCRESULT_OK;
}
} // namespace

bool ScriptShipMastLibrary::Init()
{
    IFUNCINFO info;
    info.pFuncName = "Ship_ApplyMastDamage";
    info.nArguments = 3;
    info.pReturnValueName = "int";
    info.pFuncAddress = ApplyMastDamage;
    core.SetScriptFunction(&info);
    return true;
}
