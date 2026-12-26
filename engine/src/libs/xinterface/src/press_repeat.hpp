#pragma once

#include "shared/interface/messages.h"

namespace storm::xi
{
// A click or a key that is held acts on a node again and again. A node with `bOncePerPress` changes once for each
// press, however long it lasts; the keys that only lead past it go on as they are held.
inline bool PressActs(bool oncePerPress, int action, bool firstPress)
{
    return firstPress || !oncePerPress || action == ACTION_UPSTEP || action == ACTION_DOWNSTEP;
}
} // namespace storm::xi
