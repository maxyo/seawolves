// Directional locomotion (Caribbean Legend's land movement): the hero moves in eight directions relative to where he
// faces, at a walk, a run or a sprint, with start and stop clips. The pure part, shared by the player's input, the
// NPCs and the animation choice of Character. A character walks this way when its scripts give it the directional
// actions (actions.forward_walk ...); otherwise by heading (forward / back along it, turning: actions.walk ...).
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace storm::location
{

// In the order the games' engines number the directions.
enum class MoveDir : uint8_t
{
    none,
    forward,
    back,
    right,
    left,
    forwardRight,
    forwardLeft,
    backRight,
    backLeft,
};
inline constexpr size_t kMoveDirs = 8; // without none; table index = dir - 1

enum class Gait : uint8_t
{
    walk,
    run,
    sprint,
};
inline constexpr size_t kGaits = 3;

// What every input (keys, gamepad stick, touch stick, an NPC's travel) asks of the legs.
struct MoveIntent
{
    MoveDir dir = MoveDir::none;
    bool run = false;
    bool sprint = false;
};

constexpr size_t dirIndex(MoveDir dir)
{
    return static_cast<size_t>(dir) - 1;
}

// Held direction keys; opposite keys cancel each other.
constexpr MoveDir directionFromKeys(bool forward, bool back, bool right, bool left)
{
    if (forward && back)
        forward = back = false;
    if (right && left)
        right = left = false;
    if (forward)
        return right ? MoveDir::forwardRight : left ? MoveDir::forwardLeft : MoveDir::forward;
    if (back)
        return right ? MoveDir::backRight : left ? MoveDir::backLeft : MoveDir::back;
    if (right)
        return MoveDir::right;
    if (left)
        return MoveDir::left;
    return MoveDir::none;
}

// A stick's direction (x right, y forward, each -1..1): an axis past the dead zone is a held key.
inline constexpr float kStickDeadZone = 0.2f;
struct DirectionKeys
{
    bool forward = false, back = false, right = false, left = false;
};
constexpr DirectionKeys keysFromStick(float x, float y)
{
    return {y > kStickDeadZone, y<-kStickDeadZone, x> kStickDeadZone, x < -kStickDeadZone};
}

// The gait of a step: a sprint goes forward or forward-diagonally only (the games' scripts give no other sprint), a
// sprint wanted in another direction runs.
constexpr Gait gaitFor(MoveDir dir, bool run, bool sprint)
{
    if (sprint && (dir == MoveDir::forward || dir == MoveDir::forwardRight || dir == MoveDir::forwardLeft))
        return Gait::sprint;
    return run ? Gait::run : Gait::walk;
}

// Whether a sprint goes on (its energy is asked only as it starts): while the key is held, and in the water after it is
// let go, until the swimmer is out of it, as Caribbean Legend's scripts expect; the scripts' StopSprint ends it.
constexpr bool sprintGoesOn(bool sprinting, bool key, bool swimming)
{
    return key || (sprinting && swimming);
}

// In a fight the sprint key with back, right or left (and not forward) dodges instead of walking: a backstep, a
// sidestep. Back wins over the sides, right over left.
enum class Dodge : uint8_t
{
    none,
    back,
    right,
    left,
};
constexpr Dodge dodgeFor(bool fight, bool sprintKey, DirectionKeys keys)
{
    if (!fight || !sprintKey || keys.forward)
        return Dodge::none;
    return keys.back ? Dodge::back : keys.right ? Dodge::right : keys.left ? Dodge::left : Dodge::none;
}

// The sprint key's hold: out of a fight a release counts only after `lag` seconds (the character's
// "input_lag_shift"), so a tap between strides does not drop the sprint; in a fight at once.
struct SprintKey
{
    bool held = false;
    float released = 0.0f;
    void update(bool down, bool fight, float lag, float dltTime)
    {
        if (down)
        {
            held = true;
            released = 0.0f;
        }
        else if (held)
        {
            released += dltTime;
            if (released > lag || fight)
            {
                held = false;
                released = 0.0f;
            }
        }
    }
};

// The moment a sprint starts under a held key, once for each hold: not while the game refuses it, nor again when it
// stops and starts under the same hold.
struct SprintStart
{
    bool told = false;
    bool update(bool keyDown, bool sprinting)
    {
        if (!keyDown)
            told = false;
        if (!keyDown || !sprinting || told)
            return false;
        told = true;
        return true;
    }
};

// A travel vector in the mover's own frame (right, forward): the nearest of the eight directions (none for zero).
MoveDir directionFromLocal(float right, float forward);

// A stick's step: the legs have clips for eight directions only, the travel goes exactly where the stick points.
struct StickStep
{
    MoveDir dir = MoveDir::none;
    float angle = 0.0f; // of the stick from straight ahead, clockwise from above
};
// A thumb between two directions does not flicker: the `held` one is kept a little past the middle.
inline constexpr float kHeldDirection = 0.12f; // radians
StickStep stepFromStick(float right, float forward, MoveDir held);
// From the direction the legs walk to the stick. They take a new direction a frame after the thumb, so the next one
// counts too; farther off another clip carries the legs its own way: 0.
float turnToStick(const StickStep &step, MoveDir walked);

// The unit travel of a direction in the mover's frame.
struct LocalVector
{
    float right, forward;
};
LocalVector localVector(MoveDir dir);
// The unit travel of a direction in the world (x, z) for a mover heading `ay` (forward = (sin ay, cos ay)).
struct WorldVector
{
    float x, z;
};
WorldVector worldTravel(MoveDir dir, float ay);

// Where a directional mover travels this frame, the one direction the playing clip's speed goes along: a fight-mode
// switch or an aimed walk keeps the wanted direction, a swimmer swims forward with or without a key held (the heading
// steers), any other priority action stands, a raised block walks its own way, otherwise the legs' stride.
struct TravelSources
{
    std::optional<MoveDir> modeClip; // a fight-mode switch clip plays as the priority action
    std::optional<MoveDir> aimWalk;  // the aim is held
    bool swimming = false;
    bool priorityAction = false;
    MoveDir block = MoveDir::none;
    MoveDir stride = MoveDir::none;
};
constexpr MoveDir travelDir(const TravelSources &s)
{
    if (s.modeClip)
        return *s.modeClip;
    if (s.aimWalk)
        return *s.aimWalk;
    if (s.priorityAction)
        return MoveDir::none;
    if (s.swimming)
        return MoveDir::forward;
    if (s.block != MoveDir::none)
        return s.block;
    return s.stride;
}

// The names the games' scripts give the actions: attribute "fight_back-left_run", ani action "fight back-left run".
std::string_view dirName(MoveDir dir);
std::string_view gaitName(Gait gait);
std::string moveAttribute(bool fight, Gait gait, MoveDir dir);
std::string startAttribute(bool fight, Gait gait, MoveDir dir);

// The foot that last touched the ground (the clips' RStep / LStep events) and the stop clip it calls for: the
// other foot finishes the stride. Stop clips: plain, "_rstep", "_lstep".
enum class Foot : uint8_t
{
    none,
    right,
    left,
};
inline constexpr size_t kStopSteps = 3;
constexpr size_t stopStepAfter(Foot last)
{
    return last == Foot::right ? 2 : last == Foot::left ? 1 : 0;
}
std::string stopAttribute(Gait gait, MoveDir dir, size_t step);

// Stairs clips exist for the walk in the four straight directions: a run and a diagonal go over stairs with the clips
// they have on the flat.
inline constexpr size_t kStairsDirs = 4;
constexpr bool hasStairsClip(bool run, MoveDir dir)
{
    return !run && dir != MoveDir::none && dirIndex(dir) < kStairsDirs;
}
std::string stairsAttribute(bool fight, MoveDir dir, bool up);
// Whether a step in `dir` by a mover heading `ay` goes up a floor whose normal leans to (normalX, normalZ).
bool stepsUp(MoveDir dir, float ay, float normalX, float normalZ);

// The block held while walking: attribute "block_back_left" (an axe: "block_axe_back_left").
std::string blockAttribute(bool axe, MoveDir dir);

// The speed curve of a start or stop clip (the ani's "Easing" data) over its progress t in 0..1.
enum class Easing : uint8_t
{
    none,
    startCubic,
    startQuart,
    startQuint,
    startExpo,
    stopCubic,
    stopQuart,
    stopQuint,
    stopExpo,
};
std::optional<Easing> parseEasing(std::string_view name); // nullopt: a name this engine does not know
float ease(Easing easing, float t);

// The legs' state: the direction walked and whether a start or stop clip plays. Driven once per frame by the wanted
// direction and the clips the game has for it; a clip's end moves it on.
enum class StridePhase : uint8_t
{
    still,
    starting,
    moving,
    stopping,
};
struct Stride
{
    MoveDir dir = MoveDir::none; // kept through a stop clip: it plays the direction it ends
    StridePhase phase = StridePhase::still;
    Foot lastStep = Foot::none;

    // hasStart / hasStop: the game has the start clip of `wanted` / the stop clip of the current direction.
    void want(MoveDir wanted, bool hasStart, bool hasStop);
    void clipEnded();
    void reset();
    // Another clip carries the legs (a mode change on the move): the stride follows the wanted direction at full pace,
    // with no start or stop clip.
    void carry(MoveDir wanted);
};

// A directional clip as the stride played it, and where the next one starts when it replaces it: a turn in a run or
// sprint loop goes on at the same point of the stride; a sprint dropping to a forward run starts the run at the ani's
// "Timer left|right" of the foot due; a turn during a start clip starts the new one at the pace reached; a stop during
// a start clip starts at one less that pace.
struct StrideClip
{
    StridePhase phase = StridePhase::still;
    Gait gait = Gait::walk;
    MoveDir dir = MoveDir::none;
};
enum class ClipEntry : uint8_t
{
    fromStart,
    samePoint,
    stepTimer,
    pace,
    restOfPace,
};
ClipEntry clipEntry(const StrideClip &replaced, const StrideClip &next);
// The ani data naming where the run clip has the foot due after `last`.
constexpr const char *stepTimerData(Foot last)
{
    return last == Foot::left ? "Timer right" : "Timer left";
}

} // namespace storm::location
