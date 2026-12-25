// sailone.h: interface for the SAILONE class.
//

#pragma once

#include "storm_glm.h"

#include <array>
#include <optional>
#include <string>

#include "renderer.h"
#include <storm/render/motion.hpp>
#include "sail_base.h"
#include "sail_grid.hpp"
#include "sail_picture.hpp"

extern float g_fSailHoleDepend;
extern float GetSailSpeed(int holeQ, int holeMax, float maxSpeed, float fSailHoleDepend = g_fSailHoleDepend);

// used other classes
class NODE;

#define SAILVERTEX_FORMAT (D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX3 | D3DFVF_TEXTUREFORMAT2)

// parameters for sail triangulation
#define SAIL_FAR_IDX 7

const struct
{
    uint16_t row, col;
    float len;
} farGrid[SAIL_FAR_IDX] = {
    {17, 13, 10.f},                                               // 12x16
    {13, 13, 20.f}, {13, 10, 30.f}, {13, 7, 50.f}, {9, 7, 200.f}, // 6x8
    {5, 7, 250.f},                                                // 6x4
    {5, 4, 600.f},                                                // 3x4
    //    {3, 4, 10000.f} // 3x2
};

struct WIND
{
    float base; // amplitude of wind fluctuations from 0 to 1.0
    struct
    {
        float x, y, z;
    } ang;
};

#define TEXTUREMAXCOUNTER 3

// texture table
struct TEXTURESLIST
{
    int texCount;
    int uses[TEXTUREMAXCOUNTER];
    int32_t ntex[TEXTUREMAXCOUNTER];
    int32_t htex[TEXTUREMAXCOUNTER];
    char *nname[TEXTUREMAXCOUNTER];
    char *hname[TEXTUREMAXCOUNTER];
};

#define SAILROLLSTEPS 40 // steps counter of sail rolling

struct SAILROLLING
{
    SAILGEOMETRY oldgeo; // final value of geometry parameters
    float delta;
    bool rollup; // the sail folds (false-unfolds)
};

struct ROTATEROPEDSAIL
{
    int ropenum;
    float r1, r2; // radius to the end of the rope and the beginning of another point
    glm::vec3 b;    // x, y, z coordinate for calculating rope tension in Z
    int tiePoint;
};

struct SAILTIEROPE
{
    bool pnttie[4];
    glm::vec3 *pPos[4];
    ROTATEROPEDSAIL *rrs[2];
};

struct SAILSTATE
{
    uint32_t holeCount;
    bool hole[12];

    SAIL_TYPE eSailType;

    // sail anchor points
    glm::vec3 hardPoints[4];

    bool bYesLimitPoint;
    glm::vec3 LimitPoint;

    // texture number
    uint16_t texNum;

    // ---- Parameters that make up the sail shape ----
    float fDeepZ;  // absolute vertical sail bulge
    float fDeepH;  // absolute horizontal sail bulge
    float fDeepVz; // deflection of the lower edge of the sail along the normal
    float fDeepVh; // deflection of the lower edge of the sail in height

    uint32_t sVert, nVert;
    uint32_t sIndx, nIndx;
    uint32_t sholeIndx, nnormIndx, nholeIndx;

    // sail bounding sphere
    SPHERE boundSphere;
    glm::vec3 boxCenter;
    glm::vec3 boxSize;

    bool rollingSail, turningSail;

    float maxAngle, curAngle;
};

class SAIL;
struct SAILLIST;

class SAILONE : public SAILONE_BASE
{
    friend SAIL;

  public:
    VRenderer *RenderService;
    SAILONE();
    ~SAILONE();
    bool SetSail();
    SAILSTATE ss{};

    // What the sail's triangles are made of.
    struct IndexShape
    {
        uint32_t rows, columns, holes;
        bool rolled;
        bool operator==(const IndexShape &) const = default;
    };
    void FillIndex(uint16_t *pt); // filling an array of triangles
    bool IndicesFilled()          // the index buffer holds the triangles of the sail as it is now
    {
        return filledIndices_ == IndexShapeNow();
    }
    void ForgetIndices() // the index buffer is made anew
    {
        filledIndices_.reset();
    }
    void goWave(SAILVERTEX *pv, uint32_t Delta_Time);
    void FillVertex(SAILVERTEX *pv);         // filling an array of vertices
    void SetTexGrid(SAILVERTEX *pv) const;   // setting coordinates in texture
    void SetGeometry();                      // setting parameters for creating sail geometry
    void SetRolling(bool bRoll);             // set roll-up sail
    void DoRollingStep(uint32_t Delta_Time); // perform the step of folding-unfolding the sail
    void TurnSail(float fTurnStep);          // turn the sail around the OY axis
    bool GetGrid(glm::vec3 &pos, float perspect);
    float Trace(const glm::vec3 &src, const glm::vec3 &dst, bool bCannonTrace);
    float SSailTrace(glm::vec3 &src, glm::vec3 &dst, bool bCannonTrace);
    float TSailTrace(glm::vec3 &src, glm::vec3 &dst, bool bCannonTrace);
    float CheckSailSquar(int i, glm::vec3 &va, glm::vec3 &vb, glm::vec3 &vc, glm::vec3 &vsrc, glm::vec3 &vdst, bool bCannonTrace);
    void SetAllHole(uint32_t holeData) override;
    bool IsNamed(const std::string &node, int32_t group) const;
    bool SetEmblem(storm::rigging::SailFace face, const ATTRIBUTES *emblem);
    void DrawOutline() const;
    // number of vertices vertically and horizontally
    uint32_t m_dwRow, m_dwCol;
    float sailWidth, sailHeight;

  private:
    IndexShape IndexShapeNow();
    std::optional<IndexShape> filledIndices_; // of the last FillIndex
    SAILGEOMETRY sgeo{};
    void GoVWave(SAILVERTEX *pv);
    void GoTWave(SAILVERTEX *pv);
    void DoSRollSail(SAILVERTEX *pv);
    void DoTRollSail(SAILVERTEX *pv);
    void DoSFreeSail(SAILVERTEX *pv);
    void DoTFreeSail(SAILVERTEX *pv);
    void UpdateNormals(SAILVERTEX *pv);
    float normalSide = 1.0f; // the side the grid's normals were turned to last frame (sail_normals.hpp)

    void SetTurnLimits();

    uint32_t GetHoleDword()
    {
        uint32_t v = 0, t = 1;
        for (auto i = 0; i < 12; i++, t <<= 1)
            if (ss.hole[i])
                v |= t;
        return v;
    }

    uint32_t GetMaxHoleCount() const
    {
        return ss.eSailType == SAIL_TREANGLE ? 10 : 12;
    }

    // Wind exposure parameters
    int VertIdx; // index in array of wind vectors
    int HorzIdx;
    bool WindUp; // raising the sail up from the wind
    float SumWind, MaxSumWind;
    bool bFreeSail; // free sails - when falling or flying

    glm::vec3 SailPnt[20]{};

    // Unfolding the sail
    int rollType;       // sail folding type
    SAILROLLING *sroll; // structure at the time of folding / unfolding of the sail
    bool bRolling;      // the sail is rolled on the yard

    SAIL *pp;
    // parameters for determining the position in the sail list
    int groupNum;       // sail group number in the node
    int mastNum;        // mast number
    NODE *hostNode;     // host
    glm::mat4 *pMatWorld; // the matrix of this node
    storm::render::MotionHistory motion; // *pMatWorld of the frame before, for the motion vectors

    SAILTIEROPE sailtrope{};
    float oldWindAngl;

    // physics of influence on ship speed
    float maxSpeed; // Maximum sail speed
    float curSpeed; // Current speed

    // wind
    glm::vec3 sailWind{};
    void CalculateSailWind();

    int wind_incr, wind_add;

    int HostNum; // sail group number of the ship
    bool bDeleted;

    // Parameters limiting sail turn
    glm::vec3 m_vMastTrace[2];
    float m_fMaxAngle;
    float m_fMinAngle;

    int32_t surfaceTex;
    bool m_bIsGerald;
    int32_t m_nGeraldTex;

    float m_fHorzGeraldScale;
    float m_fVertGeraldScale;

    struct EMBLEM
    {
        int32_t texture = -1;
        storm::rigging::PictureCoordinates coordinates;
    };
    std::array<EMBLEM, 2> emblems_; // by SailFace
};
