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

constexpr float kFadeSeconds = 0.125f;
constexpr float kNear = 0.1f; // nothing nearer is drawn
// A lamp that moved less than this since the last frame is the same one (a ship's lantern under way).
constexpr float kSameLamp = 1.0f;
// Questions a frame: the backends hold 256 at once, over the frames still on their way.
constexpr size_t kQuestions = 32;
// An answer this soon after a lamp's first question may be an older lamp's, whose query it took over.
constexpr uint32_t kAnswerFrames = 3;
// A backend that has not answered for this many frames does not answer at all.
constexpr uint32_t kSilentFrames = 60;
// The question's quad is never smaller than this share of the picture's half height, so that it covers a pixel.
constexpr float kLeastQuad = 0.004f;
// A lobe narrower than this many texels of its target would flicker as it moves between them: it is drawn as wide.
constexpr float kLeastDeviation = 0.7f;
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
    --budget;
    return bgfx::isValid(program_);
}

// The lamp of last frame nearest to the glow's, else a new one; null when no more can be known.
Halos::Lamp *Halos::Find(const Halo &halo)
{
    Lamp *nearest = nullptr;
    float least = kSameLamp * kSameLamp;
    for (Lamp &lamp : lamps_)
    {
        float d2 = 0.0f;
        for (int i = 0; i < 3; ++i)
            d2 += (lamp.place[i] - halo.place[i]) * (lamp.place[i] - halo.place[i]);
        if (!lamp.claimed && d2 < least)
        {
            nearest = &lamp;
            least = d2;
        }
    }
    if (!nearest)
    {
        const bgfx::OcclusionQueryHandle query = bgfx::createOcclusionQuery();
        if (!bgfx::isValid(query))
            return nullptr;
        nearest = &lamps_.emplace_back();
        nearest->query = query;
    }
    nearest->place = halo.place;
    nearest->claimed = true;
    return nearest;
}

// A camera-facing quad of half side `half` round the glow's centre at the depth `z`; its coordinates reach `extent`.
bool Halos::Quad(const Halo &halo, float half, float z, float extent)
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
    const auto &p = halo.projection;
    for (int i = 0; i < 4; ++i)
    {
        const float x = halo.centre[0] + corners[i][0] * half, y = halo.centre[1] + corners[i][1] * half;
        float clip[4];
        for (int c = 0; c < 4; ++c)
            clip[c] = x * p[c] + y * p[4 + c] + z * p[8 + c] + p[12 + c];
        v[i] = {clip[0], clip[1], clip[2], corners[i][0] * extent, corners[i][1] * extent, clip[3]};
    }
    bgfx::setVertexBuffer(0, &buffer);
    return true;
}

bool Halos::Glow(bgfx::ViewId view, uint16_t height, const Halo &halo, float shown)
{
    const float w = halo.centre[2] * halo.projection[11] + halo.projection[15];
    const HaloShape shape =
        HaloAtLeast(halo.shape, kLeastDeviation * 2.0f * std::fabs(w / halo.projection[5]) / height);
    const float reach = HaloReach(shape);
    // A glow round the eye is left out.
    if (halo.centre[2] - reach < kNear || !Quad(halo, reach, halo.centre[2], 1.0f))
        return false;
    const float light[4] = {halo.color[0] * shown, halo.color[1] * shown, halo.color[2] * shown, 0.0f};
    const float lobes[4] = {shape.core, shape.core_rate * reach * reach, shape.wide, shape.wide_rate * reach * reach};
    bgfx::setUniform(u_halo_, light);
    bgfx::setUniform(u_halo_shape_, lobes);
    // A screen, as the composite lays them over the picture: two glows come to what one after the other would.
    bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_PT_TRISTRIP |
                   BGFX_STATE_BLEND_FUNC(BGFX_STATE_BLEND_ONE, BGFX_STATE_BLEND_INV_SRC_COLOR));
    bgfx::submit(view, program_);
    return true;
}

void Halos::Ask(bgfx::ViewId view, std::span<const Halo> halos)
{
    if (!bgfx::isValid(program_))
        return;
    for (Lamp &lamp : lamps_)
        lamp.claimed = false;
    std::vector<Halo> asked;
    std::vector<int> index;
    for (const Halo &halo : halos)
        if (const Lamp *lamp = Find(halo))
        {
            asked.push_back(halo);
            index.push_back(static_cast<int>(lamp - lamps_.data()));
        }
    // Is any of the lamp seen: a quad half the body's size, before the body. It writes nothing.
    const size_t count = std::min(asked.size(), kQuestions);
    for (size_t i = 0; i < count; ++i)
    {
        const size_t turn = (next_asked_ + i) % asked.size();
        const Halo &halo = asked[turn];
        Lamp &lamp = lamps_[static_cast<size_t>(index[turn])];
        const float z = std::max(halo.centre[2] - halo.body, kNear);
        const float w = z * halo.projection[11] + halo.projection[15];
        if (!Quad(halo, std::max(halo.body / 2.0f, kLeastQuad * std::fabs(w / halo.projection[5])), z, 0.0f))
            break;
        const float none[4] = {};
        bgfx::setUniform(u_halo_, none);
        bgfx::setUniform(u_halo_shape_, none);
        bgfx::setState(BGFX_STATE_DEPTH_TEST_LEQUAL | BGFX_STATE_PT_TRISTRIP);
        bgfx::submit(view, program_, lamp.query);
        lamp.asked = std::max(lamp.asked, 1u);
    }
    next_asked_ = asked.size() > kQuestions ? (next_asked_ + kQuestions) % asked.size() : 0;
    std::erase_if(lamps_, [](const Lamp &lamp) {
        if (!lamp.claimed)
            bgfx::destroy(lamp.query);
        return !lamp.claimed;
    });
}

bool Halos::Draw(bgfx::ViewId view, uint16_t height, std::span<const Halo> halos)
{
    if (!bgfx::isValid(program_))
        return false;
    const auto now = std::chrono::steady_clock::now();
    const float step = std::min(std::chrono::duration<float>(now - drawn_).count() / kFadeSeconds, 1.0f);
    drawn_ = now;
    for (Lamp &lamp : lamps_)
    {
        lamp.claimed = false;
        const bgfx::OcclusionQueryResult::Enum answer =
            lamp.asked >= kAnswerFrames ? bgfx::getResult(lamp.query) : bgfx::OcclusionQueryResult::NoResult;
        if (answer != bgfx::OcclusionQueryResult::NoResult)
        {
            const float seen = answer == bgfx::OcclusionQueryResult::Visible ? 1.0f : 0.0f;
            lamp.shown = lamp.known ? std::clamp(seen, lamp.shown - step, lamp.shown + step) : seen;
            lamp.known = true;
        }
        if (lamp.asked > 0)
            ++lamp.asked;
    }
    bool drawn = false;
    for (const Halo &halo : halos)
    {
        const Lamp *lamp = Find(halo);
        if ((!lamp || (!lamp->known && lamp->asked >= kSilentFrames)) && render::Once(unanswered_logged_))
            render::Log().error("fx: halos: no occlusion query's answer for a lamp ({} have a query): its glow is not "
                                "drawn, for it would show through walls",
                                lamps_.size());
        if (lamp && lamp->shown > 0.0f)
            drawn |= Glow(view, height, halo, lamp->shown);
    }
    return drawn;
}

void Halos::Shutdown()
{
    for (const Lamp &lamp : lamps_)
        bgfx::destroy(lamp.query);
    lamps_.clear();
    if (bgfx::isValid(program_))
        bgfx::destroy(program_);
    for (bgfx::UniformHandle *u : {&u_halo_, &u_halo_shape_})
    {
        if (bgfx::isValid(*u))
            bgfx::destroy(*u);
        *u = BGFX_INVALID_HANDLE;
    }
    program_ = BGFX_INVALID_HANDLE;
}

} // namespace storm::fx
