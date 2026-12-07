#include "sea_height.hpp"

#include "../shim/device.hpp"
#include "../shim/ports.hpp"
#include "../shim/shim.hpp"
#include "storm/render/log.hpp"

#include <cmath>

namespace storm::effects
{

bool SeaHeight::Create()
{
    shim::Context &context = shim::Context::instance();
    const bgfx::Caps *caps = context.caps();
    constexpr uint16_t kFramebuffer = BGFX_CAPS_FORMAT_TEXTURE_FRAMEBUFFER;
    if (surf_)
    {
        if (!caps || !(caps->formats[bgfx::TextureFormat::RGBA16F] & kFramebuffer) || caps->limits.maxFBAttachments < 2)
        {
            unsupported_ = true;
            render::Log().error("effects: the device renders into no two RGBA16F targets: no sea height for the "
                                "swash, the shore has none");
            return false;
        }
        constexpr uint64_t kFlags = BGFX_TEXTURE_RT | BGFX_SAMPLER_UVW_CLAMP;
        texture_ = bgfx::createTexture2D(kSize, kSize, false, 1, bgfx::TextureFormat::RGBA16F, kFlags);
        surf_texture_ = bgfx::createTexture2D(kSize, kSize, false, 1, bgfx::TextureFormat::RGBA16F, kFlags);
        const bgfx::TextureHandle targets[2] = {texture_, surf_texture_};
        frame_buffer_ = bgfx::createFrameBuffer(2, targets, false);
    }
    else
    {
        if (!caps || !(caps->formats[bgfx::TextureFormat::R16F] & kFramebuffer))
        {
            unsupported_ = true;
            render::Log().error("effects: the device renders into no R16F target: no sea height for the shore's "
                                "wetness, which keeps its resting state");
            return false;
        }
        texture_ = bgfx::createTexture2D(kSize, kSize, false, 1, bgfx::TextureFormat::R16F,
                                         BGFX_TEXTURE_RT | BGFX_SAMPLER_UVW_CLAMP);
        frame_buffer_ = bgfx::createFrameBuffer(1, &texture_, false);
    }

    // The grid: kGrid² points over the square, in units of the half side about the centre.
    bgfx::VertexLayout layout;
    layout.begin().add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float).end();
    const bgfx::Memory *points = bgfx::alloc(uint32_t(kGrid) * kGrid * 3 * sizeof(float));
    auto *p = reinterpret_cast<float *>(points->data);
    for (uint16_t j = 0; j < kGrid; ++j)
        for (uint16_t i = 0; i < kGrid; ++i)
        {
            *p++ = 2.0f * i / (kGrid - 1) - 1.0f;
            *p++ = 0.0f;
            *p++ = 2.0f * j / (kGrid - 1) - 1.0f;
        }
    vertices_ = bgfx::createVertexBuffer(points, layout);
    const bgfx::Memory *triangles = bgfx::alloc(uint32_t(kGrid - 1) * (kGrid - 1) * 6 * sizeof(uint16_t));
    auto *t = reinterpret_cast<uint16_t *>(triangles->data);
    for (uint16_t j = 0; j + 1 < kGrid; ++j)
        for (uint16_t i = 0; i + 1 < kGrid; ++i)
        {
            const uint16_t a = j * kGrid + i, b = a + 1, c = a + kGrid, d = c + 1;
            for (const uint16_t index : {a, c, b, b, c, d})
                *t++ = index;
        }
    indices_ = bgfx::createIndexBuffer(triangles);
    u_square_ = bgfx::createUniform("u_seaHeight", bgfx::UniformType::Vec4);
    return bgfx::isValid(frame_buffer_);
}

bool SeaHeight::Render(shim::Device &device, const render::EffectsSeaFrame &sea, uint32_t frame,
                       render::EffectsSeaHeight &height)
{
    const auto fill = [&] {
        height.origin_x = origin_x_;
        height.origin_z = origin_z_;
        height.side = side_;
        height.texture = texture_.idx;
        return true;
    };
    if (frame_ == frame)
        return fill();
    if (unsupported_ || (!bgfx::isValid(texture_) && !Create()))
        return false;
    // Until the sea's GPU surface passed its self-check the CPU displaces its vertices: no field to draw from.
    if (device.s.vs_const[8][3] == 0.0f)
    {
        if (!cpu_logged_)
            render::Log().info("effects: the sea's surface is displaced on the CPU: no sea height for the shore's "
                               "wetness until its GPU surface passed (logged once)");
        cpu_logged_ = true;
        return false;
    }
    shim::TexStore *field = shim::store_of(device.s.vertex_texture);
    shim::TexStore *shore = shim::store_of(device.s.shore_texture);
    if (!field || !shore || !bgfx::isValid(field->handle) || !bgfx::isValid(shore->handle))
        return false;
    const bgfx::ProgramHandle program =
        surf_ ? device.program(shim::shader_id_by_name("vs_swash_water"), shim::shader_id_by_name("fs_swash_water"))
              : device.program(shim::shader_id_by_name("vs_sea_height"), shim::shader_id_by_name("fs_sea_height"));
    if (!bgfx::isValid(program))
        return false;
    // A view of its own beside the game's (ViewSchedule: Target lane, ahead of the scene): the scene's pass is not cut.
    const uint16_t view = device.side_view(surf_ ? "fx swash water" : "fx sea height", texture_.idx);
    if (view == UINT16_MAX)
        return false;
    shim::Context &context = shim::Context::instance();
    bgfx::setViewFrameBuffer(view, frame_buffer_);
    bgfx::setViewRect(view, 0, 0, kSize, kSize);
    // The still level where no water reaches (land inside the square): 0.
    bgfx::setViewClear(view, BGFX_CLEAR_COLOR, 0, 1.0f, 0);
    // On whole texels of the world, so a still surface stays on the same texels as the camera moves.
    const float side = side_, texel = side / kSize;
    origin_x_ = std::floor((sea.camera.x - 0.5f * side) / texel) * texel;
    origin_z_ = std::floor((sea.camera.z - 0.5f * side) / texel) * texel;
    const float square_uniform[4] = {origin_x_ + 0.5f * side - sea.vertex_origin.x,
                                     origin_z_ + 0.5f * side - sea.vertex_origin.z, 0.5f * side,
                                     context.caps()->originBottomLeft ? 1.0f : -1.0f};
    bgfx::setUniform(u_square_, square_uniform);
    bgfx::setUniform(device.uniforms[shim::Device::U_VSC].handle, &device.s.vs_const[0][0],
                     static_cast<uint16_t>(device.s.vs->port->vsc_count));
    // As Device::bind_vertex_texture binds them for the sea's port.
    constexpr uint64_t kPoint = BGFX_SAMPLER_POINT | BGFX_SAMPLER_UVW_CLAMP;
    bgfx::setTexture(static_cast<uint8_t>(shim::kVertexTextureUnit), context.sampler(shim::kVertexTextureUnit),
                     field->handle, kPoint);
    bgfx::setTexture(static_cast<uint8_t>(shim::kShoreTextureUnit), context.shore_sampler(), shore->handle, kPoint);
    bgfx::setVertexBuffer(0, vertices_);
    bgfx::setIndexBuffer(indices_);
    bgfx::setState(surf_ ? BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A : BGFX_STATE_WRITE_R);
    bgfx::submit(view, program);
    device.invalidate_uniforms(); // u_vsc was sent here: the sea's draw sends its own again
    frame_ = frame;
    return fill();
}

void SeaHeight::Shutdown()
{
    if (bgfx::isValid(frame_buffer_))
        bgfx::destroy(frame_buffer_);
    for (bgfx::TextureHandle *texture : {&texture_, &surf_texture_})
        if (bgfx::isValid(*texture))
        {
            bgfx::destroy(*texture);
            *texture = BGFX_INVALID_HANDLE;
        }
    if (bgfx::isValid(vertices_))
        bgfx::destroy(vertices_);
    if (bgfx::isValid(indices_))
        bgfx::destroy(indices_);
    if (bgfx::isValid(u_square_))
        bgfx::destroy(u_square_);
    frame_buffer_ = BGFX_INVALID_HANDLE;
    vertices_ = BGFX_INVALID_HANDLE;
    indices_ = BGFX_INVALID_HANDLE;
    u_square_ = BGFX_INVALID_HANDLE;
    frame_ = UINT32_MAX;
    unsupported_ = false;
}

} // namespace storm::effects
