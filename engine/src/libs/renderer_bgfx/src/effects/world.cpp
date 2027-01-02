// World passes of the graphics effects: the analytic sky and the improvements of the game's own sea.
// The consumer entities (SKY, shadow) call them where they would draw their legacy passes; the draws go into the shim's
// current game view in submission order, with the D3D camera of that moment as the bgfx view transform.
#include "effects/effects.hpp"

#include "effects/scene_reveal.hpp"
#include "shim/device.hpp"
#include "storm/render/depth_stencil.hpp"

#include <bx/math.h>

#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace storm::effects
{

namespace
{
// The Sea2 unit the wakes' target (fx::SeaWakes, sea_wakes.sh) is bound to (free on the Sea2 draws: fs_port_sea2.sc).
constexpr uint8_t kWakeStage = 12;
// The Sea2 units of the scene's colour behind the water and of the surf foam's lace (fs_port_sea2.sc s_seaScene,
// s_seaLace): the interiors' room light and lamp grid units, which no sea draw has.
constexpr uint8_t kSeaSceneStage = 8;
constexpr uint8_t kSeaLaceStage = 9;
constexpr uint8_t kSeaReflectionStage = 10; // the reflection cube's depth (fs_port_sea2.sc s_seaReflection)
// The sea's mirror (fs_port_sea2.sc s_seaMirror): the 2D unit of stage 3, whose texture the sea's draws bind as a cube
// (unit 11).
constexpr uint8_t kSeaMirrorStage = 3;
constexpr uint8_t kSeaMirrorDepthStage = 7; // the lit draws' material unit, which the sea's program has not
// The Sea2 unit of the sea's ship wake (effects::ShipWake, sea_wakes.sh s_seaShip): the emission's unit, which the
// sea's draws leave free (stage 2 without a texture).
constexpr uint8_t kShipWakeStage = 2;
// Metres one repeat of the game's foam texture (pena.tga, a photograph of churned water) covers.
constexpr double kFoamTile = 10.0;

// D3D perspective: _33 = f / (f - n), _43 = -n f / (f - n). Leaves the planes as they are for other matrices.
void clip_planes(const D3DMATRIX &p, float &near_plane, float &far_plane)
{
    if (p.m[2][2] != 0.0f && p.m[2][2] != 1.0f)
    {
        near_plane = -p.m[3][2] / p.m[2][2];
        far_plane = p.m[3][2] / (1.0f - p.m[2][2]);
    }
}

} // namespace

// D3D clip space -> backend clip space, as Device::apply_ff_uniforms builds it for the fixed-function draws (without
// depth bias): y flipped on bottom-left-origin backends, D3D's half-pixel offset, depth 0..1 -> -1..1 where the
// backend wants it. The fx draws then land on exactly the pixels and depths of the shim's own geometry.
std::array<float, 16> BackendProjection(const shim::Device &device, const D3DMATRIX &proj)
{
    const auto &context = shim::Context::instance();
    const float vw = static_cast<float>(std::max<DWORD>(1, device.s.viewport.Width));
    const float vh = static_cast<float>(std::max<DWORD>(1, device.s.viewport.Height));
    const std::array<float, 2> scale = device.target_scale();
    const fx::RowMatrix fix =
        fx::ClipFixup(vw * scale[0], vh * scale[1], context.flip_y(), context.caps()->homogeneousDepth, 0.0,
                      Host::instance().temporal().jitter(device));
    float fixf[16];
    for (int i = 0; i < 16; ++i)
        fixf[i] = static_cast<float>(fix[i]);
    std::array<float, 16> out;
    bx::mtxMul(out.data(), &proj.m[0][0], fixf);
    return out;
}

render::EffectsSea Host::sea() const
{
    return {settings_.sea_cascades, settings_.sea_cascade_size, settings_.sea_reflections,
            device_ready_ && settings_.sea_scene_colour};
}

render::EffectsWorld Host::world() const
{
    render::EffectsWorld world;
    if (!device_ready_)
        return world;
    world.lens_flare = settings_.lens_flare;
    world.flash_lights = lighting_.flashes_on();
    return world;
}

void Host::update_sky(float camera_height)
{
    sky_.SetCloudRemake(settings_.cloud_remake);
    sky_.Update(weather_input(), camera_height);
}

void Host::draw_sky()
{
    shim::Device *device = shim::Device::current;
    if (!device || !device_ready_ || !shim::Context::instance().ready() || !env_.sky_drawn)
        return;
    const D3DMATRIX &v = device->s.view, &p = device->s.proj;
    if (p.m[2][3] == 0.0f || p.m[0][0] == 0.0f || p.m[1][1] == 0.0f)
        return; // no perspective camera: no sky
    update_sky(camera_height_);
    // The view-space direction through a corner of D3D's clip space, turned into the world: the inverse of the view's
    // rotation is its transpose.
    const auto corner = [&](float x, float y) {
        const glm::vec3 eye{x / p.m[0][0], y / p.m[1][1], 1.0f};
        glm::vec3 world;
        for (int j = 0; j < 3; ++j)
            world[j] = eye[0] * v.m[j][0] + eye[1] * v.m[j][1] + eye[2] * v.m[j][2];
        return world;
    };
    const std::array<glm::vec3, 3> corners = {corner(-1.0f, -1.0f), corner(1.0f, -1.0f), corner(-1.0f, 1.0f)};
    const bool flip_y = shim::Context::instance().flip_y();
    const bgfx::ViewId view = device->effects_view(false);
    const std::array<float, 4> out = device->scene_out();
    sky_.Draw(view, corners, flip_y, out);
    // The sky alone, small, ahead of the scene, so nothing reads the scene while it is drawn: the sun shafts compare
    // the finished scene with it, the water look sees it under the sea. The sky drawn into a reflection is not the
    // scene's.
    if (!device->view_color || device->lane_of(*device->view_color) != shim::ViewSchedule::Lane::Scene)
        return;
    std::array<float, 16> projection;
    std::memcpy(projection.data(), &p.m[0][0], sizeof(projection));
    shafts_shown_ = settings_.sun_shafts && shafts(projection);
    if (!shafts_shown_ && !(settings_.sea_scene_colour && sea_underlay_.wanted()))
        return;
    const shim::TexStore &color = *device->view_color;
    const fx::PostChain::SmallSkyTarget sky =
        post_.PrepareSmallSky(settings_, static_cast<uint16_t>(color.width), static_cast<uint16_t>(color.height));
    if (!bgfx::isValid(sky.target))
        return;
    const bgfx::ViewId small = device->side_view("fx small sky", bgfx::getTexture(sky.target).idx);
    if (small == UINT16_MAX)
        return; // the view budget is spent: side_view said so
    bgfx::setViewFrameBuffer(small, sky.target);
    bgfx::setViewRect(small, 0, 0, sky.width, sky.height);
    bgfx::setViewClear(small, BGFX_CLEAR_COLOR, 0x00000000); // a tile GPU does not load the last frame's
    if (sky_.Draw(small, corners, flip_y, out))
        post_.SmallSkyDrawn();
}

bool Host::capture_world(shim::Device &device)
{
    if (!shafts_shown_ || !post_.HasSmallSky() || !device.rt || !device.view_color ||
        device.lane_of(*device.view_color) != shim::ViewSchedule::Lane::Scene)
        return false;
    shim::TexStore *color = device.rt->store.get();
    color->sync();
    const bgfx::ViewId copy = device.effects_target_view("fx shaft world", {}, {color->handle.idx});
    const bgfx::TextureHandle world = post_.CaptureWorld(
        settings_, copy, color->handle, static_cast<uint16_t>(color->width), static_cast<uint16_t>(color->height));
    if (bgfx::isValid(world))
        device.schedule.write(copy, world.idx);
    return true;
}

glm::vec3 Host::sky_mean()
{
    return fx::CompressHdr(sky_state().mean, env_.exposure);
}

glm::vec3 Host::sky_horizon()
{
    return sky_state().horizon;
}

bool Host::begin_world_pass(WorldPass &pass, const render::EffectsMatrix &view, bool fresh)
{
    shim::Device *device = shim::Device::current;
    if (!device || !device_ready_ || !shim::Context::instance().ready())
        return false;
    pass.view_mtx = view;
    pass.projection = BackendProjection(*device, device->s.proj);
    std::array<float, 32> transform;
    std::copy(pass.view_mtx.begin(), pass.view_mtx.end(), transform.begin());
    std::copy(pass.projection.begin(), pass.projection.end(), transform.begin() + 16);
    pass.view = device->effects_view(fresh);
    // One view transform per bgfx view: a second camera in the same shim view (rare) gets a view of its own.
    if (pass.view == transform_view_ && transform != transform_)
        pass.view = device->effects_view(true);
    if (pass.view != transform_view_ || transform != transform_)
    {
        bgfx::setViewTransform(pass.view, pass.view_mtx.data(), pass.projection.data());
        transform_view_ = pass.view;
        transform_ = transform;
    }
    // Camera position: -t * R^T of the row-vector view matrix.
    const auto &v = view;
    for (int i = 0; i < 3; ++i)
        pass.camera[i] = -(v[12] * v[i * 4 + 0] + v[13] * v[i * 4 + 1] + v[14] * v[i * 4 + 2]);
    clip_planes(device->s.proj, pass.near_plane, pass.far_plane);
    camera_height_ = pass.camera[1];
    return true;
}

// Under the loading cover (HideScenePicture: the game picture is drawn for its resources, not shown) the sea's draws
// are discarded (Device::submit_draw) and nothing reads its backdrop or depth capture: they are drawn in the first
// covered frame (their targets and the capture's pipeline are made then) and not again until the picture shows. The
// frames that follow draw them as before: a sea drawn under the cover keeps the backdrop armed (sea_drawn_). A sea
// drawn into another target is not hidden. True: this frame leaves them out.
bool Host::sea_depth_covered(const shim::Device &device)
{
    if (device.rt != device.back_color)
        return false;
    const uint32_t frame = shim::Context::instance().submitted_frames();
    const shim::TexStore *picture = device.held_color   ? device.held_color.get()
                                    : device.back_color ? device.back_color->store.get()
                                                        : nullptr;
    if (!picture || !HideScenePicture(shim::Context::instance().Surface().generation, picture->serial))
    {
        if (sea_cover_skipped_ > 0)
            render::Log().info("effects: sea: its backdrop and depth capture were left out in {} frames under the "
                               "loading cover",
                               sea_cover_skipped_);
        sea_cover_skipped_ = 0;
        return false;
    }
    if (sea_covered_frame_ != frame)
    {
        sea_cover_skip_ = sea_covered_frame_ != UINT32_MAX && sea_covered_frame_ + 1 == frame;
        sea_covered_frame_ = frame;
        sea_cover_skipped_ += sea_cover_skip_;
    }
    return sea_cover_skip_;
}

void Host::prepare_sea(shim::Device &device)
{
    if (!bgfx::isValid(u_sea_fx_))
    {
        u_sea_fx_ = bgfx::createUniform("u_seaFx", bgfx::UniformType::Vec4, kSeaFxRows);
        s_sea_depth_ = bgfx::createUniform("s_seaDepth", bgfx::UniformType::Sampler);
        s_sea_scene_ = bgfx::createUniform("s_seaScene", bgfx::UniformType::Sampler);
        s_sea_lace_ = bgfx::createUniform("s_seaLace", bgfx::UniformType::Sampler);
    }
    if (device.rt == device.back_color && device.scene_done && render::Once(sea_after_scene_logged_))
        render::Log().error("effects: the sea is drawn after an interface ended the 3D scene: it is outside the tone "
                            "curve and the colour grade (logged once)");
    float near_plane = 0.1f, far_plane = 4000.0f;
    clip_planes(device.s.proj, near_plane, far_plane);
    bool soft_edges = device_ready_ && settings_.sea_soft_edges;
    bool behind = device_ready_ && settings_.sea_depth;
    bool depth_ready = false;
    const uint32_t frame = shim::Context::instance().submitted_frames();
    const bool into_scene = sea_backdrop_target(device);
    const bool depth = (soft_edges || behind) && !sea_depth_covered(device);
    if (depth && into_scene)
    {
        // The scene distance behind the sea: the backdrop of this frame (sea_backdrop), captured at the sea's first
        // draw into the scene in a view ahead of the scene. A frame without one (the first frame of a sea) has hard
        // edges.
        if (sea_backdrop_frame_ != frame && sea_backdrop_armed(device))
        {
            // Nothing drew depth before the sea: the backdrop is the cleared depth, as the scene's is.
            if (open_sea_backdrop_view(device, sea_backdrop_transform(device)))
                bgfx::touch(sea_backdrop_view_);
        }
        if (sea_backdrop_frame_ == frame &&
            (sea_depth_held_.frame != frame || sea_depth_held_.source != &sea_backdrop_depth_))
        {
            const bgfx::ViewId capture = device.effects_target_view("fx sea depth", {}, {sea_backdrop_depth_.idx});
            const bool captured = sea_depth_.Capture(capture, sea_backdrop_depth_, sea_backdrop_width_,
                                                     sea_backdrop_height_, near_plane, far_plane);
            if (bgfx::isValid(sea_depth_.Texture()))
                device.schedule.write(capture, sea_depth_.Texture().idx);
            sea_depth_held_.captured(captured, frame, device.rt, &sea_backdrop_depth_);
        }
        depth_ready = sea_backdrop_frame_ == frame && sea_depth_held_.holds(frame, device.rt, &sea_backdrop_depth_) &&
                      bgfx::isValid(sea_depth_.Texture());
    }
    else if (depth)
    {
        // The sea in another target: the depth of that target, read in a view of its own before the first sea draw
        // into it in this frame; the sea then continues in a new view on the same target.
        shim::TexStore *color = device.rt ? device.rt->store.get() : nullptr;
        // new_view may substitute single_depth for a multisampled back-depth attachment.
        // Use what this target actually writes, never the nominal D3D depth surface.
        if (color)
            device.ensure_view();
        shim::TexStore *depth = color ? device.view_depth : nullptr;
        // ConstrainSettings keeps the soft edges off where the backend does not resolve multisampled depth.
        const bool readable = SeaDepthReadable(color, depth, support_.msaa_depth);
        if (!readable)
        {
            soft_edges = behind = false;
            if (render::Once(sea_depth_logged_))
                render::Log().error("effects: the sea is drawn into a target without a readable depth: no soft sea "
                                    "edges or depth behind the water there (logged once)");
        }
        else if (!sea_depth_held_.holds(frame, device.rt, depth))
        {
            depth->sync();
            const bgfx::ViewId capture = device.effects_view(true);
            const bool captured = sea_depth_.Capture(capture, depth->handle, static_cast<uint16_t>(color->width),
                                                     static_cast<uint16_t>(color->height), near_plane, far_plane);
            device.effects_view(true);
            sea_depth_held_.captured(captured, frame, device.rt, depth);
        }
        depth_ready = readable && sea_depth_held_.holds(frame, device.rt, depth) && bgfx::isValid(sea_depth_.Texture());
    }
    soft_edges &= depth_ready;
    behind &= depth_ready;
    // The scene's colour behind the water: the underlay of this frame, else copied once a frame at the first sea draw
    // into a target, which ends the scene's view there; the sea then goes on in a new view on it.
    bool scene_colour = false;
    if (depth_ready && settings_.sea_scene_colour && device.rt)
    {
        scene_colour = into_scene && sea_underlay_.finish(device, post_, sea_underlay_cover(device));
        if (!scene_colour)
        {
            device.ensure_view();
            const shim::TexStore *color = device.rt->store.get();
            if (!sea_scene_held_.holds(frame, device.rt, color))
                sea_scene_held_.captured(sea_underlay_.capture(device, post_), frame, device.rt, color);
            scene_colour = sea_scene_held_.holds(frame, device.rt, color);
        }
    }
    if (into_scene) // the next frames draw the backdrop (sea_backdrop)
    {
        sea_drawn_frame_ = shim::Context::instance().frame_index();
        sea_drawn_ = true;
    }
    // The ship wake's target holds the swash's chart too (the sea has no unit to spare): made for either.
    const bool wake = device_ready_ && settings_.sea_ship_wake > 0 && sea_frame_.ship_wake && sea_frame_set_ == frame;
    const bool chart = device_ready_ && settings_.sea_swash && sea_frame_.swash && sea_frame_set_ == frame;
    const bool wake_target =
        (wake || chart) && ship_wake_.Render(device, wake ? &*sea_frame_.ship_wake : nullptr,
                                             chart ? std::array<uint16_t, 2>{SwashChart::kSize, 3 * SwashChart::kSize}
                                                   : std::array<uint16_t, 2>{},
                                             wake ? settings_.sea_ship_wake : 0, frame);
    ship_wake_ready_ = wake && wake_target;
    advance_sea_wakes(device);
    if (device_ready_ && sea_frame_.height && sea_frame_set_ == frame &&
        sea_height_.Render(device, sea_frame_, frame, *sea_frame_.height))
    {
        sea_height_drawn_ = *sea_frame_.height;
        sea_height_frame_ = frame;
        if (sea_frame_.shore_wetness)
            lighting_.set_shore_history(
                shore_wetness_.Update(device, sea_height_drawn_, *sea_frame_.shore_wetness, sea_frame_.dt, frame),
                frame);
    }
    if (swash_frame_ != frame)
    {
        swash_frame_ = frame;
        swash_ =
            chart && wake_target ? swash_chart_.Update(device, sea_frame_, *sea_frame_.swash, frame) : std::nullopt;
        if (swash_ && !ship_wake_.CopyChart(device, swash_->texture))
            swash_.reset();
    }
    // After the passes above: each of their draws ends with bgfx dropping the textures bound so far, and the sea's
    // program would read whatever another draw left on the wakes' units (its alpha as the ship wake's height).
    set_sea_wakes_uniforms(device);
    if (bgfx::isValid(sea_wakes_.Target()))
        device.note_read(sea_wakes_.Target()); // bound when there are wakes
    const bool specular = device_ready_ && settings_.sea_specular && has_weather();
    const auto &sun = env_.light_dir;
    // clang-format off
    const bool sun_lit = has_weather() && env_.light_is_sun;
    const float clear_sky = sun_lit ? env_.DiscShown() : 0.0f;
    // The water lights in linear scene units: the light times the exposure (as much of the sun as the sky shows) and
    // the exposure for its limits.
    const float exposure = has_weather() ? env_.exposure : 1.0f;
    const glm::vec3 light = has_weather() ? glm::max(env_.water_light, glm::vec3(0.0f)) * exposure *
                                                (sun_lit ? clear_sky : 1.0f)
                                          : glm::vec3(0.0f);
    // The reflection cube's depth (capture_sea_reflection_face): kept with the cube's faces, which are drawn by turns.
    const bool reflection = bgfx::isValid(sea_depth_.Reflection()) && sea_reflection_faces_;
    // The sun's own light on the level water (its weather's strength, the rain's dimming in it), 0 by night.
    const float sun_on_water =
        has_weather() ? std::max(env_.sun_dir.y, 0.0f) * std::max({env_.sun_light.r, env_.sun_light.g, env_.sun_light.b, 0.0f})
                      : 0.0f;
    const float sea_fx[28] = {
        exposure, soft_edges ? 1.0f : 0.0f, specular ? 1.0f : 0.0f, far_plane,
        sun[0], sun[1], sun[2], 0.0f,
        0.0f, light.r, light.g, 1.0f / std::max(settings_.sea_edge_depth, 0.01f),
        has_weather() ? std::max(env_.fill_intensity, 0.0f) : 1.0f, sun_on_water, 0.0f, behind ? 1.0f : 0.0f,
        0.0f, 0.0f, 0.0f, light.b,
        0.0f, 0.0f, 0.0f, sun_lit ? 1.0f : 0.0f,
        scene_colour ? 1.0f : 0.0f, 0.0f, reflection ? 1.0f : 0.0f, sea_reflection_far_,
    };
    // clang-format on
    float rows[kSeaFxRows][4]{};
    memcpy(rows, sea_fx, sizeof(sea_fx));
    // The mirror of this frame (rows 7..11): its rows from the mirrored camera, whether it is bound and its margins.
    const bgfx::TextureHandle mirror{sea_frame_.mirror && sea_frame_set_ == frame ? sea_frame_.mirror->texture
                                                                                  : bgfx::kInvalidHandle};
    const bool mirrored = bgfx::isValid(mirror);
    const bgfx::TextureHandle mirror_depth{mirrored ? sea_frame_.mirror->depth : bgfx::kInvalidHandle};
    if (mirrored)
    {
        for (int row = 0; row < 4; ++row)
            memcpy(rows[7 + row], &sea_frame_.mirror->rows[row][0], sizeof(rows[0]));
        rows[11][0] = 1.0f;
        rows[11][1] = sea_frame_.mirror->margin.x;
        rows[11][2] = sea_frame_.mirror->margin.y;
        rows[11][3] = bgfx::isValid(mirror_depth) ? 1.0f : 0.0f;
        if (!bgfx::isValid(mirror_depth) && render::Once(sea_mirror_depth_logged_))
            render::Log().error("effects: the sea's mirror has no readable depth: the water judges what it reflects by "
                                "the reflection cube (logged once)");
    }
    bgfx::setUniform(u_sea_fx_, rows, kSeaFxRows);
    lighting_.bind_sea_clouds(device);
    // Bound either way: a texture of another kind left on the unit drops the draw (GL).
    if (!bgfx::isValid(sea_no_mirror_))
    {
        static const uint32_t black = 0;
        s_sea_mirror_ = bgfx::createUniform("s_seaMirror", bgfx::UniformType::Sampler);
        sea_no_mirror_ = bgfx::createTexture2D(1, 1, false, 1, bgfx::TextureFormat::RGBA8, BGFX_SAMPLER_POINT,
                                               bgfx::copy(&black, sizeof(black)));
    }
    bgfx::setTexture(kSeaMirrorStage, s_sea_mirror_, mirrored ? mirror : sea_no_mirror_, BGFX_SAMPLER_UVW_CLAMP);
    if (mirrored)
        device.note_read(mirror);
    if (!bgfx::isValid(s_sea_mirror_depth_))
        s_sea_mirror_depth_ = bgfx::createUniform("s_seaMirrorDepth", bgfx::UniformType::Sampler);
    bgfx::setTexture(kSeaMirrorDepthStage, s_sea_mirror_depth_,
                     bgfx::isValid(mirror_depth) ? mirror_depth : sea_no_mirror_,
                     BGFX_SAMPLER_UVW_CLAMP | BGFX_SAMPLER_POINT);
    if (bgfx::isValid(mirror_depth))
        device.note_read(mirror_depth);
    if (depth_ready) // otherwise neither optical feature reads the unit
    {
        bgfx::setTexture(fx::kNormalMapStage, s_sea_depth_, sea_depth_.Texture(),
                         BGFX_SAMPLER_UVW_CLAMP | BGFX_SAMPLER_POINT);
        device.note_read(sea_depth_.Texture());
    }
    // The lace is read at grazing views across the surf: the world textures' anisotropic filter keeps its thin strands
    // (the shim gives it to every mip-mapped world texture it binds; this unit is bound here).
    if (sea_frame_.foam_lace != UINT16_MAX) // set whenever the sea draws
        bgfx::setTexture(kSeaLaceStage, s_sea_lace_, bgfx::TextureHandle{sea_frame_.foam_lace},
                         device.world_anisotropy ? BGFX_SAMPLER_MIN_ANISOTROPIC | BGFX_SAMPLER_MAG_ANISOTROPIC
                                                 : UINT32_MAX);
    // The sampler is a cube in the program: without the reflection's depth it gets an empty cube (the reflection then
    // treats every texel as sky, u_seaFx[6].z = 0), never a 2D texture another program left on the unit.
    if (!bgfx::isValid(sea_no_reflection_))
    {
        static const uint32_t far[6] = {0x00ffffffu, 0x00ffffffu, 0x00ffffffu, 0x00ffffffu, 0x00ffffffu, 0x00ffffffu};
        s_sea_reflection_ = bgfx::createUniform("s_seaReflection", bgfx::UniformType::Sampler);
        sea_no_reflection_ = bgfx::createTextureCube(1, false, 1, bgfx::TextureFormat::RGBA8, BGFX_SAMPLER_POINT,
                                                     bgfx::copy(far, sizeof(far)));
    }
    bgfx::setTexture(kSeaReflectionStage, s_sea_reflection_, reflection ? sea_depth_.Reflection() : sea_no_reflection_,
                     BGFX_SAMPLER_UVW_CLAMP | BGFX_SAMPLER_POINT);
    if (reflection)
        device.note_read(sea_depth_.Reflection());
    if (scene_colour)
    {
        bgfx::setTexture(kSeaSceneStage, s_sea_scene_, sea_underlay_.copy().colour(),
                         BGFX_SAMPLER_UVW_CLAMP | BGFX_SAMPLER_POINT);
        device.note_read(sea_underlay_.copy().colour());
    }
}

void Host::capture_sea_reflection_face(shim::Device &device, int face, float near_plane, float far_plane)
{
    if (!device_ready_ || face < 0 || face > 5 || !device.rt)
        return;
    device.ensure_view();
    shim::TexStore *color = device.rt->store.get();
    shim::TexStore *depth = device.view_depth;
    if (!color || !depth || !bgfx::isValid(depth->handle) || depth->width != color->width)
    {
        if (render::Once(sea_reflection_logged_))
            render::Log().error("effects: the sea's reflection cube is drawn without a readable depth of its size: "
                                "its objects are reflected as the sky is (logged once)");
        sea_reflection_faces_ = 0;
        return;
    }
    depth->sync();
    // A new cube's faces read as the sky until each is drawn (the schedule draws the faces by turns).
    if (sea_depth_.PrepareReflection(static_cast<uint16_t>(color->width)))
    {
        sea_reflection_faces_ = 0;
        for (uint8_t f = 0; f < 6; ++f)
            sea_depth_.ClearReflectionFace(device.effects_view(true), f);
    }
    // In a view of its own after the face's draws (the next face clears the same depth), then the face goes on.
    const bgfx::ViewId view = device.effects_view(true);
    const bool captured = sea_depth_.CaptureReflectionFace(view, depth->handle, static_cast<uint16_t>(color->width),
                                                           static_cast<uint8_t>(face), near_plane, far_plane);
    device.effects_view(true);
    if (bgfx::isValid(sea_depth_.Reflection()))
        device.schedule.write(view, sea_depth_.Reflection().idx);
    if (captured)
        sea_reflection_faces_ |= 1u << face;
    sea_reflection_far_ = far_plane;
}

void Host::set_sea_frame(const render::EffectsSeaFrame &frame)
{
    sea_frame_ = frame;
    sea_sources_.assign(frame.sources.begin(), frame.sources.end());
    sea_frame_.sources = sea_sources_;
    if (frame.ship_wake)
    {
        ship_wake_emitters_.assign(frame.ship_wake->emitters.begin(), frame.ship_wake->emitters.end());
        sea_frame_.ship_wake->emitters = ship_wake_emitters_;
        if (frame.ship_wake->foam)
        {
            ship_foam_patches_.assign(frame.ship_wake->foam->patches.begin(), frame.ship_wake->foam->patches.end());
            sea_frame_.ship_wake->foam->patches = ship_foam_patches_;
        }
    }
    sea_frame_set_ = shim::Context::instance().submitted_frames();
    if (shim::Device::current && sea_backdrop_target(*shim::Device::current))
        sea_underlay_.request(frame);
    lighting_.set_caustics(frame.caustics, sea_frame_set_);
    lighting_.set_shore_wetness(frame.shore_wetness, sea_frame_set_);
    lighting_.set_characters_wetness(frame.characters_wetness, frame.dt, sea_frame_set_);
}

std::optional<render::EffectsSeaHeight> Host::sea_height() const
{
    const uint32_t frame = shim::Context::instance().submitted_frames();
    if (sea_height_frame_ == UINT32_MAX || frame - sea_height_frame_ > 1)
        return std::nullopt;
    return sea_height_drawn_;
}

void Host::advance_sea_wakes(shim::Device &device)
{
    const uint32_t frame = shim::Context::instance().submitted_frames();
    // A game's FFT ship wake drawn this frame takes the hulls' wakes' place: its stern arms and keel wash are that
    // game's trail (and its own foam ribbons are drawn as before).
    if (!settings_.sea_wakes || ship_wake_ready_)
    {
        sea_wakes_.Reset();
        sea_wakes_ready_ = false;
        return;
    }
    if (!device_ready_ || sea_frame_set_ != frame || sea_wakes_frame_ == frame)
        return;
    // The sea was not drawn in the frame before: another scene may have come since (its hulls are new).
    const bool resumed = sea_wakes_frame_ + 1 != frame;
    sea_wakes_frame_ = frame;
    const auto &focus = sea_frame_.focus;
    sea_hulls_.clear();
    for (const render::EffectsWaveSource &s : sea_sources_)
    {
        fx::WaveSource w;
        w.identity = s.identity;
        w.position = {s.position[0], s.position[2]};
        w.forward = s.forward;
        w.half_length = s.half_length;
        w.half_width = s.half_width;
        w.stern = s.stern;
        w.stem = s.stem;
        w.station_side = s.station_side;
        w.station_half = s.station_half;
        w.speed = s.speed;
        sea_hulls_.push_back(w);
    }

    // The wakes of the hulls, aged in game time and redrawn every frame into a target of their own that only these
    // draws and the sea's (Device::note_read) touch: it runs ahead of the scene (ViewSchedule).
    sea_wake_time_ += sea_frame_.dt;
    sea_wakes_.Update(sea_hulls_, sea_wake_time_, resumed);
    const uint16_t wake_view = device.effects_target_view("fx sea wakes", {}, {});
    sea_wakes_ready_ = sea_wakes_.Render(wake_view, {focus[0], focus[2]}, sea_wake_time_);
    if (bgfx::isValid(sea_wakes_.Target()))
        device.schedule.write(wake_view, sea_wakes_.Target().idx);
}

void Host::set_sea_wakes_uniforms(shim::Device &device)
{
    if (!bgfx::isValid(u_sea_wake_))
    {
        u_sea_wake_ = bgfx::createUniform("u_seaWake", bgfx::UniformType::Vec4, 11);
        s_sea_wake_ = bgfx::createUniform("s_seaWake", bgfx::UniformType::Sampler);
        s_sea_ship_ = bgfx::createUniform("s_seaShip", bgfx::UniformType::Sampler);
        u_sea_swash_ = bgfx::createUniform("u_seaSwash", bgfx::UniformType::Vec4, 5);
    }
    const bool frame = sea_frame_set_ == shim::Context::instance().submitted_frames();
    const auto &origin = sea_frame_.vertex_origin;
    // From the absolute world, as the fraction of a repeat of `tile` metres (the origin moves with the camera).
    const auto tile_uv = [](float world, double tile) {
        const double t = static_cast<double>(world) / tile;
        return static_cast<float>(t - std::floor(t));
    };
    // The wakes (fx::SeaWakes): [0] xy target uv at the sea's vertex origin, z 1 / metres it covers, w 1 = on;
    // [1] xy the foam texture's uv at the sea's vertex origin, z its repeats per metre; [2] rgb the sun's light on
    // the level sea, for the foams. A game's FFT ship wake (effects::ShipWake, sea_wakes.sh seaShipWake): [3] xy its
    // target's uv at the sea's vertex origin, z 1 / metres it covers (0: none this frame); [4] rgb the hour's fresh
    // foam (linear), w its opacity; [5] xy the foam pattern's uv at the sea's vertex origin, z its repeats per metre,
    // w 1 when the foam is the ships' patches; [6] the wake's rectangle in its target (xy size, zw corner, uv); [7] xy
    // the patches' detail square's uv at the sea's vertex origin, z 1 / metres it covers (0: none); [8] its rectangle;
    // [9] xy the eye distances over which the sea goes from it to the wake's foam; [10] rgb the hour's old foam of
    // the patches (linear), w how strongly their bubbles tint the water.
    std::array<float, 44> wake{};
    const bool wakes = device_ready_ && frame && settings_.sea_wakes && sea_wakes_ready_;
    if (wakes)
    {
        const auto centre = sea_wakes_.Centre();
        wake[0] = static_cast<float>((static_cast<double>(origin[0]) - centre[0]) / fx::SeaWakes::kExtent + 0.5);
        wake[1] = static_cast<float>((static_cast<double>(origin[2]) - centre[1]) / fx::SeaWakes::kExtent + 0.5);
        wake[2] = 1.0f / fx::SeaWakes::kExtent;
        wake[3] = 1.0f;
        wake[4] = tile_uv(origin[0], kFoamTile);
        wake[5] = tile_uv(origin[2], kFoamTile);
        wake[6] = static_cast<float>(1.0 / kFoamTile);
    }
    const bool ship = frame && ship_wake_ready_;
    const bool swash = frame && swash_.has_value();
    // The sun's colour by the sine of its height and the share of its disc the sky shows; none from the moon or under
    // the horizon (every kind of foam is lit by it).
    if ((wakes || ship || swash) && has_weather() && env_.light_is_sun)
    {
        const float lit = std::max(env_.light_dir[1], 0.0f) * env_.DiscShown();
        for (int i = 0; i < 3; ++i)
            wake[8 + i] = sun_display_[i] * lit;
    }
    if (ship)
    {
        const render::EffectsShipWake &w = *sea_frame_.ship_wake;
        const auto centre = ship_wake_.Centre();
        const double side = ship_wake_.Side();
        wake[12] = static_cast<float>((static_cast<double>(origin[0]) - centre[0]) / side + 0.5);
        wake[13] = static_cast<float>((static_cast<double>(origin[2]) - centre[1]) / side + 0.5);
        wake[14] = static_cast<float>(1.0 / side);
        for (int i = 0; i < 3; ++i)
            wake[16 + i] = w.fresh_color[i];
        wake[19] = w.opacity;
        wake[20] = tile_uv(origin[0], w.pattern_size);
        wake[21] = tile_uv(origin[2], w.pattern_size);
        wake[22] = 1.0f / w.pattern_size;
        wake[23] = w.foam ? 1.0f : 0.0f;
        const glm::vec4 rect = ship_wake_.Rect();
        std::copy(&rect[0], &rect[0] + 4, wake.begin() + 24);
        if (const double detail = ship_wake_.DetailSide(); detail > 0.0 && w.foam)
        {
            const auto at = ship_wake_.DetailCentre();
            wake[28] = static_cast<float>((static_cast<double>(origin[0]) - at[0]) / detail + 0.5);
            wake[29] = static_cast<float>((static_cast<double>(origin[2]) - at[1]) / detail + 0.5);
            wake[30] = static_cast<float>(1.0 / detail);
            const glm::vec4 detail_rect = ship_wake_.DetailRect();
            std::copy(&detail_rect[0], &detail_rect[0] + 4, wake.begin() + 32);
            wake[36] = w.foam->detail_near;
            wake[37] = w.foam->detail_far;
            for (int i = 0; i < 3; ++i)
                wake[40 + i] = w.foam->old_color[i];
            wake[43] = w.foam->subsurface;
        }
    }
    bgfx::setUniform(u_sea_wake_, wake.data(), 11);
    // The swash's chart in the ship wake's target (sea_wakes.sh seaSwash): [0] xy its uv at the sea's vertex origin,
    // z 1 / metres it covers (0: none this frame), w the share of a step the frame's seconds make (the chart steps
    // once a frame; the sea leans from its last foam to its new by it); [1] its rectangle in the target (xy size, zw
    // corner, uv); [2] x the swash's opacity, y the sheet's foam amount, z 1 / metres of its pattern, w the rim's
    // width; [3] rgb the pigment, w the sheet's relief strength; [4] x the reach (metres from the eye), yz the sea's
    // vertex origin (world x, z: the sheet's pattern stays put).
    std::array<float, 20> sheet{};
    if (swash)
    {
        const render::EffectsSwash &s = *sea_frame_.swash;
        sheet[0] = static_cast<float>((static_cast<double>(origin[0]) - swash_->origin_x) / swash_->side);
        sheet[1] = static_cast<float>((static_cast<double>(origin[2]) - swash_->origin_z) / swash_->side);
        sheet[2] = 1.0f / swash_->side;
        sheet[3] = std::clamp(sea_frame_.dt * 20.0f, 0.0f, 1.0f);
        const glm::vec4 rect = ship_wake_.ChartRect();
        std::copy(&rect[0], &rect[0] + 4, sheet.begin() + 4);
        sheet[8] = s.opacity;
        sheet[9] = s.foam_amount;
        sheet[10] = 1.0f / s.foam_scale;
        sheet[11] = s.contact_width;
        for (int i = 0; i < 3; ++i)
            sheet[12 + i] = std::max(s.pigment[i], 0.0f);
        sheet[15] = s.foam_normal;
        sheet[16] = s.reach;
        sheet[17] = origin[0];
        sheet[18] = origin[2];
    }
    bgfx::setUniform(u_sea_swash_, sheet.data(), 5);
    if (wakes)
        bgfx::setTexture(kWakeStage, s_sea_wake_, sea_wakes_.Target(), BGFX_SAMPLER_UVW_CLAMP);
    if (ship || swash)
    {
        bgfx::setTexture(kShipWakeStage, s_sea_ship_, ship_wake_.Texture(), BGFX_SAMPLER_UVW_CLAMP);
        device.note_read(ship_wake_.Texture());
    }
}

void Host::release_sea_backdrop()
{
    if (bgfx::isValid(sea_backdrop_fb_))
        bgfx::destroy(sea_backdrop_fb_); // and its depth texture with it
    sea_backdrop_fb_ = BGFX_INVALID_HANDLE;
    sea_backdrop_depth_ = BGFX_INVALID_HANDLE;
    sea_backdrop_width_ = sea_backdrop_height_ = 0;
    sea_backdrop_frame_ = UINT32_MAX;
    sea_backdrop_view_ = UINT16_MAX;
    sea_backdrop_clear_z_ = -1.0f;
    sea_drawn_ = false;
}

void Host::sea_backdrop_clear(const shim::Device &device, float z)
{
    if (sea_backdrop_target(device))
        sea_backdrop_clear_z_ = z;
}

bool Host::sea_backdrop_target(const shim::Device &device) const
{
    return device.rt == device.back_color && !device.scene_done; // the game picture before the scene boundary
}

bool Host::sea_backdrop_armed(const shim::Device &device) const
{
    const auto &context = shim::Context::instance();
    return device_ready_ && (settings_.sea_soft_edges || settings_.sea_depth) && sea_drawn_ &&
           context.frame_index() <= sea_drawn_frame_ + kSeaBackdropFrames &&
           !(sea_depth_held_.frame == context.submitted_frames() && sea_depth_held_.source == &sea_backdrop_depth_) &&
           sea_backdrop_target(device);
}

std::array<float, 32> Host::sea_backdrop_transform(const shim::Device &device) const
{
    std::array<float, 32> transform;
    memcpy(transform.data(), &device.s.view.m[0][0], sizeof(float) * 16);
    const std::array<float, 16> projection = BackendProjection(device, device.s.proj);
    std::copy(projection.begin(), projection.end(), transform.begin() + 16);
    return transform;
}

// The backdrop is the nearest surface of every pixel before the scene is drawn: one over the lid or over every
// crest hides all that lies under them, water and floor alike, so the underlay needs nothing there.
SeaUnderlay::Cover Host::sea_underlay_cover(shim::Device &device)
{
    return {.open =
                [this, &device] {
                    if (!sea_backdrop_armed(device) || !open_sea_backdrop_view(device, sea_backdrop_transform(device)))
                        return false;
                    bgfx::touch(sea_backdrop_view_); // cleared also when nothing draws into it
                    return true;
                },
            .lay =
                [this, &device](bgfx::ViewId view, const std::array<glm::vec4, 2> &under) {
                    device.schedule.read(view, sea_backdrop_depth_.idx);
                    const float *const camera = sea_backdrop_transform_.data();
                    sea_depth_.Cover(view, sea_backdrop_depth_, sea_backdrop_width_, sea_backdrop_height_,
                                     glm::make_mat4(camera + 16) * glm::make_mat4(camera), under);
                }};
}

bool Host::open_sea_backdrop_view(shim::Device &device, const std::array<float, 32> &transform)
{
    const uint32_t frame = shim::Context::instance().submitted_frames();
    if (sea_backdrop_frame_ == frame && transform == sea_backdrop_transform_ && sea_backdrop_clear_z_ < 0.0f)
        return true;
    const shim::TexStore &scene = *device.rt->store;
    const uint16_t w = static_cast<uint16_t>(scene.width), h = static_cast<uint16_t>(scene.height);
    if (!bgfx::isValid(sea_backdrop_fb_) || sea_backdrop_width_ != w || sea_backdrop_height_ != h)
    {
        if (bgfx::isValid(sea_backdrop_fb_))
            bgfx::destroy(sea_backdrop_fb_);
        sea_backdrop_depth_ = bgfx::createTexture2D(w, h, false, 1, render::DepthStencilFormat(),
                                                    BGFX_TEXTURE_RT | BGFX_SAMPLER_UVW_CLAMP | BGFX_SAMPLER_POINT);
        sea_backdrop_fb_ = bgfx::createFrameBuffer(1, &sea_backdrop_depth_, true);
        sea_backdrop_width_ = w;
        sea_backdrop_height_ = h;
    }
    const uint16_t view = device.side_view("fx sea backdrop", sea_backdrop_depth_.idx);
    if (view == UINT16_MAX)
        return false;
    bgfx::setViewFrameBuffer(view, sea_backdrop_fb_);
    bgfx::setViewRect(view, 0, 0, w, h);
    // A new frame starts as the scene's depth was cleared (the far plane unless the game said otherwise), as does a
    // clear of the scene's depth within the frame; a second camera draws on. Nothing uses the stencil: cleared too, so
    // a tile GPU does not load it.
    const bool clear = sea_backdrop_frame_ != frame || sea_backdrop_clear_z_ >= 0.0f;
    bgfx::setViewClear(view, clear ? BGFX_CLEAR_DEPTH | BGFX_CLEAR_STENCIL : BGFX_CLEAR_NONE, 0,
                       sea_backdrop_clear_z_ >= 0.0f ? sea_backdrop_clear_z_ : 1.0f, 0);
    bgfx::setViewTransform(view, transform.data(), transform.data() + 16);
    sea_backdrop_view_ = view;
    sea_backdrop_frame_ = frame;
    sea_backdrop_transform_ = transform;
    sea_backdrop_clear_z_ = -1.0f;
    return true;
}

bool Host::sea_backdrop(shim::Device &device, const shim::LayoutInfo &layout, bool vertex_port)
{
    // Before the sea's capture in a frame that follows one with a sea in the scene; what writes depth there.
    if (!sea_backdrop_armed(device) || layout.rhw || !device.s.rs[D3DRS_ZENABLE] || !device.s.rs[D3DRS_ZWRITEENABLE] ||
        device.s.proj.m[2][3] == 0.0f)
        return false;
    const shim::TexStore &scene = *device.rt->store;
    const D3DVIEWPORT9 &viewport = device.s.viewport;
    const DWORD zfunc = device.s.rs[D3DRS_ZFUNC];
    const char *left_out =
        vertex_port ? "with a vertex shader of its own"
        : viewport.X != 0 || viewport.Y != 0 || viewport.Width != scene.addressed_width(0) ||
                viewport.Height != scene.addressed_height(0) || viewport.MinZ != 0.0f || viewport.MaxZ != 1.0f
            ? "into a part of the target or its depth range"
        : zfunc != D3DCMP_LESSEQUAL && zfunc != D3DCMP_LESS                      ? "with another depth test"
        : device.s.rs[D3DRS_STENCILENABLE]                                       ? "with a stencil test"
        : device.s.rs[D3DRS_DEPTHBIAS] || device.s.rs[D3DRS_SLOPESCALEDEPTHBIAS] ? "with a depth bias"
                                                                                 : nullptr;
    if (left_out)
    {
        // The sea fades as if it were not there (logged once per reason).
        if (std::find(sea_backdrop_logged_.begin(), sea_backdrop_logged_.end(), left_out) == sea_backdrop_logged_.end())
        {
            render::Log().info(
                "effects: sea backdrop: a draw before the sea {} is left out of the soft edges' depth (logged once)",
                left_out);
            sea_backdrop_logged_.emplace_back(left_out);
        }
        return false;
    }
    sea_backdrop_material_ = caster_material(device, layout);
    if (!sea_backdrop_material_.casts)
        return false;
    // No bgfx::touch in a new view: the draw being set up would lose its bindings; the copy that follows draws in it.
    return open_sea_backdrop_view(device, sea_backdrop_transform(device));
}

void Host::submit_sea_backdrop(shim::Device &device, bool skinned, uint64_t cull, bool keep)
{
    const bgfx::ProgramHandle program =
        lighting_.casters().program(device, Casters::Pass::Sun, skinned, sea_backdrop_material_);
    bgfx::setScissor(UINT16_MAX);
    bgfx::setStencil(BGFX_STENCIL_NONE);
    bgfx::setTransform(&device.s.world.m[0][0]);
    bgfx::setState(BGFX_STATE_WRITE_Z | BGFX_STATE_DEPTH_TEST_LEQUAL | cull);
    if (bgfx::isValid(program))
    {
        bgfx::submit(sea_backdrop_view_, program, 0, keep ? BGFX_DISCARD_NONE : BGFX_DISCARD_ALL);
        ++sea_backdrop_draws_;
    }
    else if (!keep)
        bgfx::discard();
}

} // namespace storm::effects

namespace storm::render
{
EffectsWorld CurrentEffectsWorld()
{
    return effects::Host::instance().world();
}

EffectsSea CurrentEffectsSea()
{
    return effects::Host::instance().sea();
}

std::optional<EffectsSeaMirror> SceneMirror(float level, float widen)
{
    shim::Device *device = shim::Device::current;
    if (!device)
        return std::nullopt;
    return effects::Host::instance().scene_mirror().request(*device, level, widen);
}
} // namespace storm::render
