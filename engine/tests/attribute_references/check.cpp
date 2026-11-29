// An attribute that holds a script reference or a value (ATTRIBUTES::SetReference, Hold): every way of giving it text
// makes it plain, and moving the attribute keeps what it holds. The save writes what is left; a held value that
// survives a text write would be saved instead of the text.
#include "attributes.h"
#include "data.h"

#include "core_fake.hpp"

#include <catch2/catch.hpp>

#include <functional>
#include <stdexcept>
#include <vector>

TEST_CASE("text written into an attribute replaces its script reference")
{
    storm::test::Scripts scripts;
    storm::test::Codec &codec = scripts.codec;
    DATA &target = scripts.variable("target", VAR_OBJECT);
    ATTRIBUTES root(codec);

    root.SetReference(&target);
    root.SetValue(std::string_view("plain"));
    CHECK(root.GetReference() == nullptr);

    root.SetReference(&target);
    root.SetValue("plain");
    CHECK(root.GetReference() == nullptr);

    ATTRIBUTES &child = root.CreateAttribute("actor");
    const uint32_t code = child.GetThisNameCode();
    child.SetReference(&target);
    root.SetAttribute(code, "plain");
    CHECK(child.GetReference() == nullptr);
    child.SetReference(&target);
    root.SetAttribute(code, std::string_view("plain"));
    CHECK(child.GetReference() == nullptr);
    child.SetReference(&target);
    root.SetAttribute("actor", std::string_view("plain"));
    CHECK(child.GetReference() == nullptr);
}

TEST_CASE("a script reference replaces the text, and a moved attribute keeps it")
{
    storm::test::Scripts scripts;
    storm::test::Codec &codec = scripts.codec;
    DATA &target = scripts.variable("target", VAR_OBJECT);
    ATTRIBUTES attribute(codec);
    attribute.SetValue("text");
    attribute.SetReference(&target);
    CHECK(!attribute.HasValue());
    ATTRIBUTES moved(std::move(attribute));
    CHECK(moved.GetReference() == &target);
}

// Every engine-side text setter drops a held value (Caribbean Legend's `:=`), as a held reference: an engine library
// writing an attribute the scripts hold a value in must leave the text it wrote, not the old value.
TEST_CASE("text written into an attribute by any setter drops the value it holds")
{
    storm::test::Scripts scripts;
    DATA value{VAR_INTEGER};
    value.SetVCompiler(&scripts);
    value.SetInteger(5);
    ATTRIBUTES root(scripts.codec);
    ATTRIBUTES &child = root.CreateAttribute("money");
    const uint32_t code = child.GetThisNameCode();
    const std::vector<std::pair<const char *, std::function<void()>>> setters{
        {"SetValue(string_view)", [&] { child.SetValue(std::string_view("7")); }},
        {"SetValue(char *)", [&] { child.SetValue("7"); }},
        {"SetValue(nullptr)", [&] { child.SetValue(static_cast<const char *>(nullptr)); }},
        {"SetAttribute(code, char *)", [&] { root.SetAttribute(code, "7"); }},
        {"SetAttribute(code, nullptr)", [&] { root.SetAttribute(code, static_cast<const char *>(nullptr)); }},
        {"SetAttribute(code, string_view)", [&] { root.SetAttribute(code, std::string_view("7")); }},
        {"SetAttribute(name, string_view)", [&] { root.SetAttribute("money", std::string_view("7")); }},
    };
    for (const auto &[name, set] : setters)
    {
        INFO(name);
        child.Hold(value);
        REQUIRE(child.GetHeld() != nullptr);
        set();
        CHECK(child.GetHeld() == nullptr);
    }
}

TEST_CASE("an attribute moved by assignment keeps the value it holds")
{
    storm::test::Scripts scripts;
    DATA value{VAR_INTEGER};
    value.SetVCompiler(&scripts);
    value.SetInteger(5);
    ATTRIBUTES from(scripts.codec);
    from.Hold(value);
    ATTRIBUTES to(scripts.codec);
    to = std::move(from);
    REQUIRE(to.GetHeld() != nullptr);
    int64_t held = 0;
    CHECK((static_cast<DATA *>(to.GetHeld())->Get(held) && held == 5));
}

// A held value reports through the compiler as every value of the VM does: one without a compiler is refused where it
// would be held, not when it first reports through a null pointer.
TEST_CASE("an attribute refuses to hold a value without a compiler")
{
    storm::test::Scripts scripts;
    DATA value{VAR_FLOAT};
    value.SetVCompiler(&scripts);
    value.SetFloat(0.5);
    DATA bare{VAR_FLOAT};
    ATTRIBUTES attribute(scripts.codec);
    CHECK_THROWS_AS(attribute.Hold(bare), std::logic_error);
    CHECK(attribute.GetHeld() == nullptr);
    attribute.Hold(value);
    CHECK(attribute.GetHeld() != nullptr);
}
