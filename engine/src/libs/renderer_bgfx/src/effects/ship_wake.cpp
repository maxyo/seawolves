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
        u_foam_ = bgfx::createUniform("u_shipFoam", bgfx::UniformType::Vec4, 2);
        s_atlas_ = bgfx::createUniform("s_foamAtlas", bgfx::UniformType::Sampler);
        s_breakup_ = bgfx::createUniform("s_foamBreakup", bgfx::UniformType::Sampler);
        foam_layout_.begin()
            .add(bgfx::Attrib::Position, 2, bgfx::AttribType::Float)
            .add(bgfx::Attrib::TexCoord0, 4, bgfx::AttribType::Float)
            .add(bgfx::Attrib::TexCoord1, 4, bgfx::AttribType::Float)
            .add(bgfx::Attrib::TexCoord2, 4, bgfx::AttribType::Float)
            .end();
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
    if (wake.foam && !wake.foam->patches.empty())
        DrawFoam(device, view, *wake.foam, centre_, side_, size, wake.centre);
    device.invalidate_uniforms(); // the state was set here: the sea's draw sends its own again
    frame_ = frame;
    return true;
}

void ShipWake::DrawFoam(shim::Device &device, uint16_t view, const render::EffectsShipFoam &foam,
                        std::array<double, 2> centre, float side, uint16_t size, glm::dvec2 origin)
{
    const bgfx::ProgramHandle program =
        device.program(shim::shader_id_by_name("vs_ship_foam"), shim::shader_id_by_name("fs_ship_foam"));
    if (!bgfx::isValid(program))
        return;
    const uint32_t count = static_cast<uint32_t>(foam.patches.size());
    if (bgfx::getAvailTransientVertexBuffer(4 * count, foam_layout_) < 4 * count ||
        bgfx::getAvailTransientIndexBuffer(6 * count) < 6 * count)
    {
        render::Log().error("effects: no transient buffers left for {} ship foam patches this frame", count);
        return;
    }
    bgfx::TransientVertexBuffer vertices;
    bgfx::TransientIndexBuffer indices;
    bgfx::allocTransientVertexBuffer(&vertices, 4 * count, foam_layout_);
    bgfx::allocTransientIndexBuffer(&indices, 6 * count);
    struct Vertex
    {
        float x, y;
        glm::vec4 place, shape, state;
    };
    auto *out = reinterpret_cast<Vertex *>(vertices.data);
    auto *index = reinterpret_cast<uint16_t *>(indices.data);
    // The texel rows run with gl_FragCoord.y (the wake's pass places texels by it); clip y meets row 0 at the bottom
    // where the target's origin is (OpenGL) and at the top elsewhere.
    const float flip = shim::Context::instance().caps()->originBottomLeft ? 1.0f : -1.0f;
    const glm::vec2 shift{static_cast<float>(centre[0] - origin.x), static_cast<float>(centre[1] - origin.y)};
    for (uint32_t i = 0; i < count; ++i)
    {
        const render::EffectsShipFoamPatch &p = foam.patches[i];
        const glm::vec2 centre{p.place.x, p.place.y}, axis{p.place.z, p.place.w};
        // a texel more around it, so its edge texels are covered whole
        const glm::vec2 along = axis * (p.shape.x + side / size),
                        across = glm::vec2{-axis.y, axis.x} * (p.shape.y + side / size);
        const glm::vec2 corners[4] = {centre - along - across, centre + along - across, centre + along + across,
                                      centre - along + across};
        for (int c = 0; c < 4; ++c)
        {
            const glm::vec2 clip = (corners[c] - shift) / side * 2.0f;
            out[4 * i + c] = {clip.x, clip.y * flip, p.place, p.shape, p.state};
        }
        const uint16_t base = static_cast<uint16_t>(4 * i);
        const uint16_t quad[6] = {base, static_cast<uint16_t>(base + 1), static_cast<uint16_t>(base + 2),
                                  base, static_cast<uint16_t>(base + 2), static_cast<uint16_t>(base + 3)};
        std::copy(std::begin(quad), std::end(quad), index + 6 * i);
    }
    const glm::vec4 constants[2] = {{shift.x, shift.y, side, static_cast<float>(size)},
                                    {foam.strength, foam.breakup_amount, 0.0f, 0.0f}};
    bgfx::setUniform(u_foam_, constants, 2);
    bgfx::setTexture(0, s_atlas_, bgfx::TextureHandle{foam.atlas});
    bgfx::setTexture(1, s_breakup_, bgfx::TextureHandle{foam.breakup});
    bgfx::setVertexBuffer(0, &vertices);
    bgfx::setIndexBuffer(&indices);
    bgfx::setState(BGFX_STATE_WRITE_B | BGFX_STATE_BLEND_FUNC(BGFX_STATE_BLEND_ONE, BGFX_STATE_BLEND_INV_SRC_COLOR));
    bgfx::submit(view, program);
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
    for (bgfx::UniformHandle *u : {&u_wake_, &u_foam_, &s_atlas_, &s_breakup_})
    {
        if (bgfx::isValid(*u))
            bgfx::destroy(*u);
        *u = BGFX_INVALID_HANDLE;
    }
    triangle_ = BGFX_INVALID_HANDLE;
    unsupported_ = false;
}

} // namespace storm::effects
