#include "ship_wake.hpp"

#include "../shim/device.hpp"
#include "../shim/shim.hpp"
#include "storm/render/log.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace storm::effects
{

bool ShipWake::Create(uint16_t size, uint16_t detail, std::array<uint16_t, 2> chart)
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
    // The square on the left, the detail square right of it, the swash's chart right of that, each centred in height
    // (its rows the same from the top as from the bottom, so the backends that count rows from either end place it
    // alike: the heights differ by whole even rows).
    width_ = static_cast<uint16_t>(size + detail + chart[0]);
    height_ = std::max({size, detail, chart[1]});
    if ((height_ - size) % 2 != 0 || (height_ - detail) % 2 != 0 || (height_ - chart[1]) % 2 != 0)
    {
        render::Log().error("effects: the ship wake's target cannot centre squares of {}, {} and a chart of {} rows",
                            size, detail, chart[1]);
        unsupported_ = true;
        return false;
    }
    surface_ = bgfx::createTexture2D(width_, height_, false, 1, bgfx::TextureFormat::RGBA16F,
                                     BGFX_TEXTURE_RT | BGFX_SAMPLER_UVW_CLAMP);
    target_ = bgfx::createFrameBuffer(1, &surface_, false);
    if (!bgfx::isValid(triangle_))
    {
        bgfx::VertexLayout layout;
        layout.begin().add(bgfx::Attrib::Position, 2, bgfx::AttribType::Float).end();
        static const float kTriangle[] = {-1.0f, -1.0f, 3.0f, -1.0f, -1.0f, 3.0f};
        triangle_ = bgfx::createVertexBuffer(bgfx::makeRef(kTriangle, sizeof(kTriangle)), layout);
        u_wake_ =
            bgfx::createUniform("u_shipWake", bgfx::UniformType::Vec4, 5 + 13 * render::EffectsShipWake::kMaxEmitters);
        u_foam_ = bgfx::createUniform("u_shipFoam", bgfx::UniformType::Vec4, 2);
        s_atlas_ = bgfx::createUniform("s_foamAtlas", bgfx::UniformType::Sampler);
        s_breakup_ = bgfx::createUniform("s_foamBreakup", bgfx::UniformType::Sampler);
        u_copy_ = bgfx::createUniform("u_swashCopy", bgfx::UniformType::Vec4, 1);
        s_copy_ = bgfx::createUniform("s_swashCopy", bgfx::UniformType::Sampler);
        foam_layout_.begin()
            .add(bgfx::Attrib::Position, 2, bgfx::AttribType::Float)
            .add(bgfx::Attrib::TexCoord0, 4, bgfx::AttribType::Float)
            .add(bgfx::Attrib::TexCoord1, 4, bgfx::AttribType::Float)
            .add(bgfx::Attrib::TexCoord2, 4, bgfx::AttribType::Float)
            .end();
    }
    size_ = size;
    detail_size_ = detail;
    chart_ = chart;
    return bgfx::isValid(target_);
}

bool ShipWake::Render(shim::Device &device, const render::EffectsShipWake *wake_or_none, std::array<uint16_t, 2> chart,
                      uint16_t size, uint32_t frame)
{
    if (frame_ == frame)
        return true;
    if (unsupported_)
        return false;
    if (!wake_or_none)
        size = 0;
    // The patches' detail square: four times the texels (their shapes' filaments are centimetres wide), at most 1024,
    // the target's spare rows split evenly above and below the square.
    const bool detailed = wake_or_none && wake_or_none->foam && wake_or_none->foam->detail_side > 0.0f;
    uint16_t detail = detailed ? static_cast<uint16_t>(std::min(4 * static_cast<int>(size), 1024)) : 0;
    if (detail > size && (detail - size) % 2 != 0)
        --detail;
    if (size != size_ || detail != detail_size_ || chart != chart_ || !bgfx::isValid(target_))
    {
        Release();
        if (!Create(size, detail, chart))
            return false;
    }
    detail_side_ = 0.0f;
    if (!wake_or_none)
    {
        frame_ = frame;
        return true;
    }
    const render::EffectsShipWake &wake = *wake_or_none;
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
    std::vector<glm::vec4> constants(5 + 13 * count);
    constants[0] = {static_cast<float>(centre_[0] - wake.centre.x), static_cast<float>(centre_[1] - wake.centre.y),
                    wake.size, static_cast<float>(count)};
    constants[1] = {wake.wave_height, static_cast<float>(size), wake.foam_strength,
                    std::max(wake.crest_threshold, 1e-4f)};
    constants[2] = wake.bow_foam;
    constants[3] = {wake.stern_foam.x, wake.stern_foam.y, wake.stern_foam.z, wake.contact_radius};
    const uint16_t row = static_cast<uint16_t>((height_ - size) / 2);
    constants[4] = {0.0f, static_cast<float>(row), 0.0f, 0.0f};
    for (size_t i = 0; i < count; ++i)
    {
        const render::EffectsShipWakeEmitter &e = wake.emitters[i];
        const glm::vec4 fields[13] = {e.pose,    e.hull,     e.bow,    e.stern,  e.keel,         e.decay,       e.shape,
                                      e.offsets, e.geometry, e.widths, e.bounds, e.waterline[0], e.waterline[1]};
        std::copy(std::begin(fields), std::end(fields), constants.begin() + 5 + 13 * static_cast<ptrdiff_t>(i));
    }

    bgfx::setViewFrameBuffer(view, target_);
    bgfx::setViewRect(view, 0, row, size, size);
    bgfx::setUniform(u_wake_, constants.data(), static_cast<uint16_t>(constants.size()));
    bgfx::setVertexBuffer(0, triangle_);
    bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A);
    bgfx::submit(view, program);
    if (wake.foam)
    {
        const render::EffectsShipFoam &foam = *wake.foam;
        if (!foam.patches.empty())
            DrawFoam(device, view, foam, centre_, side_, size, {0, row}, wake.centre, false);
        // The detail square, cleared every frame (the sea reads it whether patches lie in it or not).
        const uint16_t detail_view = detail > 0 && !foam.patches.empty()
                                         ? device.side_view("fx sea wakes ship foam detail", surface_.idx)
                                         : UINT16_MAX;
        if (detail_view != UINT16_MAX)
        {
            const double cell = static_cast<double>(foam.detail_side) / detail;
            detail_centre_ = {std::round(foam.detail_centre.x / cell) * cell,
                              std::round(foam.detail_centre.y / cell) * cell};
            detail_side_ = foam.detail_side;
            bgfx::setViewFrameBuffer(detail_view, target_);
            const uint16_t detail_row = static_cast<uint16_t>((height_ - detail) / 2);
            bgfx::setViewRect(detail_view, size, detail_row, detail, detail);
            bgfx::setViewClear(detail_view, BGFX_CLEAR_COLOR, 0);
            bgfx::touch(detail_view);
            if (!foam.patches.empty())
                DrawFoam(device, detail_view, foam, detail_centre_, detail_side_, detail, {size, detail_row},
                         wake.centre, true);
        }
    }
    device.invalidate_uniforms(); // the state was set here: the sea's draw sends its own again
    frame_ = frame;
    return true;
}

void ShipWake::DrawFoam(shim::Device &device, uint16_t view, const render::EffectsShipFoam &foam,
                        std::array<double, 2> centre, float side, uint16_t size, std::array<uint16_t, 2> corner,
                        glm::dvec2 origin, bool detail)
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
    const glm::vec4 constants[2] = {
        {shift.x, shift.y, side, static_cast<float>(size)},
        {foam.strength, foam.breakup_amount, static_cast<float>(corner[0]), static_cast<float>(corner[1])}};
    bgfx::setUniform(u_foam_, constants, 2);
    bgfx::setTexture(0, s_atlas_, bgfx::TextureHandle{foam.atlas});
    bgfx::setTexture(1, s_breakup_, bgfx::TextureHandle{foam.breakup});
    bgfx::setVertexBuffer(0, &vertices);
    bgfx::setIndexBuffer(&indices);
    // the wake's square holds its waves' rise and height in R, G, A: the patches add to its foam only
    bgfx::setState((detail ? BGFX_STATE_WRITE_RGB : BGFX_STATE_WRITE_B) |
                   BGFX_STATE_BLEND_FUNC(BGFX_STATE_BLEND_ONE, BGFX_STATE_BLEND_INV_SRC_COLOR));
    bgfx::submit(view, program);
}

glm::vec4 ShipWake::Rect() const
{
    const float w = static_cast<float>(width_), h = static_cast<float>(height_);
    return {size_ / w, size_ / h, 0.0f, static_cast<float>((height_ - size_) / 2) / h};
}

glm::vec4 ShipWake::DetailRect() const
{
    const float w = static_cast<float>(width_), h = static_cast<float>(height_);
    return {detail_size_ / w, detail_size_ / h, size_ / w, static_cast<float>((height_ - detail_size_) / 2) / h};
}

glm::vec4 ShipWake::ChartRect() const
{
    const float w = static_cast<float>(width_), h = static_cast<float>(height_);
    return {chart_[0] / w, chart_[1] / h, static_cast<float>(size_ + detail_size_) / w,
            static_cast<float>((height_ - chart_[1]) / 2) / h};
}

bool ShipWake::CopyChart(shim::Device &device, bgfx::TextureHandle chart)
{
    if (!bgfx::isValid(target_) || chart_[0] == 0)
        return false;
    const bgfx::ProgramHandle program =
        device.program(shim::shader_id_by_name("vs_shore_wetness"), shim::shader_id_by_name("fs_swash_copy"));
    if (!bgfx::isValid(program))
        return false;
    const uint16_t view = device.side_view("fx sea wakes swash chart", surface_.idx);
    if (view == UINT16_MAX)
        return false;
    device.schedule.read(view, chart.idx);
    const uint16_t x = static_cast<uint16_t>(size_ + detail_size_),
                   row = static_cast<uint16_t>((height_ - chart_[1]) / 2);
    bgfx::setViewFrameBuffer(view, target_);
    bgfx::setViewRect(view, x, row, chart_[0], chart_[1]);
    const glm::vec4 corner{static_cast<float>(x), static_cast<float>(row), 0.0f, 0.0f};
    bgfx::setUniform(u_copy_, &corner);
    bgfx::setTexture(0, s_copy_, chart, BGFX_SAMPLER_POINT | BGFX_SAMPLER_UVW_CLAMP);
    bgfx::setVertexBuffer(0, triangle_);
    bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A);
    bgfx::submit(view, program);
    device.invalidate_uniforms();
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
    size_ = detail_size_ = width_ = height_ = 0;
    chart_ = {};
    detail_side_ = 0.0f;
    frame_ = UINT32_MAX;
}

void ShipWake::Shutdown()
{
    Release();
    if (bgfx::isValid(triangle_))
        bgfx::destroy(triangle_);
    for (bgfx::UniformHandle *u : {&u_wake_, &u_foam_, &s_atlas_, &s_breakup_, &u_copy_, &s_copy_})
    {
        if (bgfx::isValid(*u))
            bgfx::destroy(*u);
        *u = BGFX_INVALID_HANDLE;
    }
    triangle_ = BGFX_INVALID_HANDLE;
    unsupported_ = false;
}

} // namespace storm::effects
