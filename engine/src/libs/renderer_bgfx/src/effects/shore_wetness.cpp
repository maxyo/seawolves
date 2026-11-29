#include "shore_wetness.hpp"

#include "sea_height.hpp"

#include "../shim/device.hpp"
#include "../shim/shim.hpp"
#include "storm/render/log.hpp"

#include <algorithm>
#include <cmath>

namespace storm::effects
{

bool ShoreWetness::Create()
{
    shim::Context &context = shim::Context::instance();
    const bgfx::Caps *caps = context.caps();
    // RGBA16F with the update's step (step()): a frame's drying alone (dt / 10 s) is below an 8-bit step (1/255) and,
    // at a high frame rate, below a half float's near 1.
    if (!caps || !(caps->formats[bgfx::TextureFormat::RGBA16F] & BGFX_CAPS_FORMAT_TEXTURE_FRAMEBUFFER) ||
        caps->limits.maxFBAttachments < kLayers || caps->limits.maxTextureLayers < 2 * kLayers)
    {
        unsupported_ = true;
        render::Log().error("effects: the device renders into no four RGBA16F array layers: no shore wetness history, "
                            "the shore keeps its resting state");
        return false;
    }
    constexpr uint16_t kSize = SeaHeight::kSize;
    for (size_t i = 0; i < arrays_.size(); ++i)
    {
        arrays_[i] = bgfx::createTexture2D(kSize, kSize, false, 2 * kLayers, bgfx::TextureFormat::RGBA16F,
                                           BGFX_TEXTURE_RT | BGFX_SAMPLER_UVW_CLAMP);
        for (size_t quantity = 0; quantity < 2; ++quantity)
        {
            bgfx::Attachment layers[kLayers];
            for (int layer = 0; layer < kLayers; ++layer)
                layers[layer].init(arrays_[i], bgfx::Access::Write, uint16_t(quantity * kLayers + layer), 1, 0,
                                   BGFX_ATTACHMENT_NONE);
            frame_buffers_[i][quantity] = bgfx::createFrameBuffer(kLayers, layers, false);
            if (!bgfx::isValid(frame_buffers_[i][quantity]))
                return false;
        }
    }
    // One triangle over the whole target.
    bgfx::VertexLayout layout;
    layout.begin().add(bgfx::Attrib::Position, 2, bgfx::AttribType::Float).end();
    static const float kTriangle[] = {-1.0f, -1.0f, 3.0f, -1.0f, -1.0f, 3.0f};
    triangle_ = bgfx::createVertexBuffer(bgfx::makeRef(kTriangle, sizeof(kTriangle)), layout);
    u_shore_ = bgfx::createUniform("u_shoreWet", bgfx::UniformType::Vec4, 4);
    s_previous_ = bgfx::createUniform("s_shorePrevious", bgfx::UniformType::Sampler);
    s_height_ = bgfx::createUniform("s_seaHeight", bgfx::UniformType::Sampler);
    return true;
}

std::optional<ShoreWetness::History> ShoreWetness::Update(shim::Device &device, const render::EffectsSeaHeight &height,
                                                          const render::EffectsShoreWetness &wetness, float dt,
                                                          uint32_t frame)
{
    if (frame_ == frame)
        return last_;
    frame_ = frame;
    if (unsupported_ || (!bgfx::isValid(triangle_) && !Create()))
        return std::nullopt;
    pending_ += dt;
    if (bgfx::isValid(last_.texture) && pending_ < step(wetness))
        return last_;
    const bgfx::ProgramHandle program =
        device.program(shim::shader_id_by_name("vs_shore_wetness"), shim::shader_id_by_name("fs_shore_wetness"));
    if (!bgfx::isValid(program))
        return std::nullopt;
    const float taken = pending_;
    pending_ = 0.0f;
    const int target = next_;
    const bool previous = bgfx::isValid(last_.texture);
    constexpr uint16_t kSize = SeaHeight::kSize;
    constexpr uint64_t kPoint = BGFX_SAMPLER_POINT | BGFX_SAMPLER_UVW_CLAMP;
    // One pass a quantity: the darkening's layers, then the film's (its own drying).
    for (int quantity = 0; quantity < 2; ++quantity)
    {
        const uint16_t view =
            device.side_view(quantity == 0 ? "fx shore wetness" : "fx shore film", arrays_[target].idx);
        if (view == UINT16_MAX)
            return std::nullopt;
        device.schedule.read(view, height.texture);
        if (previous)
            device.schedule.read(view, last_.texture.idx);
        bgfx::setViewFrameBuffer(view, frame_buffers_[target][quantity]);
        bgfx::setViewRect(view, 0, 0, kSize, kSize);
        // Rows: [0] the square written (origin x, z, side, texels), [1] the previous one's origin, 1 = it holds a
        // history, the quantity's first layer, [2] the edge of the contact, the rise this step, the quantity's drying
        // this step, [3] the height step between the channels.
        const float drying = quantity == 0 ? wetness.drying : wetness.film_drying;
        const float u[16] = {height.origin_x,
                             height.origin_z,
                             height.side,
                             float(kSize),
                             last_.origin_x,
                             last_.origin_z,
                             previous ? 1.0f : 0.0f,
                             float(quantity * kLayers),
                             wetness.edge,
                             1.0f - std::exp(-wetness.speed * taken),
                             taken / std::max(drying, 0.001f),
                             0.0f,
                             kStep,
                             0.0f,
                             0.0f,
                             0.0f};
        bgfx::setUniform(u_shore_, u, 4);
        bgfx::setTexture(0, s_previous_, previous ? last_.texture : arrays_[1 - target], kPoint);
        bgfx::setTexture(1, s_height_, bgfx::TextureHandle{height.texture}, kPoint);
        bgfx::setVertexBuffer(0, triangle_);
        bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A);
        bgfx::submit(view, program);
    }
    last_ = {arrays_[target], height.origin_x, height.origin_z, height.side};
    next_ = 1 - target;
    return last_;
}

void ShoreWetness::Shutdown()
{
    for (auto &pair : frame_buffers_)
        for (bgfx::FrameBufferHandle &fb : pair)
            if (bgfx::isValid(fb))
            {
                bgfx::destroy(fb);
                fb = BGFX_INVALID_HANDLE;
            }
    for (bgfx::TextureHandle &texture : arrays_)
        if (bgfx::isValid(texture))
        {
            bgfx::destroy(texture);
            texture = BGFX_INVALID_HANDLE;
        }
    for (bgfx::UniformHandle *u : {&u_shore_, &s_previous_, &s_height_})
        if (bgfx::isValid(*u))
        {
            bgfx::destroy(*u);
            *u = BGFX_INVALID_HANDLE;
        }
    if (bgfx::isValid(triangle_))
        bgfx::destroy(triangle_);
    triangle_ = BGFX_INVALID_HANDLE;
    last_ = {};
    next_ = 0;
    frame_ = UINT32_MAX;
    pending_ = 0.0f;
    unsupported_ = false;
}

} // namespace storm::effects
