#include "effects/lighting.hpp"
#include "effects/effects.hpp"
#include "effects/layer_arrays.hpp"
#include "storm/render/instances.hpp"
#include "storm/render/skinned_vertex.hpp"
#include "storm/fx/texture_pixels.hpp"
#include "storm/fx/skin_tone.hpp"

#include "shim/device.hpp"
#include "shim/ports.hpp"
#include "storm/fx/height_map.hpp"
#include "string_compare.hpp"

#include <bx/math.h>
#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <optional>
#include <utility>

namespace storm::effects
{

namespace
{
// The camera of the device's view and projection at `eye` (absolute), for the lamps' choice.
fx::LampView CameraLampView(const shim::Device &device, glm::vec3 eye)
{
    std::array<float, 16> view, projection;
    memcpy(view.data(), &device.s.view.m[0][0], sizeof(view));
    memcpy(projection.data(), &device.s.proj.m[0][0], sizeof(projection));
    return fx::LampViewOf(view, projection, eye);
}

// A surface's light without the sun over its light with it, where no town light ratio says (the game's own
// lightmaps, baked vertex colours): about half of a sunlit bake is the direct sun (the towns' lightmaps measure
// shade / sun 0.4-0.6, fx/shadow_model.hpp SunShadowStrength). An assumption, not a measurement of the surface.
constexpr float kUnmeasuredSunShade = 0.5f;

// The 16 texture units of a lit or baked program (GLES 3.0's minimum): the emulator's stages 0..4, the effects' units
// (fx::kFxStages) and the skinned vertex shaders' bone palette. A second claim of a unit fails here.
constexpr bool FfUnitsDistinct()
{
    uint32_t used = (1u << 5) - 1; // stages 0..4
    for (const uint32_t unit : fx::kFxStages)
    {
        if (unit >= 16 || (used & (1u << unit)))
            return false;
        used |= 1u << unit;
    }
    return shim::kVertexTextureUnit < 16 && !(used & (1u << shim::kVertexTextureUnit));
}
static_assert(FfUnitsDistinct(), "two texture units of the lit and baked programs meet (fx::kFxStages)");
static_assert(fx::kLayerStage1Stage == shim::kVertexTextureUnit,
              "a layered ground shares only the bone palette's unit");

// The eye's height in absolute world, from the device's camera-relative view.
float EyeHeight(const D3DMATRIX &view, const glm::vec3 &origin)
{
    return origin[1] - (view.m[3][0] * view.m[1][0] + view.m[3][1] * view.m[1][1] + view.m[3][2] * view.m[1][2]);
}

// Absolute world -> view from the device's camera-relative world -> view (row vectors): (p - origin) * view.
std::array<float, 16> AbsoluteView(const std::array<float, 16> &view, const glm::vec3 &origin)
{
    std::array<float, 16> v = view;
    for (int j = 0; j < 3; ++j)
        v[12 + j] -= origin[0] * view[j] + origin[1] * view[4 + j] + origin[2] * view[8 + j];
    return v;
}

glm::vec3 rgb(const D3DCOLORVALUE &c)
{
    return {c.r, c.g, c.b};
}

fx::PointLight point_light(const D3DLIGHT9 &l, const fx::LightFalloff &falloff)
{
    fx::PointLight p;
    p.position = {l.Position.x, l.Position.y, l.Position.z};
    p.color = rgb(l.Diffuse);
    const fx::LightShape shape = fx::ShapeOfGameLight(l.Range, l.Attenuation0, l.Attenuation1, l.Attenuation2, falloff);
    p.range = shape.range;
    p.intensity = shape.intensity;
    p.core = shape.core;
    if (l.Type == D3DLIGHT_SPOT)
    {
        const glm::vec3 direction{l.Direction.x, l.Direction.y, l.Direction.z};
        if (const float length = glm::length(direction); length > 0.0f)
            p.direction = direction / length;
        p.cos_inner = std::cos(l.Theta * 0.5f);
        p.cos_outer = std::cos(l.Phi * 0.5f);
        p.falloff = l.Falloff;
    }
    return p;
}

// The per-draw budget (4 / 8) is a designed limit. Within it every light is taken (the shader applies range and
// cone); beyond it fx::SelectLights ranks them by their contribution at the draw's bounding sphere. `fade`: the
// weakest kept light fades out as the first left-out one catches up (lights that only exist per pixel, so a
// change of the chosen set is never a jump). `picked` marks the chosen entries of `lights`.
fx::LightSelection select(std::span<const fx::PointLight> lights, const glm::vec3 &center, float radius, int budget,
                          bool fade, uint8_t *picked)
{
    fx::LightSelection selection;
    if (lights.size() <= static_cast<size_t>(budget))
    {
        for (const fx::PointLight &light : lights)
            selection.lights[selection.count++] = light;
        *picked = static_cast<uint8_t>((1u << lights.size()) - 1u);
        return selection;
    }
    selection = fx::SelectLights(lights, center, radius, budget, true, fade);
    *picked = 0;
    for (int i = 0; i < selection.count; ++i)
        *picked |= static_cast<uint8_t>(1u << selection.indices[i]);
    return selection;
}

// The fill by the face's direction (fx_lighting.sh fxAmbient, u_fxLight[6]) where the sky lights a game by direction
// (environment::ResolveSkyFill): [3] the sky straight up, [6] sideways, [4] the ground's bounce alone, each through
// `form` (the colour the programs square back); [7] what a surface mirrors of the sky's part. Such a game's flat
// ambient is 0 (its hours fill only the sky).
template <typename Form>
void SetDirectionalFill(std::array<std::array<float, 4>, 8> &u, const environment::State &e, Form form)
{
    if (!e.sky_by_direction)
        return;
    const glm::vec3 up = form(e.ambient + e.sky_light), side = form(e.ambient + e.sky_side), ground = form(e.ground);
    for (int i = 0; i < 3; ++i)
    {
        u[3][i] = up[i];
        u[6][i] = side[i];
        u[4][i] = ground[i];
        u[7][i] = e.sky_reflection[i];
    }
    u[6][3] = 1.0f;
    u[7][3] = e.occlusion_ambient_only ? 1.0f : 0.0f;
}

glm::vec3 LinearForm(const glm::vec3 &c)
{
    return glm::sqrt(glm::max(c, 0.0f));
}

// The sun shadow variant of a family's programs for a draw on a preset with (`shadow`) or without the sun's shadows:
// a family without the variant (FfFamilyRow::sun_shadow) has the unshadowed one only.
uint8_t FamilyShadow(size_t family, bool shadow)
{
    return shadow && kFfFamilyRows[family].sun_shadow ? 1 : 0;
}
} // namespace

bool Lighting::aggregate_available() const
{
    const auto *caps = bgfx::getCaps();
    return lighting_ && (flags_ & fx::kLightingPoint) && !aggregate_failed_ && caps &&
           (caps->formats[bgfx::TextureFormat::RGBA32F] & BGFX_CAPS_FORMAT_TEXTURE_2D);
}

std::shared_ptr<const AggregateUpload> Lighting::aggregate_upload(std::span<const fx::AggregateRef> input)
{
    if (input.empty())
        return {};
    std::vector<fx::AggregateRef> refs;
    // The common current-snapshot case uploads the whole immutable scene once, shared by all draws.
    const auto snapshot = input.front().snapshot;
    const bool one = std::all_of(input.begin(), input.end(), [&](const auto &r) { return r.snapshot == snapshot; });
    if (one)
        for (uint32_t i = 0; i < snapshot->groups.size(); ++i)
            refs.push_back({snapshot, i});
    else
        for (const auto &r : input)
            if (std::find(refs.begin(), refs.end(), r) == refs.end())
                refs.push_back(r);
    for (const auto &cached : aggregate_cache_)
        if (cached->payload.refs == refs)
        {
            cached->used_frame = aggregate_frame_;
            return cached;
        }
    const size_t used =
        static_cast<size_t>(std::count_if(aggregate_cache_.begin(), aggregate_cache_.end(),
                                          [&](const auto &cached) { return cached->used_frame == aggregate_frame_; }));
    uint8_t reason = 0;
    if (!aggregate_available())
        reason = 1;
    else if (used >= fx::kAggregateBundlesPerFrame)
        reason = 2;
    auto upload = std::make_shared<AggregateUpload>();
    if (!reason && !upload->payload.pack(refs))
        reason = 4;
    if (!reason)
    {
        if (aggregate_free_.empty())
            upload->texture =
                bgfx::createTexture2D(fx::kAggregateTextureSide, fx::kAggregateTextureSide, false, 1,
                                      bgfx::TextureFormat::RGBA32F, BGFX_SAMPLER_POINT | BGFX_SAMPLER_UVW_CLAMP);
        else
        {
            upload->texture = aggregate_free_.back();
            aggregate_free_.pop_back();
        }
        if (bgfx::isValid(upload->texture))
        {
            // The rows that hold the payload: the shader reads no texel past it.
            const auto rows = static_cast<uint16_t>((upload->payload.used + fx::kAggregateTextureSide - 1) /
                                                    fx::kAggregateTextureSide);
            const uint32_t bytes = rows * fx::kAggregateTextureSide * sizeof(upload->payload.texels[0]);
            bgfx::updateTexture2D(upload->texture, 0, 0, 0, 0, fx::kAggregateTextureSide, rows,
                                  bgfx::copy(upload->payload.texels.data(), bytes));
            frame_.aggregate_bytes += bytes;
        }
        else
        {
            aggregate_failed_ = true;
            reason = 8;
        }
    }
    if (reason)
    {
        report_aggregate_fallback(reason, reason == 1   ? "device/mode or prior allocation failure"
                                          : reason == 2 ? "64 bundle variants per frame"
                                          : reason == 4 ? "256 source/group capacity"
                                                        : "texture allocation failure");
        return {};
    }
    upload->used_frame = aggregate_frame_;
    ++frame_.aggregate_uploads;
    aggregate_cache_.push_back(upload);
    return upload;
}

void Lighting::report_aggregate_fallback(uint8_t reason_bit, const char *text)
{
    if (aggregate_reported_ & reason_bit)
        return;
    aggregate_reported_ |= reason_bit;
    render::Log().error("compound lights: {}; original unmerged baseline draw, compound shadows disabled", text);
}

void Lighting::prepare_aggregates(FfDraw &draw, const fx::LightSelection &selection, uint8_t directional_mask)
{
    std::vector<fx::AggregateRef> refs;
    auto lamps = draw.lamps ? lamps_.aggregate_refs() : std::array<fx::AggregateRef, fx::kMaxShadowLamps>{};
    for (size_t i = 0; i < lamps.size(); ++i)
        if (draw.aggregate_lamp_overrides[i].get())
            lamps[i] = draw.aggregate_lamp_overrides[i];
    for (const auto &r : lamps)
        if (r.get() && r.get()->count > 1)
            refs.push_back(r);
    for (int i = 0; i < selection.count; ++i)
        if (const auto &r = selection.lights[i].aggregate; r.get() && r.get()->count > 1)
            refs.push_back(r);
    if (refs.empty())
        return; // singleton exact path has no payload reads/uploads
    uint32_t evaluated_members = 0;
    for (const auto &r : lamps)
        if (r.get())
            evaluated_members += r.get()->count;
    for (int i = 0; i < selection.count; ++i)
        evaluated_members += selection.lights[i].aggregate.get() ? selection.lights[i].aggregate.get()->count : 1;
    if (evaluated_members <= fx::kAggregateSources)
        draw.aggregate = aggregate_upload(refs);
    else
        report_aggregate_fallback(16, "a draw exceeds 256 evaluated members including ordinary lights");
    if (!draw.aggregate)
    {
        ++frame_.aggregate_fallbacks;
        const auto fallback = fx::PackUnmergedPointLights(selection, draw.view, draw.vertex_diffuse_off,
                                                          draw.vertex_specular_off, directional_mask);
        draw.use_unmerged_lights(directional_mask); // compounds return to original vertex lights
        draw.points = fallback.points;
        draw.vertex_diffuse_off = fallback.diffuse_off;
        draw.vertex_specular_off = fallback.specular_off;
        return;
    }
    frame_.aggregate_members =
        std::max(frame_.aggregate_members, evaluated_members); // conservative selected-member bound
    for (size_t i = 0; i < lamps.size(); ++i)
        if (lamps[i].get() && lamps[i].get()->count > 1)
            draw.aggregate_lamps[i] = draw.aggregate->payload.index(lamps[i]);
    for (int i = 0; i < selection.count; ++i)
        if (const auto &r = selection.lights[i].aggregate; r.get() && r.get()->count > 1)
        {
            draw.points.u_fxPoint[4 * i + 2][1] = draw.aggregate->payload.index(r);
            draw.points.u_fxPoint[4 * i + 3][3] = selection.lights[i].aggregate_scale;
        }
}

namespace
{
// Whether a family with the blocks `has` draws what needs `needs`.
constexpr bool Contains(const FfBlocks &has, const FfBlocks &needs)
{
    return (has.lamps || !needs.lamps) && (has.ao || !needs.ao) && (has.town_wall || !needs.town_wall) &&
           (has.wet || !needs.wet) && (has.layer || !needs.layer) && (has.terrain || !needs.terrain) &&
           has.interior == needs.interior && // an interior's families have no sun shadow
           has.paint == needs.paint &&       // a painted ground's vertices and maps are its own
           has.river == needs.river;         // so are a water strip's coordinates
}

// Every kind of a game's own material outdoors: lamps, the contact occlusion and rain may reach any of them at once.
constexpr FfBlocks kMaterialsOutdoors[] = {
    {.lamps = true, .ao = true, .wet = true},
    {.lamps = true, .ao = true, .wet = true, .layer = true},
    {.lamps = true, .ao = true, .wet = true, .terrain = true},
    {.lamps = true, .ao = true, .wet = true, .paint = true},
    {.lamps = true, .ao = true, .wet = true, .river = true},
};
static_assert(std::ranges::all_of(kMaterialsOutdoors,
                                  [](const FfBlocks &needs) {
                                      return std::ranges::any_of(kFfFamilyRows, [&](const FfFamilyRow &row) {
                                          return row.pbr && !row.blocks.interior && Contains(row.blocks, needs);
                                      });
                                  }),
              "shaders/ff_programs.cmake: a material outdoors has no family with lamps, occlusion and rain");
} // namespace

FfChoice ChooseProgram(const DrawFacts &facts)
{
    const auto holds = [&](const FfBlocks &has) { return Contains(has, facts.needs); };
    const auto width = [](const FfBlocks &b) {
        return b.lamps + b.ao + b.town_wall + b.wet + b.layer + b.interior + b.terrain + b.paint + b.river;
    };
    std::optional<size_t> narrowest, widest;
    for (size_t f = 0; f < kFfFamilyRows.size(); ++f)
    {
        const FfFamilyRow &row = kFfFamilyRows[f];
        if (row.lit != facts.lit || row.pbr != facts.pbr || row.room)
            continue;
        if (!widest || width(row.blocks) > width(kFfFamilyRows[*widest].blocks))
            widest = f;
        if (holds(row.blocks) && (!narrowest || width(row.blocks) < width(kFfFamilyRows[*narrowest].blocks)))
            narrowest = f;
    }
    if (!narrowest)
    {
        // No draw asks for what no family holds: the town's walls are baked colours only (prepare()), the materials'
        // needs are checked above.
        static bool reported = false;
        if (render::Once(reported))
            render::Log().error("effects: no {} program family holds lamps={:d} ao={:d} town_wall={:d} wet={:d} "
                                "paint={:d} river={:d}: the widest one draws without the rest",
                                facts.pbr ? "material" : (facts.lit ? "lit" : "baked"), facts.needs.lamps,
                                facts.needs.ao, facts.needs.town_wall, facts.needs.wet, facts.needs.paint,
                                facts.needs.river);
        narrowest = widest;
    }
    FfChoice choice{.program = {.family = static_cast<FfFamily>(*narrowest),
                                .specular = facts.specular,
                                .relief = facts.relief,
                                .shadow = FamilyShadow(*narrowest, facts.shadow)}};
    if (!facts.specialised_on || !facts.setup)
        return choice;
    FfSpecialised key{.entry = FfEntry::Family,
                      .family = choice.program.family,
                      .specular = facts.specular,
                      .relief = facts.relief,
                      .shadow = choice.program.shadow,
                      .setup = *facts.setup};
    // Indoors the narrowest interior kind within the draw's family; it has no sun shadow.
    if (facts.interior && !facts.sun_shadow)
    {
        std::optional<size_t> room;
        for (size_t f = 0; f < kFfFamilyRows.size(); ++f)
        {
            const FfFamilyRow &row = kFfFamilyRows[f];
            if (row.room && row.lit == facts.lit && holds(row.blocks) &&
                Contains(kFfFamilyRows[*narrowest].blocks, row.blocks) &&
                (!room || width(row.blocks) < width(kFfFamilyRows[*room].blocks)))
                room = f;
        }
        if (room)
        {
            key.family = static_cast<FfFamily>(*room);
            key.shadow = 0;
        }
    }
    choice.specialised = FindSpecialised(key);
    return choice;
}

std::optional<uint8_t> FindSetup(const shim::FfStages &stages)
{
    if (stages.point_sprite)
        return std::nullopt;
    for (const FfSetupRow &row : kFfSetupRows)
        if (row.count == stages.count &&
            std::equal(row.stage.begin(), row.stage.begin() + row.count, stages.stage.begin()))
            return row.id;
    return std::nullopt;
}

std::optional<size_t> ChoosePlainProgram(const PlainFacts &facts)
{
    if (!facts.specialised_on || !facts.setup || facts.fs_variant != 0 || facts.lit_variant || facts.ported)
        return std::nullopt;
    return FindSpecialised({.entry = facts.ground ? FfEntry::Ground : FfEntry::Plain, .setup = *facts.setup});
}

std::optional<size_t> FindSpecialised(const FfSpecialised &program)
{
    for (size_t i = 0; i < kFfSpecialisedRows.size(); ++i)
        if (kFfSpecialisedRows[i].program == program)
            return i;
    return std::nullopt;
}

MapReaders DrawReadsMaps(const fx::Settings &settings, bool has_normal, bool character)
{
    const uint32_t flags = settings.lighting_flags;
    const bool lighting = (flags & (fx::kLightingPerPixel | fx::kLightingPoint)) != 0;
    const bool takes = has_normal && (!character || settings.character_relief != fx::CharacterRelief::Off);
    return {takes && lighting && (flags & fx::kLightingNormalMap) != 0,
            takes && fx::BackgroundProductsFor(settings).gloss};
}

void Lighting::configure(const fx::Settings &settings, const fx::RendererState &state, fx::LampDepth lamp_depth)
{
    settings_ = settings;
    clouds_stale_ = true;
    game_relief_drawn_ = VariantsFor(settings).lit_relief > 0;
    interior_.set_windows(std::min<int>(settings.interior_windows, fx::kInteriorWindows));
    flags_ = settings.lighting_flags;
    lighting_ = (flags_ & (fx::kLightingPerPixel | fx::kLightingPoint)) != 0;
    coverage_ = state.alpha_to_coverage;
    budget_ = fx::PointLightBudget(settings);
    flash_cap_ = lighting_ && budget_ > 0 ? settings.flash_lights : 0;
    if (flash_cap_ == 0)
    {
        flashes_.Clear();
        flash_lights_.clear();
        device_lights_origin_valid_ = false;
    }
    shadows_.configure(settings);
    // Our own lightmaps for the towns with the per-pixel lighting (Средняя / Высокая); Низкая keeps the game's.
    town_light_.set_enabled(fx::BackgroundProductsFor(settings).town_light);
    lamps_.configure(settings, lamp_depth);
    const fx::BackgroundProducts products = fx::BackgroundProductsFor(settings);
    gloss_ = products.gloss;
    // The relief's material texture (height and gloss) is uploaded when the parallax, the cavity or the gloss reads it.
    normal_maps_.configure(products.relief, settings.normal_map_size,
                           settings.parallax != fx::ParallaxQuality::Off || settings.relief_cavity || gloss_,
                           settings.character_relief != fx::CharacterRelief::Off, products.heights);
    normal_maps_.configure_gloss(gloss_, settings.gloss_map_size);
    find_shaders();
}

void Lighting::find_shaders()
{
    if (!vs_lit_)
    {
        vs_ff_ = shim::shader_id_by_name("vs_ff");
        vs_lit_ = shim::shader_id_by_name("vs_ff_lit");
        vs_lit_skin_ = shim::shader_id_by_name("vs_ff_lit_skin");
        vs_lit_painted_ = shim::shader_id_by_name("vs_ff_lit_painted");
        fs_coverage_ = shim::shader_id_by_name("fs_ff_coverage");
        for (const FfProgramRow &row : kFfProgramRows)
        {
            const FfProgram &p = row.program;
            fs_[static_cast<size_t>(p.family)][p.specular][p.relief][p.shadow] = shim::shader_id_by_name(row.name);
        }
        for (size_t i = 0; i < kFfSpecialisedRows.size(); ++i)
            fs_specialised_[i] = shim::shader_id_by_name(kFfSpecialisedRows[i].name);
    }
}

void Lighting::find_ground_shaders()
{
    if (fs_ground_)
        return;
    vs_ground_[0] = shim::shader_id_by_name("vs_ff_dyn");
    vs_ground_[1] = shim::shader_id_by_name("vs_ff_unlit_dyn");
    fs_ground_ = shim::shader_id_by_name("fs_ff_dyn");
    fs_ground_coverage_ = shim::shader_id_by_name("fs_ff_dyn_coverage");
}

FfVariants VariantsFor(const fx::Settings &settings)
{
    const uint32_t flags = settings.lighting_flags;
    FfVariants v;
    v.lighting = (flags & (fx::kLightingPerPixel | fx::kLightingPoint)) != 0;
    const bool per_pixel = (flags & fx::kLightingPerPixel) != 0;
    v.lit_specular = per_pixel && (flags & fx::kLightingSpecular) ? 1 : 0;
    // Baked draws with a gloss map or wet in the rain take the specular variant, the others not.
    v.baked_specular = v.lit_specular && (settings.gloss || settings.wet_surfaces) ? 1 : 0;
    // 1: the normal maps, 2: and the parallax variants (draws whose map has no height keep the plain relief ones).
    const bool height = settings.parallax != fx::ParallaxQuality::Off || settings.relief_cavity;
    v.relief = v.lighting && (flags & fx::kLightingNormalMap) ? (height ? 2 : 1) : 0;
    v.lit_relief = std::max<uint8_t>(v.relief, v.lighting && settings.material_programs && settings.material_maps);
    v.character_relief = settings.character_relief == fx::CharacterRelief::Off       ? 0
                         : settings.character_relief == fx::CharacterRelief::Normals ? std::min<uint8_t>(v.relief, 1)
                                                                                     : v.relief;
    v.shadow = per_pixel && settings.shadows != fx::ShadowQuality::Off ? 1 : 0;
    const fx::BackgroundProducts products = fx::BackgroundProductsFor(settings);
    v.possible = {.lamps = per_pixel && products.lamp_shadows,
                  .ao = products.ao_volume,
                  .town_wall = per_pixel && settings.town_walls,
                  .wet = settings.wet_surfaces != 0};
    v.ground = v.shadow != 0;
    v.specialised = settings.ff_specialised;
    return v;
}

bool Lighting::prepare_programs(shim::Device &device, const fx::Settings &settings, int &budget)
{
    find_shaders();
    // The choices of prepare() for these settings; the skinned twins are the shim's (draw.cpp skinned_variant).
    const FfVariants v = VariantsFor(settings);
    const bool per_pixel = (settings.lighting_flags & fx::kLightingPerPixel) != 0;
    if (fx::RendererStateFor(settings).alpha_to_coverage && !device.prepare_program(vs_ff_, fs_coverage_, budget))
        return false;
    if (settings.depth_prepass && !device.prepare_prepass_programs(budget))
        return false;
    if (settings.lamp_halos && (!halos_.Prepare(budget) || !surface_halos_.Prepare(budget)))
        return false;
    if (settings.window_rays && !window_rays_.Prepare(budget))
        return false;
    if (v.lighting)
    {
        // The families the draws of these settings can choose: ChooseProgram over the blocks prepare() can turn on.
        bool chosen[kFfFamilyRows.size()] = {};
        for (const bool lit : {true, false})
            for (int bits = 0; bits < 16; ++bits)
            {
                const FfBlocks needs{.lamps = v.possible.lamps && (bits & 1) != 0,
                                     .ao = v.possible.ao && (bits & 2) != 0,
                                     .town_wall = !lit && v.possible.town_wall && (bits & 4) != 0,
                                     .wet = v.possible.wet && (bits & 8) != 0};
                chosen[static_cast<size_t>(ChooseProgram({.lit = lit, .needs = needs}).program.family)] = true;
            }
        for (size_t f = 0; f < kFfFamilyRows.size(); ++f)
        {
            if (!chosen[f])
                continue;
            const uint8_t shadow = FamilyShadow(f, v.shadow != 0);
            for (int n = 0; n <= (kFfFamilyRows[f].lit ? v.lit_relief : v.relief); ++n)
            {
                if (kFfFamilyRows[f].lit)
                {
                    if (!device.prepare_program(vs_lit_, fs_[f][v.lit_specular][n][shadow], budget))
                        return false;
                    // Characters (the skinned draws): their relief variants with their relief
                    // (Settings::character_relief).
                    if (n <= v.character_relief &&
                        !device.prepare_program(vs_lit_skin_, fs_[f][v.lit_specular][n][shadow], budget))
                        return false;
                    continue;
                }
                for (int s = 0; s <= v.baked_specular; ++s)
                    if (!device.prepare_program(vs_lit_, fs_[f][s][n][shadow], budget))
                        return false;
            }
        }
        // The specialised programs the same draws take where their stage setup has one (ChooseProgram), indoors and
        // out. A lit draw takes the preset's specular variant, a baked one either up to it.
        for (size_t i = 0; i < kFfSpecialisedRows.size(); ++i)
        {
            const FfSpecialised &row = kFfSpecialisedRows[i].program;
            if (row.entry != FfEntry::Family)
                continue;
            const bool lit = kFfFamilyRows[static_cast<size_t>(row.family)].lit;
            if (row.relief > (lit ? v.lit_relief : v.relief) ||
                (lit ? row.specular != v.lit_specular : row.specular > v.baked_specular))
                continue;
            bool reached = false;
            for (const bool interior : {false, true})
                for (int bits = 0; bits < 16 && !reached; ++bits)
                {
                    const FfBlocks needs{.lamps = v.possible.lamps && (bits & 1) != 0,
                                         .ao = v.possible.ao && (bits & 2) != 0,
                                         .town_wall = !lit && !interior && v.possible.town_wall && (bits & 4) != 0,
                                         .wet = !interior && v.possible.wet && (bits & 8) != 0};
                    reached = ChooseProgram({.lit = lit,
                                             .needs = needs,
                                             .specular = row.specular != 0,
                                             .relief = row.relief,
                                             .shadow = v.shadow != 0,
                                             .interior = interior,
                                             .setup = row.setup,
                                             .specialised_on = v.specialised})
                                  .specialised == i;
                }
            if (!reached)
                continue;
            if (!device.prepare_program(vs_lit_, fs_specialised_[i], budget))
                return false;
            if (lit && row.relief <= v.character_relief &&
                !device.prepare_program(vs_lit_skin_, fs_specialised_[i], budget))
                return false;
        }
    }
    // A game's own materials draw on every preset: their families' programs at the preset's axes.
    if (settings.material_programs)
        for (size_t f = 0; f < kFfFamilyRows.size(); ++f)
        {
            const FfBlocks &blocks = kFfFamilyRows[f].blocks;
            if (!kFfFamilyRows[f].pbr || (blocks.lamps && !v.possible.lamps && !v.possible.ao) ||
                (blocks.terrain && !settings.terrain_blending))
                continue;
            const uint8_t shadow = FamilyShadow(f, v.shadow != 0);
            for (int n = 0; n <= (settings.material_maps && !blocks.river ? 1 : 0); ++n)
                if (blocks.paint)
                {
                    if (!device.prepare_program(vs_lit_painted_, fs_[f][1][n][shadow], budget))
                        return false;
                }
                else
                    for (const uint32_t vs : {vs_lit_, vs_lit_skin_})
                        if ((vs == vs_lit_ || !(blocks.terrain || blocks.river)) &&
                            !device.prepare_program(vs, fs_[f][1][n][shadow], budget))
                            return false;
        }
    // The ground's clip that the objects blending into it read (effects/terrain_clip.hpp).
    if (settings.material_programs && settings.terrain_blending)
        for (const auto &[vs, fs] : {std::pair("vs_terrain_clip", "fs_terrain_clip"),
                                     std::pair("vs_terrain_clip_painted", "fs_terrain_clip_painted")})
            if (!device.prepare_program(shim::shader_id_by_name(vs), shim::shader_id_by_name(fs), budget))
                return false;
    if (per_pixel && settings.lamp_shadows &&
        !(casters_.prepare_programs(device, Casters::Pass::Lamp, budget) &&
          LampShadows::prepare_programs(device, settings, budget)))
        return false;
    if (!v.ground)
        return true;
    // The plain fixed-function ground under moving casters (FfDraw::ground), lit per vertex or not, and the
    // specialised programs of its setups: such a draw appears in play, when a caster's shadow first reaches it.
    find_ground_shaders();
    for (const uint32_t vs : vs_ground_)
    {
        if (!device.prepare_program(vs, fs_ground_, budget))
            return false;
        for (size_t i = 0; i < kFfSpecialisedRows.size(); ++i)
            if (v.specialised && kFfSpecialisedRows[i].program.entry == FfEntry::Ground &&
                !device.prepare_program(vs, fs_specialised_[i], budget))
                return false;
    }
    if (fx::RendererStateFor(settings).alpha_to_coverage &&
        !device.prepare_program(vs_ground_[0], fs_ground_coverage_, budget))
        return false;
    return casters_.prepare_programs(device, Casters::Pass::Sun, budget);
}

void Lighting::set_technique(const char *name)
{
    technique_set_ = name && name[0];
    if (!technique_set_)
    {
        material_ = Material::Hull;
        return;
    }
    // CTechnique keeps block names in lower case.
    const auto starts = [name](const char *prefix) { return strncmp(name, prefix, strlen(prefix)) == 0; };
    if (starts("animation"))
        material_ = Material::Character;
    else if (starts("shipsail") || starts("shipflag"))
        material_ = Material::Sail;
    else
        material_ = Material::Stone;
}

// What prepare() learns of a draw, step by step; lives on prepare()'s stack.
struct Lighting::DrawPrep
{
    const shim::Device &device;
    const shim::LayoutInfo &layout;
    uint32_t cube_variant;
    std::optional<uint8_t> setup;
    const DrawSphereSource &sphere_source;
    FfDraw &draw;
    const DWORD *rs;
    const shim::TexStore *stage0;
    const shim::TexStore *target;
    const shim::TexStore *picture = nullptr;
    bool coverage = false;
    bool lit_state = false;
    bool per_pixel = false;
    bool specular = false; // per-pixel highlights
    bool lit = false;
    bool lamp_on = false;
    bool baked = false;
    fx::LightSelection baked_lights;
    // Relief: stage 0's or stage 1's normal map, or the game's own (render::SetEffectsGameRelief) on stage 0's
    // coordinates.
    bgfx::TextureHandle normal_map = BGFX_INVALID_HANDLE;
    shim::BaseTexture *game_relief = nullptr;
    float relief_fade = 0.0f; // a map just uploaded fades in (effects::kReliefFade)
    int relief_stage = -1;
    NormalMaps::Relief relief_map;
    bool character = false;
    MapReaders reads;
    // Gloss: stage 0's.
    NormalMaps::Relief gloss_map;
    fx::GlossClass gloss_class = fx::GlossClass::None;
    bool metal_mask = false; // the material's R is a metal mask (a gloss map's), not a relief's height
    shim::TexStore *gloss_store = nullptr;
    bool ao = false;
    bool contact = false;
    bool lightmapped = false;
    const shim::TexStore *lightmap = nullptr;
    bool town_wall = false;
    bool wet = false;
    bool game_canvas = false; // a sail lit as its game's own engine lights canvas (compute_light_terms)
};

// The device's lights of a lit or baked draw: the sun's slot and the point lights the draw may take per pixel.
struct Lighting::DrawLights
{
    fx::LightingInput input;
    fx::PointLight points[shim::kMaxLights];
    uint8_t point_slot[shim::kMaxLights];
    size_t point_count = 0;
    int sun_slot = -1;
};

void Lighting::prepare(const shim::Device &device, const shim::LayoutInfo &layout, uint32_t cube_variant,
                       std::optional<uint8_t> setup, const DrawSphereSource &sphere_source, FfDraw &draw)
{
    if (layout.rhw)
        return;
    DrawPrep p{device,
               layout,
               cube_variant,
               setup,
               sphere_source,
               draw,
               device.s.rs,
               shim::store_of(device.s.textures[0]),
               device.rt ? device.rt->store.get() : nullptr};
    classify_draw(p);
    note_halo(p);
    if (surface_ && layout.has_normal && cube_variant == 0)
    {
        prepare_material(p);
        return;
    }
    select_baked_lights(p);
    select_relief(p);
    select_gloss(p);
    classify_surface(p);
    if (!p.lit && !p.baked && !p.coverage)
    {
        draw.ground = ground_receiver(p); // the plain program's twin with the dynamic layer's tap
        return;
    }
    if (cube_variant != 0)
    {
        if (render::Once(cube_reported_))
            render::Log().info("effects: cube-mapped fixed-function draws have no lighting / coverage variant; they "
                               "keep vertex lighting and the alpha test");
        return;
    }
    if (!begin_variant(p))
        return;
    DrawLights lights;
    gather_device_lights(p, lights);
    const bool two_sided = compute_light_terms(p, lights);
    const int relief = choose_relief_variant(p, two_sided);
    const bool baked_specular = apply_gloss(p);
    if (p.lit)
        finish_lit(p, lights, relief, budget_);
    else
        finish_baked(p, lights, relief, baked_specular);
}

void Lighting::prepare_port(const shim::Device &device, const shim::ShaderPort &port, FfDraw &draw)
{
    if (device.scene_out()[0] <= 0.0f)
        return; // another target, or a game lit by its scripts' weather: the port's fixed-function stages
    if (!environment_set_)
    {
        if (render::Once(port_environment_reported_))
            render::Log().error("effects: a lit vertex port ({}) in an hours-lit scene without a scene environment: "
                                "drawn with its fixed-function stages",
                                port.key);
        return;
    }
    // The scene environment's light as the material programs take it (prepare_material): the direct light, the sky's
    // fill above and the ground's below, linear in scene units (fxLightColor squares them back).
    fx::LightingInput input;
    input.sun_dir = environment_.light_dir;
    input.sun_diffuse = glm::sqrt(glm::max(environment::SurfaceLight(environment_), glm::vec3(0.0f)));
    input.ambient = glm::sqrt(glm::max(environment_.ambient + environment_.sky_light, glm::vec3(0.0f)));
    memcpy(input.view.data(), &device.s.view.m[0][0], sizeof(float) * 16);
    draw.light = fx::ComputeLighting(input, fx::LightingMaterial::Stone(), sky_, settings_);
    auto &u = draw.light.u_fxLight;
    for (int i = 0; i < 3; ++i)
    {
        u[1][i] = input.sun_diffuse[i];
        u[3][i] = input.ambient[i];
        u[4][i] = std::sqrt(std::max(environment_.ambient[i] + environment_.ground[i], 0.0f));
    }
    SetDirectionalFill(u, environment_, LinearForm);
    u[2][3] = u[3][3] = 0.0f;
    u[5] = {1.0f, 0.0f, 0.0f, 1.0f};
    memcpy(draw.view.data(), &device.s.view.m[0][0], sizeof(float) * 16);
    draw.shadow_variant = shadows_.enabled();
    draw.shadow = draw.shadow_variant && weather_sun_.present &&
                  shadows_.prepare(const_cast<shim::Device &>(device), draw.view, origin_, casters_, shadow_casters_);
    draw.active = true;
    draw.port_lit = true;
    draw.vs_id = shim::shader_id_by_name(port.lit_vertex);
    draw.fs_id = shim::shader_id_by_name(draw.shadow_variant ? port.lit_fragment_shadowed : port.lit_fragment);
    frame_.shadowed += draw.shadow ? 1 : 0;
    ++frame_.lit;
}

// A glow fades out over the last quarter of the distance it is seen to (Caribbean Legend's halo upload).
static float HaloFade(const glm::vec3 &eye, float max_distance)
{
    return 1.0f - glm::smoothstep(0.75f * max_distance, max_distance, glm::length(eye));
}

// A game's lamp object drawn into the game picture: its glows join the frame's when it is drawn (submit_halo).
void Lighting::note_halo(const DrawPrep &p)
{
    if (!surface_ || !surface_->halo || !settings_.lamp_halos || !environment_set_ || !p.target ||
        p.target != p.picture)
        return;
    const render::EffectsHalo &h = *surface_->halo;
    if (!h.group.empty() &&
        std::ranges::any_of(unlit_groups_, [&](const std::string &g) { return storm::iEquals(g, h.group); }))
        return;
    const D3DMATRIX &w = p.device.s.world, &v = p.device.s.view;
    // The object's own scale scales its glow.
    const float scale = std::cbrt(std::fabs(glm::determinant(
        glm::mat3(w.m[0][0], w.m[0][1], w.m[0][2], w.m[1][0], w.m[1][1], w.m[1][2], w.m[2][0], w.m[2][1], w.m[2][2]))));
    const std::array<float, 16> projection = BackendProjection(p.device, p.device.s.proj);
    const auto world_of = [&](const glm::vec3 &at) {
        return glm::vec3(glm::make_mat4(&w.m[0][0]) * glm::vec4(at, 1.0f));
    };
    const auto view_of = [&](const glm::vec3 &at) {
        return glm::vec3(glm::make_mat4(&v.m[0][0]) * glm::vec4(at, 1.0f));
    };
    const auto add = [&](const glm::vec3 &at, float body, const fx::HaloShape &shape) {
        glm::vec3 world = world_of(at);
        if (h.light_within > 0.0f)
        {
            float nearest = h.light_within * scale;
            const glm::vec3 centre = world + origin_;
            for (const fx::Lamp &light : lamps_.reported())
                if (const float d = glm::distance(light.position, centre); d < nearest)
                {
                    nearest = d;
                    world = light.position - origin_;
                }
        }
        const glm::vec3 eye = view_of(world);
        const float shown = HaloFade(eye, h.max_distance);
        if (shown > 0.0f)
            halo_pending_.push_back({{eye.x, eye.y, eye.z},
                                     body,
                                     shape,
                                     {h.color[0] * shown, h.color[1] * shown, h.color[2] * shown},
                                     projection});
    };
    const float size = h.size * scale;
    for (const glm::vec3 &at : h.points)
        add(at, h.body * scale, fx::MakeHaloShape(size));
    if (!h.surface)
        return;
    const glm::vec3 middle = (h.surface->lo + h.surface->hi) * 0.5f;
    const float shown = HaloFade(view_of(world_of(middle)), h.max_distance);
    if (shown > 0.0f)
        surface_halo_pending_ = {.surface = *h.surface,
                                 .size = size,
                                 // The surface's brightness of the hour.
                                 .strength = surface_->emission_strength * environment_.emission,
                                 .color = {h.color[0] * shown, h.color[1] * shown, h.color[2] * shown}};
}

bool Lighting::place_surface_halo(shim::Device &device, const float *projection)
{
    if (!surface_halo_pending_)
        return false;
    const shim::TexStore *emission = shim::store_of(surface_->emission), &depth = *device.back_depth->store;
    if (!emission || !bgfx::isValid(emission->handle)) // its texture is made in a later frame
        return false;
    if ((depth.target_flags & BGFX_TEXTURE_RT_WRITE_ONLY) || !bgfx::isValid(depth.handle))
    {
        if (render::Once(surface_halo_depth_logged_))
            render::Log().error("fx: halos: the scene's depth cannot be read: lamps whose surface shines have no glow");
        return false;
    }
    fx::SurfaceHalos::Lamp &lamp = *surface_halo_pending_;
    const glm::mat4 clip =
        glm::make_mat4(projection) * glm::make_mat4(&device.s.view.m[0][0]) * glm::make_mat4(&device.s.world.m[0][0]);
    memcpy(lamp.clip.data(), &clip[0][0], sizeof(float) * 16);
    lamp.scale = {std::fabs(projection[0]), std::fabs(projection[5])};
    lamp.depth_scale = std::fabs(projection[14]) * (bgfx::getCaps()->homogeneousDepth ? 0.5f : 1.0f);
    const shim::TexStore &picture = *device.back_color->store;
    if (!surface_halos_.Place(
            lamp, {depth.handle, static_cast<uint16_t>(picture.width), static_cast<uint16_t>(picture.height)}))
        return false;
    if (surface_halo_view_ != UINT16_MAX)
        return true;
    const bgfx::FrameBufferHandle atlas = surface_halos_.Atlas();
    surface_halo_view_ = device.after_scene_view("fx lamp glows", bgfx::getTexture(atlas).idx);
    if (surface_halo_view_ == UINT16_MAX)
    {
        surface_halos_.Forget();
        return false;
    }
    bgfx::setViewFrameBuffer(surface_halo_view_, atlas);
    bgfx::setViewRect(surface_halo_view_, 0, 0, fx::SurfaceHalos::kAtlasWidth, fx::SurfaceHalos::kAtlasHeight);
    bgfx::setViewClear(surface_halo_view_, BGFX_CLEAR_COLOR, 0x00000000);
    return true;
}

void Lighting::copy_surface_halo(shim::Device &device, uint64_t primitive)
{
    const shim::TexStore &emission = *shim::store_of(surface_->emission);
    bgfx::discard(BGFX_DISCARD_BINDINGS | BGFX_DISCARD_STATE);
    surface_halos_.Copy(surface_halo_view_, emission.handle, device.sampler_flags(0, emission), primitive);
}

void Lighting::submit_halo()
{
    frame_halos_.insert(frame_halos_.end(), halo_pending_.begin(), halo_pending_.end());
}

void Lighting::add_halos(const shim::Device &device, std::span<const render::EffectsHalo> halos)
{
    const shim::TexStore *picture = device.back_color ? device.back_color->store.get() : nullptr;
    if (halos.empty() || !settings_.lamp_halos || !environment_set_ || !picture || !device.rt ||
        device.rt->store.get() != picture)
        return;
    // The lights' centres are absolute; the device's view is of its camera-relative world.
    std::array<float, 16> v;
    memcpy(v.data(), &device.s.view.m[0][0], sizeof(float) * 16);
    v = AbsoluteView(v, origin_);
    const std::array<float, 16> projection = BackendProjection(device, device.s.proj);
    for (const render::EffectsHalo &h : halos)
        for (const glm::vec3 &at : h.points)
        {
            std::array<float, 3> eye;
            for (int c = 0; c < 3; ++c)
                eye[c] = at.x * v[c] + at.y * v[4 + c] + at.z * v[8 + c] + v[12 + c];
            const float shown = HaloFade({eye[0], eye[1], eye[2]}, h.max_distance);
            if (shown > 0.0f)
                frame_halos_.push_back({eye,
                                        h.body,
                                        fx::MakeHaloShape(h.size),
                                        {h.color[0] * shown, h.color[1] * shown, h.color[2] * shown},
                                        projection});
        }
}

// A full beam's light over the picture as it is shown: a hazy sun's.
constexpr glm::vec3 kWindowRayColor{0.20f, 0.175f, 0.135f};

void Lighting::give_halos(fx::PostChain::Frame &frame)
{
    frame.halos = &halos_;
    frame.surface_halos = &surface_halos_;
    frame.glows = frame_halos_;
    frame_rays_.clear();
    if (!settings_.window_rays || !environment_set_ || !rays_camera_)
        return;
    const float sun = environment_.light_is_sun ? environment_.DiscShown() * (1.0f - environment_.overcast) : 0.0f;
    frame_rays_ = interior_.window_rays(environment_.light_dir, sun);
    frame.window_rays = &window_rays_;
    frame.rays = frame_rays_;
    frame.rays_camera = *rays_camera_;
    frame.rays_color = kWindowRayColor;
}

float Lighting::window_ray_light(const glm::vec3 &at) const
{
    float light = 0.0f;
    for (const fx::WindowRay &ray : frame_rays_)
        light = std::max(light, fx::WindowRayAt(ray, at));
    return light;
}

void Lighting::forget_halos()
{
    rays_camera_.reset();
    frame_halos_.clear();
    surface_halos_.Forget();
    surface_halo_view_ = UINT16_MAX;
}

// Alpha to coverage, the lighting and the room's lamps.
void Lighting::classify_draw(DrawPrep &p)
{
    const shim::Device &device = p.device;
    const shim::LayoutInfo &layout = p.layout;
    const DWORD *rs = p.rs;
    const shim::TexStore *stage0 = p.stage0;
    const shim::TexStore *target = p.target;

    // ---- alpha to coverage ----
    const DWORD func = rs[D3DRS_ALPHAFUNC];
    p.coverage = coverage_ && device.draw_alpha_test && !rs[D3DRS_ALPHABLENDENABLE] &&
                 (func == D3DCMP_GREATER || func == D3DCMP_GREATEREQUAL) && target && target->target_flags != 0 &&
                 stage0 && stage0->kind == shim::TexKind::Tex2D && device.s.tss[0][D3DTSS_COLOROP] != D3DTOP_DISABLE;

    // ---- lighting ----
    p.lit_state = rs[D3DRS_LIGHTING] != 0;
    p.per_pixel = (flags_ & fx::kLightingPerPixel) != 0;
    p.specular = p.per_pixel && (flags_ & fx::kLightingSpecular);
    p.lit = lighting_ && layout.has_normal && p.lit_state;
    // The room's lamps relight what is drawn into the game picture, each with its shadow (effects/lamp_shadows.hpp):
    // baked location geometry (which then takes the baked variant) and lit models. The first receiver of a frame
    // gives the lamps around its camera their slots.
    p.picture = device.back_color ? device.back_color->store.get() : nullptr;
    if (layout.has_normal && target && target == p.picture)
    {
        const D3DMATRIX &v = device.s.view;
        glm::vec3 eye{}; // absolute, like the lamps
        for (int j = 0; j < 3; ++j)
            eye[j] = origin_[j] - (v.m[3][0] * v.m[j][0] + v.m[3][1] * v.m[j][1] + v.m[3][2] * v.m[j][2]);
        interior_.set_eye(eye);                     // a game's materials take the room's light on every preset
        if (settings_.window_rays && !rays_camera_) // the frame's first draw of the scene tells its camera
        {
            std::array<float, 16> view;
            memcpy(view.data(), &v.m[0][0], sizeof(float) * 16);
            rays_camera_ = {AbsoluteView(view, origin_), BackendProjection(device, device.s.proj)};
        }
        if (lighting_ && lamps_.enabled())
            p.lamp_on = lamps_.prepare(const_cast<shim::Device &>(device), CameraLampView(device, eye), casters_,
                                       shadow_casters_);
    }
    p.baked = !p.lit_state && p.lamp_on;
}

// Baked colours: dynamic lights only (the lighter tool put the location's own lights into the colours).
void Lighting::select_baked_lights(DrawPrep &p)
{
    uint8_t unused = 0;
    // The dynamic and flash lights are absolute; the draw's sphere and view are in the device's camera-relative world.
    if (!device_lights_origin_valid_ && (!dynamic_lights_.empty() || !flash_lights_.empty()))
    {
        device_flash_lights_ = flash_lights_;
        for (fx::PointLight &l : device_flash_lights_)
            l.position -= origin_;
        device_dynamic_lights_ = dynamic_lights_;
        for (fx::PointLight &l : device_dynamic_lights_)
            l.position -= origin_;
        device_dynamic_lights_.insert(device_dynamic_lights_.end(), device_flash_lights_.begin(),
                                      device_flash_lights_.end());
        device_lights_origin_valid_ = true;
    }
    if (lighting_ && p.layout.has_normal && !p.lit_state && budget_ > 0 &&
        (!dynamic_lights_.empty() || !flash_lights_.empty()))
    {
        // The candidates of this draw: a carried lantern that has a lamp slot is lit by the lamps, with its shadow
        // (where the lamps light this draw), so it is not added a second time. The flashes follow them (no lamp has
        // one).
        candidate_lights_.clear();
        for (size_t i = 0; i < dynamic_lights_.size(); ++i)
            if (!p.lamp_on || !lamps_.relit(dynamic_lights_[i].position))
                candidate_lights_.push_back(device_dynamic_lights_[i]);
        const size_t first_flash = candidate_lights_.size();
        candidate_lights_.insert(candidate_lights_.end(), device_flash_lights_.begin(), device_flash_lights_.end());
        // Ranked at the draw's own vertices: a torch lights the wall next to it wherever the camera is.
        if (const DrawSphere &sphere = p.sphere_source.get(); sphere.valid)
        {
            if (!candidate_lights_.empty())
                p.baked_lights = select(candidate_lights_, sphere.center, sphere.radius, budget_, true, &unused);
            p.baked |= p.baked_lights.count > 0;
            // select() takes every candidate within the budget, else ranks them (SelectLights' indices).
            const bool all_taken = candidate_lights_.size() <= static_cast<size_t>(budget_);
            for (int i = 0; i < p.baked_lights.count; ++i)
                if ((all_taken ? static_cast<size_t>(i) : p.baked_lights.indices[i]) >= first_flash)
                {
                    ++frame_.flashed;
                    break;
                }
        }
        else if (render::Once(bounds_reported_))
        {
            render::Log().info("effects: a baked draw without vertex positions gets no dynamic lights");
        }
    }
}

// Relief: the normal map of stage 1's texture (a grey height texture: the game's 2x detail layer, on the second UV
// set) or else of stage 0's (the colour texture of stone, wood, plaster, ground).
void Lighting::select_relief(DrawPrep &p)
{
    const shim::Device &device = p.device;
    // Characters: with Settings::character_relief, faded out on skin and hair per vertex (ff_fragment.sh ffSkin).
    p.character = p.lit && material_ == Material::Character;
    p.reads = DrawReadsMaps(settings_, p.layout.has_normal, p.character);
    if (game_relief_ && game_relief_drawn_ && p.lit && p.layout.has_normal)
    {
        p.game_relief = game_relief_;
        p.relief_stage = 0;
    }
    else if (p.reads.relief && device.s.tss[0][D3DTSS_COLOROP] != D3DTOP_DISABLE)
    {
        const auto enabled_store = [&](int stage) {
            return device.s.tss[stage][D3DTSS_COLOROP] != D3DTOP_DISABLE ? shim::store_of(device.s.textures[stage])
                                                                         : nullptr;
        };
        const auto selected = normal_maps_.select(enabled_store(0), enabled_store(1), fx_);
        p.relief_map = selected.map;
        p.draw.relief_entry = selected.entry;
        p.normal_map = p.relief_map.handle;
        p.relief_fade = p.relief_map.fade;
        p.relief_stage = selected.stage;
    }
    p.baked |= !p.lit_state && bgfx::isValid(p.normal_map);
}

// Gloss: stage 0's colour texture's: the G of its relief's material texture when its relief class has a height
// (relief_store.hpp), else its own gloss map (characters: only with their relief, faded out on skin).
void Lighting::select_gloss(DrawPrep &p)
{
    const shim::Device &device = p.device;
    p.gloss_store = shim::store_of(device.s.textures[0]);
    shim::TexStore *gloss_store = p.gloss_store;
    if (p.reads.gloss && gloss_store && device.s.tss[0][D3DTSS_COLOROP] != D3DTOP_DISABLE)
    {
        if (gloss_store->normal_map && gloss_store->normal_map->material_gloss != fx::GlossClass::None)
        {
            const NormalMaps::Relief material =
                p.relief_stage == 0 ? p.relief_map : normal_maps_.handle(*gloss_store, fx_);
            p.gloss_map = {material.material, material.fade};
            p.gloss_class = gloss_store->normal_map->material_gloss;
        }
        else if (gloss_store->gloss_map)
        {
            p.gloss_map = normal_maps_.gloss(*gloss_store, fx_);
            p.gloss_class = gloss_store->gloss_map->gloss;
            p.metal_mask = true;
        }
    }
    p.baked |= !p.lit_state && bgfx::isValid(p.gloss_map.handle) && p.target && p.target == p.picture;
}

// Whether a draw (`takes`: a lit or baked surface of the game's picture with nothing painted for its place) takes the
// contact occlusion. It is of the still things outdoors: a character or a sail passing through its cells is not in it.
bool Lighting::contact_occluded(bool takes)
{
    takes = takes && !lamps_.interior() && material_ != Material::Character && material_ != Material::Sail;
    frame_.contact_wanted += takes;
    return takes && ao_volume_ && ao_volume_->contact[0] > 0.0f;
}

// The AO volume, the lightmap, the town's walls and the rain.
void Lighting::classify_surface(DrawPrep &p)
{
    const shim::Device &device = p.device;
    const shim::LayoutInfo &layout = p.layout;
    const shim::TexStore *target = p.target;
    const shim::TexStore *picture = p.picture;
    // Under a location lightmap (relit by the town light's ratio, TownLight::ratio): no cascade (finish_lit).
    for (int stage = 0; stage < 4 && !p.lightmapped; ++stage)
        if (device.s.tss[stage][D3DTSS_COLOROP] != D3DTOP_DISABLE)
            if (const shim::TexStore *store = shim::store_of(device.s.textures[stage]); store && store->lightmap)
            {
                p.lightmapped = true;
                p.lightmap = store;
            }
    // A lightmap holds the occlusion its game painted: such a surface does not take the volume on top of it.
    const bool takes = lighting_ && layout.has_normal && target && target == picture;
    frame_.ao_wanted += takes && !p.lightmapped;
    frame_.ao_own += takes && p.lightmapped;
    p.ao = ao_volume_ && takes && !p.lightmapped;
    p.contact = contact_occluded(takes);
    p.baked |= !p.lit_state && (p.ao || p.contact);
    // A town's walls and props without a lightmap, drawn with the game's baked colours into the game picture: our
    // sun and sky relight them as the town light relights the lightmapped ground (town_light.hpp TownWallTone).
    p.town_wall = p.per_pixel && lighting_ && layout.has_normal && !p.lit_state && !p.lightmapped && target &&
                  target == picture && !lamps_.interior() && settings_.town_walls && town_light_.walls_active();
    p.baked |= p.town_wall;
    // Rain: the outdoor surfaces drawn into the game picture are wet (characters and sails keep their look); baked
    // location geometry then takes the baked variant.
    p.wet = settings_.wet_surfaces && wet_.level > 0.0f && lighting_ && layout.has_normal && target &&
            target == picture && !lamps_.interior() &&
            !(p.lit && (material_ == Material::Character || material_ == Material::Sail));
    p.baked |= !p.lit_state && p.wet;
    // Under a place's water the caustics light the baked location geometry too: a draw into the game picture outdoors
    // whose bounds reach below the water's still level takes the baked variant (the baked family has them).
    if (!p.lit_state && caustics_set() && lighting_ && layout.has_normal && target && target == picture &&
        !lamps_.interior())
        if (const DrawSphere &sphere = p.sphere_source.get();
            sphere.valid && sphere.center.y + origin_.y - sphere.radius < caustics_->water_level)
            p.baked = true;
    // A plant bent by the guess needs the lit vertex program, so baked location geometry takes the baked variant.
    p.baked |= !p.lit_state && lighting_ && target && target == picture && guesses_sway();
}

bool Lighting::guesses_sway() const
{
    return sway_ && sway_->kind == render::EffectsSway::Kind::Height && settings_.sway_guess && environment_set_;
}

void Lighting::set_environment(const environment::State &state)
{
    environment_ = state;
    environment_set_ = true;
    clouds_stale_ = true;
    interior_.set_periods(state.periods);
    // A window's colour is the game's irradiance cube looking out times the place's fill: the sky above the horizon
    // only (the cube holds no ground), whose colour the dome's mean stands for.
    interior_.set_window_sky(state.twilight, state.sky_light);
    // A room without ambient light: none for its materials, whose light the probes and the windows hold. The device's
    // ambient (SceneAmbient) stays for the draws without a game material, which take neither.
    if (!state.ambient_light)
        environment_.ambient = environment_.sky_light = environment_.sky_side = environment_.ground = glm::vec3(0.0f);
    sway_time_ = static_cast<float>(std::fmod(
        std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(), kSwaySeconds));
}

void Lighting::prepare_sway(DrawPrep &p)
{
    FfDraw &draw = p.draw;
    draw.sway = {};
    if (!sway_ || !environment_set_ || (sway_->kind == render::EffectsSway::Kind::Height && !guesses_sway()))
        return;
    // The wind's direction from world to the draw's view (row vectors, as D3D's).
    const D3DMATRIX &view = p.device.s.view;
    const glm::vec2 wind = environment_.wind_dir;
    for (int j = 0; j < 3; ++j)
        draw.sway[0][size_t(j)] = wind.x * view.m[0][j] + wind.y * view.m[2][j];
    draw.sway[0][3] = sway_->kind == render::EffectsSway::Kind::Plant    ? 1.0f
                      : sway_->kind == render::EffectsSway::Kind::Tent   ? 2.0f
                      : sway_->kind == render::EffectsSway::Kind::Height ? 3.0f
                                                                         : 4.0f;
    draw.sway[1] = {sway_time_, environment::WindStrength(environment_.wind_speed), environment_.wind_gust, 0.0f};
    if (sway_->kind == render::EffectsSway::Kind::Height)
        // The top of a plant sways a fiftieth of its height at full wind, at most 0.3 m (a palm's crown).
        draw.sway[2] = {sway_->base, 1.0f / sway_->height, std::min(0.02f * sway_->height, 0.3f), 0.0f};
    if (sway_->kind == render::EffectsSway::Kind::Foliage)
    {
        // A tree bends in its own frame: the wind in the world's xz.
        draw.sway[1][3] = sway_->speed;
        draw.sway[2] = {wind.x, wind.y, sway_->wind_scale, sway_->branch_motion};
        draw.sway[3] = {sway_->leaf_motion, sway_->detail_distance, sway_->fades ? 1.0f : 0.0f, sway_->trunk_motion};
    }
}

// The moving casters' sun shadows on a surface with its own static light (a lightmap, baked colours): an opaque
// unskinned draw into the game picture outdoors that a caster's shadow can reach. Under a relit lightmap its tone
// says how much of an open texel's light is the sun's; elsewhere kUnmeasuredSunShade stands in. The shadow lies over
// the shade the surface's own light shows (its lightmap, its colours), as it is.
bool Lighting::ground_receiver(DrawPrep &p)
{
    const shim::Device &device = p.device;
    const DWORD *rs = p.rs;
    FfDraw &draw = p.draw;
    if (!shadows_.enabled() || !weather_sun_.present || !p.target || p.target != p.picture || lamps_.interior() ||
        p.layout.skinned || p.cube_variant != 0 || !rs[D3DRS_ZWRITEENABLE] || rs[D3DRS_ALPHABLENDENABLE] ||
        device.s.proj.m[2][3] == 0.0f)
        return false;
    memcpy(draw.view.data(), &device.s.view.m[0][0], sizeof(float) * 16);
    if (!shadows_.prepare(const_cast<shim::Device &>(device), draw.view, origin_, casters_, shadow_casters_) ||
        !shadows_.casting())
        return false; // before the draw's bounds: nothing moves under the sun in most frames of most places
    const DrawSphere &sphere = p.sphere_source.get();
    if (!sphere.valid || !shadows_.shaded(sphere.center, sphere.radius))
        return false;
    draw.shadow = true;
    draw.sun_receiver.ground = true;
    draw.sun_receiver.shade = town_light_.sun_shade(p.lightmap, kUnmeasuredSunShade);
    ++frame_.ground;
    return true;
}

// The variant's common state; the alpha-tested draw without lighting is complete here (false).
bool Lighting::begin_variant(DrawPrep &p)
{
    const shim::Device &device = p.device;
    const shim::TexStore *stage0 = p.stage0;
    FfDraw &draw = p.draw;
    draw.active = true;
    draw.coverage = {stage0 ? static_cast<float>(stage0->width) : 1.0f,
                     stage0 ? static_cast<float>(stage0->height) : 1.0f, p.coverage ? 1.0f : 0.0f, 0.0f};
    if (p.coverage)
    {
        draw.state = BGFX_STATE_BLEND_ALPHA_TO_COVERAGE;
        ++frame_.coverage;
    }
    if (!p.lit && !p.baked)
    {
        draw.vs_id = vs_ff_;
        draw.fs_id = fs_coverage_;
        // The game draws its location geometry with the alpha test on: the ground under a moving caster is here.
        if (ground_receiver(p))
        {
            find_ground_shaders();
            draw.ground = true;
            draw.vs_id = vs_ground_[0];
            draw.fs_id = fs_ground_coverage_;
        }
        return false;
    }
    draw.lit = true;
    draw.vs_id = vs_lit_;
    prepare_sway(p);
    // A preset with sun shadows draws every lit and baked draw with its shadowed program (one program per draw kind
    // to prepare, not two): the draws that receive nothing bind the map unshadowed (submit()).
    draw.shadow_variant = p.per_pixel && shadows_.enabled();
    draw.ao = p.ao;
    draw.contact = p.contact;
    frame_.ao += p.ao || p.contact;
    if (p.lamp_on)
    {
        draw.lamps = true;
        draw.skinned = p.layout.skinned;
        ++frame_.lamp_lit;
    }
    if (p.wet)
    {
        draw.wet = {{{wet_.level, settings_.wet_surfaces >= 2 ? 1.0f : 0.0f, wet_.rain, 0.0f},
                     {wet_.sky[0], wet_.sky[1], wet_.sky[2], wet_.time}}};
        ++frame_.wet;
    }
    // Compound fallback also needs absolute view-to-world with lamp shadows disabled.
    {
        memcpy(draw.view.data(), &device.s.view.m[0][0], sizeof(float) * 16);
        draw.origin = origin_;
        draw.world_view = AbsoluteView(draw.view, origin_);
    }
    return true;
}

// Sun and ambient as the fixed-function pipeline would use them, and the device's point lights.
void Lighting::gather_device_lights(DrawPrep &p, DrawLights &lights)
{
    const shim::Device &device = p.device;
    FfDraw &draw = p.draw;
    fx::LightingInput &input = lights.input;
    memcpy(input.view.data(), &device.s.view.m[0][0], sizeof(float) * 16);
    D3DCOLORVALUE ambient;
    {
        const DWORD c = p.rs[D3DRS_AMBIENT];
        ambient = {((c >> 16) & 255) / 255.0f, ((c >> 8) & 255) / 255.0f, (c & 255) / 255.0f, 1.0f};
    }
    input.ambient = rgb(ambient);
    fx::PointLight *points = lights.points;
    const auto lamp_refs = p.lamp_on ? lamps_.aggregate_refs() : std::array<fx::AggregateRef, fx::kMaxShadowLamps>{};
    // A restored stateblock owns its RGB, not merely a live group ID. Reuse current faces only for unchanged geometry.
    for (const auto &entry : device.lights)
        if (entry.enabled && entry.aggregate.get())
            for (const auto &ref : lamp_refs)
                if (ref.get() && ref.get()->id == entry.aggregate.get()->id &&
                    !fx::SameAggregateGeometry(ref, entry.aggregate))
                    draw.lamps = false;
    uint32_t slot = 0;
    for (const shim::Light &entry : device.lights)
    {
        if (!entry.enabled || slot >= shim::kMaxLights)
            continue;
        const D3DLIGHT9 &l = entry.light;
        if (l.Type == D3DLIGHT_DIRECTIONAL)
        {
            if (lights.sun_slot < 0)
            {
                lights.sun_slot = static_cast<int>(slot);
                const glm::vec3 direction{l.Direction.x, l.Direction.y, l.Direction.z};
                if (const float length = glm::length(direction); length > 0.0f)
                    input.sun_dir = -direction / length;
                input.sun_diffuse = rgb(l.Diffuse);
            }
        }
        else if (draw.lamps && l.Type == D3DLIGHT_POINT &&
                 (entry.aggregate.get() ? lamps_.relit(entry.aggregate)
                                        : lamps_.relit({l.Position.x + origin_[0], l.Position.y + origin_[1],
                                                        l.Position.z + origin_[2]})))
        {
            // A captured older flicker frame overrides this lamp's payload for this draw only.
            if (entry.aggregate.get())
                for (size_t i = 0; i < lamp_refs.size(); ++i)
                    if (lamp_refs[i].get() && lamp_refs[i].get()->id == entry.aggregate.get()->id)
                        draw.aggregate_lamp_overrides[i] = entry.aggregate;
            // One of the room's lamps: the receiver lights it per pixel from the lamp grid, with its shadow.
            draw.vertex_diffuse_off |= static_cast<uint8_t>(1u << slot);
            draw.vertex_specular_off |= static_cast<uint8_t>(1u << slot);
        }
        else
        {
            size_t &point_count = lights.point_count;
            points[point_count] = point_light(l, settings_.light_falloff);
            points[point_count].aggregate = entry.aggregate;
            points[point_count].device_slot = static_cast<uint8_t>(slot);
            points[point_count].aggregate_origin = origin_;
            if (const auto *g = entry.aggregate.get())
            {
                points[point_count].range = g->support;
                points[point_count].intensity = g->shape.intensity;
                points[point_count].core = g->shape.core;
                points[point_count].width = g->shape.width;
            }
            lights.point_slot[point_count++] = static_cast<uint8_t>(slot);
        }
        ++slot;
    }
}

// The per-pixel terms (ComputeLighting) and which of them leave the vertex sum. True: a two-sided sail.
bool Lighting::compute_light_terms(DrawPrep &p, const DrawLights &lights)
{
    FfDraw &draw = p.draw;
    const fx::LightingInput &input = lights.input;
    const int sun_slot = lights.sun_slot;
    const bool lit = p.lit, per_pixel = p.per_pixel;
    fx::LightingMaterial material = fx::LightingMaterial::Stone();
    bool two_sided = false;
    if (lit)
        switch (material_)
        {
        case Material::Hull:
            material = fx::LightingMaterial::Hull();
            break;
        case Material::Sail:
            material = fx::LightingMaterial::Sail();
            two_sided = true; // also drawn one side at a time, each with its emblem
            break;
        case Material::Character:
            material = fx::LightingMaterial::Character();
            break;
        case Material::Stone:
            break;
        }
    draw.light = fx::ComputeLighting(input, material, sky_, settings_);
    auto &u = draw.light.u_fxLight;
    const bool hemisphere = per_pixel && (flags_ & fx::kLightingHemisphere);
    const bool specular = p.specular;
    // The per-pixel sun reaches a pixel by how open it is (the visibility volume, ff_fragment.sh): under a roof none
    // of it arrives, whatever the scripts say of the place's weather.
    if (!lit && per_pixel && (bgfx::isValid(p.gloss_map.handle) || p.wet) && weather_sun_.present)
    {
        // A glossy (or wet) baked surface: the bake holds the sun's light, its highlight is added per pixel
        // (ff_fragment.sh, by how open the pixel is) from the weather's sun (a baked draw has the fixed-function lights
        // off).
        fx::LightingInput sun = input;
        sun.sun_dir = weather_sun_.dir;
        sun.sun_diffuse = weather_sun_.color;
        const fx::LightingUniforms from_weather = fx::ComputeLighting(sun, material, sky_, settings_);
        for (int k = 0; k < 3; ++k)
        {
            u[0][k] = from_weather.u_fxLight[0][k];
            u[1][k] = from_weather.u_fxLight[1][k];
        }
    }
    else if (!per_pixel || sun_slot < 0 || !lit)
        u[1][0] = u[1][1] = u[1][2] = 0.0f; // the sun stays in the vertex sum (or there is none)
    else
    {
        draw.vertex_diffuse_off |= static_cast<uint8_t>(1u << sun_slot);
        if (specular)
            draw.vertex_specular_off |= static_cast<uint8_t>(1u << sun_slot);
    }
    // Lit models of an interior stand in the room's own light (the baked colours around them, ff_fragment.sh
    // ffRoomLight) instead of the weather's ambient.
    draw.hemisphere_ambient = hemisphere && lit;
    // Baked draws read it too: the AO volume takes only the occlusion their bake lacks against it (ff_fragment.sh).
    draw.room_light = draw.lamps && lamps_.room_light();
    if ((hemisphere || draw.room_light) && lit)
        draw.vertex_ambient_off = true;
    if (lit && draw.room_light && !hemisphere)
        // An interior model's ambient where the sky is seen (ff_fragment.sh, over the room light): the weather's, flat.
        for (int i = 0; i < 3; ++i)
            u[3][i] = u[4][i] = input.ambient[i];
    else if (!hemisphere || !lit)
        for (int i = 0; i < 3; ++i)
            u[3][i] = u[4][i] = 0.0f;
    if (!per_pixel || !(flags_ & fx::kLightingTranslucent))
        u[2][3] = 0.0f;
    if (!per_pixel || !(flags_ & fx::kLightingRim))
        u[5][1] = 0.0f;
    // A game's own normal map at full strength, as its materials'.
    u[5][0] =
        p.game_relief ? 1.0f : u[5][0] * p.relief_fade * (p.character ? settings_.character_relief_strength : 1.0f);
    p.game_canvas = material_ == Material::Sail && lit && per_pixel && environment_set_ &&
                    !environment_.legacy_materials && sun_slot >= 0;
    if (p.game_canvas)
    {
        // A game lit by its hours draws its sails in its material pass (Caribbean Legend):
        // the scene's light as on any surface, the sun at pbr_sail_dir_light_intensity and light through the canvas
        // at sail_cloth_params.x, both the game's defaults (0.2 and 1.4; ambient 1.0).
        constexpr float kDirect = 0.2f, kTransmission = 1.4f;
        const float exposure = environment_.exposure;
        const auto form = [exposure](const glm::vec3 &c) { return glm::sqrt(glm::max(c * exposure, 0.0f)); };
        // The scene's light as the material pass takes it (prepare_material): the device's sun stops at 1 by its
        // brightest channel, which at dusk dims and reddens it against the unclipped sky light below.
        const glm::vec3 sun = form(environment::SurfaceLight(environment_) * kDirect);
        for (int i = 0; i < 3; ++i)
            u[1][i] = sun[i];
        if (hemisphere)
        {
            const glm::vec3 above = form(environment_.ambient + environment_.sky_light);
            const glm::vec3 below = form(environment_.ambient + environment_.ground);
            for (int i = 0; i < 3; ++i)
            {
                u[3][i] = above[i];
                u[4][i] = below[i];
            }
            SetDirectionalFill(u, environment_, form);
        }
        u[3][3] = 0.0f; // no wrap: their direct light is the plain cosine
        if (u[2][3] > 0.0f)
            u[2][3] = kTransmission * std::max(settings_.sail_light, 0.0f);
    }
    return two_sided;
}

// The skin's colour reference and the relief's variant: 0 none, 1 the normal map, 2 with the parallax.
int Lighting::choose_relief_variant(DrawPrep &p, bool two_sided)
{
    const shim::Device &device = p.device;
    FfDraw &draw = p.draw;
    const bool character = p.character;
    const int relief_stage = p.relief_stage;
    const NormalMaps::Relief &relief_map = p.relief_map;
    const float relief_fade = p.relief_fade;
    const auto &u = draw.light.u_fxLight;
    const bool has_relief = (bgfx::isValid(p.normal_map) || p.game_relief) && u[5][0] > 0.0f;
    // The gloss can be ready while the normal map is pending or its strength is zero; the reference's colour always
    // comes from the stage-0 albedo, independently of relief UVs.
    if (fx::DrawNeedsSkinTone(has_relief, bgfx::isValid(p.gloss_map.handle), character && p.layout.skinned, p.stage0,
                              settings_.character_skin_colour))
    {
        shim::TexStore &atlas = *shim::store_of(device.s.textures[0]);
        draw.skin_tone = atlas.skin.tone(atlas.skin.needs_vertices() ? p.sphere_source.vertices() : DrawVertices{},
                                         std::max(atlas.width, atlas.height), atlas.name);
    }
    draw.ff = {two_sided && u[2][3] > 0.0f ? 1.0f : 0.0f, has_relief ? static_cast<float>(relief_stage) : 0.0f,
               p.game_canvas ? 1.0f : 0.0f, 0.0f};
    int relief = 0;
    if (has_relief && p.game_relief)
    {
        // Made and bound with the stages' textures (Device::bind_textures); no height, so no parallax.
        relief = 1;
        draw.pbr_maps[0] = p.game_relief;
        ++frame_.relief;
    }
    else if (has_relief)
    {
        relief = 1;
        draw.normal_map = p.normal_map;
        draw.normal_map_flags = device.sampler_flags(relief_stage, *shim::store_of(device.s.textures[relief_stage]));
        ++frame_.relief;
        // The parallax: the relief stage's map with its height (stage 0's colour texture, or stage 1's grey height
        // texture with its own heights), on coordinates that are not projected (the variant reads that stage where the
        // relief is); its depth fades in with the relief.
        // A clamp-addressed stage (a texture drawn once over its polygon, not tiled) has none: the shifted reads would
        // run off its edge into the clamped border.
        const uint32_t u = draw.normal_map_flags & BGFX_SAMPLER_U_MASK, v = draw.normal_map_flags & BGFX_SAMPLER_V_MASK;
        const bool clamped = u == BGFX_SAMPLER_U_CLAMP || u == BGFX_SAMPLER_U_BORDER || v == BGFX_SAMPLER_V_CLAMP ||
                             v == BGFX_SAMPLER_V_BORDER;
        // The cavity needs no shift: it also draws on a clamped stage 0 or with the parallax off.
        // Zero strength must disable the UV steps too: the shader's world-depth floor would otherwise turn a
        // submitted zero depth back into visible parallax. The cavity can still use the unshifted material below.
        const bool parallax = settings_.parallax != fx::ParallaxQuality::Off && settings_.parallax_strength > 0.0f &&
                              !clamped && relief_map.parallax &&
                              (!character || (settings_.character_relief == fx::CharacterRelief::Parallax &&
                                              settings_.character_parallax_depth > 0.0f));
        const bool cavity =
            settings_.relief_cavity && (!character || settings_.character_relief == fx::CharacterRelief::Parallax);
        if (bgfx::isValid(relief_map.material) && relief_map.depth > 0.0f && (parallax || cavity) &&
            !(device.s.tss[relief_stage][D3DTSS_TEXTURETRANSFORMFLAGS] & D3DTTFF_PROJECTED))
        {
            relief = 2;
            draw.parallax_variant = true;
            draw.parallax_untrusted =
                settings_.parallax != fx::ParallaxQuality::Off && !clamped && !relief_map.parallax;
            draw.material = relief_map.material;
            draw.material_flags = draw.normal_map_flags;
            // The class's own depth (stored with the height, fx::ReliefDepthTexels), the player's strength, the
            // fade-in.
            const float depth = relief_map.depth * std::clamp(settings_.parallax_strength, 0.0f, 3.0f) * relief_fade *
                                (character ? std::clamp(settings_.character_parallax_depth, 0.0f, 10.0f) : 1.0f);
            const bool occlusion = parallax && settings_.parallax == fx::ParallaxQuality::Occlusion;
            // The relief's own shadow towards the sun: occlusion mapping only, not indoors (no sun shines there).
            // Not on characters: their parallax is shallow, a shadow inside it would only crawl as they move.
            const bool self_shadow = occlusion && settings_.parallax_shadow && !lamps_.interior() && !character;
            draw.parallax = {
                depth / static_cast<float>(relief_map.width), depth / static_cast<float>(relief_map.height_texels),
                // Characters: 8 steps at every angle (their relief is two texels deep).
                !parallax   ? 0.0f
                : occlusion ? (character ? 8.0f : static_cast<float>(fx::kParallaxSteps))
                            : 1.0f,
                std::log2(static_cast<float>(std::max(relief_map.width, relief_map.height_texels))),
                self_shadow ? fx::kParallaxShadow : 0.0f, 0.0f, cavity ? fx::kReliefCavity : 0.0f,
                fx::ReliefParallaxMaxDepth(draw.relief_entry ? draw.relief_entry->relief : fx::ReliefClass::None)};
            if (draw.has_parallax())
                ++frame_.parallax;
        }
    }
    return relief;
}

// Gloss: the map's texels shape the highlight; u_fxGloss.w switches on the lamps' and the baked surfaces'
// highlights (develop's look without gloss: the lit materials' fixed highlight only). True: a baked draw takes the
// specular program.
bool Lighting::apply_gloss(DrawPrep &p)
{
    FfDraw &draw = p.draw;
    const NormalMaps::Relief &gloss_map = p.gloss_map;
    // The parallax's material, when it is bound, is the same texture (stage 0's relief); a stage 1 parallax binds stage
    // 1's at the same unit: stage 0's gloss yields to it (counted in the census).
    const bool gloss_yields = draw.parallax_variant && p.relief_stage == 1 && bgfx::isValid(gloss_map.handle);
    if (gloss_yields)
        ++frame_.gloss_yields;
    const bool glossy = !gloss_yields && bgfx::isValid(gloss_map.handle) && gloss_map.fade > 0.0f;
    if (glossy)
    {
        draw.material = gloss_map.handle;
        draw.material_flags = p.device.sampler_flags(0, *p.gloss_store);
        ++frame_.glossy;
    }
    // The metal tint: by a gloss map's metal mask (its R, u_fxGloss.y > 0); a relief's material has its height in R,
    // so there by its polished texels, their gloss (u_fxGloss.y < 0, ff_fragment.sh).
    const float metal_tint = fx::GlossMetalTint(p.gloss_class);
    draw.gloss = {glossy ? gloss_map.fade : 0.0f, glossy ? (p.metal_mask ? metal_tint : -metal_tint) : 0.0f, 0.0f,
                  gloss_ ? settings_.gloss_strength : 0.0f};
    // Wet baked surfaces take the highlights too (their gloss is the rain's, ff_wet.sh).
    return p.specular && ((gloss_ && glossy) || p.wet);
}

// A lit draw: its point lights (up to `budget`) and flashes, the sun's shadow and the program.
void Lighting::finish_lit(DrawPrep &p, const DrawLights &lights, int relief, int budget)
{
    const shim::Device &device = p.device;
    FfDraw &draw = p.draw;
    const fx::PointLight *points = lights.points;
    const size_t point_count = lights.point_count;
    const int sun_slot = lights.sun_slot;
    const bool specular = p.specular;
    // Flashes first, up to half of the budget (they exist only per pixel: their choice fades); the D3D point lights
    // take what is left, the rest of them stays in the vertex sum.
    const D3DMATRIX &w = device.s.world;
    const DrawSphere &sphere = p.sphere_source.get();
    const glm::vec3 center = sphere.valid ? sphere.center : glm::vec3{w.m[3][0], w.m[3][1], w.m[3][2]};
    fx::LightSelection flashes;
    if (!flash_lights_.empty() && budget > 1)
    {
        flashes =
            fx::SelectLights(device_flash_lights_, center, sphere.valid ? sphere.radius : 0.0f, budget / 2, true, true);
        if (flashes.count > 0)
            ++frame_.flashed;
    }
    fx::LightSelection selection;
    if (budget > 0 && point_count > 0)
    {
        uint8_t picked = 0;
        // Lights left out stay in the vertex sum, so the choice is not faded; it depends only on where the
        // draw's vertices and the lights are. Without positions the model origin stands for the draw.
        if (!sphere.valid && render::Once(bounds_reported_))
        {
            render::Log().info(
                "effects: a lit draw without vertex positions: its lights are chosen at the model origin");
        }
        const int exact_budget =
            std::any_of(points, points + point_count, [](const auto &light) { return light.aggregate.get(); })
                ? fx::kMaxPointLights
                : budget;
        selection = select(std::span(points, point_count), center, sphere.valid ? sphere.radius : 0.0f,
                           exact_budget - flashes.count, false, &picked);
        for (size_t i = 0; i < point_count; ++i)
            if (picked & (1u << i))
            {
                draw.vertex_diffuse_off |= static_cast<uint8_t>(1u << lights.point_slot[i]);
                if (specular)
                    draw.vertex_specular_off |= static_cast<uint8_t>(1u << lights.point_slot[i]);
            }
        selection.dropped = 0; // the rest is lit per vertex
    }
    for (int i = 0; i < flashes.count && selection.count < fx::kMaxPointLights; ++i)
        selection.lights[selection.count++] = flashes.lights[i];
    draw.points = fx::PackPointLights(selection, lights.input.view);
    prepare_aggregates(draw, selection, sun_slot >= 0 ? static_cast<uint8_t>(1u << sun_slot) : 0);
    // Sun shadows: lit draws into the game picture (the first one of a frame prepares the map with its camera).
    // Surfaces under a location lightmap carry the sun's shadows already (ours: the same sun, TownLight): they
    // do not receive. (Where one walks under a roof no sun shadow map is made: the sun reaches a pixel there by
    // its openness.) The same draws are what the sun's dynamic layer takes as casters (sun_lit()).
    if (p.per_pixel && sun_slot >= 0 && p.target && p.target == p.picture && !lamps_.interior() && !p.lightmapped)
    {
        memcpy(draw.view.data(), &device.s.view.m[0][0], sizeof(float) * 16);
        draw.shadow =
            shadows_.prepare(const_cast<shim::Device &>(device), draw.view, origin_, casters_, shadow_casters_);
        draw.sun_receiver.far_layer =
            !(p.device.instances && p.device.instances->kind == render::EffectsInstances::Kind::Impostor);
    }
    choose_program(p, {.lit = true,
                       .pbr = draw.pbr,
                       .needs = {.lamps = draw.lamps,
                                 .ao = draw.ao || draw.contact,
                                 .wet = p.wet,
                                 .layer = draw.layer,
                                 .interior = lamps_.interior(),
                                 .terrain = draw.terrain,
                                 .paint = draw.painted,
                                 .river = draw.river},
                       .specular = specular,
                       .relief = static_cast<uint8_t>(relief),
                       .shadow = draw.shadow_variant});
    frame_.shadowed += draw.shadow ? 1 : 0;
    ++frame_.lit;
}

// A game's own material (render::EffectsSurfaceMaterial), on every preset: lit per pixel by the sun, the ambient, the
// point lights (at least kMaterialPointLights: the material programs read no vertex sum to leave the others in) and
// the lamps, in linear light, with its highlights; its normal map with Settings::material_maps.
void Lighting::prepare_material(DrawPrep &p)
{
    constexpr int kMaterialPointLights = 4; // «Средняя»'s per-pixel lights
    const render::EffectsSurfaceMaterial &surface = *surface_;
    FfDraw &draw = p.draw;
    p.lit = true;
    p.per_pixel = true;
    p.specular = true;
    // Nothing for a painted ground without all its maps: from here on it is the model's own material.
    const std::optional<PaintedMaps> painted = surface.painted ? MapsOf(*surface.painted) : std::nullopt;
    // A surface with an occlusion of its own (its rma map's, the stage-1 map's, the vertex's, a tree's) does not take
    // the baked volume on top of it.
    const bool own_occlusion = painted || surface.rma || surface.packed_normal || surface.vertex_occlusion ||
                               (surface.occlusion_uv1 && p.device.s.textures[1]) ||
                               (surface.foliage && surface.subsurface);
    const bool takes = p.target && p.target == p.picture;
    frame_.ao_wanted += takes && !own_occlusion;
    frame_.ao_own += takes && own_occlusion;
    p.ao = ao_volume_ && takes && !own_occlusion;
    // That occlusion is the model's alone: it does not know what stands against it.
    p.contact = contact_occluded(takes && !surface.foliage);
    p.wet = settings_.wet_surfaces && wet_.level > 0.0f && p.target && p.target == p.picture && !lamps_.interior() &&
            material_ != Material::Character && material_ != Material::Sail;
    if (!begin_variant(p))
        return;
    DrawLights lights;
    gather_device_lights(p, lights);
    // The material's light is the scene environment's, linear and in scene units (its colours carry the intensity):
    // the direct light, the sky's fill above and the ground's below. Without one (a game that draws no environment)
    // the device's lights stand in, as linear light at exposure 1 (logged once).
    if (environment_set_)
    {
        lights.input.sun_dir = environment_.light_dir;
        lights.input.sun_diffuse =
            glm::sqrt(glm::max(environment::SurfaceLight(environment_) * room_sun_, glm::vec3(0.0f)));
        lights.input.ambient = glm::sqrt(glm::max(environment_.ambient + environment_.sky_light, glm::vec3(0.0f)));
    }
    else if (render::Once(environment_reported_))
        render::Log().warn("effects: a material draw without a scene environment: the device's lights at exposure 1");
    compute_light_terms(p, lights);
    // No wrap, rim, translucency or desaturation of the legacy materials; linear light (fxLightColor squares the
    // colours back); the game's normal map at full strength.
    auto &u = draw.light.u_fxLight;
    if (environment_set_)
        for (int i = 0; i < 3; ++i)
        {
            u[1][i] = lights.input.sun_diffuse[i];
            u[3][i] = lights.input.ambient[i];
            u[4][i] = std::sqrt(std::max(environment_.ambient[i] + environment_.ground[i], 0.0f));
        }
    if (environment_set_)
        SetDirectionalFill(u, environment_, LinearForm);
    else if (!(flags_ & fx::kLightingHemisphere))
        for (int i = 0; i < 3; ++i)
            u[3][i] = u[4][i] = lights.input.ambient[i];
    u[2][3] = u[3][3] = 0.0f;
    u[5] = {1.0f, 0.0f, 0.0f, 1.0f};
    draw.ff = {};
    prepare_river(p, surface);
    const bool normal = settings_.material_maps && (surface.normal || painted) && !draw.river;
    draw.pbr = true;
    const bool puddle = surface.puddle_mask && surface.puddle_normal && !surface.layers;
    const bool foliage = surface.foliage && surface.subsurface;
    draw.pbr_maps = {normal ? surface.normal : nullptr,
                     surface.packed_normal ? surface.normal : surface.rma,
                     foliage ? surface.subsurface : surface.emission,
                     nullptr,
                     puddle ? surface.puddle_mask : nullptr,
                     puddle ? surface.puddle_normal : nullptr,
                     nullptr};
    const bool occlusion = surface.occlusion_uv1 && p.device.s.textures[1];
    const float exposure = environment_set_ ? environment_.exposure : 1.0f;
    const float emission = environment_set_ ? environment_.emission : 1.0f;
    draw.pbr_uniform = {surface.roughness,
                        surface.metallic,
                        surface.packed_normal ? 2.0f
                        : surface.rma         ? 1.0f
                                              : 0.0f,
                        occlusion ? 1.0f : 0.0f,
                        exposure,
                        surface.emission ? surface.emission_strength * emission : 0.0f,
                        puddle ? 1.0f : 0.0f,
                        surface.normal_y_against_v ? -1.0f : 1.0f,
                        p.device.instances ? 1.0f : 0.0f,
                        surface.vertex_occlusion ? 1.0f : 0.0f,
                        surface.two_sided ? 1.0f : 0.0f,
                        foliage ? surface.foliage->mip_bias : 0.0f};
    if (foliage)
    {
        const render::EffectsFoliageLook &f = *surface.foliage;
        draw.pbr_uniform[5] = 0.0f; // the emission stage holds the subsurface map
        std::copy_n(std::array<float, 8>{f.brightness, f.saturation, f.contrast, f.ao_strength, f.roughness_scale,
                                         f.normal_strength, f.transmission, 1.0f}
                        .data(),
                    8, draw.pbr_uniform.begin() + 12);
        std::copy_n(
            std::array<float, 8>{
                f.shade_ao_strength.value_or(-1.0f),
                p.device.instances && p.device.instances->kind == render::EffectsInstances::Kind::Impostor ? 0.0f
                                                                                                           : 1.0f,
                0.0f, 0.0f, f.crown_color[0], f.crown_color[1], f.crown_color[2], f.crown_strength}
                .data(),
            8, draw.pbr_uniform.begin() + 36);
    }
    else
    {
        std::fill(draw.pbr_uniform.begin() + 12, draw.pbr_uniform.begin() + 20, 0.0f);
        std::fill(draw.pbr_uniform.begin() + 36, draw.pbr_uniform.end(), 0.0f);
    }
    if (draw.river)
    {
        draw.pbr_uniform[12] = sway_time_;
        draw.pbr_uniform[13] = surface.river_flow;
    }
    std::copy(surface.albedo_uv.begin(), surface.albedo_uv.end(), draw.pbr_uniform.begin() + 20);
    // The sea's wetness on a shore material: the level and look of the game's numbers (fs_ff_pbr.sc u_fxPbr[6..7]).
    const bool shore_wet = surface.shore_wetness && shore_wetness_ &&
                           shore_wetness_frame_ + 1 >= shim::Context::instance().submitted_frames();
    if (shore_wet)
    {
        const render::EffectsShoreWetness &w = *shore_wetness_;
        std::copy_n(std::array<float, 8>{w.water_level, w.edge, w.darkening, w.roughness, 1.0f / (w.speed * w.drying),
                                         1.0f / (w.speed * w.film_drying), 1.0f, 0.0f}
                        .data(),
                    8, draw.pbr_uniform.begin() + 24);
        // Where the history covers the pixel it replaces the resting state (u_fxPbr[8], unit 8).
        if (const ShoreWetness::History *history = current_shore_history())
            std::copy_n(
                std::array<float, 4>{history->origin_x, history->origin_z, 1.0f / history->side, ShoreWetness::kStep}
                    .data(),
                4, draw.pbr_uniform.begin() + 32);
        else
            std::fill(draw.pbr_uniform.begin() + 32, draw.pbr_uniform.begin() + 36, 0.0f);
    }
    else
        std::fill(draw.pbr_uniform.begin() + 24, draw.pbr_uniform.begin() + 36, 0.0f);
    prepare_character_wet(draw, surface);
    draw.layer = draw.painted = false;
    if (surface.painted)
    {
        draw.vs_id = vs_lit_painted_; // its vertices need it whatever draws them
        if (painted)
        {
            draw.painted = true;
            draw.painted_maps = *painted;
            draw.pbr_maps = {};
        }
    }
    else if (surface.layers)
    {
        if (second_coordinates(p))
            prepare_layers(p, normal);
        else if (render::Once(layer_coordinates_reported_))
            render::Log().error("materials: a layered material's draw has no plain second texture coordinates for "
                                "its mask: drawn as its base");
    }
    if (!draw.river)
        prepare_terrain(p, surface);
    finish_lit(p, lights, normal ? 1 : 0, std::max(budget_, kMaterialPointLights));
    if (draw.layer)
        draw.light.u_fxLight[5][0] = surface.normal_strength;
}

// Running water (EffectsSurfaceMaterial::river): outdoors, with its strip's numbers on the second texture coordinates
// or a plain strip's flow.
void Lighting::prepare_river(DrawPrep &p, const render::EffectsSurfaceMaterial &surface)
{
    p.draw.river = surface.river && !lamps_.interior() && !p.layout.skinned &&
                   (surface.river_flow != 0.0f || second_coordinates(p));
    if (surface.river && !p.draw.river && render::Once(river_reported_))
        render::Log().error("materials: running water indoors, skinned or without plain second texture coordinates: "
                            "drawn as a still surface");
}

// An object that blends into the ground (Caribbean Legend's terrain blending, «Высокая»): outdoors, a plain static
// material, where the ground's clip of this frame covers it; asks for the clip otherwise. Without the clip it draws
// its own foot (the normal state far from the camera), so nothing is said.
void Lighting::prepare_terrain(DrawPrep &p, const render::EffectsSurfaceMaterial &surface)
{
    FfDraw &draw = p.draw;
    draw.terrain = false;
    if (!surface.terrain_blending || !settings_.terrain_blending || draw.layer || draw.painted || p.layout.skinned ||
        !p.target || p.target != p.picture || lamps_.interior())
        return;
    auto &device = const_cast<shim::Device &>(p.device);
    terrain_clip_.want();
    shadow_volumes(device); // the frame's clip, before this draw reads it
    const TerrainClip::Bound *clip = terrain_clip_.bound();
    if (!clip)
        return;
    const render::EffectsTerrainBlending &b = *surface.terrain_blending;
    draw.terrain = true;
    draw.terrain_clip = clip->texture;
    draw.terrain_uniform = {clip->origin_x,
                            clip->origin_z,
                            1.0f / TerrainClip::kSide,
                            clip->base,
                            b.height,
                            b.strength,
                            b.noise,
                            b.depth,
                            b.preserve_luminance,
                            TerrainClip::kRange,
                            float(TerrainClip::kSize),
                            clip->rows_against_z ? 1.0f : 0.0f};
    device.note_read(clip->texture);
}

void Lighting::bind_terrain(const FfDraw &draw)
{
    if (!bgfx::isValid(u_terrain_))
    {
        u_terrain_ = bgfx::createUniform("u_fxTerrain", bgfx::UniformType::Vec4, 3);
        s_terrain_ = bgfx::createUniform("s_fxTerrainClip", bgfx::UniformType::Sampler);
    }
    bgfx::setUniform(u_terrain_, draw.terrain_uniform.data(), 3);
    bgfx::setTexture(fx::kTerrainClipStage, s_terrain_, draw.terrain_clip, BGFX_SAMPLER_POINT | BGFX_SAMPLER_UVW_CLAMP);
}

// A character's wetness by Caribbean Legend's rule, once a frame: at each of 32 heights from its feet it rises with the
// water's contact (soft over the edge) at the game's speed and dries over its drying time.
void Lighting::prepare_character_wet(FfDraw &draw, const render::EffectsSurfaceMaterial &surface)
{
    const uint32_t frame = shim::Context::instance().submitted_frames();
    if (!surface.characters_wetness || !character_water_ || !characters_wetness_ ||
        characters_wetness_frame_ + 1 < frame || character_water_->height <= 0.0f)
        return;
    const render::EffectsCharactersWetness &w = *characters_wetness_;
    const render::EffectsCharacterWater &water = *character_water_;
    CharacterWet &state = character_wet_[water.identity];
    if (state.frame != frame)
    {
        state.frame = frame;
        const float rise = 1.0f - std::exp(-w.speed * characters_dt_);
        const float dry = characters_dt_ / w.drying;
        for (size_t i = 0; i < state.heights.size(); ++i)
        {
            const float height = water.feet + water.height * float(i) / float(state.heights.size() - 1);
            const float t = std::clamp((water.water - height + w.edge) / (2.0f * w.edge), 0.0f, 1.0f);
            const float contact = t * t * (3.0f - 2.0f * t);
            float &wet = state.heights[i];
            wet = std::clamp(wet + contact * rise * (1.0f - wet) - (1.0f - contact) * dry, 0.0f, 1.0f);
        }
    }
    std::copy(state.heights.begin(), state.heights.end(), draw.character_wet.begin());
    std::copy_n(std::array<float, 4>{water.feet, 1.0f / water.height, w.darkening, w.roughness}.data(), 4,
                draw.character_wet.begin() + 32);
    draw.pbr_uniform[31] = 1.0f;
}

// The mask of a layered material spans the place on the models' second texture coordinates (Caribbean Legend's layered
// program reads it there), which the vertex program passes as stage 1's: they must be the vertices' own second set.
bool Lighting::second_coordinates(const DrawPrep &p)
{
    const DWORD index = p.device.s.tss[1][D3DTSS_TEXCOORDINDEX];
    return p.layout.texcoord_count >= 2 && index == 1 && (p.device.s.tss[1][D3DTSS_TEXTURETRANSFORMFLAGS] & 0xFF) == 0;
}

// A layered material: its mask on unit 1 in place of the occlusion, the arrays of the kinds the preset draws on units
// 2-4 in place of the emission and the stages' fades (the material programs read neither), each layer's share of a
// kind zero where the array has no such layer or is not there yet: the base shows through.
void Lighting::prepare_layers(DrawPrep &p, bool normal)
{
    const render::EffectsSurfaceMaterial &surface = *surface_;
    FfDraw &draw = p.draw;
    draw.layer = true;
    draw.pbr_maps[3] = surface.layer_mask;
    if (draw.pbr_uniform[3] > 0.5f) // the model's stage 1 multiplies the blend, as on every material
        draw.pbr_maps[6] = p.device.s.textures[1];
    if (surface.emission && render::Once(layer_emission_reported_))
        render::Log().warn("materials: the emission of a layered material is not drawn");
    draw.pbr_uniform[5] = 0.0f; // no emission
    std::array<float, 16> &u = draw.layer_uniform;
    u = {};
    std::copy(surface.layer_tiling.begin(), surface.layer_tiling.end(), u.begin());
    for (const render::EffectsLayerKind kind :
         {render::EffectsLayerKind::Albedo, render::EffectsLayerKind::Rma, render::EffectsLayerKind::Normal})
    {
        const size_t k = size_t(kind);
        draw.layer_arrays[k] = BGFX_INVALID_HANDLE;
        // The layers' rma and normal maps lean on the base's: without it the material reads none of that kind.
        if ((kind == render::EffectsLayerKind::Rma && !surface.rma) ||
            (kind == render::EffectsLayerKind::Normal && !normal))
            continue;
        const render::EffectsLayerSet::Array &array = surface.layers->array(kind);
        draw.layer_arrays[k] = array.handle;
        for (size_t layer = 0; layer < 3; ++layer)
            u[4 * (k + 1) + layer] = bgfx::isValid(array.handle) && array.present[layer] ? 1.0f : 0.0f;
    }
}

// A baked draw: its dynamic lights, the town wall's or the ground's sun shadows and the program.
void Lighting::finish_baked(DrawPrep &p, const DrawLights &lights, int relief, bool baked_specular)
{
    const shim::Device &device = p.device;
    FfDraw &draw = p.draw;
    draw.points = fx::PackPointLights(p.baked_lights, lights.input.view);
    prepare_aggregates(draw, p.baked_lights);
    // Both geometry mismatch and upload failure can disable the lamps after the original carried-light filter.
    // Reselect the complete independent list so a torch formerly represented by its own shadow slot survives.
    if (p.lamp_on && !draw.lamps && budget_ > 0 && !dynamic_lights_.empty())
        if (const DrawSphere &sphere = p.sphere_source.get(); sphere.valid)
        {
            uint8_t ignored = 0;
            const auto raw = select(device_dynamic_lights_, sphere.center, sphere.radius, budget_, true, &ignored);
            draw.points = fx::PackPointLights(raw, lights.input.view);
        }
    if (p.town_wall)
    {
        draw.town_wall = true;
        ++frame_.town_walls;
        // They receive both layers (the place's still geometry casts into the static one from its tiles).
        if (settings_.shadows != fx::ShadowQuality::Off && weather_sun_.present)
        {
            memcpy(draw.view.data(), &device.s.view.m[0][0], sizeof(float) * 16);
            draw.shadow =
                shadows_.prepare(const_cast<shim::Device &>(device), draw.view, origin_, casters_, shadow_casters_);
            const DrawSphere &sphere = p.sphere_source.get();
            draw.sun_receiver.dynamic_reaches =
                draw.shadow && (!sphere.valid || shadows_.shaded(sphere.center, sphere.radius));
        }
        if (draw.view == std::array<float, 16>{})
            memcpy(draw.view.data(), &device.s.view.m[0][0], sizeof(float) * 16);
    }
    else
        ground_receiver(p);
    frame_.shadowed += draw.shadow ? 1 : 0;
    choose_program(
        p, {.lit = false,
            .needs = {.lamps = draw.lamps, .ao = draw.ao || draw.contact, .town_wall = draw.town_wall, .wet = p.wet},
            .specular = baked_specular,
            .relief = static_cast<uint8_t>(relief),
            .shadow = draw.shadow_variant});
    ++frame_.baked;
}

// The program of a lit or baked draw: `facts` completed with the place, the setup and the settings.
void Lighting::choose_program(DrawPrep &p, DrawFacts facts)
{
    facts.interior = lamps_.interior();
    facts.sun_shadow = p.draw.shadow;
    facts.setup = p.setup;
    facts.specialised_on = settings_.ff_specialised;
    const FfChoice choice = ChooseProgram(facts);
    const FfProgram &program = choice.program;
    FfDraw &draw = p.draw;
    draw.family = program.family;
    draw.specialised = choice.specialised.has_value();
    draw.fs_id = choice.specialised
                     ? fs_specialised_[*choice.specialised]
                     : fs_[static_cast<size_t>(program.family)][program.specular][program.relief][program.shadow];
}

const char *Lighting::ParallaxMissName(ParallaxMiss miss)
{
    static const char *const names[] = {"no relief by its class",
                                        "ported shader",
                                        "decal",
                                        "pretransformed",
                                        "no vertex normals",
                                        "cube map",
                                        "character",
                                        "switched off",
                                        "stage 1 height texture without a height",
                                        "map not ready",
                                        "map without height",
                                        "projected coordinates",
                                        "clamp-addressed",
                                        "no relief on the draw",
                                        "its class takes none, too few trusted texels or excluded",
                                        "other"};
    static_assert(std::size(names) == kParallaxMisses);
    return names[static_cast<int>(miss)];
}

void Lighting::census(const shim::Device &device, const shim::LayoutInfo &layout, bool ported, bool decal,
                      uint32_t cube_variant, const FfDraw &draw)
{
    if (!render::DetailedDiagnostics())
        return;
    const shim::TexStore *s0 = shim::store_of(device.s.textures[0]);
    if (!s0 || s0->kind != shim::TexKind::Tex2D || device.s.tss[0][D3DTSS_COLOROP] == D3DTOP_DISABLE)
        return; // untextured
    // The relief's stage: stage 1's grey height texture when it took the draw, else stage 0's colour texture.
    const shim::TexStore *s1 = shim::store_of(device.s.textures[1]);
    const bool stage1 = s1 && s1->normal_map && device.s.tss[1][D3DTSS_COLOROP] != D3DTOP_DISABLE &&
                        (!draw.relief_entry || draw.relief_entry == s1->normal_map.get());
    const int stage = stage1 ? 1 : 0;
    const shim::TexStore &texture = stage1 ? *s1 : *s0;
    if (draw.has_parallax())
    {
        // Only actual offset/POM submission, not the shared cavity-only shader variant.
        cover(texture, texture.normal_map->relief, kCoverageParallax);
        return;
    }
    const uint32_t flags = device.sampler_flags(stage, texture);
    const uint32_t u = flags & BGFX_SAMPLER_U_MASK, v = flags & BGFX_SAMPLER_V_MASK;
    const NormalMapEntry *entry = texture.normal_map.get();
    ParallaxMiss miss = ParallaxMiss::Other;
    if (!entry)
        miss = ParallaxMiss::NoReliefClass;
    else if (ported)
        miss = ParallaxMiss::Ported;
    else if (decal)
        miss = ParallaxMiss::Decal;
    else if (layout.rhw)
        miss = ParallaxMiss::Pretransformed;
    else if (!layout.has_normal)
        miss = ParallaxMiss::NoNormals;
    else if (cube_variant != 0)
        miss = ParallaxMiss::Cube;
    else if (device.s.rs[D3DRS_LIGHTING] && material_ == Material::Character &&
             settings_.character_relief != fx::CharacterRelief::Parallax)
        miss = ParallaxMiss::Character;
    else if (!lighting_ || !(flags_ & fx::kLightingNormalMap) ||
             (settings_.parallax == fx::ParallaxQuality::Off || settings_.parallax_strength <= 0.0f))
        miss = ParallaxMiss::Off;
    else if (entry->state != NormalMapEntry::Uploaded)
        miss = ParallaxMiss::NotReady;
    else if (!bgfx::isValid(entry->material) || entry->depth <= 0.0f)
        miss = stage1 ? ParallaxMiss::Stage1 : ParallaxMiss::NoHeight;
    else if (device.s.tss[stage][D3DTSS_TEXTURETRANSFORMFLAGS] & D3DTTFF_PROJECTED)
        miss = ParallaxMiss::Projected;
    else if (u == BGFX_SAMPLER_U_CLAMP || u == BGFX_SAMPLER_U_BORDER || v == BGFX_SAMPLER_V_CLAMP ||
             v == BGFX_SAMPLER_V_BORDER)
        miss = ParallaxMiss::Clamped;
    else if (!bgfx::isValid(draw.normal_map))
        miss = ParallaxMiss::NoRelief;
    else if (draw.parallax_untrusted)
        miss = ParallaxMiss::NotTrusted;
    ++frame_.parallax_miss[static_cast<size_t>(miss)];
    cover(texture, entry ? entry->relief : fx::ReliefClass::None, static_cast<uint8_t>(miss));
}

void Lighting::cover(const shim::TexStore &texture, fx::ReliefClass relief, uint8_t status)
{
    if (texture.name.empty())
        return; // not a game file (render targets, the renderer's own textures)
    auto [it, added] = parallax_coverage_.try_emplace(texture.serial);
    Coverage &c = it->second;
    if (added)
        c.name = texture.name;
    // A texture that drew with the parallax in the window counts with it (its other draws may be clamped, decals...).
    const bool parallax = status == kCoverageParallax;
    if (parallax)
        c.parallax_frame = census_frame_;
    c.seen |= 1u << (parallax ? 31 : status);
    if ((added || c.relief != relief) && relief == fx::ReliefClass::None)
        c.rule = fx::ClassifyTextureName(c.name).rule;
    c.relief = relief;
    c.status = !parallax && c.parallax_frame && census_frame_ - c.parallax_frame < kCoverageFrames ? kCoverageParallax
                                                                                                   : status;
    c.frame = census_frame_;
}

// One line per texture whose set of reasons changed since its last line (a texture drawn with two reasons in a window
// is one line, not one per draw).
void Lighting::log_texture(Coverage &c)
{
    std::string reasons;
    if (c.seen & (1u << 31))
        reasons = "parallax";
    for (size_t i = 0; i < kParallaxMisses; ++i)
        if (c.seen & (1u << i))
            reasons += std::string(reasons.empty() ? "" : ", ") +
                       "no parallax: " + ParallaxMissName(static_cast<ParallaxMiss>(i));
    render::Log().info("effects parallax: texture {} ({}): {}{}{}", c.name, fx::ReliefClassName(c.relief), reasons,
                       c.rule && c.relief == fx::ReliefClass::None ? ", rule " : "",
                       c.rule && c.relief == fx::ReliefClass::None ? c.rule : "");
    c.logged = c.seen;
}

void Lighting::log_coverage()
{
    // Per class: textures with the parallax, without it, and why (by reason; a class without relief by its rules).
    struct Row
    {
        uint32_t with = 0, without = 0;
        std::vector<std::pair<std::string, uint32_t>> reasons;
    };
    std::array<Row, static_cast<size_t>(fx::ReliefClass::Character) + 1> rows{};
    for (auto it = parallax_coverage_.begin(); it != parallax_coverage_.end();)
    {
        Coverage &c = it->second;
        if (census_frame_ - c.frame >= 10 * kCoverageFrames)
        {
            it = parallax_coverage_.erase(it); // not drawn for a long while (another location)
            continue;
        }
        if (census_frame_ - c.frame < kCoverageFrames)
        {
            if (c.seen != c.logged)
                log_texture(c);
            Row &row = rows[static_cast<size_t>(c.relief)];
            if (c.status == kCoverageParallax)
                ++row.with;
            else
            {
                ++row.without;
                const std::string reason = c.relief == fx::ReliefClass::None && c.rule
                                               ? std::string("rule ") + c.rule
                                               : ParallaxMissName(static_cast<ParallaxMiss>(c.status));
                const auto found = std::find_if(row.reasons.begin(), row.reasons.end(),
                                                [&](const auto &r) { return r.first == reason; });
                if (found == row.reasons.end())
                    row.reasons.emplace_back(reason, 1);
                else
                    ++found->second;
            }
        }
        c.seen = 0; // the next window's census starts empty
        ++it;
    }
    std::string table;
    for (size_t i = 0; i < rows.size(); ++i)
    {
        Row &row = rows[i];
        if (!row.with && !row.without)
            continue;
        std::sort(row.reasons.begin(), row.reasons.end(), [](const auto &a, const auto &b) {
            return a.second != b.second ? a.second > b.second : a.first < b.first;
        });
        std::string reasons;
        for (const auto &[reason, n] : row.reasons)
            reasons += (reasons.empty() ? "" : ", ") + reason + " " + std::to_string(n);
        table += std::string(table.empty() ? "" : "; ") + fx::ReliefClassName(static_cast<fx::ReliefClass>(i)) + " " +
                 std::to_string(row.with) + " with, " + std::to_string(row.without) + " without" +
                 (reasons.empty() ? "" : " (" + reasons + ")");
    }
    if (table.empty() || table == logged_coverage_)
        return;
    logged_coverage_ = table;
    render::Log().info("effects parallax coverage, textures drawn in the last {} frames: {}", kCoverageFrames, table);
}

void Lighting::bind_layers(const FfDraw &draw)
{
    if (!bgfx::isValid(u_layer_))
    {
        u_layer_ = bgfx::createUniform("u_fxLayer", bgfx::UniformType::Vec4, 4);
        const char *names[] = {"s_fxLayerMask", "s_fxLayerAlbedo", "s_fxLayerMaterial", "s_fxLayerNormal",
                               "s_fxLayerStage1"};
        for (size_t i = 0; i < s_layer_.size(); ++i)
            s_layer_[i] = bgfx::createUniform(names[i], bgfx::UniformType::Sampler);
    }
    if (!bgfx::isValid(empty_layers_))
    {
        // An array the shader may read with no weight: one black texel per layer.
        const bgfx::Memory *texels = bgfx::alloc(3 * 4);
        std::memset(texels->data, 0, texels->size);
        empty_layers_ = bgfx::createTexture2D(1, 1, false, 3, bgfx::TextureFormat::RGBA8, BGFX_TEXTURE_NONE, texels);
    }
    bgfx::setUniform(u_layer_, draw.layer_uniform.data(), 4);
    // Without a mask no layer has a share (GEOM::LoadLayers): any texture satisfies the sampler.
    bgfx::setTexture(1, s_layer_[0],
                     bgfx::isValid(draw.layer_mask) ? draw.layer_mask : shim::Context::instance().missing_texture(),
                     draw.layer_mask_flags);
    for (size_t k = 0; k < draw.layer_arrays.size(); ++k)
        bgfx::setTexture(uint8_t(2 + k), s_layer_[k + 1],
                         bgfx::isValid(draw.layer_arrays[k]) ? draw.layer_arrays[k] : empty_layers_, draw.layer_flags);
    // Read only with u_fxPbr[0].w; otherwise any 2D texture satisfies the sampler.
    bgfx::setTexture(fx::kLayerStage1Stage, s_layer_[4],
                     bgfx::isValid(draw.layer_stage1) ? draw.layer_stage1 : shim::Context::instance().missing_texture(),
                     draw.layer_stage1_flags);
}

void Lighting::submit(const FfDraw &draw)
{
    if (draw.port_lit)
    {
        fx_.Apply(draw.light);
        if (draw.shadow)
            shadows_.bind(draw.view, draw.sun_receiver);
        else if (draw.shadow_variant)
            shadows_.bind_unshadowed();
        if (draw.shadow || draw.shadow_variant)
            bind_clouds(draw.view, origin_);
        return;
    }
    if (!bgfx::isValid(u_coverage_))
    {
        u_coverage_ = bgfx::createUniform("u_fxCoverage", bgfx::UniformType::Vec4);
        u_ff_ = bgfx::createUniform("u_fxFf", bgfx::UniformType::Vec4);
        u_wet_ = bgfx::createUniform("u_fxWet", bgfx::UniformType::Vec4, 2);
    }
    bgfx::setUniform(u_coverage_, draw.coverage.data());
    if (!draw.lit)
    {
        if (draw.ground)
            shadows_.bind(draw.view, draw.sun_receiver); // the coverage twin of the ground variant
        return;
    }
    // The uniforms and textures of the blocks the draw's program family compiles, with their "off" values where this
    // draw does not use a block its family has.
    const FfBlocks &blocks = kFfFamilyRows[static_cast<size_t>(draw.family)].blocks;
    bgfx::setUniform(u_ff_, draw.ff.data());
    bind_sway(draw.sway);
    if (blocks.wet)
        bgfx::setUniform(u_wet_, draw.wet.data(), 2);
    fx_.Apply(draw.light);
    fx_.Apply(draw.points);
    if (bgfx::isValid(draw.normal_map))
        fx_.BindNormalMap(draw.normal_map, draw.normal_map_flags);
    if (!bgfx::isValid(u_gloss_))
        u_gloss_ = bgfx::createUniform("u_fxGloss", bgfx::UniformType::Vec4);
    if (!bgfx::isValid(u_skin_tone_))
        u_skin_tone_ = bgfx::createUniform("u_fxSkinTone", bgfx::UniformType::Vec4, 2);
    bgfx::setUniform(u_skin_tone_, draw.skin_tone.data(), 2);
    bgfx::setUniform(u_gloss_, draw.gloss.data());
    if (bgfx::isValid(draw.material))
        fx_.BindMaterial(draw.material, draw.material_flags);
    if (draw.pbr)
    {
        if (!bgfx::isValid(u_pbr_))
        {
            u_pbr_ = bgfx::createUniform("u_fxPbr", bgfx::UniformType::Vec4, 11);
            s_emission_ = bgfx::createUniform("s_fxEmission", bgfx::UniformType::Sampler);
        }
        bgfx::setUniform(u_pbr_, draw.pbr_uniform.data(), 11);
        if (draw.pbr_uniform[31] > 0.5f)
        {
            if (!bgfx::isValid(u_character_wet_))
                u_character_wet_ = bgfx::createUniform("u_fxCharWet", bgfx::UniformType::Vec4, 9);
            bgfx::setUniform(u_character_wet_, draw.character_wet.data(), 9);
        }
        if (draw.layer)
            bind_layers(draw);
        else if (draw.painted)
            painted_binding_.bind(draw.painted_maps, draw.layer_flags);
        else if (bgfx::isValid(draw.emission))
            bgfx::setTexture(fx::kEmissionStage, s_emission_, draw.emission, draw.emission_flags);
        if (bgfx::isValid(draw.puddle_mask) && bgfx::isValid(draw.puddle_normal))
        {
            if (!bgfx::isValid(s_puddle_mask_))
            {
                s_puddle_mask_ = bgfx::createUniform("s_fxPuddleMask", bgfx::UniformType::Sampler);
                s_puddle_normal_ = bgfx::createUniform("s_fxPuddleNormal", bgfx::UniformType::Sampler);
            }
            bgfx::setTexture(fx::kPuddleMaskStage, s_puddle_mask_, draw.puddle_mask, draw.puddle_mask_flags);
            bgfx::setTexture(fx::kPuddleNormalStage, s_puddle_normal_, draw.puddle_normal, draw.puddle_normal_flags);
        }
    }
    if (draw.parallax_variant)
        fx_.SetParallax(draw.parallax);
    if (draw.shadow)
        shadows_.bind(draw.view, draw.sun_receiver);
    else if (draw.shadow_variant)
        shadows_.bind_unshadowed();
    if (draw.shadow || draw.shadow_variant)
        bind_clouds(draw.view, origin_);
    if (blocks.ao)
        bind_ao_volume(draw);
    bind_unit12(blocks);
    bind_visibility(draw);
    if (blocks.town_wall)
        bind_town_wall(draw);
    lamps_.bind_view(draw.world_view);
    if (blocks.lamps)
        lamps_.bind(draw.lamps, draw.room_light, draw.skinned,
                    draw.shadow           ? LampShadows::SunUnit::Read
                    : draw.shadow_variant ? LampShadows::SunUnit::Bound
                                          : LampShadows::SunUnit::Free,
                    draw.aggregate_lamps, draw.aggregate_lamp_overrides);
    bind_unit8(draw, kFfFamilyRows[static_cast<size_t>(draw.family)]);
    if (blocks.terrain)
        bind_terrain(draw);
    if (!bgfx::isValid(s_aggregate_))
        s_aggregate_ = bgfx::createUniform("s_fxAggregate", bgfx::UniformType::Sampler);
    if (!bgfx::isValid(aggregate_open_))
    {
        const std::array<uint8_t, 4> zero{};
        aggregate_open_ =
            bgfx::createTexture2D(1, 1, false, 1, bgfx::TextureFormat::RGBA8,
                                  BGFX_SAMPLER_POINT | BGFX_SAMPLER_UVW_CLAMP, bgfx::copy(zero.data(), sizeof(zero)));
    }
    bgfx::setTexture(fx::kAggregateStage, s_aggregate_, draw.aggregate ? draw.aggregate->texture : aggregate_open_,
                     BGFX_SAMPLER_POINT | BGFX_SAMPLER_UVW_CLAMP);
}

void Lighting::bind_clouds(const std::array<float, 16> &view, const glm::vec3 &origin)
{
    if (!bgfx::isValid(u_clouds_))
        u_clouds_ = bgfx::createUniform("u_fxClouds", bgfx::UniformType::Vec4, 3);
    if (view != clouds_view_ || origin != clouds_origin_ || clouds_stale_)
    {
        clouds_view_ = view;
        clouds_origin_ = origin;
        clouds_stale_ = false;
        fx::CloudShadeInput input;
        if (settings_.cloud_shadows && environment_set_ && environment_.sky && environment_.light_is_sun)
        {
            input.sun_dir = environment_.light_dir;
            input.cover = environment_.cloud_shade_cover;
            input.sun_shown = environment_.DiscShown() * (1.0f - environment_.overcast);
            input.shift = environment_.cloud_shade_shift;
        }
        clouds_ = fx::CloudShadeUniform(input, view, origin);
    }
    bgfx::setUniform(u_clouds_, clouds_.data(), 3);
}

void Lighting::bind_sea_clouds(const shim::Device &device)
{
    static constexpr std::array<float, 16> kWorldAxes{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    const D3DMATRIX &v = device.s.view;
    glm::vec3 eye{}; // absolute, like the lamps
    for (int j = 0; j < 3; ++j)
        eye[j] = origin_[j] - (v.m[3][0] * v.m[j][0] + v.m[3][1] * v.m[j][1] + v.m[3][2] * v.m[j][2]);
    bind_clouds(kWorldAxes, eye);
}

void Lighting::submit_ground(const FfDraw &draw)
{
    shadows_.bind(draw.view, draw.sun_receiver);
}

bool Lighting::shadow_volumes(shim::Device &device)
{
    if (!lighting_)
        return false;
    const shim::TexStore *picture = device.back_color ? device.back_color->store.get() : nullptr;
    const shim::TexStore *target = device.rt ? device.rt->store.get() : nullptr;
    if (!target || target != picture)
        return false;
    // The traversal asks for every node and object the camera rejects: the lights are asked once a frame.
    if (shadow_volumes_prepared_)
        return shadow_casters_.volumes() != 0;
    shadow_volumes_prepared_ = true;
    {
        std::array<float, 16> view_proj;
        bx::mtxMul(view_proj.data(), &device.s.view.m[0][0], &device.s.proj.m[0][0]);
        shadow_casters_.set_camera(view_proj, origin_);
    }
    // The same calls the first receiver of the frame makes (prepare()): whichever comes first prepares the maps.
    const D3DMATRIX &v = device.s.view;
    glm::vec3 eye{}; // absolute, like the lamps
    for (int j = 0; j < 3; ++j)
        eye[j] = origin_[j] - (v.m[3][0] * v.m[j][0] + v.m[3][1] * v.m[j][1] + v.m[3][2] * v.m[j][2]);
    if (lamps_.enabled())
        lamps_.prepare(device, CameraLampView(device, eye), casters_, shadow_casters_);
    if ((flags_ & fx::kLightingPerPixel) && shadows_.enabled() && !lamps_.interior())
    {
        std::array<float, 16> view;
        memcpy(view.data(), &device.s.view.m[0][0], sizeof(float) * 16);
        shadows_.prepare(device, view, origin_, casters_, shadow_casters_);
    }
    if (settings_.terrain_blending && !lamps_.interior())
        terrain_clip_.prepare(device, shadow_casters_, eye, shim::Context::instance().submitted_frames());
    return shadow_casters_.volumes() != 0;
}

bool Lighting::sun_lit(const shim::Device &device) const
{
    if (!device.s.rs[D3DRS_LIGHTING])
        return false;
    for (int stage = 0; stage < 4; ++stage)
        if (device.s.tss[stage][D3DTSS_COLOROP] != D3DTOP_DISABLE)
            if (const shim::TexStore *store = shim::store_of(device.s.textures[stage]); store && store->lightmap)
                return false;
    return std::any_of(device.lights.begin(), device.lights.end(),
                       [](const auto &entry) { return entry.enabled && entry.light.Type == D3DLIGHT_DIRECTIONAL; });
}

namespace
{
// A location's AO or visibility volume that arrives where there was none (its bake or cache load ended, possibly after
// the reveal: scene_reveal.hpp kSceneProductBudgetMs) fades in over this instead of popping in.
constexpr std::chrono::milliseconds kVolumeFade{300};
float volume_weight(std::chrono::steady_clock::time_point &since, const void *was, const void *volume)
{
    const auto now = std::chrono::steady_clock::now();
    if (!volume)
        return 0.0f;
    if (!was)
        since = now;
    return std::min(1.0f, std::chrono::duration<float>(now - since).count() /
                              std::chrono::duration<float>(kVolumeFade).count());
}
} // namespace

void Lighting::set_ao_volume(const Visibility::Bound *volume)
{
    ao_weight_ = volume_weight(ao_since_, ao_volume_, volume);
    ao_volume_ = volume;
}

void Lighting::set_visibility(const Visibility::Bound *volume, bool room_awaited)
{
    visibility_weight_ = volume_weight(visibility_since_, visibility_, volume);
    room_sun_ = room_awaited ? visibility_weight_ : 1.0f;
    visibility_ = volume;
}

std::optional<std::array<float, 12>> FfDraw::cut() const
{
    const auto &u = pbr_uniform;
    if (!active || !pbr || u[8] < 0.5f || u[3] > 0.5f)
        return std::nullopt;
    return std::array<float, 12>{coverage[0], coverage[1], coverage[2], 0.0f,  u[20],
                                 u[21],       u[22],       u[23],       u[11], u[2] > 1.5f ? 0.0f : 1.0f};
}

void Lighting::bind_sway(const std::array<std::array<float, 4>, 4> &sway)
{
    if (!bgfx::isValid(u_sway_))
        u_sway_ = bgfx::createUniform("u_fxSway", bgfx::UniformType::Vec4, 4);
    bgfx::setUniform(u_sway_, sway.data(), 4);
}

void Lighting::bind_unit8(const FfDraw &draw, const FfFamilyRow &row)
{
    if (row.blocks.interior && interior_.bind())
        return;
    if (row.pbr && !row.blocks.interior)
    {
        bind_surface_data();
        return;
    }
    if (row.blocks.lamps)
        lamps_.bind_room(draw.lamps, draw.room_light);
}

const ShoreWetness::History *Lighting::current_shore_history() const
{
    return shore_history_ && shore_history_frame_ + 1 >= shim::Context::instance().submitted_frames() ? &*shore_history_
                                                                                                      : nullptr;
}

// The outdoor surface data at unit 8 of the outdoor material families: the shore's wetness history, else two dry
// layers (the sampler is a 2D array: GL refuses a draw that leaves another type on its unit).
void Lighting::bind_surface_data()
{
    if (!bgfx::isValid(s_surface_data_))
    {
        s_surface_data_ = bgfx::createUniform("s_fxSurfaceData", bgfx::UniformType::Sampler);
        const bgfx::Memory *texels = bgfx::alloc(2 * 4);
        std::memset(texels->data, 0, texels->size);
        surface_data_off_ =
            bgfx::createTexture2D(1, 1, false, 2, bgfx::TextureFormat::RGBA8, BGFX_SAMPLER_POINT, texels);
    }
    const ShoreWetness::History *history = current_shore_history();
    bgfx::setTexture(fx::kRoomLightStage, s_surface_data_, history ? history->texture : surface_data_off_,
                     BGFX_SAMPLER_UVW_CLAMP);
}

void Lighting::bind_unit12(const FfBlocks &blocks)
{
    if (blocks.caustics)
        bind_caustics();
}

// Set by the sea this frame or the last: a place without its sea draws none.
bool Lighting::caustics_set() const
{
    return caustics_ && (caustics_->pattern != UINT16_MAX || caustics_->bed) &&
           caustics_frame_ + 1 >= shim::Context::instance().submitted_frames();
}

void Lighting::bind_caustics()
{
    if (!bgfx::isValid(u_caustics_))
    {
        s_caustics_ = bgfx::createUniform("s_fxCaustics", bgfx::UniformType::Sampler);
        u_caustics_ = bgfx::createUniform("u_fxCaustics", bgfx::UniformType::Vec4, 4);
        const uint8_t off = 0;
        caustics_off_ =
            bgfx::createTexture2D(1, 1, false, 1, bgfx::TextureFormat::R8, BGFX_SAMPLER_POINT, bgfx::copy(&off, 1));
    }
    const bool on = caustics_set();
    float caustics[16]{};
    bgfx::TextureHandle pattern = caustics_off_;
    if (on)
    {
        const render::EffectsCaustics &c = *caustics_;
        const render::EffectsBedLight bed = c.bed.value_or(render::EffectsBedLight{});
        const bool patterned = c.pattern != UINT16_MAX;
        if (patterned)
            pattern = bgfx::TextureHandle{c.pattern};
        const float values[16] = {patterned ? c.intensity : 0.0f,
                                  patterned ? 1.0f / c.world_size : 1.0f,
                                  static_cast<float>(c.time * c.speed),
                                  patterned ? c.depth_fade : 1.0f,
                                  c.water_level,
                                  c.cutoff,
                                  c.softness,
                                  patterned ? c.shore_depth : 1.0f,
                                  bed.loss.r,
                                  bed.loss.g,
                                  bed.loss.b,
                                  bed.limit,
                                  bed.sun,
                                  bed.sky,
                                  bed.caustics,
                                  0.0f};
        std::copy(std::begin(values), std::end(values), caustics);
    }
    bgfx::setUniform(u_caustics_, caustics, 4);
    bgfx::setTexture(fx::kCausticsStage, s_caustics_, pattern);
}

void Lighting::bind_ao_volume(const FfDraw &draw)
{
    if (!bgfx::isValid(u_ao_params_))
    {
        u_ao_params_ = bgfx::createUniform("u_fxAoParams", bgfx::UniformType::Vec4);
        u_probes_ = bgfx::createUniform("u_fxProbes", bgfx::UniformType::Vec4);
        u_contact_ = bgfx::createUniform("u_fxContact", bgfx::UniformType::Vec4);
    }
    const bool contact = draw.contact && ao_volume_;
    const float steps[4] = {contact ? ao_volume_->contact[0] : 0.0f, contact ? ao_volume_->contact[1] : 0.0f,
                            contact ? ao_volume_->contact[2] : 0.0f,
                            contact ? fx::kContactPower * settings_.ao_gain * ao_weight_ : 0.0f};
    const std::array<float, 4> none{};
    bgfx::setUniform(u_contact_, steps);
    bgfx::setUniform(u_probes_, ao_volume_ ? ao_volume_->layout.data() : none.data());
    // x = 0 turns the volume off for a draw without it; its lobes ride on the visibility's texture (bind_visibility).
    if (!draw.ao || !ao_volume_)
    {
        const float off[4] = {0.0f, 1.0f, 0.0f, 0.0f};
        bgfx::setUniform(u_ao_params_, off);
        return;
    }
    const fx::AoVolumeLevel &level = fx::kAoVolumeLevel[std::min<uint8_t>(settings_.ao_volume, fx::kAoVolumeLevels)];
    const float params[4] = {level.strength * settings_.ao_gain * ao_weight_, level.contrast, ao_volume_->ao_cell,
                             1.0f / fx::kAoOpenSurface};
    bgfx::setUniform(u_ao_params_, params);
}

void Lighting::bind_visibility(const FfDraw &draw)
{
    if (!bgfx::isValid(u_visibility_params_))
    {
        s_visibility_ = bgfx::createUniform("s_fxVisibility", bgfx::UniformType::Sampler);
        u_visibility_matrix_ = bgfx::createUniform("u_fxVisibility", bgfx::UniformType::Mat4);
        u_visibility_params_ = bgfx::createUniform("u_fxVisibilityParams", bgfx::UniformType::Vec4);
    }
    // Like the AO volume: the 3D sampler needs a 3D texture on its unit whether or not this draw has a volume.
    // The texture also carries the AO volume's lobes: bound for them where the visibility is off (fx_visibility=0).
    const Visibility::Bound *probes = visibility_ ? visibility_ : ao_volume_;
    if (!probes)
    {
        if (!bgfx::isValid(visibility_open_))
        {
            const uint8_t open[2] = {255, 255};
            visibility_open_ = bgfx::createTexture3D(1, 1, 1, false, bgfx::TextureFormat::RG8, BGFX_SAMPLER_POINT,
                                                     bgfx::copy(open, 2));
        }
        const float off[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        bgfx::setUniform(u_visibility_params_, off);
        bgfx::setTexture(fx::kVisibilityStage, s_visibility_, visibility_open_);
        return;
    }
    // x the volume's share while it fades in (kVolumeFade), y the receivers' offset along their normal in metres.
    const float params[4] = {visibility_ ? visibility_weight_ : 0.0f, probes->offset,
                             probes->layout[3] / probes->layout[1], probes->slab_top};
    bgfx::setUniform(u_visibility_matrix_, visibility_transform_.of(draw.world_view, probes->world_to_uvw).data());
    bgfx::setUniform(u_visibility_params_, params);
    bgfx::setTexture(fx::kVisibilityStage, s_visibility_, probes->texture);
}

void Lighting::bind_town_wall(const FfDraw &draw)
{
    if (!bgfx::isValid(u_town_wall_))
        u_town_wall_ = bgfx::createUniform("u_fxTownWall", bgfx::UniformType::Vec4, 5);
    std::array<std::array<float, 4>, 5> u{};
    const fx::TownLightTone *tone = town_light_.wall_light();
    const fx::TownWallTone *wall = town_light_.wall_tone();
    if (draw.town_wall && tone && wall)
    {
        // Directions into the draw's view space (the device view's rotation; directions are the same absolute or
        // camera-relative).
        auto to_view = [&](const glm::vec3 &d, std::array<float, 4> &out) {
            for (int k = 0; k < 3; ++k)
                out[k] = d[0] * draw.view[0 * 4 + k] + d[1] * draw.view[1 * 4 + k] + d[2] * draw.view[2 * 4 + k];
        };
        u[0] = {tone->a, tone->b, tone->c, town_light_.wall_weight()};
        to_view(town_light_.live_sun(), u[1]);
        to_view(town_light_.bake_sun(), u[2]);
        u[2][3] = town_light_.wall_lift();
        for (int i = 0; i < fx::TownWallTone::kSkyBins; ++i)
            u[3 + i / 4][i % 4] = wall->game_sky[i];
    }
    bgfx::setUniform(u_town_wall_, u.data(), 5);
}

std::array<float, 2> Lighting::mist(const D3DMATRIX &view) const
{
    if (!(flags_ & fx::kLightingAerial) || !environment_set_ || environment_.mist <= 0.0f)
        return {};
    return {environment_.mist * std::exp(-std::max(EyeHeight(view, origin_), 0.0f) / environment::kMistLayer),
            1.0f / environment::kMistLayer};
}

bool Lighting::aerial_fog(const D3DMATRIX &view, bool fixed_port, bool own_factor, float density,
                          std::array<float, 3> &fog)
{
    if (!(flags_ & fx::kLightingAerial) || !sky_)
        return false;
    // A port's own fog factor is replaced only by a game's height fog (a fog layer): a scene fogged by the scripts'
    // plain fog keeps the port's own (the sea's Fog.SeaDensity).
    if (own_factor && sky_->fog_layer <= 0.0f)
        return false;
    if (fixed_port)
    {
        if (render::Once(aerial_port_reported_))
            render::Log().info(
                "effects: aerial perspective: draws with a ported vertex shader keep the fixed-function fog");
        return false;
    }
    if (!bgfx::isValid(u_aerial_axes_))
        u_aerial_axes_ = bgfx::createUniform("u_fxAerialAxes", bgfx::UniformType::Vec4, 2);
    // World up in view space is the second row of the row-vector view matrix, the sun's horizontal direction the sum
    // of the x and z rows by it; the eye's height -t * R^T, in absolute world (the device's view is camera-relative:
    // its eye is at the origin's height).
    const glm::vec4 &sun = sky_->haze_terms[3];
    const float axes[8] = {view.m[1][0],
                           view.m[1][1],
                           view.m[1][2],
                           0.0f,
                           sun.x * view.m[0][0] + sun.y * view.m[2][0],
                           sun.x * view.m[0][1] + sun.y * view.m[2][1],
                           sun.x * view.m[0][2] + sun.y * view.m[2][2],
                           0.0f};
    fog = fx::AddMist(density, fx::ComputeAerialFogHaze(EyeHeight(view, origin_), sky_->fog_layer), mist(view)[0],
                      environment::kMistLayer);
    bgfx::setUniform(u_aerial_axes_, axes, 2);
    ++frame_.aerial;
    return true;
}

void Lighting::bind_haze()
{
    if (!bgfx::isValid(u_haze_))
        u_haze_ = bgfx::createUniform("u_fxHaze", bgfx::UniformType::Vec4, 4);
    static constexpr std::array<glm::vec4, 4> kNone{};
    bgfx::setUniform(u_haze_, sky_ ? sky_->haze_terms.data() : kNone.data(), 4);
}

// Every 30 frames, when it changed: the parallax census of the last frame; every kCoverageFrames the coverage table.
void Lighting::log_census()
{
    if (++census_frames_ >= 30)
    {
        census_frames_ = 0;
        uint32_t missed = 0;
        for (const uint32_t n : last_frame_.parallax_miss)
            missed += n;
        if ((last_frame_.parallax != logged_parallax_ || last_frame_.parallax_miss != logged_miss_) &&
            (last_frame_.parallax || missed))
        {
            logged_parallax_ = last_frame_.parallax;
            logged_miss_ = last_frame_.parallax_miss;
            std::string without;
            for (size_t i = 0; i < last_frame_.parallax_miss.size(); ++i)
                if (last_frame_.parallax_miss[i])
                    without += std::string(without.empty() ? "" : ", ") +
                               ParallaxMissName(static_cast<ParallaxMiss>(i)) + " " +
                               std::to_string(last_frame_.parallax_miss[i]);
            render::Log().info("effects parallax: {} textured draws drew with it, {} without ({}); stage 0's gloss "
                               "yielded to a stage 1 parallax in {}",
                               last_frame_.parallax, missed, without.empty() ? "none" : without,
                               last_frame_.gloss_yields);
        }
    }
    ++census_frame_;
    if (census_frame_ % kCoverageFrames == 0)
        log_coverage();
}

void Lighting::end_frame()
{
    // Uploads this frame did not draw with are dropped, their textures kept for the next ones (lights that flicker
    // make one every frame); the rest are reused by the next frame as they are.
    std::erase_if(aggregate_cache_, [&](const auto &cached) {
        if (cached->used_frame == aggregate_frame_)
            return false;
        if (cached.use_count() == 1)
            aggregate_free_.push_back(std::exchange(cached->texture, BGFX_INVALID_HANDLE));
        return true;
    });
    ++aggregate_frame_;
    frame_.flashes = static_cast<uint32_t>(flash_lights_.size()); // the flashes this frame drew with
    last_frame_ = frame_;
    frame_ = {};
    if (render::DetailedDiagnostics())
        log_census();
    else
    {
        // A census turned on again starts empty (an emptied map's buckets are not cleared every frame).
        if (!parallax_coverage_.empty())
            parallax_coverage_.clear();
        logged_coverage_.clear();
        logged_parallax_ = 0;
        logged_miss_ = {};
    }
    town_light_.end_frame();
    shadows_.end_frame();
    normal_maps_.end_frame();
    lamps_.end_frame();
    shadow_casters_.end_frame(); // after the lights: they read their volumes' counts in their own end_frame()
    shadow_volumes_prepared_ = false;
    if (!dynamic_lights_this_frame_)
        dynamic_lights_.clear(); // no location reported them: none exist
    dynamic_lights_this_frame_ = false;
    // Flashes age with the presented frames in real time (a 0.2 s flash is the same at 30 and 60 fps), but by at most
    // a 30 fps frame per frame: below that rate a flash is slowed down, never skipped or shown for a single frame.
    constexpr float kMaxFlashStep = 1.0f / 30.0f;
    const auto now = std::chrono::steady_clock::now();
    const float dt = flash_clock_.time_since_epoch().count() == 0
                         ? 0.0f
                         : std::min(std::chrono::duration<float>(now - flash_clock_).count(), kMaxFlashStep);
    flash_clock_ = now;
    if (flash_cap_ > 0 && (flashes_.Count() > 0 || !flash_lights_.empty()))
    {
        flashes_.Update(dt, origin_, flash_cap_);
        flash_lights_.clear();
        flashes_.AppendTo(flash_lights_, settings_.light_falloff);
        device_lights_origin_valid_ = false;
    }
}

void Lighting::shutdown()
{
    terrain_clip_.shutdown();
    for (bgfx::UniformHandle *u : {&u_terrain_, &s_terrain_})
        if (bgfx::isValid(*u))
        {
            bgfx::destroy(*u);
            *u = BGFX_INVALID_HANDLE;
        }
    aggregate_cache_.clear();
    for (const bgfx::TextureHandle texture : aggregate_free_)
        bgfx::destroy(texture);
    aggregate_free_.clear();
    if (bgfx::isValid(aggregate_open_))
        bgfx::destroy(aggregate_open_);
    if (bgfx::isValid(s_aggregate_))
        bgfx::destroy(s_aggregate_);
    aggregate_open_ = BGFX_INVALID_HANDLE;
    s_aggregate_ = BGFX_INVALID_HANDLE;
    fx_.Shutdown();
    shadows_.shutdown();
    town_light_.shutdown();
    lamps_.shutdown();
    interior_.shutdown();
    casters_.shutdown();
    halos_.Shutdown();
    surface_halos_.Shutdown();
    window_rays_.Shutdown();
    if (bgfx::isValid(caustics_off_))
        bgfx::destroy(caustics_off_);
    caustics_off_ = BGFX_INVALID_HANDLE;
    if (bgfx::isValid(visibility_open_))
        bgfx::destroy(visibility_open_);
    visibility_open_ = BGFX_INVALID_HANDLE;
    painted_binding_.shutdown();
    if (bgfx::isValid(empty_layers_))
        bgfx::destroy(empty_layers_);
    empty_layers_ = BGFX_INVALID_HANDLE;
    if (bgfx::isValid(surface_data_off_))
        bgfx::destroy(surface_data_off_);
    surface_data_off_ = BGFX_INVALID_HANDLE;
    shore_history_.reset();
    for (bgfx::UniformHandle *u : {&u_coverage_,
                                   &u_ff_,
                                   &u_wet_,
                                   &u_clouds_,
                                   &u_gloss_,
                                   &u_skin_tone_,
                                   &u_aerial_axes_,
                                   &u_haze_,
                                   &s_caustics_,
                                   &u_caustics_,
                                   &u_ao_params_,
                                   &u_probes_,
                                   &u_contact_,
                                   &s_visibility_,
                                   &u_visibility_matrix_,
                                   &u_visibility_params_,
                                   &u_town_wall_,
                                   &u_pbr_,
                                   &u_character_wet_,
                                   &s_emission_,
                                   &u_layer_,
                                   &s_layer_[0],
                                   &s_layer_[1],
                                   &s_layer_[2],
                                   &s_layer_[3],
                                   &s_layer_[4],
                                   &s_surface_data_,
                                   &s_puddle_mask_,
                                   &s_puddle_normal_,
                                   &u_sway_})
    {
        if (bgfx::isValid(*u))
            bgfx::destroy(*u);
        *u = BGFX_INVALID_HANDLE;
    }
}

} // namespace storm::effects
