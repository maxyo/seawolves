#include "storm/fx/post_chain.hpp"

#include "gpu_util.hpp"
#include "storm/fx/color_lut.hpp"
#include "storm/fx/sky.hpp"
#include "storm/render/log.hpp"

#include <algorithm>
#include <bitset>
#include <cmath>
#include <cstring>

// The reference SMAA tables (fetched with SMAA.hlsl, see CMakeLists.txt) and FidelityFX FSR 1's constant setup on
// the CPU (A_CPU: the same FsrEasuCon / FsrRcasCon the reference shaders are written against).
#include "AreaTex.h"
#include "SearchTex.h"
#define A_CPU 1
#include "ffx_a.h"
#include "ffx_fsr1.h"

namespace storm::fx
{
namespace
{
using namespace detail;

// The composite pass changes the picture (bloom, tone curve, grades, dither): otherwise the scene goes
// straight to SMAA / the upscale («Низкая» with FSR 1).
bool NeedsComposite(const Settings &s)
{
    Settings rest = s;
    rest.smaa = rest.lens_flare = false;
    return !rest.PostIsIdentity();
}

// The frame's ACES camera is drawn (and with it the game's bloom).
bool DrawsAces(const Settings &s, const PostChain::Frame &frame)
{
    return PostChain::DrawsCamera(s) && frame.aces;
}
const PostChain::Frame::GameBloom *GameBloomOf(const Settings &s, const PostChain::Frame &frame)
{
    return DrawsAces(s, frame) && frame.game_bloom ? &*frame.game_bloom : nullptr;
}

enum ProgramIndex
{
    kCopy,
    kBloomPrefilter,
    kBloomDown,
    kBloomUp,
    kComposite,                      // + 1 bloom, + 2 tone curve
    kCompositeAces = kComposite + 4, // + 1 bloom: the table holds an ACES camera's tone curve
    kSmaaEdges = kCompositeAces + 2, // vs_fx_smaa_* + fs_fx_smaa_*
    kSmaaWeights,
    kSmaaBlend,
    kEasu,
    kRcas,
    kWobble,
    kFlare,     // vs_fx_sprite + fs_fx_sprite
    kEasuDepth, // + the scene's depth (Frame::scene_depth)
    kRcasDepth,
    kBloomPrefilterGame, // the game's bright pass (Frame::game_bloom)
    kShaftMask,          // the sun shafts (Frame::shafts): the source on the sky
    kShaftBlur,          // ... smeared towards the light
    kCopyDepth,          // the temporal upscaler's picture onto the target with the scene's depth, without sharpening
    kShaftColumns,       // the sun shafts' shown share: the columns of the grid over the source
    kShaftShare,         // ... summed
};

constexpr const char *kFragmentNames[] = {
    "fs_fx_copy",        "fs_fx_bloom_prefilter",
    "fs_fx_bloom_down",  "fs_fx_bloom_up",
    "fs_fx_composite",   "fs_fx_composite_b",
    "fs_fx_composite_t", "fs_fx_composite_bt",
    "fs_fx_composite_a", "fs_fx_composite_ab",
    "fs_fx_smaa_edges",  "fs_fx_smaa_weights",
    "fs_fx_smaa_blend",  "fs_fx_easu",
    "fs_fx_rcas",        "fs_fx_wobble",
    "fs_fx_sprite",      "fs_fx_easu_depth",
    "fs_fx_rcas_depth",  "fs_fx_bloom_prefilter_g",
    "fs_fx_shaft_mask",  "fs_fx_shaft_blur",
    "fs_fx_copy_depth",  "fs_fx_shaft_columns",
    "fs_fx_shaft_share",
};
static_assert(std::size(kFragmentNames) == kShaftShare + 1);

constexpr uint64_t kWriteColor = BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A;
// The scene's depth into the target's: every pixel, whatever was there (Frame::scene_depth).
constexpr uint64_t kWriteDepth = BGFX_STATE_WRITE_Z | BGFX_STATE_DEPTH_TEST_ALWAYS;
} // namespace

PostChain::~PostChain()
{
    Shutdown();
}

PostChain::Programs::~Programs()
{
    for (bgfx::ProgramHandle &program : handles)
        Destroy(program);
}

void PostChain::Shutdown()
{
    // Another chain may still use the shared programs: this one lets go of them, the last one destroys them.
    programs_ = std::make_shared<Programs>();
    uniforms_loaded_ = false;
    for (Target &target : bloom_)
        Destroy(target.fb);
    Destroy(graded_.fb);
    Destroy(smaa_edges_.fb);
    Destroy(smaa_weights_.fb);
    Destroy(antialiased_.fb);
    Destroy(upscaled_.fb);
    temporal_.Shutdown();
    Destroy(smaa_area_);
    Destroy(smaa_search_);
    Destroy(wobbled_.fb);
    Destroy(shaft_mask_.fb);
    Destroy(shafts_.fb);
    Destroy(shaft_columns_.fb);
    Destroy(shaft_share_.fb);
    Destroy(glows_.fb);
    Destroy(black_);
    Destroy(lut_);
    Destroy(u_dither_);
    Destroy(u_wobble_);
    for (bgfx::UniformHandle *uniform :
         {&s_scene_,       &s_bloom_,      &s_lut_,         &u_bloom_,       &u_shafts_,      &u_tone_,
          &u_lut_,         &u_smaa_,       &s_smaa_edges_,  &s_smaa_area_,   &s_smaa_search_, &s_smaa_weights_,
          &u_fsr_,         &u_fsr_out_,    &s_scene_depth_, &s_shafts_,      &u_shaft_light_, &u_shaft_up_,
          &u_shaft_view_,  &u_shaft_blur_, &u_shaft_depth_, &u_shaft_color_, &s_shaft_sky_,   &u_shaft_share_,
          &s_shaft_share_, &s_glows_,      &u_glow_})
        Destroy(*uniform);
    pending_slice_ = -1;
}

void PostChain::EnsureUniforms()
{
    if (!uniforms_loaded_)
    {
        uniforms_loaded_ = true;
        s_scene_ = bgfx::createUniform("s_fxScene", bgfx::UniformType::Sampler);
        s_bloom_ = bgfx::createUniform("s_fxBloomTex", bgfx::UniformType::Sampler);
        s_lut_ = bgfx::createUniform("s_fxLut", bgfx::UniformType::Sampler);
        u_bloom_ = bgfx::createUniform("u_fxBloom", bgfx::UniformType::Vec4);
        u_shafts_ = bgfx::createUniform("u_fxShafts", bgfx::UniformType::Vec4);
        u_tone_ = bgfx::createUniform("u_fxTone", bgfx::UniformType::Vec4);
        u_lut_ = bgfx::createUniform("u_fxLut", bgfx::UniformType::Vec4);
        u_dither_ = bgfx::createUniform("u_fxDither", bgfx::UniformType::Vec4);
        u_wobble_ = bgfx::createUniform("u_fxWobble", bgfx::UniformType::Vec4, 2);
        u_smaa_ = bgfx::createUniform("u_fxSmaa", bgfx::UniformType::Vec4);
        s_smaa_edges_ = bgfx::createUniform("s_fxSmaaEdges", bgfx::UniformType::Sampler);
        s_smaa_area_ = bgfx::createUniform("s_fxSmaaArea", bgfx::UniformType::Sampler);
        s_smaa_search_ = bgfx::createUniform("s_fxSmaaSearch", bgfx::UniformType::Sampler);
        s_smaa_weights_ = bgfx::createUniform("s_fxSmaaWeights", bgfx::UniformType::Sampler);
        u_fsr_ = bgfx::createUniform("u_fxFsr", bgfx::UniformType::Vec4, 4);
        u_fsr_out_ = bgfx::createUniform("u_fxFsrOut", bgfx::UniformType::Vec4);
        s_scene_depth_ = bgfx::createUniform("s_fxSceneDepth", bgfx::UniformType::Sampler);
        s_glows_ = bgfx::createUniform("s_fxGlowTex", bgfx::UniformType::Sampler);
        u_glow_ = bgfx::createUniform("u_fxGlow", bgfx::UniformType::Vec4);
        s_shafts_ = bgfx::createUniform("s_fxShaftTex", bgfx::UniformType::Sampler);
        s_shaft_sky_ = bgfx::createUniform("s_fxShaftSky", bgfx::UniformType::Sampler);
        u_shaft_light_ = bgfx::createUniform("u_fxShaftLight", bgfx::UniformType::Vec4);
        u_shaft_up_ = bgfx::createUniform("u_fxShaftUp", bgfx::UniformType::Vec4);
        u_shaft_view_ = bgfx::createUniform("u_fxShaftView", bgfx::UniformType::Vec4);
        u_shaft_blur_ = bgfx::createUniform("u_fxShaftBlur", bgfx::UniformType::Vec4);
        u_shaft_depth_ = bgfx::createUniform("u_fxShaftDepth", bgfx::UniformType::Vec4);
        u_shaft_color_ = bgfx::createUniform("u_fxShaftColor", bgfx::UniformType::Vec4);
        u_shaft_share_ = bgfx::createUniform("u_fxShaftShare", bgfx::UniformType::Vec4);
        s_shaft_share_ = bgfx::createUniform("s_fxShaftShare", bgfx::UniformType::Sampler);
    }
}

void PostChain::BindSceneDepth(bgfx::ViewId view, bgfx::TextureHandle depth)
{
    // The pass writes every pixel's colour and depth: nothing of the target is loaded (a tile GPU reads no memory).
    bgfx::setViewClear(view, BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH | BGFX_CLEAR_STENCIL, 0x00000000, 1.0f, 0);
    bgfx::setTexture(1, s_scene_depth_, depth, kClampPoint);
}

bgfx::ProgramHandle PostChain::Program(int index)
{
    EnsureUniforms();
    bgfx::ProgramHandle &program = programs_->handles[index];
    static constexpr const char *kSmaaVertex[] = {"vs_fx_smaa_edges", "vs_fx_smaa_weights", "vs_fx_smaa_blend"};
    if (!bgfx::isValid(program))
        program = LoadProgram(index == kFlare                              ? "vs_fx_sprite"
                              : index >= kSmaaEdges && index <= kSmaaBlend ? kSmaaVertex[index - kSmaaEdges]
                                                                           : "vs_fx_screen",
                              kFragmentNames[index]);
    return program;
}

bgfx::ProgramHandle PostChain::CopyProgram()
{
    return Program(kCopy);
}

bool PostChain::DrawsCamera(const Settings &settings)
{
    return settings.scene_grading && settings.tonemap && SupportsLut3d();
}

bool PostChain::Prepare(const Settings &settings, int &budget)
{
    // The programs Submit() picks for these settings (a frame with the scene depth and the sun on screen).
    // A set over the program enum, not a list: it holds every program at most once, so no preset can overflow it.
    // std::bitset::set checks the index, so a new program past kCount fails loudly instead of writing the stack.
    static_assert(Programs::kCount == kShaftShare + 1, "Programs::kCount must cover the program enum");
    std::bitset<Programs::kCount> needed;
    needed.set(kWobble); // underwater, on every preset
    needed.set(kCopy);   // a frame at the display size without post effects (or a scale that is 1 there)
    if (settings.render_height && SupportsLut3d())
    {
        needed.set(kEasu);
        if (settings.sharpen)
            needed.set(kRcas);
        needed.set(settings.sharpen ? kRcasDepth : kEasuDepth); // the game's frames carry the scene's depth up
    }
    if (!settings.PostIsIdentity() && SupportsLut3d())
    {
        if (settings.bloom)
        {
            needed.set(kBloomPrefilter);
            if (game_bloom_seen_)
                needed.set(kBloomPrefilterGame);
            needed.set(kBloomDown);
            needed.set(kBloomUp);
        }
        if (settings.sun_shafts)
        {
            needed.set(kShaftMask);
            needed.set(kShaftColumns);
            needed.set(kShaftShare);
            needed.set(kShaftBlur);
        }
        if (NeedsComposite(settings))
            needed.set(kComposite + (settings.bloom ? 1 : 0) + (settings.tonemap ? 2 : 0));
        if (NeedsComposite(settings) && aces_seen_ && settings.tonemap && settings.scene_grading)
            needed.set(kCompositeAces + (settings.bloom ? 1 : 0));
        if (settings.smaa)
        {
            needed.set(kSmaaEdges);
            needed.set(kSmaaWeights);
            needed.set(kSmaaBlend);
        }
        if (settings.lens_flare)
            needed.set(kFlare);
        if (settings.temporal)
            needed.set(settings.sharpen ? kRcasDepth : kCopyDepth);
    }
    if (settings.temporal && !temporal_.Prepare(budget))
        return false;
    for (int index = 0; index < Programs::kCount; ++index)
        if (needed.test(index) && !bgfx::isValid(programs_->handles[index]))
        {
            if (budget <= 0)
                return false;
            Program(index);
            --budget;
        }
    return true;
}

void PostChain::EnsureTarget(Target &target, uint16_t width, uint16_t height, bgfx::TextureFormat::Enum format)
{
    width = std::max<uint16_t>(width, 1);
    height = std::max<uint16_t>(height, 1);
    target.used = submits_;
    if (bgfx::isValid(target.fb) && target.width == width && target.height == height)
        return;
    Destroy(target.fb);
    target.fb = bgfx::createFrameBuffer(width, height, format, BGFX_TEXTURE_RT | kClampLinear);
    target.width = width;
    target.height = height;
    target.bytes_per_pixel = format == bgfx::TextureFormat::RG8 ? 2 : format == bgfx::TextureFormat::R8 ? 1 : 4;
}

uint64_t PostChain::ReleaseTargets(uint32_t idle_submits)
{
    uint64_t released = 0;
    const auto release = [&](Target &target) {
        if (!bgfx::isValid(target.fb) || (idle_submits && submits_ - target.used < idle_submits))
            return;
        released += uint64_t(target.width) * target.height * target.bytes_per_pixel;
        Destroy(target.fb);
        target = {};
    };
    for (Target &target : bloom_)
        release(target);
    for (Target *target : {&graded_, &smaa_edges_, &smaa_weights_, &antialiased_, &upscaled_, &wobbled_, &shaft_sky_,
                           &shaft_mask_, &shafts_, &shaft_world_, &shaft_columns_, &shaft_share_, &glows_})
        release(*target);
    return released;
}

void PostChain::EnsureSmaaTables()
{
    if (bgfx::isValid(smaa_area_))
        return;
    // As the headers specify: the area table RG8, the search table R8, rows top first; sampled linear, clamped.
    smaa_area_ = bgfx::createTexture2D(AREATEX_WIDTH, AREATEX_HEIGHT, false, 1, bgfx::TextureFormat::RG8, kClampLinear,
                                       bgfx::makeRef(areaTexBytes, sizeof(areaTexBytes)));
    smaa_search_ = bgfx::createTexture2D(SEARCHTEX_WIDTH, SEARCHTEX_HEIGHT, false, 1, bgfx::TextureFormat::R8,
                                         kClampLinear, bgfx::makeRef(searchTexBytes, sizeof(searchTexBytes)));
}

void PostChain::EnsureLut(const Settings &settings, const Frame &frame)
{
    SceneLook scene;
    if (DrawsAces(settings, frame))
        scene.aces = frame.aces;
    else if (settings.scene_grading)
        scene.grade = frame.scene_grade;
    aces_seen_ = aces_seen_ || scene.aces;
    const ColorGrade grade = PlayerGrade(settings);
    constexpr int size = kDefaultLutSize;
    const auto upload = [&](const std::vector<uint8_t> &texels) {
        const bgfx::Memory *memory = bgfx::copy(texels.data(), static_cast<uint32_t>(texels.size()));
        if (!bgfx::isValid(lut_))
            lut_ = bgfx::createTexture3D(size, size, size, false, bgfx::TextureFormat::RGBA8, kClampLinear);
        bgfx::updateTexture3D(lut_, 0, 0, 0, 0, size, size, size, memory);
    };

    // The player's choice changed, a cut, a table of the other kind, or first use: the whole table now.
    if (!bgfx::isValid(lut_) || !(lut_grade_ == grade) || (frame.scene_cut && !(lut_scene_ == scene)) ||
        lut_scene_.aces.has_value() != scene.aces.has_value())
    {
        upload(BuildLutRgba8(grade, size, scene));
        lut_grade_ = grade;
        lut_scene_ = scene;
        pending_slice_ = -1;
        return;
    }
    // The scene grade drifts with the hour and the weather. A full table costs ~13 ms on a desktop CPU, so
    // it is rebuilt only once the drift shows in 8-bit output, a few slices per frame, then swapped in.
    if (pending_slice_ < 0 && !(lut_scene_ == scene) && LookDifference(lut_scene_, scene) > 0.5f / 255.0f)
    {
        pending_scene_ = scene;
        pending_texels_.resize(static_cast<size_t>(size) * size * size * 4);
        pending_slice_ = 0;
    }
    if (pending_slice_ < 0)
        return;
    const int count = std::min(kLutSlicesPerFrame, size - pending_slice_);
    BuildLutSlices(grade, size, pending_scene_, pending_slice_, count, pending_texels_.data());
    pending_slice_ += count;
    if (pending_slice_ == size)
    {
        upload(pending_texels_);
        lut_scene_ = pending_scene_;
        pending_slice_ = -1;
    }
}

uint16_t PostChain::Submit(const Settings &settings, const Frame &input)
{
    if (!bgfx::isValid(input.scene_color) || input.scene_width == 0 || input.scene_height == 0)
        return 0;
    if (const uint64_t released = ReleaseTargets(kIdleSubmits))
        render::Log().info("fx: effects: post chain: released {:.1f} MB of targets unused for {} frames",
                           static_cast<double>(released) / (1024.0 * 1024.0), kIdleSubmits);
    ++submits_;
    Frame frame = input;
    bgfx::ViewId view = frame.first_view;
    const bool same_size = frame.scene_width == frame.target_width && frame.scene_height == frame.target_height;

    // Everything past a plain copy goes through the 3D grading table.
    const bool usable = SupportsLut3d();
    if (!usable && (!settings.PostIsIdentity() || !same_size))
        if (render::Once(reported_lut_))
            render::Log().error("fx: post effects or the upscale are on but the device has no 3D textures "
                                "(Support::lut_3d): frame copied unprocessed");
    // A scene smaller than the target (Settings::render_height) is upscaled by EASU even without any post effect.
    const bool copy_only = (settings.PostIsIdentity() && same_size) || !usable;

    // The underwater wobble replaces the copy, or feeds the wobbled picture to the passes below.
    if (frame.wobble.on && SubmitWobble(frame, view, copy_only))
        return 1;
    if (copy_only)
    {
        SetupView(view, "fx copy", frame.target, frame.target_width, frame.target_height, true);
        const bgfx::ProgramHandle copy = Program(kCopy);
        bgfx::setTexture(0, s_scene_, frame.scene_color, same_size ? kClampPoint : kClampLinear);
        SubmitScreenTriangle(view, copy, kWriteColor, frame.flip_v);
        return 1;
    }

    // The shafts need the scene's depth for their fade near the camera.
    shafts_drawn_ =
        settings.sun_shafts && frame.shafts && bgfx::isValid(frame.scene_depth) && SubmitShafts(settings, frame, view);
    if (settings.sun_shafts && frame.shafts && !bgfx::isValid(frame.scene_depth) && render::Once(reported_depth_))
        render::Log().warn("fx: the sun shafts need the scene's depth, which this frame's scene target cannot "
                           "give (multisampled without a depth resolve): none drawn");
    glows_drawn_ = settings.lamp_halos && SubmitGlows(frame, view);
    const int levels = settings.bloom ? SubmitBloom(settings, frame, view) : 0;

    // The composite (bloom, tone curve, grade), then SMAA and FSR. Different sizes: the scene is the internal picture
    // of Settings::render_height, EASU brings it to the target and RCAS sharpens it there (only after an upscale).
    const bool upscale = !same_size;
    const bool temporal = settings.temporal && bgfx::isValid(frame.temporal.velocity);
    const bool then_smaa = settings.smaa;
    const bool then_sharpen = settings.sharpen && (upscale || temporal);
    const bool composite_is_final = !then_smaa && !upscale && !temporal;
    // When it would change nothing it is skipped, unless it is the pass that writes the target (lens flare alone).
    const bool run_composite = NeedsComposite(settings) || composite_is_final;
    if (run_composite && !composite_is_final)
        EnsureTarget(graded_, frame.scene_width, frame.scene_height);
    if (run_composite)
        SubmitComposite(settings, frame, view, levels, composite_is_final);
    bgfx::TextureHandle current = frame.scene_color;
    if (run_composite && !composite_is_final)
        current = bgfx::getTexture(graded_.fb);

    if (then_smaa)
        current = SubmitSmaa(frame, view, current, upscale, then_sharpen);

    SubmitFsr(settings, frame, view, current, upscale, temporal, then_sharpen);
    if (settings.lens_flare && frame.sun_visibility > 0.0f)
        SubmitLensFlare(settings, frame, view);
    return static_cast<uint16_t>(view - frame.first_view);
}

// The underwater wobble: into the target when nothing else follows (true), else into wobbled_, which is the frame's
// scene from then on.
bool PostChain::SubmitWobble(Frame &frame, bgfx::ViewId &view, bool copy_only)
{
    const float sizes[2] = {static_cast<float>(frame.scene_width), static_cast<float>(frame.scene_height)};
    float wobble[2][4] = {{frame.wobble.phase, bgfx::getCaps()->originBottomLeft ? 1.0f : 0.0f, 0.0f, 0.0f}, {}};
    for (int axis = 0; axis < 2; ++axis)
    {
        // As the game's grid: a whole number of pixels, the picture squeezed by twice that.
        const float d = std::floor(sizes[axis] * std::max(frame.wobble.amplitude, 0.0f));
        wobble[1][axis] = sizes[axis] / (sizes[axis] + 2.0f * d);
        wobble[1][axis + 2] = d / (sizes[axis] + 2.0f * d);
    }
    if (!copy_only)
        EnsureTarget(wobbled_, frame.scene_width, frame.scene_height);
    SetupView(view, "fx underwater wobble", copy_only ? frame.target : wobbled_.fb,
              copy_only ? frame.target_width : frame.scene_width, copy_only ? frame.target_height : frame.scene_height,
              true);
    const bgfx::ProgramHandle program = Program(kWobble);
    bgfx::setUniform(u_wobble_, wobble, 2);
    bgfx::setTexture(0, s_scene_, frame.scene_color, kClampLinear);
    SubmitScreenTriangle(view++, program, kWriteColor, copy_only && frame.flip_v);
    if (copy_only)
        return true;
    frame.scene_color = bgfx::getTexture(wobbled_.fb);
    return false;
}

// The bloom's levels; their count.
int PostChain::SubmitBloom(const Settings &settings, const Frame &frame, bgfx::ViewId &view)
{
    int levels = 0;
    const uint16_t divisor = settings.bloom_downscale >= 4 ? 4 : 2;
    uint16_t width = std::max<uint16_t>(frame.scene_width / divisor, 1);
    uint16_t height = std::max<uint16_t>(frame.scene_height / divisor, 1);
    levels = std::clamp<int>(settings.bloom_levels, 1, kMaxBloomLevels);
    while (levels > 1 && (std::min(width, height) >> levels) < 4)
        --levels;
    for (int i = 0; i <= levels; ++i)
        EnsureTarget(bloom_[i], width >> i, height >> i);

    SetupView(view, "fx bloom bright", bloom_[0].fb, bloom_[0].width, bloom_[0].height, true);
    const PostChain::Frame::GameBloom *game = GameBloomOf(settings, frame);
    const float threshold = game ? game->threshold : std::clamp(settings.bloom_threshold, 0.0f, 0.98f);
    const float knee =
        game ? game->threshold * game->soft_threshold : std::clamp(settings.bloom_knee, 0.0f, 1.0f) * threshold;
    const float prefilter[4] = {1.0f / frame.scene_width, 1.0f / frame.scene_height, threshold, knee};
    game_bloom_seen_ = game_bloom_seen_ || game;
    const bgfx::ProgramHandle bright = Program(game ? kBloomPrefilterGame : kBloomPrefilter);
    bgfx::setUniform(u_bloom_, prefilter);
    bgfx::setTexture(0, s_scene_, frame.scene_color, kClampLinear);
    SubmitScreenTriangle(view++, bright, kWriteColor);

    for (int i = 1; i <= levels; ++i)
    {
        SetupView(view, "fx bloom down", bloom_[i].fb, bloom_[i].width, bloom_[i].height, true);
        const float half[4] = {0.5f / bloom_[i - 1].width, 0.5f / bloom_[i - 1].height, 0.0f, 0.0f};
        const bgfx::ProgramHandle down = Program(kBloomDown);
        bgfx::setUniform(u_bloom_, half);
        bgfx::setTexture(0, s_scene_, bgfx::getTexture(bloom_[i - 1].fb), kClampLinear);
        SubmitScreenTriangle(view++, down, kWriteColor);
    }
    for (int i = levels; i >= 1; --i)
    {
        SetupView(view, "fx bloom up", bloom_[i - 1].fb, bloom_[i - 1].width, bloom_[i - 1].height, true);
        const float half[4] = {0.5f / bloom_[i].width, 0.5f / bloom_[i].height, 0.0f, 0.0f};
        const bgfx::ProgramHandle up = Program(kBloomUp);
        bgfx::setUniform(u_bloom_, half);
        bgfx::setTexture(0, s_scene_, bgfx::getTexture(bloom_[i].fb), kClampLinear);
        SubmitScreenTriangle(view++, up, kWriteColor);
    }
    return levels;
}

void PostChain::SubmitComposite(const Settings &settings, const Frame &frame, bgfx::ViewId &view, int levels,
                                bool composite_is_final)
{
    EnsureLut(settings, frame);
    const bgfx::FrameBufferHandle out = composite_is_final ? frame.target : graded_.fb;
    SetupView(view, "fx composite", out, composite_is_final ? frame.target_width : frame.scene_width,
              composite_is_final ? frame.target_height : frame.scene_height, true);
    const bool aces = lut_scene_.aces.has_value();
    const bgfx::ProgramHandle composite = Program(
        aces ? kCompositeAces + (levels > 0 ? 1 : 0) : kComposite + (levels > 0 ? 1 : 0) + (settings.tonemap ? 2 : 0));
    // The game's bloom replaces this share of the picture by the glow times its intensity (its own engine's
    // composite); ours adds the glow.
    const PostChain::Frame::GameBloom *game = GameBloomOf(settings, frame);
    const float tone[4] = {settings.exposure * (aces ? 1.0f : TonemapExposureBias()),
                           game   ? kGameBloomShare
                           : aces ? 0.0f
                                  : std::clamp(settings.tonemap_strength, 0.0f, 1.0f),
                           game ? kGameBloomShare * game->intensity
                                : settings.bloom_intensity * settings.bloom_strength,
                           settings.exposure};
    const float lut[4] = {static_cast<float>(kDefaultLutSize - 1) / kDefaultLutSize, 0.5f / kDefaultLutSize,
                          kAcesLutLog2Min, 1.0f / (kAcesLutLog2Max - kAcesLutLog2Min)};
    bgfx::setUniform(u_tone_, tone);
    bgfx::setUniform(u_lut_, lut);
    const float dither[4] = {settings.dither ? 1.0f / 255.0f : 0.0f,
                             static_cast<float>((++frame_counter_ * 37u) % 251u), 0.0f, 0.0f};
    bgfx::setUniform(u_dither_, dither);
    bgfx::setTexture(0, s_scene_, frame.scene_color, kClampPoint);
    if (levels > 0)
        bgfx::setTexture(1, s_bloom_, bgfx::getTexture(bloom_[0].fb), kClampLinear);
    bgfx::setTexture(2, s_lut_, lut_, kClampLinear);
    {
        // The sun shafts' light, or none.
        if (!bgfx::isValid(black_))
        {
            static const uint8_t kBlack[4] = {};
            black_ = bgfx::createTexture2D(1, 1, false, 1, bgfx::TextureFormat::RGBA8, kClampPoint,
                                           bgfx::copy(kBlack, sizeof(kBlack)));
        }
        const glm::vec3 c = shafts_drawn_ ? frame.shafts->color : glm::vec3(0.0f);
        const float color[4] = {c.r, c.g, c.b, 0.0f};
        bgfx::setUniform(u_shaft_color_, color);
        bgfx::setTexture(3, s_shafts_, shafts_drawn_ ? bgfx::getTexture(shafts_.fb) : black_, kClampLinear);
    }
    const float glow[4] = {glows_drawn_ ? 1.0f : 0.0f, 0.0f, 0.0f, 0.0f};
    bgfx::setUniform(u_glow_, glow);
    bgfx::setTexture(4, s_glows_, glows_drawn_ ? bgfx::getTexture(glows_.fb) : black_, kClampLinear);
    SubmitScreenTriangle(view++, composite, kWriteColor, composite_is_final && frame.flip_v);
}

// The lamps' glows (Frame::glows, Frame::surface_halos) into glows_. False when there are none: glows_ then keeps an
// earlier frame's.
bool PostChain::SubmitGlows(const Frame &frame, bgfx::ViewId &view)
{
    const bool surfaces = frame.surface_halos && !frame.surface_halos->Empty();
    bool points = frame.halos && !frame.glows.empty();
    // Without the scene's depth nothing says what hides a lamp.
    if (points && !bgfx::isValid(frame.scene_depth))
    {
        if (render::Once(reported_glow_depth_))
            render::Log().error("fx: halos: the scene's depth cannot be read: lamps have no glow");
        points = false;
    }
    if (!surfaces && !points)
        return false;
    if (surfaces)
        frame.surface_halos->Blur(view);
    EnsureTarget(glows_, frame.scene_width / 2, frame.scene_height / 2, LightFormat());
    SetupView(view, "fx lamp glows", glows_.fb, glows_.width, glows_.height, true);
    if (surfaces)
        frame.surface_halos->Draw(view);
    if (points)
        frame.halos->Draw(view, glows_.height, {frame.scene_depth, frame.scene_width, frame.scene_height}, frame.glows);
    ++view;
    return true;
}

// The sun shafts (Frame::shafts) into shafts_: their source on the sky, then smeared towards the light. False when
// the light is off this frame.
bool PostChain::SubmitShafts(const Settings &settings, const Frame &frame, bgfx::ViewId &view)
{
    const Frame::Shafts &g = *frame.shafts;
    if (g.intensity <= 0.0f)
        return false;
    // Without the sky as it was drawn nothing says what covers it.
    if (shaft_sky_submit_ != submits_ || !bgfx::isValid(shaft_sky_.fb))
    {
        if (render::Once(reported_sky_))
            render::Log().warn("fx: the sun shafts need the sky copied after it was drawn into the scene, which this "
                               "frame did not do: none drawn");
        return false;
    }
    const uint16_t divisor = std::max<uint16_t>(settings.sun_shaft_divisor, 1);
    const uint16_t width = std::max<uint16_t>(frame.scene_width / divisor, 1),
                   height = std::max<uint16_t>(frame.scene_height / divisor, 1);
    EnsureTarget(shaft_mask_, width, height, bgfx::TextureFormat::RGBA8);
    EnsureTarget(shaft_columns_, kShaftShareColumns, 1, bgfx::TextureFormat::RGBA8);
    EnsureTarget(shaft_share_, 1, 1, bgfx::TextureFormat::RGBA8);
    EnsureTarget(shafts_, width, height, bgfx::TextureFormat::R8);
    const float light_v = bgfx::getCaps()->originBottomLeft ? 1.0f - g.uv[1] : g.uv[1];
    const float light[4] = {g.light[0], g.light[1], g.light[2], g.radius};
    // zw: a quarter of a mask texel in the scene's uv, where the mask reads its block of the scene.
    const float unproject[4] = {g.inv_proj_x, g.inv_proj_y, 0.25f * divisor / frame.scene_width,
                                0.25f * divisor / frame.scene_height};
    const float up[4] = {g.up[0], g.up[1], g.up[2], 0.0f};
    const float shafts[4] = {g.uv[0], light_v, g.intensity, g.length};
    SetupView(view, "fx shaft source", shaft_mask_.fb, width, height, true);
    bgfx::setUniform(u_shaft_light_, light);
    bgfx::setUniform(u_shaft_view_, unproject);
    bgfx::setUniform(u_shaft_up_, up);
    const bool world = shaft_world_submit_ == submits_ && bgfx::isValid(shaft_world_.fb);
    bgfx::setTexture(0, s_scene_, world ? bgfx::getTexture(shaft_world_.fb) : frame.scene_color, kClampLinear);
    bgfx::setTexture(1, s_shaft_sky_, bgfx::getTexture(shaft_sky_.fb), kClampLinear);
    SubmitScreenTriangle(view++, Program(kShaftMask), kWriteColor);

    // The shown share of the source in this frame, from the mask as just drawn: a square grid over the source's box
    // (two radii each way from the light) of bilinear taps on texel corners two texels apart, so that every texel of
    // the box counts once; its columns summed (fs_fx_shaft_columns), then the columns (fs_fx_shaft_share). A source
    // wider than the grid's kShaftShareColumns taps spreads them: thinner things than their step may then be missed.
    const float half_x = g.radius / g.inv_proj_x * width, half_y = g.radius / g.inv_proj_y * height;
    const float half = std::max(half_x, half_y);
    const float first_x = std::floor(g.uv[0] * width - half), first_y = std::floor(light_v * height - half);
    const int wanted = static_cast<int>(std::ceil(half)) + 2;
    const int taps = std::clamp(wanted, 2, static_cast<int>(kShaftShareColumns));
    const float step = taps == wanted ? 2.0f : (2.0f * half + 2.0f) / static_cast<float>(taps - 1);
    if (taps < wanted && render::Once(reported_share_taps_))
        render::Log().info("fx: the sun shafts' source spans {:.0f} of the mask's texels: its shown share is read with "
                           "{} taps a side, {:.1f} texels apart",
                           2.0f * half, taps, step);
    const float grid[4] = {first_x / width, first_y / height, step / width, step / height};
    const float blur[4] = {g.falloff, static_cast<float>(settings.sun_shaft_samples), g.near_fade,
                           static_cast<float>(taps)};
    SetupView(view, "fx shaft columns", shaft_columns_.fb, kShaftShareColumns, 1, true);
    bgfx::setUniform(u_shaft_share_, grid);
    bgfx::setUniform(u_shaft_blur_, blur);
    bgfx::setTexture(0, s_scene_, bgfx::getTexture(shaft_mask_.fb), kClampLinear);
    SubmitScreenTriangle(view++, Program(kShaftColumns), kWriteColor);
    SetupView(view, "fx shaft share", shaft_share_.fb, 1, 1, true);
    bgfx::setUniform(u_shaft_blur_, blur);
    bgfx::setTexture(0, s_scene_, bgfx::getTexture(shaft_columns_.fb), kClampPoint);
    SubmitScreenTriangle(view++, Program(kShaftShare), kWriteColor);

    const float depth[4] = {g.depth_a, g.depth_b, 0.0f, 0.0f};
    SetupView(view, "fx shafts", shafts_.fb, width, height, true);
    bgfx::setUniform(u_shafts_, shafts);
    bgfx::setUniform(u_shaft_blur_, blur);
    bgfx::setUniform(u_shaft_depth_, depth);
    bgfx::setUniform(u_shaft_light_, light);
    bgfx::setUniform(u_shaft_view_, unproject);
    bgfx::setTexture(0, s_scene_, bgfx::getTexture(shaft_mask_.fb), kClampLinear);
    bgfx::setTexture(1, s_scene_depth_, frame.scene_depth, kClampPoint);
    bgfx::setTexture(2, s_shaft_share_, bgfx::getTexture(shaft_share_.fb), kClampPoint);
    SubmitScreenTriangle(view++, Program(kShaftBlur), kWriteColor);
    return true;
}

bgfx::TextureHandle PostChain::CaptureSky(const Settings &settings, bgfx::ViewId view, bgfx::TextureHandle scene,
                                          uint16_t width, uint16_t height)
{
    EnsureUniforms();
    const uint16_t divisor = std::max<uint16_t>(settings.sun_shaft_divisor, 1);
    EnsureTarget(shaft_sky_, width / divisor, height / divisor, bgfx::TextureFormat::RGBA8);
    SetupView(view, "fx shaft sky", shaft_sky_.fb, shaft_sky_.width, shaft_sky_.height, true);
    bgfx::setTexture(0, s_scene_, scene, kClampLinear);
    if (!SubmitScreenTriangle(view, Program(kCopy), kWriteColor))
        return BGFX_INVALID_HANDLE;
    // For the next Submit: CaptureSky runs while the game draws the frame, Submit after it.
    shaft_sky_submit_ = submits_ + 1;
    return bgfx::getTexture(shaft_sky_.fb);
}

bgfx::TextureHandle PostChain::CaptureWorld(const Settings &settings, bgfx::ViewId view, bgfx::TextureHandle scene,
                                            uint16_t width, uint16_t height)
{
    EnsureUniforms();
    EnsureTarget(shaft_world_, width, height, bgfx::TextureFormat::RGBA8);
    SetupView(view, "fx shaft world", shaft_world_.fb, width, height, true);
    bgfx::setTexture(0, s_scene_, scene, kClampPoint);
    if (!settings.sun_shafts || !SubmitScreenTriangle(view, Program(kCopy), kWriteColor))
        return BGFX_INVALID_HANDLE;
    shaft_world_submit_ = submits_ + 1;
    return bgfx::getTexture(shaft_world_.fb);
}

// SMAA 1x at the scene size: edges, blending weights, neighbourhood blend. The picture it leaves.
bgfx::TextureHandle PostChain::SubmitSmaa(const Frame &frame, bgfx::ViewId &view, bgfx::TextureHandle current,
                                          bool upscale, bool then_sharpen)
{
    EnsureSmaaTables();
    EnsureTarget(smaa_edges_, frame.scene_width, frame.scene_height, SmaaEdgeFormat());
    EnsureTarget(smaa_weights_, frame.scene_width, frame.scene_height);
    const float metrics[4] = {1.0f / frame.scene_width, 1.0f / frame.scene_height,
                              static_cast<float>(frame.scene_width), static_cast<float>(frame.scene_height)};
    // Edge pixels only: the rest discards and keeps the clear (no edge), as the reference requires.
    SetupView(view, "fx smaa edges", smaa_edges_.fb, smaa_edges_.width, smaa_edges_.height, true);
    bgfx::setUniform(u_smaa_, metrics);
    bgfx::setTexture(0, s_scene_, current, kClampLinear);
    SubmitScreenTriangle(view++, Program(kSmaaEdges), kWriteColor);

    SetupView(view, "fx smaa weights", smaa_weights_.fb, smaa_weights_.width, smaa_weights_.height, true);
    bgfx::setUniform(u_smaa_, metrics);
    bgfx::setTexture(0, s_smaa_edges_, bgfx::getTexture(smaa_edges_.fb), kClampLinear);
    bgfx::setTexture(1, s_smaa_area_, smaa_area_, kClampLinear);
    bgfx::setTexture(2, s_smaa_search_, smaa_search_, kClampLinear);
    SubmitScreenTriangle(view++, Program(kSmaaWeights), kWriteColor);

    const bool smaa_is_final = !upscale && !then_sharpen;
    if (!smaa_is_final)
        EnsureTarget(antialiased_, frame.scene_width, frame.scene_height);
    SetupView(view, "fx smaa blend", smaa_is_final ? frame.target : antialiased_.fb,
              smaa_is_final ? frame.target_width : frame.scene_width,
              smaa_is_final ? frame.target_height : frame.scene_height, true);
    bgfx::setUniform(u_smaa_, metrics);
    bgfx::setTexture(0, s_scene_, current, kClampLinear);
    bgfx::setTexture(1, s_smaa_weights_, bgfx::getTexture(smaa_weights_.fb), kClampLinear);
    SubmitScreenTriangle(view++, Program(kSmaaBlend), kWriteColor, smaa_is_final && frame.flip_v);
    if (!smaa_is_final)
        current = bgfx::getTexture(antialiased_.fb);
    return current;
}

// FSR 1: EASU upscales `current` to the target size, RCAS sharpens it there. The constants are the reference's
// (FsrEasuCon / FsrRcasCon); [3].zw of the uniform carries the input size.
void PostChain::SubmitFsr(const Settings &settings, const Frame &frame, bgfx::ViewId &view, bgfx::TextureHandle current,
                          bool upscale, bool temporal, bool then_sharpen)
{
    if (temporal)
    {
        TemporalUpscale::Input input = frame.temporal;
        input.color = current;
        input.render_width = frame.scene_width;
        input.render_height = frame.scene_height;
        input.display_width = frame.target_width;
        input.display_height = frame.target_height;
        input.reset = input.reset || frame.scene_cut;
        if (const bgfx::TextureHandle upscaled = temporal_.Submit(view, input); bgfx::isValid(upscaled))
        {
            current = upscaled;
            upscale = false;
            if (!then_sharpen)
            {
                // The upscaled picture onto the target as it is, with the scene's depth where the chain carries it.
                SetupView(view, "fx temporal copy", frame.target, frame.target_width, frame.target_height, true);
                bgfx::setTexture(0, s_scene_, current, kClampPoint);
                const bool with_depth = bgfx::isValid(frame.scene_depth);
                if (with_depth)
                    BindSceneDepth(view, frame.scene_depth);
                SubmitScreenTriangle(view++, Program(with_depth ? kCopyDepth : kCopy),
                                     kWriteColor | (with_depth ? kWriteDepth : 0), frame.flip_v);
                return;
            }
        }
        else if (!upscale)
        {
            // Nothing upscaled (TemporalUpscale::Submit logged why): the composite's picture onto the target.
            SetupView(view, "fx copy", frame.target, frame.target_width, frame.target_height, true);
            bgfx::setTexture(0, s_scene_, current, kClampPoint);
            SubmitScreenTriangle(view++, Program(kCopy), kWriteColor, frame.flip_v);
            return;
        }
    }
    float fsr[4][4] = {};
    const auto fsr_constants = [&fsr](const AU1 *con, int count, float input_width, float input_height) {
        std::memset(fsr, 0, sizeof(fsr));
        std::memcpy(fsr, con, sizeof(AU1) * count);
        fsr[3][2] = input_width;
        fsr[3][3] = input_height;
    };
    if (upscale)
    {
        varAU4(con0);
        varAU4(con1);
        varAU4(con2);
        varAU4(con3);
        FsrEasuCon(con0, con1, con2, con3, frame.scene_width, frame.scene_height, frame.scene_width, frame.scene_height,
                   frame.target_width, frame.target_height);
        AU1 con[16];
        std::memcpy(con, con0, sizeof(AU1) * 4);
        std::memcpy(con + 4, con1, sizeof(AU1) * 4);
        std::memcpy(con + 8, con2, sizeof(AU1) * 4);
        std::memcpy(con + 12, con3, sizeof(AU1) * 2); // con3.zw are unused by EASU and carry the input size
        fsr_constants(con, 14, frame.scene_width, frame.scene_height);
        if (then_sharpen)
            EnsureTarget(upscaled_, frame.target_width, frame.target_height);
        SetupView(view, "fx fsr easu", then_sharpen ? upscaled_.fb : frame.target, frame.target_width,
                  frame.target_height, true);
        const float out_size[4] = {static_cast<float>(frame.target_width), static_cast<float>(frame.target_height),
                                   0.0f, 0.0f};
        bgfx::setUniform(u_fsr_, fsr, 4);
        bgfx::setUniform(u_fsr_out_, out_size);
        // EASU fetches texels: the sampler state does not matter.
        bgfx::setTexture(0, s_scene_, current, kClampPoint);
        const bool with_depth = !then_sharpen && bgfx::isValid(frame.scene_depth);
        if (with_depth)
            BindSceneDepth(view, frame.scene_depth);
        SubmitScreenTriangle(view++, Program(with_depth ? kEasuDepth : kEasu),
                             kWriteColor | (with_depth ? kWriteDepth : 0), !then_sharpen && frame.flip_v);
        // Without RCAS EASU wrote the target itself: upscaled_ is neither made nor read (fx_sharpen=0 at a render scale
        // once read the texture of its invalid frame buffer and crashed).
        if (then_sharpen)
            current = bgfx::getTexture(upscaled_.fb);
    }
    if (then_sharpen)
    {
        // sharpness 1 = 0 stops (the reference's maximum), 0 = 2 stops softer.
        varAU4(con0);
        FsrRcasCon(con0, 2.0f * (1.0f - std::clamp(settings.sharpness, 0.0f, 1.0f)));
        con0[1] = con0[2] = con0[3] = 0; // packed halves of the 16-bit path: not used in the 32-bit one
        fsr_constants(con0, 4, frame.target_width, frame.target_height);
        SetupView(view, "fx fsr rcas", frame.target, frame.target_width, frame.target_height, true);
        bgfx::setUniform(u_fsr_, fsr, 4);
        bgfx::setTexture(0, s_scene_, current, kClampPoint);
        const bool with_depth = bgfx::isValid(frame.scene_depth);
        if (with_depth)
            BindSceneDepth(view, frame.scene_depth);
        SubmitScreenTriangle(view++, Program(with_depth ? kRcasDepth : kRcas),
                             kWriteColor | (with_depth ? kWriteDepth : 0), frame.flip_v);
    }
}

// The lens flare: procedural sprites added on top of the finished image.
void PostChain::SubmitLensFlare(const Settings &settings, const Frame &frame, bgfx::ViewId &view)
{
    struct Element
    {
        float along;   // position on the line sun -> screen centre -> beyond (0 = at the sun)
        float size;    // half height in clip units
        float stretch; // width / height
        float shape;   // fs_fx_sprite.sc: 0 glare, 1 ghost, 2 streak
        float r, g, b;
    };
    static constexpr Element kElements[] = {
        {0.0f, 0.62f, 1.0f, 0.0f, 0.42f, 0.36f, 0.26f},   {0.0f, 0.10f, 14.0f, 2.0f, 0.20f, 0.26f, 0.36f},
        {0.42f, 0.050f, 1.0f, 1.0f, 0.05f, 0.09f, 0.05f}, {0.70f, 0.110f, 1.0f, 1.0f, 0.08f, 0.045f, 0.03f},
        {1.22f, 0.080f, 1.0f, 1.0f, 0.04f, 0.05f, 0.09f}, {1.60f, 0.190f, 1.0f, 1.0f, 0.045f, 0.04f, 0.025f},
        {2.05f, 0.045f, 1.0f, 1.0f, 0.06f, 0.07f, 0.04f},
    };
    const float sx = frame.sun_uv[0] * 2.0f - 1.0f;
    const float sy = (1.0f - frame.sun_uv[1] * 2.0f) * (frame.flip_v ? -1.0f : 1.0f);
    // Fades out as the sun leaves the screen.
    const float off_screen = std::max(std::fabs(sx), std::fabs(sy));
    const float strength =
        settings.lens_flare_intensity * frame.sun_visibility * std::clamp((1.25f - off_screen) / 0.35f, 0.0f, 1.0f);
    const float glare = strength * std::clamp(frame.sun_glare, 0.0f, 1.0f);
    const float ghosts = glare * std::clamp(frame.sun_ghosts, 0.0f, 1.0f);
    struct Vertex
    {
        float pos[3], color[3], uv[3];
    };
    static const bgfx::VertexLayout layout = [] {
        bgfx::VertexLayout l;
        l.begin()
            .add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float)
            .add(bgfx::Attrib::Normal, 3, bgfx::AttribType::Float)
            .add(bgfx::Attrib::TexCoord0, 3, bgfx::AttribType::Float)
            .end();
        return l;
    }();
    const uint32_t count = static_cast<uint32_t>(std::size(kElements)) * 6;
    if (glare > 0.0f && bgfx::getAvailTransientVertexBuffer(count, layout) >= count)
    {
        bgfx::TransientVertexBuffer buffer;
        bgfx::allocTransientVertexBuffer(&buffer, count, layout);
        auto *v = reinterpret_cast<Vertex *>(buffer.data);
        const float aspect = static_cast<float>(frame.target_height) / static_cast<float>(frame.target_width);
        for (const Element &e : kElements)
        {
            const float k = e.shape == 1.0f ? ghosts : glare;
            const float cx = sx * (1.0f - e.along), cy = sy * (1.0f - e.along);
            const float corners[6][2] = {{-1, -1}, {1, -1}, {-1, 1}, {-1, 1}, {1, -1}, {1, 1}};
            for (const auto &corner : corners)
                *v++ = {{cx + corner[0] * e.size * e.stretch * aspect, cy + corner[1] * e.size, 0.0f},
                        {e.r * frame.sun_color[0] * k, e.g * frame.sun_color[1] * k, e.b * frame.sun_color[2] * k},
                        {corner[0], corner[1], e.shape}};
        }
        const bgfx::ProgramHandle flare = Program(kFlare);
        SetupView(view, "fx lens flare", frame.target, frame.target_width, frame.target_height);
        bgfx::setVertexBuffer(0, &buffer);
        bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_BLEND_ADD);
        bgfx::submit(view++, flare);
    }
}

} // namespace storm::fx
