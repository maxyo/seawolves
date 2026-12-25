// Spirenkov Maxim aka Sp-Max Shaman, 2001
// Storm engine v2.00
// AnimationImp
// Implementing the Animation interface

#include "animation_imp.h"
#include "animation_service_imp.h"
#include "core.h"
#include "debug-trap.h"

// Animation Service Pointer
AnimationServiceImp *AnimationImp::aniService = nullptr;

AnimationImp::AnimationImp(int32_t id, AnimationInfo *animationInfo)
{
    Assert(animationInfo);
    aniInfo = animationInfo;
    aniInfo->AddRef();
    thisID = id;
    for (int32_t i = 0; i < ANI_MAX_ACTIONS; i++)
    {
        action[i].SetAnimation(this, i);
        timer[i].SetAnimation(this);
    }
    matrix = new glm::mat4[aniInfo->NumBones()];
    memset(ae_listeners, 0, sizeof(ae_listeners));
    ae_listenersExt = nullptr;
    // Auto normalization
    isAutoNormalize = true;
    // Custom blending
    isUserBlend = true;
    isControllableHead = false;
    headBoneIndex = 16;
    const char *dataStr = GetData("Head bone index");
    if (dataStr)
        headBoneIndex = atol(dataStr);
    customHeadAX = 0.0f;
    customHeadAY = 0.0f;
}

AnimationImp::~AnimationImp()
{
    aniInfo->RelRef();
    aniService->DeleteAnimation(this);
    delete[] matrix;
}

// Access the action player
ActionPlayer &AnimationImp::Player(int32_t index)
{
    Assert(index >= 0 && index < ANI_MAX_ACTIONS);
    return action[index];
}

// Access the animation timer
AnimationTimer &AnimationImp::Timer(int32_t index)
{
    Assert(index >= 0 && index < ANI_MAX_ACTIONS);
    return timer[index];
}

// Set internal event
int32_t AnimationImp::SetEvent(AnimationEvent event, int32_t index, AnimationEventListener *ael)
{
    Assert(event < ae_numevents);
    if (!ael)
        return -1;
    for (int32_t i = 0; i < ANIIMP_MAXLISTENERS; i++)
        if (!ae_listeners[event][i])
        {
            ae_listeners[event][i] = ael;
            return (event << 16) | i;
        }
    return -1;
}

// Delete internal event
void AnimationImp::DelEvent(int32_t eventID)
{
    if (eventID < 0)
        return;
    const auto event = eventID >> 16;
    const auto lindex = eventID & 0xffff;
    Assert(event < ae_numevents);
    Assert(lindex < ANIIMP_MAXLISTENERS);
    Assert(ae_listeners[event][lindex]);
    ae_listeners[event][lindex] = nullptr;
}

// Set an external event handler
void AnimationImp::SetEventListener(AnimationEventListener *ael)
{
    ae_listenersExt = ael;
}

// Get the number of bones in a skeleton
int32_t AnimationImp::GetNumBones() const
{
    return aniInfo->NumBones();
}

// Get animation matrix for bone
glm::mat4 &AnimationImp::GetAnimationMatrix(int32_t iBone) const
{
    Assert(iBone >= 0 && iBone < aniInfo->NumBones());
    // Matrices are built on first use after a time step, not on every step:
    // animations that nothing reads this frame (characters that are not drawn)
    // cost no matrix work, and a long frame split into several steps builds once.
    if (matricesDirty_ && (!distantPose_ || stepsSinceBuild_ >= 2))
    {
        matricesDirty_ = false;
        stepsSinceBuild_ = 0;
        const_cast<AnimationImp *>(this)->BuildAnimationMatrices();
    }
    return matrix[iBone];
}

// Get custom data for animation
const char *AnimationImp::GetData(const char *dataName) const
{
    const auto &userData = aniInfo->GetUserData();
    const auto it = userData.find(dataName);
    return it != userData.end() ? it->second.c_str() : nullptr;
}

// Copy the state of one player to another
void AnimationImp::CopyPlayerState(int32_t indexSrc, int32_t indexDst, bool copyTimerState)
{
    Assert(indexSrc >= 0 && indexSrc < ANI_MAX_ACTIONS);
    Assert(indexDst >= 0 && indexDst < ANI_MAX_ACTIONS);
    if (indexSrc == indexDst)
        return;
    action[indexDst].CopyState(action[indexSrc]);
    for (int32_t i = 0; i < ANI_MAX_ACTIONS; i++)
    {
        auto isInv = false;
        if (timer[i].IsUsedPlayer(indexSrc, &isInv))
        {
            timer[i].SetPlayer(indexDst, isInv);
        }
    }
}

// Get animation speed
float AnimationImp::GetFPS()
{
    return aniInfo->GetFPS();
}

// Set blending modes
// Automatic normalization of blending coefficients
bool AnimationImp::SetAutoNormalize(bool isNormalize)
{
    const auto b = isAutoNormalize;
    isAutoNormalize = isNormalize;
    return b;
}

bool AnimationImp::GetAutoNormalize()
{
    return isAutoNormalize;
}

// Allow custom blending coefficients in ActionPlayer
bool AnimationImp::UserBlend(bool isBlend)
{
    const auto b = isUserBlend;
    isUserBlend = isBlend;
    return b;
}

bool AnimationImp::IsUserBlend()
{
    return isUserBlend;
}

bool AnimationImp::HeadControl(bool isControllable)
{
    const auto b = isControllableHead;
    isControllableHead = isControllable;
    return b;
}

bool AnimationImp::IsControllableHead()
{
    return isControllableHead;
}

void AnimationImp::RotateHead(float x, float y)
{
    customHeadAX = x;
    customHeadAY = y;
}

// AnimationImp

// Take a step in time
void AnimationImp::Execute(int32_t dltTime)
{
    // execute animation
    for (int32_t i = 0; i < ANI_MAX_ACTIONS; i++)
        action[i].Execute(dltTime);
    // execute the timers
    for (int32_t i = 0; i < ANI_MAX_ACTIONS; i++)
        timer[i].Execute(dltTime);
    // Animation matrices are rebuilt lazily, see GetAnimationMatrix()
    matricesDirty_ = true;
    if (stepsSinceBuild_ < 2)
        ++stepsSinceBuild_;
}

// Calculate animation matrices
void AnimationImp::BuildAnimationMatrices()
{
    ++builds_;
    auto nFrames = aniInfo->GetAniNumFrames();
    auto nbones = aniInfo->NumBones();
    // see how many players are playing, calculate the current blending coefficients
    int32_t plCnt = 0;
    auto normBlend = 0.0f;
    for (int32_t i = 0; i < ANI_MAX_ACTIONS; i++)
        if (action[i].IsPlaying())
        {
            plCnt++;
            action[i].kBlendCurrent = action[i].TimerBlend();
            if (isUserBlend)
                action[i].kBlendCurrent *= action[i].Blend();
            normBlend += action[i].kBlendCurrent;
        }
    if (!plCnt)
        return;

    // Auto normalization
    if (normBlend != 0.0f)
    {
        // The two frames a player is between, and how far.
        struct Key
        {
            int32_t frame;
            float blend;
        };
        const auto keyOf = [&](int32_t player) {
            const auto frame = action[player].GetCurrentFrame();
            const auto f = static_cast<int32_t>(frame);
            return f >= nFrames ? Key{nFrames - 1, 0.0f} : Key{f, frame - static_cast<float>(f)};
        };
        // Each bone's rotation comes from `rotation(bone)`, the root's position from `position(root)`.
        const auto build = [&](const auto &rotation, const auto &position) {
            for (int32_t j = 0; j < nbones; j++)
            {
                auto &bn = aniInfo->GetBone(j);
                auto inmtx = glm::mat4_cast(rotation(bn));
                storm::math::pos(inmtx) = j == 0 ? position(bn) : bn.pos0;
                if (j == headBoneIndex && isControllableHead)
                {
                    inmtx = storm::math::rotationX(customHeadAX) * inmtx;
                    inmtx = storm::math::rotationY(customHeadAY) * inmtx;
                }
                bn.matrix = bn.parent ? bn.parent->matrix * inmtx : inmtx;
            }
        };
        if (plCnt > 1)
        {
            const Key key0 = keyOf(0), key1 = keyOf(1);
            const auto kBlend = 1.0f - action[0].kBlendCurrent * (1.0f / normBlend);
            build(
                [&](Bone &bn) {
                    glm::quat qt0, qt1;
                    bn.BlendFrame(key0.frame, key0.blend, qt0);
                    bn.BlendFrame(key1.frame, key1.blend, qt1);
                    return storm::math::slerp(qt0, qt1, kBlend);
                },
                [&](const Bone &bn) {
                    const auto p0 = bn.BlendPosition(key0.frame, key0.blend);
                    const auto p1 = bn.BlendPosition(key1.frame, key1.blend);
                    return p0 + kBlend * (p1 - p0);
                });
        }
        else if (action[0].IsPlaying() || action[1].IsPlaying())
        {
            const Key key = keyOf(action[0].IsPlaying() ? 0 : 1);
            build(
                [&](Bone &bn) {
                    glm::quat qt;
                    bn.BlendFrame(key.frame, key.blend, qt);
                    return qt;
                },
                [&](const Bone &bn) { return bn.BlendPosition(key.frame, key.blend); });
        }
        else
        {
            core.Trace("AnimationImp::BuildAnimationMatrices -> Not support mode");
            psnip_trap();
        }
    }
    for (int32_t j = 0; j < nbones; j++)
    {
        auto &bn = aniInfo->GetBone(j);
        matrix[j] = bn.matrix * bn.start;
    }
}

// Send events
void AnimationImp::SendEvent(AnimationEvent event, int32_t index)
{
    for (int32_t i = 0; i < ANIIMP_MAXLISTENERS; i++)
    {
        if (ae_listeners[event][i])
        {
            ae_listeners[event][i]->Event(this, index, (event << 16) | i, event);
        }
    }
}
