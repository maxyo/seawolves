// The quick action's button (RunQuickAction): it presses the control the running scripts name for the action, and
// BI_FastCommand when they name that one or have no such table.
#include "core_fake.hpp"
#include "quick_action_control.hpp"

#include <catch2/catch.hpp>

static storm::test::FakeCore fake;
Core &core = fake;

using Events = std::vector<std::string>;

// The events one tap on `action` raises, when the scripts' table answers `control` (none: they have no table).
static Events tap(const char *action, std::optional<std::string> control)
{
    static DATA &answer = fake.scripts.variable("answer", VAR_STRING);
    Events events;
    fake.callFunction = [&](std::string_view name, MESSAGE &arguments) -> std::optional<VDATA *> {
        REQUIRE(name == "FindControlFromActionName");
        if (!control)
            return std::nullopt;
        arguments.Move2Start();
        REQUIRE(arguments.String() == action);
        answer.Set(*control);
        return &answer;
    };
    fake.messageEvent = [&](std::string_view name, MESSAGE &arguments) -> VDATA * {
        arguments.Move2Start();
        events.push_back(std::string(name) + ":" + arguments.String());
        return nullptr;
    };
    RunQuickAction(action);
    return events;
}

TEST_CASE("quick_action_control")
{
    CHECK(tap("DeadBox", "BOAL_DeadSearch") == Events{"Control Activation:BOAL_DeadSearch"});
    CHECK(tap("BoardingReload", "ChrAction") == Events{"Control Activation:ChrAction"});
    CHECK(tap("OpenBox", "BIFastCommand") == Events{"BI_FastCommand:OpenBox"});
    CHECK(tap("DeadBox", std::nullopt) == Events{"BI_FastCommand:DeadBox"});
    CHECK(tap("OpenBox", "") == Events{}); // said in the log, and nothing else is guessed
}
