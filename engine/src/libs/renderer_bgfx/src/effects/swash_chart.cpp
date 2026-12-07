#include "swash_chart.hpp"

#include "../shim/device.hpp"
#include "../shim/shim.hpp"
#include "storm/render/log.hpp"

#include <algorithm>
#include <cmath>

namespace storm::effects
{

bool SwashChart::Create()
{
    shim::Context &context = shim::Context::instance();
    const bgfx::Caps *caps = context.caps();
    if (!caps || !(caps->formats[bgfx::TextureFormat::RGBA16F] & BGFX_CAPS_FORMAT_TEXTURE_FRAMEBUFFER) ||
        !(caps->formats[bgfx::TextureFormat::R32F] & BGFX_CAPS_FORMAT_TEXTURE_2D))
    {
        unsupported_ = true;
        render::Log().error("effects: the device renders into no RGBA16F target or reads no R32F texture: no swash, "
                            "the shore has none");
        return false;
    }
    for (size_t i = 0; i < charts_.size(); ++i)
    {
        charts_[i] = bgfx::createTexture2D(kSize, 3 * kSize, false, 1, bgfx::TextureFormat::RGBA16F,
                                           BGFX_TEXTURE_RT | BGFX_SAMPLER_UVW_CLAMP);
        frame_buffers_[i] = bgfx::createFrameBuffer(1, &charts_[i], false);
        if (!bgfx::isValid(frame_buffers_[i]))
            return false;
    }
    bgfx::VertexLayout layout;
    layout.begin().add(bgfx::Attrib::Position, 2, bgfx::AttribType::Float).end();
    static const float kTriangle[] = {-1.0f, -1.0f, 3.0f, -1.0f, -1.0f, 3.0f};
    triangle_ = bgfx::createVertexBuffer(bgfx::makeRef(kTriangle, sizeof(kTriangle)), layout);
    u_swash_ = bgfx::createUniform("u_swash", bgfx::UniformType::Vec4, 5);
    s_previous_ = bgfx::createUniform("s_swashPrevious", bgfx::UniformType::Sampler);
    s_water_ = bgfx::createUniform("s_swashWater", bgfx::UniformType::Sampler);
    s_surf_ = bgfx::createUniform("s_swashSurf", bgfx::UniformType::Sampler);
    s_ground_ = bgfx::createUniform("s_swashGround", bgfx::UniformType::Sampler);
    return true;
}

bool SwashChart::UploadGround(const render::EffectsSwash &swash)
{
    if (swash.revision == ground_revision_ && bgfx::isValid(ground_))
        return true;
    const size_t texels = size_t(swash.grid) * size_t(swash.grid);
    if (!swash.ground || swash.grid <= 0 || swash.ground->size() != texels || swash.grid > 4096)
    {
        render::Log().error("effects: the swash's ground holds {} heights, not {} x {}: no swash",
                            swash.ground ? swash.ground->size() : 0, swash.grid, swash.grid);
        return false;
    }
    if (bgfx::isValid(ground_))
        bgfx::destroy(ground_);
    ground_ = bgfx::createTexture2D(uint16_t(swash.grid), uint16_t(swash.grid), false, 1, bgfx::TextureFormat::R32F,
                                    BGFX_SAMPLER_POINT | BGFX_SAMPLER_UVW_CLAMP,
                                    bgfx::copy(swash.ground->data(), uint32_t(texels * sizeof(float))));
    ground_revision_ = swash.revision;
    last_ = {}; // another place: no chart of it yet
    render::Log().info("effects: swash ground {} x {} over {:.0f} m; chart {:.0f} m around the camera", swash.grid,
                       swash.grid, swash.side, side(swash));
    return bgfx::isValid(ground_);
}

std::optional<SwashChart::Chart> SwashChart::Update(shim::Device &device, const render::EffectsSeaFrame &sea,
                                                    const render::EffectsSwash &swash, uint32_t frame)
{
    if (frame_ == frame)
        return bgfx::isValid(last_.texture) ? std::optional<Chart>(last_) : std::nullopt;
    frame_ = frame;
    if (unsupported_ || (!bgfx::isValid(triangle_) && !Create()) || !UploadGround(swash))
        return std::nullopt;
    // The breakers' clock as the sea's registers hold it this frame (sea_surface_gpu.hpp c12, c13), before the water's
    // pass sends its own.
    const float *profile = device.s.vs_const[12];
    const double cycles = double(device.s.vs_const[13][0]) * profile[2] / std::max(profile[1], 0.05f);
    const float clock_phase = float(2.0 * 3.14159265358979 * (cycles - std::floor(cycles)));
    const float amplitude = profile[0];

    render::EffectsSeaHeight water{};
    water_.set_side(side(swash));
    if (!water_.Render(device, sea, frame, water))
        return std::nullopt;
    const bgfx::ProgramHandle program =
        device.program(shim::shader_id_by_name("vs_shore_wetness"), shim::shader_id_by_name("fs_swash_chart"));
    if (!bgfx::isValid(program))
        return std::nullopt;
    const int target = next_;
    const uint16_t view = device.side_view("fx swash chart", charts_[target].idx);
    if (view == UINT16_MAX)
        return std::nullopt;
    const bool previous = bgfx::isValid(last_.texture) && last_.side == water.side;
    const float texel = water.side / kSize;
    const float shift_x = previous ? std::round((water.origin_x - last_.origin_x) / texel) : 0.0f;
    const float shift_z = previous ? std::round((water.origin_z - last_.origin_z) / texel) : 0.0f;
    device.schedule.read(view, water.texture);
    device.schedule.read(view, water_.Surf().idx);
    if (previous)
        device.schedule.read(view, last_.texture.idx);
    bgfx::setViewFrameBuffer(view, frame_buffers_[target]);
    bgfx::setViewRect(view, 0, 0, kSize, 3 * kSize);
    const float u[20] = {water.origin_x,
                         water.origin_z,
                         water.side,
                         float(kSize),
                         shift_x,
                         shift_z,
                         previous ? 1.0f : 0.0f,
                         sea.dt,
                         float(swash.origin_x),
                         float(swash.origin_z),
                         1.0f / swash.side,
                         swash.level,
                         sea.camera.x,
                         sea.camera.y,
                         sea.camera.z,
                         swash.reach,
                         amplitude,
                         clock_phase,
                         swash.lifetime,
                         0.0f};
    bgfx::setUniform(u_swash_, u, 5);
    constexpr uint64_t kPoint = BGFX_SAMPLER_POINT | BGFX_SAMPLER_UVW_CLAMP;
    // The last chart filtered: its donors are read between texels.
    bgfx::setTexture(0, s_previous_, previous ? last_.texture : charts_[1 - target], BGFX_SAMPLER_UVW_CLAMP);
    bgfx::setTexture(1, s_water_, bgfx::TextureHandle{water.texture}, kPoint);
    bgfx::setTexture(2, s_surf_, water_.Surf(), kPoint);
    bgfx::setTexture(3, s_ground_, ground_, kPoint);
    bgfx::setVertexBuffer(0, triangle_);
    bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A);
    bgfx::submit(view, program);
    last_ = {charts_[target], water.origin_x, water.origin_z, water.side};
    next_ = 1 - target;
    return last_;
}

void SwashChart::Shutdown()
{
    water_.Shutdown();
    for (bgfx::FrameBufferHandle &fb : frame_buffers_)
        if (bgfx::isValid(fb))
        {
            bgfx::destroy(fb);
            fb = BGFX_INVALID_HANDLE;
        }
    for (bgfx::TextureHandle *texture : {&charts_[0], &charts_[1], &ground_})
        if (bgfx::isValid(*texture))
        {
            bgfx::destroy(*texture);
            *texture = BGFX_INVALID_HANDLE;
        }
    for (bgfx::UniformHandle *u : {&u_swash_, &s_previous_, &s_water_, &s_surf_, &s_ground_})
        if (bgfx::isValid(*u))
        {
            bgfx::destroy(*u);
            *u = BGFX_INVALID_HANDLE;
        }
    if (bgfx::isValid(triangle_))
        bgfx::destroy(triangle_);
    triangle_ = BGFX_INVALID_HANDLE;
    ground_revision_ = UINT64_MAX;
    last_ = {};
    next_ = 0;
    frame_ = UINT32_MAX;
    unsupported_ = false;
}

} // namespace storm::effects
