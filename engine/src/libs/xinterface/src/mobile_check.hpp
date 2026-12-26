#pragma once
#include "shared/interface/messages.h"
#include "storm_ui/action.h"

// The touch UI sets option `action.index` of a check node (CXI_CHECKBUTTONS) and then clicks the node for the scripts:
// a window may answer the node's click (its ini "command = click,event:…"), not CheckButtonChange.
template <class Checks> bool MobileCheckApply(Checks &checks, const storm::ui::Action &action)
{
    if (!checks.m_bUse || !checks.m_bClickable || checks.m_bLockedNode || checks.m_bLockStatus ||
        action.verb != "toggle" || action.index < 0 || action.index >= static_cast<int>(checks.m_aButton.size()) ||
        checks.m_aButton[action.index]->bDisable || (action.value != "0" && action.value != "1"))
        return false;
    checks.SetCheckToButton(action.index, action.value == "1");
    checks.RaiseCommand(ACTION_MOUSECLICK);
    return true;
}
