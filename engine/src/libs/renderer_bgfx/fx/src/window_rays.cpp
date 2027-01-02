#include "storm/fx/window_rays.hpp"

#include "gpu_util.hpp"
#include "storm/render/log.hpp"

#include <algorithm>

namespace storm::fx
{
using namespace detail;

namespace
{
struct RayVertex
{
    float x, y; // clip space
    float u, v; // the way from the eye, view space at z 1
};

const bgfx::VertexLayout &Layout()
{
    static const bgfx::VertexLayout layout = [] {
        bgfx::VertexLayout l;
        l.begin()
            .add(bgfx::Attrib::Position, 2, bgfx::AttribType::Float)
            .add(bgfx::Attrib::TexCoord0, 2, bgfx::AttribType::Float)
            .end();
        return l;
    }();
    static_assert(sizeof(RayVertex) == 4 * sizeof(float));
    return layout;
}
} // namespace

WindowRays::~WindowRays()
{
    Shutdown();
}

bool WindowRays::Prepare(int &budget)
{
    if (bgfx::isValid(program_))
        return true;
    if (budget <= 0)
        return false;
    program_ = LoadProgram("vs_fx_window_ray", "fs_fx_window_ray");
    u_ray_ = bgfx::createUniform("u_windowRay", bgfx::UniformType::Vec4, 5);
    s_depth_ = bgfx::createUniform("s_fxSceneDepth", bgfx::UniformType::Sampler);
    --budget;
    return bgfx::isValid(program_);
}

void WindowRays::Draw(bgfx::ViewId view, const Camera &camera, const Halos::Scene &scene,
                      std::span<const WindowRay> rays, const glm::vec3 &color)
{
    if (!bgfx::isValid(program_))
        return;
    const std::array<float, 16> &v = camera.view, &p = camera.projection;
    for (const WindowRay &ray : rays)
    {
        // The part of the picture the beam takes up: all of it while the beam reaches past the eye's plane.
        glm::vec2 lo(1.0f), hi(-1.0f);
        int before = 0;
        for (const glm::vec3 &c : ray.corners)
        {
            glm::vec3 e;
            for (int i = 0; i < 3; ++i)
                e[i] = c.x * v[i] + c.y * v[4 + i] + c.z * v[8 + i] + v[12 + i];
            if (e.z < 0.05f)
                continue;
            ++before;
            const glm::vec2 at(e.x / e.z * p[0] + p[8], e.y / e.z * p[5] + p[9]);
            lo = glm::min(lo, at);
            hi = glm::max(hi, at);
        }
        if (before == 0)
            continue;
        lo = before < 8 ? glm::vec2(-1.0f) : glm::max(lo, glm::vec2(-1.0f));
        hi = before < 8 ? glm::vec2(1.0f) : glm::min(hi, glm::vec2(1.0f));
        if (lo.x >= hi.x || lo.y >= hi.y)
            continue;
        if (bgfx::getAvailTransientVertexBuffer(4, Layout()) < 4)
        {
            if (unbuffered_++ % 600 == 0)
                render::Log().error("fx: window rays: no transient vertex buffer: a beam not drawn ({} times so far)",
                                    unbuffered_);
            return;
        }
        bgfx::TransientVertexBuffer buffer;
        bgfx::allocTransientVertexBuffer(&buffer, 4, Layout());
        auto *vertex = reinterpret_cast<RayVertex *>(buffer.data);
        for (int i = 0; i < 4; ++i)
        {
            const float x = i & 1 ? hi.x : lo.x, y = i & 2 ? hi.y : lo.y;
            vertex[i] = {x, y, (x - p[8]) / p[0], (y - p[9]) / p[5]};
        }
        // The rows for a point of view space: p = (e - t) * transpose(R).
        std::array<glm::vec4, 5> u;
        for (int r = 0; r < 3; ++r)
        {
            const glm::vec4 &w = ray.rows[r];
            glm::vec3 turned;
            for (int i = 0; i < 3; ++i)
                turned[i] = w.x * v[i] + w.y * v[4 + i] + w.z * v[8 + i];
            u[r] = glm::vec4(turned, w.w - glm::dot(turned, glm::vec3(v[12], v[13], v[14])));
        }
        u[3] = glm::vec4(color * ray.light, 0.0f);
        // The eye's depth of a texel d: y / (d' - x), d' = d * z + w in the range of the projection.
        const bool deep = bgfx::getCaps()->homogeneousDepth;
        u[4] = glm::vec4(p[10], p[14], deep ? 2.0f : 1.0f, deep ? -1.0f : 0.0f);
        bgfx::setVertexBuffer(0, &buffer);
        bgfx::setUniform(u_ray_, u.data(), 5);
        bgfx::setTexture(0, s_depth_, scene.depth, kClampPoint);
        bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_PT_TRISTRIP |
                       BGFX_STATE_BLEND_FUNC(BGFX_STATE_BLEND_ONE, BGFX_STATE_BLEND_INV_SRC_COLOR));
        bgfx::submit(view, program_);
    }
}

void WindowRays::Shutdown()
{
    Destroy(program_);
    Destroy(u_ray_);
    Destroy(s_depth_);
}

} // namespace storm::fx
