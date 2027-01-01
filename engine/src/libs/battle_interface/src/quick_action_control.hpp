#pragma once
#include "core.h"
#include "string_compare.hpp"
#include "v_data.h"

#include <spdlog/spdlog.h>

// The control that runs the selected quick action by default: the scripts' BI_FastCommand takes the action's name.
inline constexpr const char *kFastCommandControl = "BIFastCommand";

// Runs the quick action the scripts offer. Scripts whose FindControlFromActionName names another control for it (a
// body to search, the way on after a boarding fight) leave it out of BI_FastCommand and act on that control, the one
// their hint shows; scripts without the function do everything in BI_FastCommand.
inline void RunQuickAction(const char *action)
{
    const char *control = kFastCommandControl;
    if (const auto answer = core.CallFunction("FindControlFromActionName", "s", action))
        if (!*answer || !(*answer)->Get(control) || !control || !*control)
        {
            spdlog::error("the scripts' FindControlFromActionName names no control for the quick action '{}'", action);
            return;
        }
    if (storm::iEquals(control, kFastCommandControl))
        core.Event("BI_FastCommand", "s", action);
    else
        core.Event("Control Activation", "s", control);
}
