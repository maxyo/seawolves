#include "ship_wake.hpp"

#include "../shim/device.hpp"
#include "../shim/shim.hpp"
#include "storm/render/log.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace storm::effects
{

bool ShipWake::Create(uint16_t size)
{
    shim::Context &context = shim::Context::instance();
    const bgfx::Caps *caps = context.caps();
    if (!caps || !(caps->formats[bgfx::TextureFormat::RGBA16F] & BGFX_CAPS_FORMAT_TEXTURE_FRAMEBUFFER))
    {
        unsupported_ = true;
        render::Log().error("effects: the device renders into no RGBA16F target: no ship wake waves, the hulls keep "
                            "their foam wakes");
        return false;
    }
    surface_ = bgfx::createTexture2D(size, size, false, 1, bgfx::TextureFormat::RGBA16F,
                                     BGFX_TEXTURE_RT | BGFX_SAMPLER_UVW_CLAMP);
    target_ = bgfx::createFrameBuffer(1, &surface_, false);
    if (!bgfx::isValid(triangle_))
    {
        bgfx::VertexLayout layout;
        layout.begin().add(bgfx::Attrib::Position, 2, bgfx::AttribType::Float).end();
        static const float kTriangle[] = {-1.0f, -1.0f, 3.0f, -1.0f, -1.0f, 3.0f};
        triangle_ = bgfx::createVertexBuffer(bgfx::makeRef(kTriangle, sizeof(kTriangle)), layout);
        u_wake_ =
            bgfx::createUniform("u_shipWake", bgfx::UniformType::Vec4, 4 + 13 * render::EffectsShipWake::kMaxEmitters);
    }
    size_ = size;
    return bgfx::isValid(target_);
}

bool ShipWake::Render(shim::Device &device, const render::EffectsShipWake &wake, uint16_t size, uint32_t frame)
{
    if (frame_ == frame)
        return true;
    if (unsupported_)
        return false;
    if (size != size_)
    {
        Release();
        if (!Create(size))
            return false;
    }
    const bgfx::ProgramHandle program =
        device.program(shim::shader_id_by_name("vs_ship_wake"), shim::shader_id_by_name("fs_ship_wake"));
    if (!bgfx::isValid(program))
        return false;
    const uint16_t view = device.side_view("fx sea wakes ship", surface_.idx);
    if (view == UINT16_MAX)
        return false;

    // On whole texels of the world, so a still wake stays on the same texels as the ship moves.
    const double texel = static_cast<double>(wake.size) / size;
    centre_ = {std::round(wake.centre.x / texel) * texel, std::round(wake.centre.y / texel) * texel};
    side_ = wake.size;
    const size_t count = std::min(wake.emitters.size(), render::EffectsShipWake::kMaxEmitters);
    std::vector<glm::vec4> constants(4 + 13 * count);
    constants[0] = {static_cast<float>(centre_[0] - wake.centre.x), static_cast<float>(centre_[1] - wake.centre.y),
                    wake.size, static_cast<float>(count)};
    constants[1] = {wake.wave_height, static_cast<float>(size), wake.foam_strength,
                    std::max(wake.crest_threshold, 1e-4f)};
    constants[2] = wake.bow_foam;
    constants[3] = {wake.stern_foam.x, wake.stern_foam.y, wake.stern_foam.z, wake.contact_radius};
    for (size_t i = 0; i < count; ++i)
    {
        const render::EffectsShipWakeEmitter &e = wake.emitters[i];
        const glm::vec4 fields[13] = {e.pose,    e.hull,     e.bow,    e.stern,  e.keel,         e.decay,       e.shape,
                                      e.offsets, e.geometry, e.widths, e.bounds, e.waterline[0], e.waterline[1]};
        std::copy(std::begin(fields), std::end(fields), constants.begin() + 4 + 13 * static_cast<ptrdiff_t>(i));
    }

    bgfx::setViewFrameBuffer(view, target_);
    bgfx::setViewRect(view, 0, 0, size, size);
    bgfx::setUniform(u_wake_, constants.data(), static_cast<uint16_t>(constants.size()));
    bgfx::setVertexBuffer(0, triangle_);
    bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A);
    bgfx::submit(view, program);
    device.invalidate_uniforms(); // the state was set here: the sea's draw sends its own again
    frame_ = frame;
    return true;
}

void ShipWake::Release()
{
    if (bgfx::isValid(target_))
        bgfx::destroy(target_);
    if (bgfx::isValid(surface_))
        bgfx::destroy(surface_);
    target_ = BGFX_INVALID_HANDLE;
    surface_ = BGFX_INVALID_HANDLE;
    size_ = 0;
    frame_ = UINT32_MAX;
}

void ShipWake::Shutdown()
{
    Release();
    if (bgfx::isValid(triangle_))
        bgfx::destroy(triangle_);
    if (bgfx::isValid(u_wake_))
        bgfx::destroy(u_wake_);
    triangle_ = BGFX_INVALID_HANDLE;
    u_wake_ = BGFX_INVALID_HANDLE;
    unsupported_ = false;
}

} // namespace storm::effects
