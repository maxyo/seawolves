// Spirenkov Maxim aka Sp-Max Shaman, 2001
// Storm engine v2.00
// Bone
// Model bone containing its animation

#include "bone.h"

#include "core.h"
#include "storm_assert.h"
#include "vma.hpp"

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

namespace
{
// The packed value of a part, |v| <= 1, before it is cut to a whole number, to within kAngleError (fdlibm's asinf).
constexpr float kAngleError = 0.02f, kQuarterTurn = static_cast<float>(PI * 0.5);
inline float RoughAngle(float v)
{
    const float a = std::abs(v);
    const bool small = a <= 0.5f;
    const float z = small ? a * a : 0.5f * (1.0f - a);
    const float s = small ? a : std::sqrt(z);
    const float p = z * (1.6666586697e-01f + z * (-4.2743422091e-02f + z * -8.6563630030e-03f));
    const float r = s + s * (p / (1.0f - 7.0662963390e-01f * z));
    return std::copysign((small ? r : kQuarterTurn - 2.0f * r) * (32767.0f / kQuarterTurn), v);
}

// A quaternion's part, |v| <= 1, as a key holds it: its arcsine in steps of a 32767th of a right angle. Half the parts
// of the games' files are 0 or 1; of the others the exact arcsine decides only those next to a whole step.
short PackAngle(float v)
{
    if (v == 0.0f)
        return 0;
    if (std::abs(v) == 1.0f)
        return v > 0.0f ? 32767 : -32767;
    const float rough = RoughAngle(v);
    const auto whole = static_cast<int32_t>(rough);
    const float part = std::abs(rough - static_cast<float>(whole));
    if (part > kAngleError && part < 1.0f - kAngleError)
        return static_cast<short>(whole);
    return static_cast<short>(static_cast<int32_t>(static_cast<float>(asin(v) / (PI * 0.5)) * 32767.0f));
}
} // namespace

// Set animation angles
void Bone::SetAngles(const glm::quat *aArray, int32_t numAng)
{
    Assert(numAng == numFrames);
    Assert(aArray);
    Assert(!ang.empty());
    static_assert(sizeof(glm::quat) == 4 * sizeof(float) && sizeof(COMP_QUATERNION) == 4 * sizeof(short));
    const float *const in = &aArray[0].x;
    short *const out = &ang[0].x;
    for (size_t i = 0; i < static_cast<size_t>(numAng) * 4; ++i)
        out[i] = PackAngle(Clamp(in[i], "Animation is break: a quaternion's part < -1.0f or > 1.0f !!!"));
}

namespace
{
// The sines of packed angles, in loops the compilers turn into vector code: the series up to x^13, whose rest is below
// half of the last bit of a float on -pi/2..pi/2. Of all 65536 packed values it gives sinf's float but for some 800,
// there the neighbouring one.
template <int Count> void Unpack(const short (&packed)[Count], float (&sine)[Count])
{
    float angle[Count];
    for (int i = 0; i < Count; ++i)
        angle[i] = (packed[i] * (1.0f / 32767.0f)) * PI * 0.5f;
    for (int i = 0; i < Count; ++i)
    {
        const double x = angle[i], xx = x * x;
        const double series = 1.0 + xx * (-1.0 / 6.0 + xx * (1.0 / 120.0 + xx * (-1.0 / 5040.0 +
                              xx * (1.0 / 362880.0 + xx * (-1.0 / 39916800.0 + xx * (1.0 / 6227020800.0))))));
        sine[i] = static_cast<float>(x * series);
    }
}
} // namespace

inline void Bone::GetFrame(int32_t f, glm::quat &qt)
{
    const short packed[4] = {ang[f].x, ang[f].y, ang[f].z, ang[f].w};
    float sine[4];
    Unpack(packed, sine);
    qt = glm::quat(sine[3], sine[0], sine[1], sine[2]);
}

// The frame and the one after it, unpacked together.
inline void Bone::GetFrames(int32_t f, glm::quat &q0, glm::quat &q1)
{
    const COMP_QUATERNION &a = ang[f], &b = ang[f + 1];
    const short packed[8] = {a.x, a.y, a.z, a.w, b.x, b.y, b.z, b.w};
    float sine[8];
    Unpack(packed, sine);
    q0 = glm::quat(sine[3], sine[0], sine[1], sine[2]);
    q1 = glm::quat(sine[7], sine[4], sine[5], sine[6]);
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

inline void Bone::GetFrames(int32_t f, glm::quat &q0, glm::quat &q1)
{
    q0 = ang[f];
    q1 = ang[f + 1];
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
    GetFrames(f0, q0, q1);
    if (kBlend < 0.0f)
        kBlend = 0.0f;
    if (kBlend > 1.0f)
        kBlend = 1.0f;
    res = storm::math::slerp(q0, q1, kBlend);
}

