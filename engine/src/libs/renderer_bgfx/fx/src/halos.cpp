#include "storm/fx/halos.hpp"

#include "gpu_util.hpp"
#include "storm/render/log.hpp"

#include <algorithm>
#include <cmath>

namespace storm::fx
{
using namespace detail;

namespace
{
struct HaloVertex
{
    float x, y, z; // clip space
    float u, v, w; // offset from the centre in shares of the reach, clip w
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

constexpr float kNear = 0.1f; // nothing nearer is drawn
// A lamp's body is looked for over at least that many pixels each way, or a far one's glow would come and go at once.
constexpr float kLeastBody = 2.0f;
// A lobe narrower than this many texels of its target would flicker as it moves between them: it is drawn as wide.
constexpr float kLeastDeviation = 0.7f;

// A place of the camera's space in clip space.
std::array<float, 4> Clip(const std::array<float, 16> &p, float x, float y, float z)
{
    std::array<float, 4> clip;
    for (int c = 0; c < 4; ++c)
        clip[c] = x * p[c] + y * p[4 + c] + z * p[8 + c] + p[12 + c];
    return clip;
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
    u_halo_shape_ = bgfx::createUniform("u_haloShape", bgfx::UniformType::Vec4);
    u_halo_seen_ = bgfx::createUniform("u_haloSeen", bgfx::UniformType::Vec4, 2);
    s_depth_ = bgfx::createUniform("s_fxSceneDepth", bgfx::UniformType::Sampler);
    --budget;
    return bgfx::isValid(program_);
}

// A camera-facing quad of half side `half` round the glow's centre; its coordinates reach 1.
bool Halos::Quad(const Halo &halo, float half)
{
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
    const float corners[4][2] = {{-1.0f, -1.0f}, {1.0f, -1.0f}, {-1.0f, 1.0f}, {1.0f, 1.0f}};
    for (int i = 0; i < 4; ++i)
    {
        const std::array<float, 4> clip = Clip(halo.projection, halo.centre[0] + corners[i][0] * half,
                                               halo.centre[1] + corners[i][1] * half, halo.centre[2]);
        v[i] = {clip[0], clip[1], clip[2], corners[i][0], corners[i][1], clip[3]};
    }
    bgfx::setVertexBuffer(0, &buffer);
    return true;
}

void Halos::Draw(bgfx::ViewId view, uint16_t height, const Scene &scene, std::span<const Halo> halos)
{
    if (!bgfx::isValid(program_))
        return;
    const bool rows_up = bgfx::getCaps()->originBottomLeft, deep = bgfx::getCaps()->homogeneousDepth;
    const float width = scene.width, rows = scene.height;
    for (const Halo &halo : halos)
    {
        const float w = halo.centre[2] * halo.projection[11] + halo.projection[15];
        const HaloShape shape =
            HaloAtLeast(halo.shape, kLeastDeviation * 2.0f * std::fabs(w / halo.projection[5]) / height);
        const float reach = HaloReach(shape);
        // A glow round the eye is left out.
        if (halo.centre[2] - reach < kNear || !Quad(halo, reach))
            continue;
        // The lamp's body as a square before it on the way to the eye: what is in the body does not hide it.
        const float nearer = std::max(halo.centre[2] - halo.body, kNear) / halo.centre[2];
        const std::array<float, 4> body =
            Clip(halo.projection, halo.centre[0] * nearer, halo.centre[1] * nearer, halo.centre[2] * nearer);
        const float x = body[0] / body[3] * 0.5f + 0.5f, y = body[1] / body[3] * (rows_up ? 0.5f : -0.5f) + 0.5f,
                    depth = body[2] / body[3];
        const float half = halo.body / std::fabs(body[3]) * 0.5f;
        const float seen[2][4] = {{x * width, y * rows,
                                   std::max(half * std::fabs(halo.projection[0]) * width, kLeastBody),
                                   std::max(half * std::fabs(halo.projection[5]) * rows, kLeastBody)},
                                  {width, rows, deep ? depth * 0.5f + 0.5f : depth, 0.0f}};
        const float light[4] = {halo.color[0], halo.color[1], halo.color[2], 0.0f};
        const float lobes[4] = {shape.core, shape.core_rate * reach * reach, shape.wide,
                                shape.wide_rate * reach * reach};
        bgfx::setUniform(u_halo_, light);
        bgfx::setUniform(u_halo_shape_, lobes);
        bgfx::setUniform(u_halo_seen_, seen, 2);
        bgfx::setTexture(0, s_depth_, scene.depth, kClampPoint);
        // A screen, as the composite lays them over the picture: two glows come to what one after the other would.
        bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_PT_TRISTRIP |
                       BGFX_STATE_BLEND_FUNC(BGFX_STATE_BLEND_ONE, BGFX_STATE_BLEND_INV_SRC_COLOR));
        bgfx::submit(view, program_);
    }
}

void Halos::Shutdown()
{
    Destroy(program_);
    for (bgfx::UniformHandle *u : {&u_halo_, &u_halo_shape_, &u_halo_seen_, &s_depth_})
        Destroy(*u);
}

} // namespace storm::fx
