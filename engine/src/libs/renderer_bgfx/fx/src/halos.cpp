#include "storm/fx/halos.hpp"

#include "gpu_util.hpp"
#include "storm/render/log.hpp"

namespace storm::fx
{
using namespace detail;

namespace
{
struct HaloVertex
{
    float x, y, z; // clip space
    float u, v, w; // offset in coronas' radii from the centre, clip w
};

const bgfx::VertexLayout &Layout()
{
    static const bgfx::VertexLayout layout = [] {
        bgfx::VertexLayout l;
        l.begin()
            .add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float)
            .add(bgfx::Attrib::TexCoord0, 3, bgfx::AttribType::Float)
            .end();
        return l;
    }();
    static_assert(sizeof(HaloVertex) == 6 * sizeof(float));
    return layout;
}
} // namespace

Halos::~Halos()
{
    Shutdown();
}

bool Halos::Prepare(int &budget)
{
    if (bgfx::isValid(program_))
        return true;
    if (budget <= 0)
        return false;
    program_ = LoadProgram("vs_fx_halo", "fs_fx_halo");
    u_halo_ = bgfx::createUniform("u_halo", bgfx::UniformType::Vec4);
    u_scene_out_ = bgfx::createUniform("u_fxSceneOut", bgfx::UniformType::Vec4);
    --budget;
    return bgfx::isValid(program_);
}

bool Halos::Draw(bgfx::ViewId view, const std::array<float, 3> &centre, float size, const std::array<float, 3> &color,
                 const std::array<float, 16> &projection, const std::array<float, 4> &scene_out)
{
    // View space looks along +z (D3D's left-handed view); a corona reaching the near plane is left out.
    if (!bgfx::isValid(program_) || centre[2] - size * kExtent < 0.1f)
        return false;
    if (bgfx::getAvailTransientVertexBuffer(4, Layout()) < 4)
    {
        if (unbuffered_++ % 600 == 0)
            render::Log().error("fx: halos: no transient vertex buffer: a lamp's glow not drawn ({} times so far)",
                                unbuffered_);
        return false;
    }
    bgfx::TransientVertexBuffer buffer;
    bgfx::allocTransientVertexBuffer(&buffer, 4, Layout());
    auto *v = reinterpret_cast<HaloVertex *>(buffer.data);
    const float r = size * kExtent;
    const float corners[4][2] = {{-1.0f, -1.0f}, {1.0f, -1.0f}, {-1.0f, 1.0f}, {1.0f, 1.0f}};
    const auto &p = projection;
    for (int i = 0; i < 4; ++i)
    {
        const float x = centre[0] + corners[i][0] * r, y = centre[1] + corners[i][1] * r, z = centre[2];
        float clip[4];
        for (int c = 0; c < 4; ++c)
            clip[c] = x * p[c] + y * p[4 + c] + z * p[8 + c] + p[12 + c];
        v[i] = {clip[0], clip[1], clip[2], corners[i][0] * kExtent, corners[i][1] * kExtent, clip[3]};
    }
    const float halo[4] = {color[0], color[1], color[2], 0.0f};
    bgfx::setUniform(u_halo_, halo);
    bgfx::setUniform(u_scene_out_, scene_out.data());
    bgfx::setVertexBuffer(0, &buffer);
    bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_DEPTH_TEST_LEQUAL | BGFX_STATE_PT_TRISTRIP |
                   BGFX_STATE_BLEND_FUNC(BGFX_STATE_BLEND_ONE, BGFX_STATE_BLEND_ONE));
    bgfx::submit(view, program_);
    return true;
}

void Halos::Shutdown()
{
    if (bgfx::isValid(program_))
        bgfx::destroy(program_);
    for (bgfx::UniformHandle *u : {&u_halo_, &u_scene_out_})
    {
        if (bgfx::isValid(*u))
            bgfx::destroy(*u);
        *u = BGFX_INVALID_HANDLE;
    }
    program_ = BGFX_INVALID_HANDLE;
}

} // namespace storm::fx
