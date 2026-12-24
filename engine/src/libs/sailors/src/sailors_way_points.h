#pragma once

#include "storm_glm.h"
#include "renderer.h"
#include "math_inlines.h"
#include "deck_way.hpp"

#include <string>
#include <vector>

enum PointType
{
    PT_TYPE_NORMAL,
    PT_TYPE_CANNON_L,
    PT_TYPE_CANNON_R,
    PT_TYPE_CANNON_F,
    PT_TYPE_CANNON_B,

    PT_TYPE_MAST_1,
    PT_TYPE_MAST_2,
    PT_TYPE_MAST_3,
    PT_TYPE_MAST_4,
    PT_TYPE_MAST_5,
    PT_TYPE_NOT_TARGETPOINT,

    // Places of a crew whose animation has clips for them (CrewClips)
    PT_TYPE_ROPE = 11,
    PT_TYPE_DECK = 13,
    PT_TYPE_HATCH = 14, // where hands come up from below and go back
    PT_TYPE_NEST_1 = 15, // the crow's nest of mast 1, and so on
    PT_TYPE_NEST_5 = 19
};

#define COLOR_SHADOW D3DCOLOR_ARGB(150, 0, 0, 0);
#define COLOR_SHADOW_SELECTED D3DCOLOR_ARGB(200, 150, 150, 150);
#define COLOR_POINT D3DCOLOR_ARGB(255, 200, 200, 0);
#define COLOR_GRAY D3DCOLOR_ARGB(200, 200, 200, 200);
#define COLOR_SELECTED 0xFFFFFFFF;

struct Path
{
    std::vector<int> point;        // Walking sequence; empty: no way
    int currentPointPosition = -1; // Current position on the way

    [[nodiscard]] int Length() const
    {
        return static_cast<int>(point.size());
    }
    [[nodiscard]] bool AtEnd() const
    {
        return currentPointPosition == Length() - 1;
    }
};

struct Link
{
    int first, next;
};

class Links
{
  public:
    std::vector<Link> link;
    int selected;
    int count;


    Links()
    {
        selected = -1;
        count = 0;
    };
};

struct Point
{
    float x, y, z;
    PointType pointType;

    bool buisy;
    bool disabled;
    bool cannonReloaded;

    int gun = -1; // the ship's gun this place belongs to, an index into ShipState::guns

    int climbPosition; // If there is more than one person on the mast

    Point()
    {
        pointType = PT_TYPE_NORMAL;
        buisy = false;
        disabled = false;
        cannonReloaded = true;
        climbPosition = 0;
        x = 0;
        y = 8;
        z = 0;
    };

    bool IsMast() const;
    bool IsCannon() const;
    bool IsNest() const;
    // The point is on mast `mast` (1..5): the shroud's top or the crow's nest
    bool IsOnMast(int mast) const;
    glm::vec3 Position() const;
};

struct Points
{
    std::vector<Point> point;

    int count;
    int selected;


    Points()
    {
        count = 0;
        selected = -1;
    }
};

class SailorsPoints
{
  private:
    DeckSteps steps; // what the links make of the points

  public:
    Points points;
    Links links;

    [[nodiscard]] Path FindPath(int from, int to) const;

    void UpdateLinks(); // Refresh the steps from the links

    int WriteToFile(std::string fileName);
    int ReadFromFile(std::string fileName);
};

inline float Dest(const glm::vec3 &_v1, const glm::vec3 &_v2)
{
    return sqrt((_v2.x - _v1.x) * (_v2.x - _v1.x) + (_v2.y - _v1.y) * (_v2.y - _v1.y) +
                (_v2.z - _v1.z) * (_v2.z - _v1.z));
};

inline bool Dest(const glm::vec3 &_v1, const glm::vec3 &_v2, float d)
{
    return (fabs(_v2.x - _v1.x) < d && fabs(_v2.y - _v1.y) < d && fabs(_v2.z - _v1.z) < d);
};

inline float Vector2Angle(const glm::vec3 &_v)
{
    auto result = atan2(_v.x, _v.z);

    while (result >= PI * 2)
        result -= PI * 2;
    while (result < 0)
        result += PI * 2;

    return result;
}
