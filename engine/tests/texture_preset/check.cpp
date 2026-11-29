// A prefab variant read from an invented material file (scene_data) and laid on an object's surface (geometry).
#include "texture_preset.hpp"

#include <catch2/catch.hpp>

#include <map>

namespace
{
constexpr const char *kSidecar = R"({
    "models": {"wall": {"rma_texture": "Resource\\Textures\\Walls\\wall_rma.dds"}},
    "texture_presets": [
        {"id": "default"},
        {"id": "harbour", "models": {"wall": {"albedo_texture": "Walls\\harbour.tga", "ao_texture": null,
                                              "uv_region": {"from": [0, 0, 1, 1], "to": [0.5, 0, 1, 0.5]}}}},
        {"id": "hill", "models": {"wall": {"ao_texture": "Walls\\hill_ao.dds"}}}
    ]})";

struct Textures
{
    std::map<std::string, GEOS::ID> made;
    GEOS::ID operator()(const std::string &path, bool)
    {
        return made.try_emplace(path, static_cast<GEOS::ID>(made.size() + 10)).first->second;
    }
};
} // namespace

TEST_CASE("a preset replaces an object's colour texture and takes its second texture away")
{
    storm::scene_data::Report report;
    const auto sidecar = storm::scene_data::ParseModelSidecar(kSidecar, report);
    CHECK(report.errors.empty());
    CHECK(report.unknown_keys.empty());
    REQUIRE(sidecar.texture_presets.size() == 3);
    CHECK(sidecar.texture_presets.at("default").empty());

    Textures textures;
    GEOS::SURFACE surface;
    surface.rma = 3;
    surface.occlusion_uv1 = true;
    REQUIRE(storm::geometry::ApplyTexturePreset(sidecar.texture_presets.at("harbour").at("wall"), surface,
                                                std::ref(textures)));
    CHECK(surface.albedo == textures.made.at("Walls\\harbour.tga"));
    CHECK(surface.albedo_uv == std::array<float, 4>{0.5f, 0.5f, 0.5f, 0.0f});
    CHECK(surface.rma == 3);
    CHECK_FALSE(surface.occlusion_uv1);
    CHECK(surface.occlusion == -1);

    GEOS::SURFACE other;
    other.occlusion_uv1 = true;
    REQUIRE(
        storm::geometry::ApplyTexturePreset(sidecar.texture_presets.at("hill").at("wall"), other, std::ref(textures)));
    CHECK(other.occlusion == textures.made.at("Walls\\hill_ao.dds"));
    CHECK(other.albedo == -1);
    GEOS::SURFACE bare; // no second texture to replace
    CHECK_FALSE(
        storm::geometry::ApplyTexturePreset(sidecar.texture_presets.at("hill").at("wall"), bare, std::ref(textures)));
    CHECK(bare.occlusion == -1);
}

TEST_CASE("a preset list that names a preset twice or none is refused loudly")
{
    storm::scene_data::Report report;
    const auto sidecar = storm::scene_data::ParseModelSidecar(
        R"({"texture_presets": [{"id": "a"}, {"id": "a"}, {"models": {}}]})", report);
    CHECK(sidecar.texture_presets.size() == 1);
    CHECK(report.errors.size() == 2);
}
