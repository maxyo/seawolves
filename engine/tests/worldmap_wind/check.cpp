// The world map's wind field (wdm_objects_wind.h): the wind a game sets around a point, and the field kept in a save
// (WindData), which is untrusted on the way back in.
#include "wdm_objects_wind.h"

#include <catch2/catch.hpp>

#include <memory>

namespace
{
std::unique_ptr<WindField> Field()
{
    auto field = std::make_unique<WindField>();
    field->Init(0.0f, 0.0f, 1000.0f, 1000.0f);
    return field;
}

std::pair<float, float> Wind(const WindField &field, float x, float z)
{
    std::pair<float, float> w;
    field.GetWind(x, z, w.first, w.second);
    return w;
}
} // namespace

TEST_CASE("a set wind holds at its point and leaves the far field alone")
{
    auto field = Field();
    auto other = std::make_unique<WindField>(*field);
    field->SetWind(500.0f, 500.0f, 1.08f, -0.54f, 50.0f, true);
    other->SetWind(900.0f, 900.0f, 1.08f, -0.54f, 50.0f, true); // the same moment, elsewhere
    const auto here = Wind(*field, 500.0f, 500.0f);
    CHECK(here.first == Approx(1.0f));
    CHECK(here.second == Approx(-0.5f));
    CHECK(Wind(*field, 30.0f, 30.0f) == Wind(*other, 30.0f, 30.0f));
    CHECK(Wind(*field, 900.0f, 900.0f) != Wind(*other, 900.0f, 900.0f));
}

TEST_CASE("a saved field comes back as it was")
{
    auto field = Field();
    field->SetWind(300.0f, 700.0f, 0.5f, 0.5f, 100.0f, true);
    const std::string text = field->Save();
    auto loaded = std::make_unique<WindField>();
    REQUIRE(loaded->Load(text));
    for (float x : {10.0f, 300.0f, 650.0f})
        for (float z : {20.0f, 700.0f, 990.0f})
            CHECK(Wind(*loaded, x, z) == Wind(*field, x, z));
}

TEST_CASE("text that is not a consistent field is refused and leaves the field untouched")
{
    auto field = Field();
    const std::string good = field->Save();
    auto target = Field();
    target->SetWind(500.0f, 500.0f, 1.08f, 0.0f, 50.0f, true);
    const auto before = Wind(*target, 500.0f, 500.0f);

    std::string nan = good;
    nan.replace(4, 8, "0000c07f"); // the first cell's x: a NaN
    std::string versionless = good.substr(4);
    std::string shortened = good.substr(0, good.size() - 2);
    std::string upper = good;
    upper[4] = 'A';
    for (const std::string &text : {nan, versionless, shortened, upper, std::string("v03_")})
    {
        CHECK_FALSE(target->Load(text));
        CHECK(Wind(*target, 500.0f, 500.0f) == before);
    }
}
