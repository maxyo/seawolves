// Spirenkov Maxim aka Sp-Max Shaman, 2001
// Storm engine v2.00
// Bone
// Model bone containing its animation

#include "bone.h"

#include "core.h"
#include "storm_assert.h"
#include "vma.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

Bone::Bone()
{
    parent = nullptr;
    numFrames = 0;
}

Bone::~Bone() = default;

// how many frames of animation there will be
void Bone::SetNumFrames(int32_t num, const glm::vec3 &sPos, bool isRoot)
{
    ang.clear();
    pos.clear();
    numFrames = num;
    if (numFrames <= 0)
    {
        numFrames = 0;
        return;
    }
#ifdef ANI_COMPRESS_ENABLE
    ang.assign(num, COMP_QUATERNION{});
#else
    ang.assign(num, glm::quat(0.0f, 0.0f, 0.0f, 0.0f));
#endif

    if (isRoot)
    {
        pos.assign(num, glm::vec3(0.0f));
    }
    pos0 = sPos;
}

// Set animation positions
void Bone::SetPositions(const glm::vec3 *pArray, int32_t numPos)
{
    Assert(numPos == numFrames);
    Assert(pArray);
    Assert(!pos.empty());
    memcpy(pos.data(), pArray, numFrames * sizeof(glm::vec3));
}

#ifdef ANI_COMPRESS_ENABLE

// Compressed animation

// Set animation angles
void Bone::SetAngles(const glm::quat *aArray, int32_t numAng)
{
    Assert(numAng == numFrames);
    Assert(aArray);
    Assert(!ang.empty());
    static_assert(sizeof(glm::quat) == 4 * sizeof(float) && sizeof(COMP_QUATERNION) == 4 * sizeof(short));
    PackAngles(&aArray[0].x, &ang[0].x, static_cast<size_t>(numAng) * 4);
}

namespace
{
// A quaternion's component as a key holds it.
short PackAngle(float v)
{
    return static_cast<short>(static_cast<int32_t>(static_cast<float>(asin(v) / (PI * 0.5)) * 32767.0f));
}

// PackAngle's value before it is cut to a whole number, for |v| <= 1, to within kAngleError (fdlibm's asinf).
constexpr float kAngleError = 0.02f;
inline float RoughAngle(float v)
{
    const float a = std::abs(v);
    const bool small = a <= 0.5f;
    const float z = small ? a * a : 0.5f * (1.0f - a);
    const float s = small ? a : std::sqrt(z);
    const float p = z * (1.6666586697e-01f + z * (-4.2743422091e-02f + z * -8.6563630030e-03f));
    const float r = s + s * (p / (1.0f - 7.0662963390e-01f * z));
    return std::copysign((small ? r : PI * 0.5f - 2.0f * r) * (32767.0f / (PI * 0.5f)), v);
}
} // namespace

// `count` components, x, y, z, w in turn: PackAngle of each. The exact arcsine (a call per component, a thousand frames
// of forty bones an animation) is taken only where the rough one lies next to a whole number.
void Bone::PackAngles(const float *in, short *out, size_t count)
{
    constexpr size_t kBlock = 64;
    for (size_t done = 0; done < count; done += kBlock)
    {
        const size_t n = std::min(count - done, kBlock);
        const float *const v = in + done;
        float rough[kBlock];
        bool inside = true;
        for (size_t i = 0; i < n; ++i)
        {
            inside &= std::abs(v[i]) <= 1.0f;
            rough[i] = RoughAngle(v[i]);
        }
        for (size_t i = 0; i < n; ++i)
        {
            if (!inside)
            {
                out[done + i] = PackAngle(Clamp(v[i], "Animation is break: a quaternion's part < -1.0f or > 1.0f !!!"));
                continue;
            }
            const auto whole = static_cast<int32_t>(rough[i]);
            const float part = std::abs(rough[i] - static_cast<float>(whole));
            out[done + i] = part > kAngleError && part < 1.0f - kAngleError ? static_cast<short>(whole) : PackAngle(v[i]);
        }
    }
}

inline void Bone::GetFrame(int32_t f, glm::quat &qt)
{
    qt.x = sinf((ang[f].x * (1.0f / 32767.0f)) * PI * 0.5f);
    qt.y = sinf((ang[f].y * (1.0f / 32767.0f)) * PI * 0.5f);
    qt.z = sinf((ang[f].z * (1.0f / 32767.0f)) * PI * 0.5f);
    qt.w = sinf((ang[f].w * (1.0f / 32767.0f)) * PI * 0.5f);
}

#else

// Uncompressed animation

// Set animation angles
void Bone::SetAngles(const glm::quat *aArray, int32_t numAng)
{
    Assert(numAng == numFrames);
    Assert(aArray);
    Assert(!ang.empty());
    memcpy(ang.data(), aArray, numFrames * sizeof(ang[0]));
}

inline void Bone::GetFrame(int32_t f, glm::quat &qt)
{
    qt = ang[f];
}

#endif

inline float Bone::Clamp(float v, const char *str)
{
    auto isErr = false;
    if (v < -1.0f)
    {
        v = -1.0f;
        isErr = true;
    }
    if (v > 1.0f)
    {
        v = 1.0f;
        isErr = true;
    }
    if (isErr && str)
        core.Trace(str);
    return v;
}

// Initialize start matrix
void Bone::BuildStartMatrix()
{
    if (numFrames == 0 || ang.empty())
        return;
    glm::quat a;
    GetFrame(0, a);
    auto inmtx = glm::mat4_cast(a);
    storm::math::pos(inmtx) = pos0;
    if (parent)
        start = parent->start * inmtx;
    else
        start = inmtx;
}

// Working with a bone

// Add animation frames
glm::vec3 Bone::BlendPosition(int32_t frame, float kBlend) const
{
    if (frame + 1 >= numFrames)
        return pos[numFrames - 1];
    return pos[frame] + kBlend * (pos[frame + 1] - pos[frame]);
}

void Bone::BlendFrame(int32_t frame, float kBlend, glm::quat &res)
{
    if (numFrames <= 0)
        return;
    const auto f0 = frame;
    const auto f1 = frame + 1;
    if (f0 >= numFrames || f1 >= numFrames)
    {
        GetFrame(numFrames - 1, res);
        return;
    }
    glm::quat q0, q1;
    GetFrame(f0, q0);
#ifdef ANI_COMPRESS_ENABLE
    // Identical packed keys decode identically within this call. Reuse only
    // the decoding; SLerp still applies its original rounding and sign rules.
    if (std::memcmp(&ang[f0], &ang[f1], sizeof(ang[0])) == 0)
        q1 = q0;
    else
        GetFrame(f1, q1);
#else
    GetFrame(f1, q1);
#endif
    if (kBlend < 0.0f)
        kBlend = 0.0f;
    if (kBlend > 1.0f)
        kBlend = 1.0f;
    res = storm::math::slerp(q0, q1, kBlend);
}

