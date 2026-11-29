// The preset's share of the grass (src/libs/location/src/grass_quality.hpp): every preset starts from the game's own
// quality, so a game whose scripts start at middle (Caribbean Legend) is not drawn at full.
#include "grass_quality.hpp"

#include <catch2/catch.hpp>

TEST_CASE("grass_quality")
{
    using grass_quality::Drawn;
    for (int32_t game = 0; game <= 3; ++game)
    {
        CHECK(Drawn(game, 2) == game); // Высокая draws the game's own quality
        CHECK(Drawn(game, 1) == game); // so does Средняя
        CHECK(Drawn(game, 0) >= game); // Низкая never more blades than the game's
    }
    CHECK(Drawn(0, 0) == 1); // Низкая: one step fewer
    CHECK(Drawn(1, 0) == 2);
    CHECK(Drawn(2, 0) == 2); // never past low: the game's off is its own choice
    CHECK(Drawn(3, 0) == 3);
    CHECK(Drawn(1, 7) == 1);  // out-of-range presets clamp
    CHECK(Drawn(-4, 2) == 0); // out-of-range answers of the scripts clamp
    CHECK(grass_quality::ForPreset(0).distance < grass_quality::ForPreset(1).distance);
    CHECK(grass_quality::ForPreset(1).distance < grass_quality::ForPreset(2).distance);
}
