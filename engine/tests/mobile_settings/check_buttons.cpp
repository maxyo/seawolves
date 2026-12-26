// The touch UI's toggle of a check node (mobile_check.hpp): the option is set, then the node is clicked for the
// scripts (the rest window writes its date in the answer to that click); a toggle not taken clicks nothing.
#include "mobile_check.hpp"

#include <catch2/catch.hpp>

#include <vector>

namespace
{
struct Option
{
    bool bDisable = false, bChoose = false;
};

// The members of CXI_CHECKBUTTONS that MobileCheckApply reads and calls.
struct Checks
{
    bool m_bUse = true, m_bClickable = true, m_bLockedNode = false, m_bLockStatus = false;
    Option night{.bChoose = true}, hours, days{.bDisable = true};
    std::vector<Option *> m_aButton{&night, &hours, &days};
    int clicks = 0;
    bool hoursAtClick = false; // what the scripts' handler finds chosen

    void SetCheckToButton(int option, bool on)
    {
        for (auto *other : m_aButton)
            other->bChoose = false;
        m_aButton[option]->bChoose = on;
    }
    void RaiseCommand(int code)
    {
        CHECK(code == ACTION_MOUSECLICK);
        ++clicks;
        hoursAtClick = hours.bChoose;
    }
};

storm::ui::Action Toggle(int option, const char *value)
{
    storm::ui::Action action;
    action.verb = "toggle";
    action.index = option;
    action.value = value;
    return action;
}
} // namespace

TEST_CASE("a toggle clicks the node once its option is set")
{
    Checks checks;
    REQUIRE(MobileCheckApply(checks, Toggle(1, "1")));
    CHECK(checks.hours.bChoose);
    CHECK(checks.clicks == 1);
    CHECK(checks.hoursAtClick);
}

TEST_CASE("a toggle not taken neither sets nor clicks")
{
    Checks checks;
    for (const auto &action : {Toggle(2, "1"), Toggle(3, "1"), Toggle(-1, "1"), Toggle(1, ""), Toggle(1, "2")})
        CHECK_FALSE(MobileCheckApply(checks, action));
    for (bool Checks::*flag : {&Checks::m_bLockedNode, &Checks::m_bLockStatus})
    {
        checks.*flag = true;
        CHECK_FALSE(MobileCheckApply(checks, Toggle(1, "1")));
        checks.*flag = false;
    }
    CHECK(checks.night.bChoose);
    CHECK(checks.clicks == 0);
}
