#include "t_butterfly.h"
#include "storm_glm.h"
#include "core.h"
#include "math_inlines.h"
#include "rands.h"


glm::vec3 TButterfly::center;

TButterfly::TButterfly() : minY(0.f), maxY(MAX_HEIGHT), firstDraw(true), time(0.f)
{
}

TButterfly::~TButterfly()
{
}

void TButterfly::Initialize(const glm::vec3 &_center, float _radius, int32_t _bufferIndex, int _tI, int _tJ)
{
    bufferIndex = _bufferIndex;
    centerPosition.x = _center.x + randCentered(_radius);
    centerPosition.y = _center.y + randCentered(_radius);
    centerPosition.z = _center.z + randCentered(_radius);
    centerVelocity = storm::math::normalizeOrZero(glm::vec3(randCentered(1.0f), 0.f /*randCentered(1.0f)*/, randCentered(1.0f)));
    displaceVector = storm::math::normalizeOrZero(glm::vec3(randCentered(1.0f), randCentered(1.0f), randCentered(1.0f)));
    timeToNextDisplace = static_cast<int32_t>(rand(static_cast<float>(MAX_DISPLACE_TIME)));
    tI = SINGLE_SIZE * _tI;
    tJ = SINGLE_SIZE * _tJ;

    if (rand() & 0x1)
    {
        // active, flying
        fullActiveTime = static_cast<int32_t>(randUpper(static_cast<float>(MAX_ACTIVITY_TIME)));
        activeTime = static_cast<int32_t>(rand(static_cast<float>(fullActiveTime)));
        waitTime = 0;
        active = true;
    }
    else
    {
        // inactive, not flying
        waitTime = static_cast<int32_t>(rand(static_cast<float>(MAX_WAIT_TIME)));
        centerPosition.y = minY;
        fullActiveTime = static_cast<int32_t>(randUpper(static_cast<float>(MAX_ACTIVITY_TIME)));
        activeTime = 0;
        active = false;
    }
}

void TButterfly::Calculate(int32_t _dTime, COLLIDE *_collide, entity_container_cref its)
{
    if (!active)
    {
        waitTime -= _dTime;

        if (waitTime < 0)
        {
            // start being active
            fullActiveTime = static_cast<int32_t>(randUpper(static_cast<float>(MAX_ACTIVITY_TIME)));
            activeTime = 0;
            waitTime = 0;
            active = true;
            return;
        }
    }

    // active
    activeTime += _dTime;
    if (activeTime > fullActiveTime)
    {
        if (fabsf(centerPosition.y - minY) < MIN_Y_DELTA)
        {
            // near minY
            centerPosition.y = minY;
            waitTime = static_cast<int32_t>(rand(static_cast<float>(MAX_WAIT_TIME)));
            active = false;
            return;
        }
        // far from minY
        if (centerPosition.y < minY)
        {
            activeTime = 0;
            centerPosition.y = minY;
        }
    }

    const auto timeDelta = static_cast<float>(_dTime) / 1000.0f;

    // calculate new velocity
    timeToNextDisplace -= _dTime;
    if (timeToNextDisplace < 0)
    {
        displaceVector = storm::math::normalizeOrZero(glm::vec3(randCentered(1.0f), 0.f, randCentered(1.0f)));
        timeToNextDisplace = static_cast<int32_t>(rand(static_cast<float>(MAX_DISPLACE_TIME)));
    }
    centerVelocity = storm::math::normalizeOrZero(centerVelocity + (rand(DISPLACE_SPEED) * timeDelta) * displaceVector);

    auto activity = 1.0f - activeTime / fullActiveTime; //~!~
    if (activity < MIN_ACTIVITY)
        activity = MIN_ACTIVITY;

    const auto velocityDelta = /*activity * */ VELOCITY * timeDelta;
    time = fmodf(time + activity * timeDelta * WINGS_TIME_K, PI);
    const auto yDeltaAbs = fabsf(velocityDelta * Y_SPEED);

    // trace and change velocity if needed
    if ((activeTime < fullActiveTime) || (fabsf(centerPosition.y - minY) > (yDeltaAbs + MIN_Y_DELTA)))
    {
        const auto ray = _collide->Trace(
            its, centerPosition,
            centerPosition + glm::vec3(velocityDelta * centerVelocity.x, 0.f, velocityDelta * centerVelocity.z), nullptr,
            0);
        if (ray <= 1.0f)
            centerVelocity = -centerVelocity;
    }

    // calculate new position
    centerPosition.x += velocityDelta * centerVelocity.x;
    centerPosition.z += velocityDelta * centerVelocity.z;

    if (activity > 0.5f)
    {
        const auto probable = ((rand() % RISE_IMPROBABILITY) != 1);
        if (probable)
            centerPosition.y += yDeltaAbs;
        else
            centerPosition.y -= yDeltaAbs;
    }
    else
    {
        const auto probable = ((rand() % FALL_IMPROBABILITY) != 1);
        if (probable)
            centerPosition.y -= yDeltaAbs;
        else
            centerPosition.y += yDeltaAbs;
    }

    if (centerPosition.y > maxY)
        activeTime = fullActiveTime;
    if (centerPosition.y < minY)
        activeTime = 0;

    static auto maxRemoteDistance2 = 1.7f * MAX_REMOTE_DISTANCE;
    if ((fabsf(centerPosition.x - center.x) + fabsf(centerPosition.z - center.z)) > maxRemoteDistance2)
    {
        // teleport near center
        centerPosition.x = center.x + randCentered(MAX_REMOTE_DISTANCE);
        centerPosition.y = center.y + randUpper(MAX_REMOTE_DISTANCE / 10.0f);
        centerPosition.z = center.z + randCentered(MAX_REMOTE_DISTANCE);
    }
}

void TButterfly::Effect(const glm::vec3 &_position)
{
    if (active)
        return;

    if (fabsf(_position.x - centerPosition.x) + fabsf(_position.z - centerPosition.z) > MAX_EFFECT_RADIUS)
        return;

    fullActiveTime = static_cast<int32_t>(randUpper(static_cast<float>(MAX_ACTIVITY_TIME)));
    activeTime = 0;
    waitTime = 0;
    active = true;
}

void PlaceButterflyWings(tButterflyVertex *vertices, const glm::vec3 &position, const glm::vec3 &direction, float wing)
{
    static const glm::vec3 v0(-MODEL_SIDE, 0, -MODEL_SIDE);
    static const glm::vec3 v1(-MODEL_SIDE, 0, MODEL_SIDE);
    static const glm::vec3 v2(0, 0, -MODEL_SIDE);
    static const glm::vec3 v3(0, 0, MODEL_SIDE);
    static const glm::vec3 v4(MODEL_SIDE, 0, -MODEL_SIDE);
    static const glm::vec3 v5(MODEL_SIDE, 0, MODEL_SIDE);

    glm::mat4 rotateYm;
    const glm::mat4 moveToPos = storm::math::translation(position.x, position.y, position.z);
    const glm::mat4 rightWingRotate = storm::math::rotationZ(wing);
    const glm::mat4 leftWingRotate = storm::math::rotationZ(-wing);
    storm::math::vx(rotateYm) = glm::cross(direction, glm::vec3(0.0f, 1.0f, 0.0f));
    storm::math::vy(rotateYm) = glm::vec3(0.0f, 1.0f, 0.0f);
    storm::math::vz(rotateYm) = direction;

    vertices[0].pos = storm::math::transformPoint(moveToPos * (rotateYm * leftWingRotate), v0);
    vertices[1].pos = storm::math::transformPoint(moveToPos * (rotateYm * leftWingRotate), v1);
    vertices[2].pos = storm::math::transformPoint(moveToPos * rotateYm, v2);
    vertices[3].pos = storm::math::transformPoint(moveToPos * rotateYm, v3);
    vertices[4].pos = storm::math::transformPoint(moveToPos * (rotateYm * rightWingRotate), v4);
    vertices[5].pos = storm::math::transformPoint(moveToPos * (rotateYm * rightWingRotate), v5);
}

void MapButterflyWings(tButterflyVertex *vertices, float tu, float tv)
{
    for (int n = 0; n < BUTTERFLY_VERTICES; ++n)
    {
        vertices[n].tu = n == 2 || n == 3 ? tu + SINGLE_SIZE : tu;
        vertices[n].tv = n % 2 == 0 ? tv + SINGLE_SIZE : tv;
    }
}

void TButterfly::Draw(IVBufferManager *_ivManager)
{
    uint16_t *iPointer;
    tButterflyVertex *vPointer;
    int32_t vOffset;
    short shortVOffset;

    _ivManager->GetPointers(bufferIndex, &iPointer, (void **)&vPointer, &vOffset);

    if (firstDraw)
    {
        firstDraw = false;
        shortVOffset = static_cast<short>(vOffset);

        for (int n = 0; n < BUTTERFLY_INDICES; ++n)
            iPointer[n] = kButterflyIndices[n] + shortVOffset;
        MapButterflyWings(vPointer, tI, tJ);
    }

    PlaceButterflyWings(vPointer, centerPosition, centerVelocity, time);
}
