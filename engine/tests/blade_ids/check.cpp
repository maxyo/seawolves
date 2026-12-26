// A character's blade in recycled memory. The ids it holds are entities it owns and erases: one it was never given has
// to be none, not whatever the memory held before, which can be the id of an entity that lives (the location, its
// lights).
#include "blade.h"
#include "core_fake.hpp"
#include "shared/messages.h"

#include <catch2/catch.hpp>

#include <algorithm>
#include <cstddef>
#include <new>
#include <vector>

namespace
{
storm::test::FakeCore game;
} // namespace

Core &core = game;

TEST_CASE("a blade erases no entity it was not given")
{
    constexpr entid_t stranger = 0xdfb00000038;
    alignas(BLADE) static std::byte memory[sizeof(BLADE)];
    std::fill_n(reinterpret_cast<entid_t *>(memory), sizeof(memory) / sizeof(entid_t), stranger);
    std::vector<entid_t> erased;
    game.erase = [&](entid_t id) { erased.push_back(id); };

    auto *blade = new (memory) BLADE;
    SECTION("when it goes")
    {
        blade->~BLADE();
    }
    SECTION("when the character takes its first pistol in hand")
    {
        // No model's name: the old pistol is erased and none is loaded.
        MESSAGE message;
        message.Reset("lis", MSG_BLADE_GUNSET, entid_t{1}, "");
        blade->ProcessMessage(message);
        blade->~BLADE();
    }
    CHECK(std::ranges::count(erased, stranger) == 0);
}
