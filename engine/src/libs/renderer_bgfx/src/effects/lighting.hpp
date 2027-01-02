// Per-pixel lighting, point / spot lights and alpha to coverage for the fixed-function emulator (fx_lighting.sh,
// fx_coverage.sh): prepare() picks a draw's program variant and the terms that move to the fragment shader, submit()
// sets them before bgfx::submit. Design: renderer_bgfx/README.md, "Lighting".
#pragma once

#include "effects/skin_reference.hpp"
#include "effects/view_to_volume.hpp"
#include "effects/visibility.hpp"
#include "effects/casters.hpp"
#include "effects/shadow_casters.hpp"
#include "effects/lamp_shadows.hpp"
#include "effects/interior_light.hpp"
#include "effects/shore_wetness.hpp"
#include "effects/terrain_clip.hpp"
#include "effects/normal_maps.hpp"
#include "effects/shadows.hpp"
#include "effects/town_light.hpp"
#include "effects/ff_programs.hpp"
#include "storm/fx/cloud_shade.hpp"
#include "storm/fx/halos.hpp"
#include "storm/fx/surface_halos.hpp"
#include "storm/fx/post_chain.hpp"
#include "storm/fx/lighting.hpp"
#include "storm/fx/settings.hpp"
#include "storm/fx/sky_model.hpp"
#include "storm/render/effects.hpp"

#include <bgfx/bgfx.h>

#include <array>
#include <chrono>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

namespace storm::shim
{
struct Device;
struct LayoutInfo;
struct ShaderPort;
} // namespace storm::shim

namespace storm::effects
{

// What one fixed-function draw does differently under the effects.
// World-space bounding sphere of the vertices a draw covers (shim::Device::draw_bounds): the lights are chosen
// for it, so the choice depends on where the geometry is, never on the camera.
struct DrawSphere
{
    glm::vec3 center{0.0f, 0.0f, 0.0f};
    float radius = 0.0f;
    bool valid = false;
};

// A draw's sphere computed when prepare() first needs it (walking the vertices of every dynamic
// lit draw cost 12-14 % of the engine's CPU at sea, where most draws choose no point lights).
class DrawSphereSource
{
  public:
    using Compute = DrawSphere (*)(const void *context);
    using Vertices = DrawVertices (*)(const void *context);
    DrawSphereSource(Compute compute, const void *context, Vertices vertices = nullptr)
        : compute_(compute), context_(context), vertices_(vertices)
    {
    }
    DrawVertices vertices() const
    {
        return vertices_ ? vertices_(context_) : DrawVertices{};
    }
    const DrawSphere &get() const
    {
        if (!computed_)
        {
            sphere_ = compute_(context_);
            computed_ = true;
        }
        return sphere_;
    }

  private:
    Compute compute_;
    const void *context_;
    Vertices vertices_;
    mutable DrawSphere sphere_;
    mutable bool computed_ = false;
};

// What chooses a lit or baked draw's program.
struct DrawFacts
{
    bool lit = false; // a lit draw (D3DRS_LIGHTING), else baked colours
    bool pbr = false; // a game's own material (render::EffectsSurfaceMaterial): the pbr entry's families
    FfBlocks needs;   // the blocks the draw reads
    bool specular = false;
    uint8_t relief = 0;           // 0 none, 1 normal map, 2 normal map with parallax
    bool shadow = false;          // the preset's sun shadow variant
    bool interior = false;        // the place is an interior (LampShadows::interior)
    bool sun_shadow = false;      // the draw receives the sun's shadow (FfDraw::shadow)
    std::optional<uint8_t> setup; // the draw's stage setup (FindSetup)
    bool specialised_on = false;  // Settings::ff_specialised
};
struct FfChoice
{
    FfProgram program;                 // the general program
    std::optional<size_t> specialised; // a row of kFfSpecialisedRows that draws the same for this draw
};
// The program of the narrowest family of the draw's entry (lit or baked) that holds every block it needs, and the
// specialised program of its setup, of the interior kind indoors, where one exists.
FfChoice ChooseProgram(const DrawFacts &facts);
// The setup a draw's stages are, if any; never a point sprite's (the specialised programs take their coordinates as
// a plain stage's).
std::optional<uint8_t> FindSetup(const shim::FfStages &stages);
// The row of kFfSpecialisedRows of that program, if it exists.
std::optional<size_t> FindSpecialised(const FfSpecialised &program);
// What chooses a plain draw's program (Device::choose_program).
struct PlainFacts
{
    std::optional<uint8_t> setup; // FindSetup
    uint32_t fs_variant = 0;      // the shim's plain variant: 0 fs_ff, 1..3 a cube stage, 4 the slope bias
    bool ground = false;          // FfDraw::ground: fs_ff_dyn
    bool lit_variant = false;     // FfDraw::active: Lighting chose its program
    bool ported = false;          // a pixel shader port
    bool specialised_on = false;  // Settings::ff_specialised
};
// What the draws of one set of settings can be: the axes a draw's program takes (a lit draw the specular variant
// exactly, a baked one up to it; relief and the characters' relief up to theirs; the sun shadow variant exactly),
// the blocks prepare() can turn on, whether plain draws can be ground receivers. Lighting::prepare_programs prepares
// the programs these allow.
struct FfVariants
{
    bool lighting = false; // per-pixel or point lighting: the lit and baked families draw
    uint8_t lit_specular = 0, baked_specular = 0, relief = 0, character_relief = 0, shadow = 0;
    // The lit draws' relief variants: the derived relief's, or 1 where a game's own relief
    // (render::SetEffectsGameRelief) draws, as its materials' normal maps do.
    uint8_t lit_relief = 0;
    FfBlocks possible;
    bool ground = false;      // plain draws under moving casters take fs_ff_dyn
    bool specialised = false; // Settings::ff_specialised
};
FfVariants VariantsFor(const fx::Settings &settings);

// The specialised program of a plain draw's entry (fs_ff, or fs_ff_dyn under moving casters), if its setup has one.
std::optional<size_t> ChoosePlainProgram(const PlainFacts &facts);

struct AggregateUpload
{
    fx::AggregatePayload payload;
    bgfx::TextureHandle texture = BGFX_INVALID_HANDLE;
    uint64_t used_frame = 0; // Lighting's frame that last drew with it
    ~AggregateUpload()
    {
        if (bgfx::isValid(texture))
            bgfx::destroy(texture);
    }
};

struct FfDraw
{
    bool active = false; // a variant below replaces the legacy program
    uint32_t vs_id = 0, fs_id = 0;
    uint8_t vertex_diffuse_off = 0;  // enabled-light slots (order of apply_ff_uniforms) lit per pixel: no diffuse
    uint8_t vertex_specular_off = 0; // ... and no specular in the vertex sum
    bool aggregate_fallback = false;
    bool hemisphere_ambient = false; // ambient suppression that survives a room-light fallback
    bool vertex_ambient_off = false; // the global ambient is the per-pixel hemisphere
    uint64_t state = 0;              // extra bgfx state bits (alpha to coverage)
    // fragment uniforms, set by submit()
    bool lit = false;            // FX_FF_LIT / FX_FF_BAKED program: u_fxLight, u_fxPoint, u_fxFf
    FfFamily family{};           // the program's family: submit() binds the uniforms of its blocks
    bool shadow_variant = false; // the program reads the sun's maps (FX_LIGHT_SHADOW): `shadow` or unshadowed
    bool specialised = false;    // fs_id is a specialised program (kFfSpecialisedRows)
    fx::LightingUniforms light{};
    fx::PointLightUniforms points{};
    std::shared_ptr<const AggregateUpload> aggregate;
    std::array<float, fx::kMaxShadowLamps> aggregate_lamps{};
    std::array<fx::AggregateRef, fx::kMaxShadowLamps> aggregate_lamp_overrides{};
    std::array<float, 4> ff{};
    std::array<float, 4> coverage{};
    bgfx::TextureHandle normal_map = BGFX_INVALID_HANDLE; // FX_LIGHT_NORMALMAP variant: bound at stage 14
    uint32_t normal_map_flags = 0;
    // The material texture at stage kMaterialStage (invalid: none): the relief's (R height, G gloss) when the draw
    // takes the parallax or its texture's relief has one, else stage 0's gloss map (R flat). u_fxGloss (ff_fragment.sh:
    // x a gloss is bound, y how much the texture colour tints the highlight, z 0, w 1 = the gloss highlights
    // of the lamps and of baked surfaces are on); u_fxParallax[2] for the FX_LIGHT_PARALLAX variants.
    bgfx::TextureHandle material = BGFX_INVALID_HANDLE;
    uint32_t material_flags = 0;
    std::array<float, 4> gloss{};
    std::array<float, 8> parallax{};
    // u_fxSkinTone (ff_fragment.sh ffSkinLikeness): a character's skin colour for the torso test (fx/skin_tone.hpp
    // PackSkinTone, [1].w the lod the test reads); zero: no test (not a character, no reference).
    std::array<float, 8> skin_tone{};
    // Preserve sun suppression when only point/compound lighting falls back; the upgraded sun still runs.
    void use_unmerged_lights(uint8_t directional_mask)
    {
        aggregate_fallback = true;
        lamps = room_light = false;
        vertex_ambient_off = hemisphere_ambient;
        if (!hemisphere_ambient) // the flat ambient of the room light's sky share returns to the vertex sum
            for (int i = 0; i < 3; ++i)
                light.u_fxLight[3][i] = light.u_fxLight[4][i] = 0.0f;
        vertex_diffuse_off &= directional_mask;
        vertex_specular_off &= directional_mask;
        points = {};
        aggregate.reset();
        aggregate_lamps = {};
    }
    // What its depth pre-pass copy needs to cut the samples this draw's alpha cuts (fs_ff_depth_cut.sc u_fxCut, without
    // the test's reference); none: an alpha that copy does not know (no instanced material, or a second map's).
    std::optional<std::array<float, 12>> cut() const;
    bool parallax_variant = false; // the FX_LIGHT_PARALLAX variant: u_fxParallax is set
    // The parallax variant also carries cavity-only draws. Count UV displacement only when it is enabled.
    bool has_parallax() const
    {
        return parallax_variant && parallax[2] > 0.0f && parallax[0] > 0.0f && parallax[1] > 0.0f;
    }
    bool parallax_untrusted =
        false; // ... but the texture's mask or a list takes the parallax from it (the cavity still draws)
    const NormalMapEntry *relief_entry = nullptr; // the relief texture's entry (its map ready or not)
    bool shadow = false;   // receives the sun's shadow maps: submit() / submit_ground() bind them for `view`
    bool port_lit = false; // a vertex port's lit fragment (prepare_port): submit() binds the light and the sun's maps
    // A plain fixed-function draw that receives the moving casters' sun shadows. Not `active`: the shim picks
    // vs_ff[_unlit]_dyn / fs_ff_dyn and calls submit_ground(). `active` (alpha to coverage): vs_id / fs_id are the
    // ground variant's coverage twin and submit() binds the maps.
    bool ground = false;
    fx::SunReceiver sun_receiver{}; // how it receives (fx/shadows.hpp)
    std::array<float, 16> view{};   // the draw's device world -> view (the sun's layers' receivers)
    // Absolute world -> view: the device's world is camera-relative (the game's Renderer moves the camera translation
    // into every world matrix and light: set_world_origin); the effects' own world data (AO volume, lamps and their
    // atlases, the location's geometry) is absolute.
    std::array<float, 16> world_view{};
    glm::vec3 origin{};      // absolute = device world + origin
    bool ao = false;         // samples the place's AO volume (submit() binds it for `view`)
    bool contact = false;    // and its contact occlusion (fx/contact_occlusion.hpp)
    bool lamps = false;      // lit by the place's lamps with their shadows (submit() binds them for `view`)
    bool skinned = false;    // a character: a carried lantern casts no character's shadow on it
    bool room_light = false; // its ambient is the room light of the interior
    bool town_wall = false;  // a town's wall relit by our sun and sky (u_fxTownWall)
    std::array<std::array<float, 4>, 2> wet{};  // u_fxWet (ff_wet.sh); x of the first = 0: the draw stays dry
    std::array<std::array<float, 4>, 4> sway{}; // u_fxSway (ff_sway.sh); w of the first = 0: nothing bends
    // A game's own material (fs_ff_pbr.sc): its maps (normal, rma, emission; null: none), made with the stages'
    // textures (Device::bind_textures), which sets `normal_map`, `material` and `emission` from them; u_fxPbr.
    bool pbr = false;
    // and the layer mask, the puddle's mask and normal map, a layered material's stage 1; a legacy lit draw's game
    // relief (render::SetEffectsGameRelief) is its normal map
    std::array<shim::BaseTexture *, 7> pbr_maps{};
    bgfx::TextureHandle emission = BGFX_INVALID_HANDLE;
    uint32_t emission_flags = 0;
    std::array<float, 44> pbr_uniform{};
    // A wet character's material (u_fxPbr[7].w 1): its wetness at 32 heights from its feet up, then its feet's
    // height, 1 / its height, the darkening and the wet roughness (u_fxCharWet).
    std::array<float, 36> character_wet{};
    // A layered material (the pbr_layer families): its mask (made with the maps), its arrays (albedo, rma, normal;
    // invalid: the empty one) sampled as stage 0, u_fxLayer.
    bool layer = false;
    bgfx::TextureHandle layer_mask = BGFX_INVALID_HANDLE;
    uint32_t layer_mask_flags = 0;
    // The model's own stage 1 (its baked light, u_fxPbr[0].w) at unit 13, since the mask takes unit 1.
    bgfx::TextureHandle layer_stage1 = BGFX_INVALID_HANDLE;
    uint32_t layer_stage1_flags = 0;
    uint32_t layer_flags = 0;
    std::array<bgfx::TextureHandle, 3> layer_arrays{{BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE}};
    std::array<float, 16> layer_uniform{};
    // A painted ground (the pbr_paint families, drawn with vs_ff_lit_painted): its maps, sampled as stage 0.
    bool painted = false;
    PaintedMaps painted_maps;
    // A puddle (u_fxPbr[1].z = 1): its mask and normal map (made with the maps) on fx::kPuddleMaskStage and
    // fx::kPuddleNormalStage.
    bgfx::TextureHandle puddle_mask = BGFX_INVALID_HANDLE, puddle_normal = BGFX_INVALID_HANDLE;
    uint32_t puddle_mask_flags = 0, puddle_normal_flags = 0;
    // An object that blends into the ground (the pbr_terrain families): the ground's clip at fx::kTerrainClipStage and
    // u_fxTerrain (fs_ff_pbr.sc, ff_terrain.sh).
    bool terrain = false;
    bool river = false; // running water (the pbr_river family, ff_river.sh)
    bgfx::TextureHandle terrain_clip = BGFX_INVALID_HANDLE;
    std::array<float, 12> terrain_uniform{};
};

// The weather's wetness of this frame for the draws outdoors (effects::Host, environment::State::wetness).
struct WetFrame
{
    float level = 0.0f; // 0 dry (or no weather: interiors) .. 1 soaked
    glm::vec3 sky{};    // the sky the wet surfaces reflect: the weather's fog colour (its horizon), darker at night
    float rain = 0.0f;  // falling now, 0..1: the rings on the puddles
    float time = 0.0f;  // seconds, wrapped at kRippleSeconds (ff_puddle.sh: its rings repeat over that period)
};
inline constexpr float kRippleSeconds = 5000.0f;
// The plants' and tents' clock wraps so (ff_sway.sh): once in so long their swing jumps; float seconds keep 2 ms there.
inline constexpr float kSwaySeconds = 20000.0f;

// Whether a draw reads the relief (normal) map and the gloss of its textures at these settings: `has_normal` its
// vertices carry normals, `character` a lit character draw. Only such a draw asks NormalMaps for the maps (and so has
// them looked up and made): a texture drawn only otherwise never gets one.
struct MapReaders
{
    bool relief = false, gloss = false;
};
MapReaders DrawReadsMaps(const fx::Settings &settings, bool has_normal, bool character);

class Lighting
{
  public:
    // lamp_depth: Support::lamp_depth (the format of the lamps' shadow faces).
    void configure(const fx::Settings &settings, const fx::RendererState &state, fx::LampDepth lamp_depth);
    bool aggregate_available() const;
    // Creates the fixed-function programs the draws of `settings` can pick (lit / baked variants with and without
    // relief and shadow, their skinned twins, coverage, shadow casters), at most `budget` of them (reduced by the
    // number created; each is a shader link on the GPU driver). True once all exist. A settings switch calls it
    // while the previous settings still draw (Host::advance_switch).
    bool prepare_programs(shim::Device &device, const fx::Settings &settings, int &budget);
    // Nothing to decide per draw (preset «Низкая» without a game's own material): the shim skips prepare().
    bool idle() const
    {
        return !lighting_ && !coverage_ && !shadows_.enabled() && !surface_;
    }
    // The game's own material of the draws that follow (render::SetEffectsSurfaceMaterial; null: none).
    void set_surface(const render::EffectsSurfaceMaterial *surface)
    {
        surface_ = surface;
    }
    const render::EffectsSurfaceMaterial *surface() const
    {
        return surface_;
    }
    // The game's own normal map of the legacy lit draws that follow (render::SetEffectsGameRelief; null: none).
    void set_game_relief(shim::BaseTexture *normal)
    {
        game_relief_ = normal;
    }
    // The ground under the camera seen from above, for the objects that blend into it (effects/terrain_clip.hpp).
    const TerrainClip &terrain_clip() const
    {
        return terrain_clip_;
    }
    // Before a draw is prepared: the glow of the draw before is no longer pending, taken or not. Its surface is gone,
    // and draws prepare() is not called for (a port's, a slope-biased one) reach the submit too.
    void begin_draw()
    {
        halo_pending_.clear();
        surface_halo_pending_.reset();
    }
    // After a draw prepare() took: the glow of its lamp object, if it has one (note_halo), joins the frame's.
    void submit_halo();
    // Of that draw, before its submit: its lamp glows by its shining surface (fx::SurfaceHalos) and `projection` (the
    // backend's, as the draw's) sees it; the draw then keeps its buffers for copy_surface_halo(), its last submit.
    bool place_surface_halo(shim::Device &device, const float *projection);
    void copy_surface_halo(shim::Device &device, uint64_t primitive);
    // The glows of lights (render::DrawEffectsHalos), world space, seen by the device's camera, join the frame's when
    // it draws into the game picture.
    void add_halos(const shim::Device &device, std::span<const render::EffectsHalo> halos);
    // The end of the scene (Device::scene_complete): the glows for the post chain's composite (they are light of the
    // shown picture, not of the scene); the frame's are done.
    void give_halos(fx::PostChain::Frame &frame);
    float window_ray_light(const glm::vec3 &at) const; // render::WindowRayLight
    void forget_halos();
    // The light types the place's schedule leaves unlit now (render::SetEffectsUnlitLightTypes): a lamp object's glow
    // of such a type is not drawn.
    void set_unlit_groups(std::span<const std::string> groups)
    {
        unlit_groups_.assign(groups.begin(), groups.end());
    }
    // How the draws that follow bend in the wind (render::SetEffectsSway; null: they stand still).
    void set_sway(const render::EffectsSway *sway)
    {
        sway_ = sway;
    }
    // The frame's scene environment (render::SetSceneEnvironment): the material draws' light and exposure, the wind.
    void set_environment(const environment::State &state);

    // Fixed-function draw (no shader ports). `cube_variant` = the fs_ff_cube* variant the shim picked (0 = none);
    // `setup`: its stage setup (FindSetup).
    void prepare(const shim::Device &device, const shim::LayoutInfo &layout, uint32_t cube_variant,
                 std::optional<uint8_t> setup, const DrawSphereSource &sphere_source, FfDraw &draw);
    // The plain draws' specialised programs: Settings::ff_specialised, and the shader of a kFfSpecialisedRows row.
    bool specialised() const
    {
        return settings_.ff_specialised;
    }
    uint32_t specialised_fs(size_t row) const
    {
        return fs_specialised_[row];
    }
    // A vertex port with a lit fragment (shim::ShaderPort::lit_fragment) into the scene of a game lit by its hours:
    // that pair, lit by the scene environment with the sun's shadow (`draw.active`); elsewhere nothing changes.
    void prepare_port(const shim::Device &device, const shim::ShaderPort &port, FfDraw &draw);
    void submit(const FfDraw &draw);
    // u_fxSway (FfDraw::sway) for a draw with vs_ff_lit: the colour copy's and its depth pre-pass copy's, which bgfx
    // runs in a view of its own and so without the colour copy's uniforms.
    void bind_sway(const std::array<std::array<float, 4>, 4> &sway);
    // The clouds' shadows (fx_cloud_shade.sh) for the sea's program, which asks for points from the camera in world
    // axes.
    void bind_sea_clouds(const shim::Device &device);
    // A plain fixed-function draw with FfDraw::ground: the sun map and its uniforms.
    void submit_ground(const FfDraw &draw);
    // The plain program pair of a draw with FfDraw::ground (`vertex_lit`: D3DRS_LIGHTING on).
    uint32_t ground_vs(bool vertex_lit)
    {
        find_ground_shaders();
        return vs_ground_[vertex_lit ? 0 : 1];
    }
    uint32_t ground_fs()
    {
        find_ground_shaders();
        return fs_ground_;
    }
    // Fog of a draw with fog enabled in D3DFOG_EXP mode (the game's): true when it takes the aerial perspective (fog
    // mode 5); u_fxAerialAxes is then set for that draw and `haze` goes where fog mode 5 reads it (the fog start and
    // end slots of u_ffFs, unused by exp fog). `view`: the draw's world -> view. `fixed_port`: a ported vertex shader
    // that does not lay its fog out for it (it keeps the fixed-function fog); `own_factor`: the fog is a port's own
    // factor (ShaderPort::aerial_fog without the game's exp fog), replaced only by a game's height fog.
    // `fog`: {density, haze density relative to it, 1 / layer thickness} from the draw's own density.
    bool aerial_fog(const D3DMATRIX &view, bool fixed_port, bool own_factor, float density, std::array<float, 3> &fog);
    // The morning mist at the eye's height per metre and 1 / its layer's thickness (environment::State::mist).
    std::array<float, 2> mist(const D3DMATRIX &view) const;
    // The fog's haze of a fogged draw (fx_aerial.sh u_fxHaze, fx::SkyState::haze_terms; none indoors).
    void bind_haze();

    void set_technique(const char *name);
    // The frame's dynamic point lights (not in any baked colours, absolute world); kept until a frame passes without
    // them.
    void set_dynamic_lights(std::span<const fx::PointLight> lights)
    {
        dynamic_lights_.assign(lights.begin(), lights.end());
        dynamic_lights_this_frame_ = true;
        device_lights_origin_valid_ = false;
    }
    // A muzzle flash, ball burst or explosion (fx::FlashKind) at `position` (absolute world); nothing while
    // Settings::flash_lights is 0 («Низкая»).
    void add_flash(fx::FlashKind kind, const glm::vec3 &position)
    {
        if (flash_cap_ > 0)
        {
            flashes_.Add(kind, position);
            ++flash_events_;
        }
    }
    // Flashes reported since the last call (effects profile).
    uint32_t take_flash_events()
    {
        const uint32_t events = flash_events_;
        flash_events_ = 0;
        return events;
    }
    bool flashes_on() const
    {
        return flash_cap_ > 0;
    }
    const fx::FlashLights &flashes() const
    {
        return flashes_;
    }
    // This frame's caustics under the water (render::EffectsSeaFrame::caustics), set by the sea in submitted frame
    // `frame`.
    void set_caustics(const std::optional<render::EffectsCaustics> &caustics, uint32_t frame)
    {
        caustics_ = caustics;
        caustics_frame_ = frame;
    }
    // This frame's shore wetness (render::EffectsSeaFrame::shore_wetness), set by the sea in submitted frame `frame`.
    void set_shore_wetness(const std::optional<render::EffectsShoreWetness> &wetness, uint32_t frame)
    {
        shore_wetness_ = wetness;
        shore_wetness_frame_ = frame;
    }
    // The shore's wetness history the sea's frame `frame` updated (ShoreWetness; none: the resting state).
    void set_shore_history(const std::optional<ShoreWetness::History> &history, uint32_t frame)
    {
        shore_history_ = history;
        shore_history_frame_ = frame;
    }
    // This frame's characters' wetness (render::EffectsSeaFrame::characters_wetness), the frame's game seconds.
    void set_characters_wetness(const std::optional<render::EffectsCharactersWetness> &wetness, float dt,
                                uint32_t frame)
    {
        characters_wetness_ = wetness;
        characters_dt_ = dt;
        characters_wetness_frame_ = frame;
        if (!wetness)
            character_wet_.clear(); // no sea: the characters of the next place start dry
    }
    // The character whose draws follow (render::SetEffectsCharacterWater; null: none).
    void set_character_water(const render::EffectsCharacterWater *water)
    {
        character_water_ = water ? std::optional(*water) : std::nullopt;
    }
    // Where the device's camera-relative world has its origin in absolute world (the camera position the game's
    // Renderer subtracted from every world matrix and D3D light; render::SetEffectsWorldOrigin).
    void set_world_origin(const glm::vec3 &origin)
    {
        if (origin != origin_)
            device_lights_origin_valid_ = false;
        origin_ = origin;
    }
    const glm::vec3 &world_origin() const
    {
        return origin_;
    }
    void set_sky(const fx::SkyState *sky)
    {
        sky_ = sky;
    }
    // The weather's sun (towards it, world; its colour; above the horizon): the highlight of glossy baked surfaces
    // outdoors, whose draws have the fixed-function lights off and so no sun of their own.
    void set_weather_sun(const glm::vec3 &dir, const glm::vec3 &color, bool present)
    {
        weather_sun_ = {dir, color, present};
    }
    void set_wet(const WetFrame &wet)
    {
        wet_ = wet;
    }
    const WetFrame &wet() const
    {
        return wet_;
    }
    // The place's AO volume for this frame's draws into the game picture (null: none). Once per frame. A volume
    // arriving where there was none fades in over kVolumeFade (one made after the reveal does not pop in).
    void set_ao_volume(const Visibility::Bound *volume);
    // This frame's share of the AO volume while it fades in (1 once it is whole, 0 without one).
    float ao_weight() const
    {
        return ao_weight_;
    }
    // The location's visibility volume for this frame's lit and baked draws (null: none yet, or no location). Once
    // per frame; fades in like the AO volume. `room_awaited`: the place is a room whose volume is being made or fades
    // in: until it is whole a material takes only that share of the sun, which is most often not in the room at all.
    void set_visibility(const Visibility::Bound *volume, bool room_awaited);
    NormalMaps &normal_maps()
    {
        return normal_maps_;
    }
    int prepare_scene_texture(shim::TexStore &store, bool *inference_pending = nullptr)
    {
        return normal_maps_.prepare_scene(store, fx_, inference_pending);
    }
    SunShadows &shadows()
    {
        return shadows_;
    }
    TownLight &town_light()
    {
        return town_light_;
    }
    // After TownLight::update(): the hour's sun on the town's lightmaps (the place's sun map, the ratio maps' compose).
    void relight_town(shim::Device &device)
    {
        town_light_.render(device, shadows_, casters_);
    }
    // The shadow volumes of the frame for the picture the device is drawing now: on the first call of a frame the
    // lights prepare their maps for the device's camera and publish them (effects/shadow_casters.hpp). False: this
    // is not the game picture, or no light has a shadow map this frame.
    bool shadow_volumes(shim::Device &device);
    ShadowCasters &shadow_casters()
    {
        return shadow_casters_;
    }
    Casters &casters()
    {
        return casters_;
    }
    // A draw under these states is lit by the frame's sun and carries no location lightmap: what the sun's dynamic
    // layer takes (and what receives it).
    bool sun_lit(const shim::Device &device) const;
    InteriorLight &interior_light()
    {
        return interior_;
    }
    LampShadows &lamp_shadows()
    {
        return lamps_;
    }
    const LampShadows &lamp_shadows() const
    {
        return lamps_;
    }
    // Right before every bgfx::frame() (Context::set_before_frame): frame uniforms that depend on the frame's casters.
    void before_frame()
    {
        forget_halos(); // of a frame whose world never ended
        lamps_.before_frame();
    }
    void end_frame();
    // A textured draw of `texture` for the parallax census: it drew with the parallax (kCoverageParallax) or missed it
    // for a ParallaxMiss. census() calls it; public for tests/renderer_bgfx/relief_switch_check.cpp.
    void cover(const shim::TexStore &texture, fx::ReliefClass relief, uint8_t status);
    static constexpr uint8_t kCoverageParallax = 0xff;
    static constexpr uint32_t kCoverageFrames = 300; // the census window
    // Why a textured draw drew without the parallax (census()).
    enum class ParallaxMiss : uint8_t
    {
        NoReliefClass,  // the texture's class has no relief: what the parallax cannot work on (its rule says which)
        Ported,         // a ported vertex or pixel shader of the game's technique
        Decal,          // a slope-biased decal
        Pretransformed, // RHW vertices
        NoNormals,      // no vertex normals: no per-pixel lighting variant
        Cube,           // a cube-mapped stage: the legacy path
        Character,
        Off,       // relief or parallax switched off
        Stage1,    // the stage 1 grey height texture's relief took the draw, without a height of its own
        NotReady,  // the map not uploaded yet (being made, read, faded in)
        NoHeight,  // the map has no height (flat)
        Projected, // the relief's stage with projected coordinates
        Clamped,   // the relief's stage clamp-addressed
        NoRelief,  // the draw took no relief: a lit material without it (props, hull parts), or fading in at 0
        // the texture's class takes no parallax (not masonry), its trust coverage is below kParallaxMinCoverage, or a
        // list excludes it
        NotTrusted,
        Other,
    };
    static const char *ParallaxMissName(ParallaxMiss miss);
    // After prepare() (or instead of it, for a draw prepare() never sees): counts the draw for the census (detailed
    // diagnostics only).
    void census(const shim::Device &device, const shim::LayoutInfo &layout, bool ported, bool decal,
                uint32_t cube_variant, const FfDraw &draw);
    static constexpr size_t kParallaxMisses = 16;
    // Draws of the last presented frame that used a lit / baked / coverage variant (effects profile).
    struct Counts
    {
        uint32_t lit = 0, baked = 0, coverage = 0, relief = 0, parallax = 0, glossy = 0, shadowed = 0, ground = 0,
                 aerial = 0, ao = 0, lamp_lit = 0, town_walls = 0, wet = 0;
        // Draws that would take the AO volume, and those that bring an occlusion of their own and so do not.
        uint32_t ao_wanted = 0, ao_own = 0;
        uint32_t contact_wanted = 0;       // draws that would take the contact occlusion, whatever occlusion they bring
        uint32_t flashed = 0, flashes = 0; // flashed: draws lit by a flash; flashes: flashes lighting this frame
        // Textured draws that drew without the parallax, by the reason (ParallaxMiss), so a parallax that never
        // reaches the screen shows in the "effects parallax:" line.
        std::array<uint32_t, kParallaxMisses> parallax_miss{};
        uint32_t aggregate_uploads = 0, aggregate_bytes = 0, aggregate_members = 0, aggregate_fallbacks = 0;
        uint32_t gloss_yields = 0; // draws whose stage 0 gloss gave unit 7 to a stage 1 parallax
    };
    Counts last_frame() const
    {
        return last_frame_;
    }

    void shutdown();

  private:
    enum class Material : uint8_t
    {
        Hull,
        Stone,
        Sail,
        Character,
    };

    // Immutable snapshots: an upload stays valid while the frames keep drawing with the same refs; one not used in
    // a frame is released at its end (Lighting::end_frame).
    std::vector<std::shared_ptr<AggregateUpload>> aggregate_cache_;
    std::vector<bgfx::TextureHandle> aggregate_free_; // of dropped uploads, for the next ones
    uint64_t aggregate_frame_ = 1;
    bgfx::UniformHandle s_aggregate_ = BGFX_INVALID_HANDLE;
    bgfx::TextureHandle aggregate_open_ = BGFX_INVALID_HANDLE;
    bool aggregate_failed_ = false;
    uint8_t aggregate_reported_ = 0; // one log line per fallback reason (bits of report_aggregate_fallback)
    void report_aggregate_fallback(uint8_t reason_bit, const char *text);
    std::shared_ptr<const AggregateUpload> aggregate_upload(std::span<const fx::AggregateRef> refs);
    void prepare_aggregates(FfDraw &draw, const fx::LightSelection &selection, uint8_t directional_mask = 0);
    // The steps of prepare().
    struct DrawPrep;
    struct DrawLights;
    void classify_draw(DrawPrep &p);
    void select_baked_lights(DrawPrep &p);
    void select_relief(DrawPrep &p);
    void select_gloss(DrawPrep &p);
    void classify_surface(DrawPrep &p);
    bool contact_occluded(bool takes);
    bool ground_receiver(DrawPrep &p);
    bool begin_variant(DrawPrep &p);
    void gather_device_lights(DrawPrep &p, DrawLights &lights);
    bool compute_light_terms(DrawPrep &p, const DrawLights &lights);
    int choose_relief_variant(DrawPrep &p, bool two_sided);
    bool apply_gloss(DrawPrep &p);
    void finish_lit(DrawPrep &p, const DrawLights &lights, int relief, int budget);
    void prepare_material(DrawPrep &p);
    void note_halo(const DrawPrep &p);
    void finish_baked(DrawPrep &p, const DrawLights &lights, int relief, bool baked_specular);
    void choose_program(DrawPrep &p, DrawFacts facts);
    fx::Settings settings_{};
    uint32_t flags_ = 0;
    const render::EffectsSurfaceMaterial *surface_ = nullptr;
    shim::BaseTexture *game_relief_ = nullptr;
    bool game_relief_drawn_ = false; // FfVariants::lit_relief has it
    const render::EffectsSway *sway_ = nullptr;
    float sway_time_ = 0.0f; // seconds, wrapped at kSwaySeconds
    // u_fxSway of a lit draw (ff_sway.sh): the wind in the draw's view; zero where nothing bends.
    void prepare_sway(DrawPrep &p);
    bool guesses_sway() const;
    environment::State environment_{};
    bool environment_set_ = false;
    bool environment_reported_ = false;
    bool port_environment_reported_ = false;
    bgfx::UniformHandle u_pbr_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_sway_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle s_puddle_mask_ = BGFX_INVALID_HANDLE, s_puddle_normal_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle s_emission_ = BGFX_INVALID_HANDLE;
    static bool second_coordinates(const DrawPrep &p);
    void prepare_layers(DrawPrep &p, bool normal);
    void prepare_character_wet(FfDraw &draw, const render::EffectsSurfaceMaterial &surface);
    void bind_layers(const FfDraw &draw);
    PaintedBinding painted_binding_;
    bgfx::UniformHandle u_layer_ = BGFX_INVALID_HANDLE;
    std::array<bgfx::UniformHandle, 5> s_layer_{{BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE,
                                                 BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE}}; // mask, albedo, rma,
                                                                                             // normal, stage 1
    bgfx::TextureHandle empty_layers_ = BGFX_INVALID_HANDLE; // bound for an array not there (yet)
    bool layer_emission_reported_ = false;
    bool layer_coordinates_reported_ = false;
    bool lighting_ = false; // per-pixel sun or point lights
    bool gloss_ = false;    // gloss maps on (Settings::gloss with per-pixel specular)
    bgfx::UniformHandle u_gloss_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_skin_tone_ = BGFX_INVALID_HANDLE;
    bool coverage_ = false;
    int budget_ = 0;
    Material material_ = Material::Hull;
    bool technique_set_ = false;
    std::vector<fx::PointLight> dynamic_lights_;        // absolute world
    std::vector<fx::PointLight> device_dynamic_lights_; // the same in the device's camera-relative world
    std::vector<fx::PointLight> candidate_lights_;      // ... those a baked draw may take (scratch of prepare())
    fx::FlashLights flashes_;
    int flash_cap_ = 0; // Settings::flash_lights
    uint32_t flash_events_ = 0;
    std::vector<fx::PointLight> flash_lights_;        // this frame's, absolute world
    std::vector<fx::PointLight> device_flash_lights_; // the same in the device's camera-relative world
    std::chrono::steady_clock::time_point flash_clock_{};
    bool device_lights_origin_valid_ = false;
    glm::vec3 origin_{};
    bool dynamic_lights_this_frame_ = false;
    const fx::SkyState *sky_ = nullptr;
    struct WeatherSun
    {
        glm::vec3 dir{0.0f, 1.0f, 0.0f}, color{};
        bool present = false;
    } weather_sun_;
    WetFrame wet_{};
    bgfx::UniformHandle u_wet_ = BGFX_INVALID_HANDLE;
    // The clouds' shadows, and the view and origin their rows were made for.
    bgfx::UniformHandle u_clouds_ = BGFX_INVALID_HANDLE;
    fx::CloudShadeRows clouds_{};
    std::array<float, 16> clouds_view_{};
    glm::vec3 clouds_origin_{};
    bool clouds_stale_ = true; // the environment or the settings changed since
    void bind_clouds(const std::array<float, 16> &view, const glm::vec3 &origin);
    void find_shaders();

    uint32_t vs_ff_ = 0, vs_lit_ = 0, vs_lit_skin_ = 0, vs_lit_painted_ = 0, fs_coverage_ = 0;
    // Shader ids of kFfProgramRows by FfProgram: [family][specular][relief][sun shadow]
    uint32_t fs_[kFfFamilyRows.size()][kFfSpecularVariants][kFfReliefVariants][kFfShadowVariants] = {};
    std::array<uint32_t, kFfSpecialisedRows.size()> fs_specialised_{};
    uint32_t vs_ground_[2] = {}, fs_ground_ = 0, fs_ground_coverage_ = 0; // FfDraw::ground: [lit per vertex, unlit]
    void find_ground_shaders();
    NormalMaps normal_maps_;
    SunShadows shadows_;
    TownLight town_light_;
    LampShadows lamps_;
    InteriorLight interior_;
    Casters casters_;              // the caster programs and material rule of the sun's layers and the lamp atlases
    ShadowCasters shadow_casters_; // the frame's shadow volumes and the casters collected into them
    TerrainClip terrain_clip_;     // published with the shadow volumes when an object that blends asks for it
    bgfx::UniformHandle u_terrain_ = BGFX_INVALID_HANDLE, s_terrain_ = BGFX_INVALID_HANDLE;
    void prepare_terrain(DrawPrep &p, const render::EffectsSurfaceMaterial &surface);
    void prepare_river(DrawPrep &p, const render::EffectsSurfaceMaterial &surface);
    bool river_reported_ = false;
    void bind_terrain(const FfDraw &draw);
    bool shadow_volumes_prepared_ = false; // shadow_volumes() asked the lights this frame
    bool cube_reported_ = false;
    bool bounds_reported_ = false;
    bool aerial_port_reported_ = false;
    bgfx::UniformHandle u_aerial_axes_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_haze_ = BGFX_INVALID_HANDLE;
    fx::Lighting fx_;
    bgfx::UniformHandle u_ff_ = BGFX_INVALID_HANDLE;
    // The AO volume's parameters (ff_volumes.sh ffAoVolume; its lobes come with the visibility's texture)
    void bind_ao_volume(const FfDraw &draw);
    // Unit 12 (fx::kCausticsStage): the caustics' pattern in the families with them (ff_programs.cmake).
    void bind_unit12(const FfBlocks &blocks);
    // Unit 8 (fx::kRoomLightStage): an interior family's light probes, else the lamps' room light in the lit and baked
    // families with the lamps; in the outdoor material families the outdoor surface data (the shore's wetness history,
    // fs_ff_pbr.sc s_fxSurfaceData).
    void bind_unit8(const FfDraw &draw, const FfFamilyRow &row);
    void bind_surface_data();
    void bind_caustics();
    // The sea set this frame's caustics (or the last frame's) with a pattern.
    bool caustics_set() const;
    std::optional<render::EffectsCaustics> caustics_;
    uint32_t caustics_frame_ = 0; // submitted frame the sea last set them in
    std::optional<render::EffectsShoreWetness> shore_wetness_;
    uint32_t shore_wetness_frame_ = 0;
    std::optional<ShoreWetness::History> shore_history_;
    uint32_t shore_history_frame_ = 0;
    // A history updated this frame or the last, which the outdoor material families read at unit 8.
    const ShoreWetness::History *current_shore_history() const;
    bgfx::UniformHandle s_surface_data_ = BGFX_INVALID_HANDLE;
    bgfx::TextureHandle surface_data_off_ = BGFX_INVALID_HANDLE; // bound when no history: two dry layers
    std::optional<render::EffectsCharactersWetness> characters_wetness_;
    float characters_dt_ = 0.0f;
    uint32_t characters_wetness_frame_ = 0;
    std::optional<render::EffectsCharacterWater> character_water_;
    struct CharacterWet
    {
        std::array<float, 32> heights{}; // the wetness from the feet (0) to the top (31)
        uint32_t frame = 0;              // the submitted frame it was last brought up to
    };
    std::unordered_map<uint64_t, CharacterWet> character_wet_;
    bgfx::UniformHandle u_character_wet_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle s_caustics_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_caustics_ = BGFX_INVALID_HANDLE;
    bgfx::TextureHandle caustics_off_ = BGFX_INVALID_HANDLE; // 1x1 R8 for draws without them (the unit's 2D sampler)
    const Visibility::Bound *ao_volume_ = nullptr;
    float ao_weight_ = 0.0f, visibility_weight_ = 0.0f; // 0..1 while a volume fades in (kVolumeFade)
    float room_sun_ = 1.0f;                             // the share of the sun the materials take (set_visibility)
    std::chrono::steady_clock::time_point ao_since_{}, visibility_since_{};
    bgfx::UniformHandle u_ao_params_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_probes_ = BGFX_INVALID_HANDLE, u_contact_ = BGFX_INVALID_HANDLE;
    // Visibility volume (ff_fragment.sh ffVisibility): sampler stage kVisibilityStage, view -> volume uvw, x on
    void bind_visibility(const FfDraw &draw);
    // The town walls' relight (ff_fragment.sh, u_fxTownWall[0].w = 0: off for this draw).
    void bind_town_wall(const FfDraw &draw);
    bgfx::UniformHandle u_town_wall_ = BGFX_INVALID_HANDLE;
    const Visibility::Bound *visibility_ = nullptr;
    bgfx::UniformHandle s_visibility_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_visibility_matrix_ = BGFX_INVALID_HANDLE;
    bgfx::UniformHandle u_visibility_params_ = BGFX_INVALID_HANDLE;
    bgfx::TextureHandle visibility_open_ = BGFX_INVALID_HANDLE; // 1x1x1: sky 1, open 1
    ViewToVolume visibility_transform_;
    bgfx::UniformHandle u_coverage_ = BGFX_INVALID_HANDLE;
    Counts frame_{}, last_frame_{};
    std::vector<fx::Halo> halo_pending_; // the glows of the draw prepare() took last
    std::vector<fx::Halo> frame_halos_;
    std::optional<fx::SurfaceHalos::Lamp> surface_halo_pending_; // likewise, of a lamp whose surface shines
    uint16_t surface_halo_view_ = UINT16_MAX;                    // this frame's view of their copies
    bool surface_halo_depth_logged_ = false;
    std::vector<std::string> unlit_groups_;
    fx::Halos halos_;
    fx::SurfaceHalos surface_halos_;
    fx::WindowRays window_rays_;
    std::vector<fx::WindowRay> frame_rays_;
    std::optional<fx::WindowRays::Camera> rays_camera_; // of this frame
    uint32_t census_frames_ = 0, logged_parallax_ = 0;
    std::array<uint32_t, kParallaxMisses> logged_miss_{};
    // The parallax's coverage by texture (census()): each texture drawn, its class, whether it drew with the parallax
    // (kCoverageParallax) or why not (a ParallaxMiss), the frame it was last drawn. The "effects parallax coverage:"
    // table counts the textures drawn in the last kCoverageFrames frames. Keyed by TexStore::serial; a texture's
    // status is logged once per window (log_coverage), with every reason it drew with in that window.
    struct Coverage
    {
        std::string name;
        uint32_t seen = 0;   // this window: bit per ParallaxMiss drawn with, bit 31 the parallax
        uint32_t logged = 0; // `seen` of the last line logged for it
        fx::ReliefClass relief = fx::ReliefClass::None;
        uint8_t status = 0;
        const char *rule = nullptr; // a texture without relief: the rule that says so
        uint32_t frame = 0;
        uint32_t parallax_frame = 0; // the last frame it drew with the parallax (0: never)
    };
    std::unordered_map<uint64_t, Coverage> parallax_coverage_;
    uint32_t census_frame_ = 1;
    std::string logged_coverage_;
    void log_census();
    void log_texture(Coverage &c);
    void log_coverage();
};

} // namespace storm::effects
