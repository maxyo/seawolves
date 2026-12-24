#pragma once

#include "environment_view.hpp"
#include "typedef.h"
#include "weather_base.h"
#include <string>
#include <vector>

class SKY;

class SUNGLOW : public Entity
{
  public:
    SUNGLOW();
    ~SUNGLOW() override;

    void SetDevice();
    bool Init() override;
    void Realize(uint32_t Delta_Time);
    void Execute(uint32_t Delta_Time);
    uint32_t AttributeChanged(ATTRIBUTES *pAttribute) override;

    void ProcessStage(Stage stage, uint32_t delta) override
    {
        switch (stage)
        {
        case Stage::execute:
            Execute(delta);
            break;
        case Stage::loading_realize:
        case Stage::realize: {
            const storm::render::EnvironmentView view(*pRS);
            Realize(stage == Stage::realize ? delta : 0);
            break;
        }
        }
    }

    // The half sizes of the sun's and the moon's sprites the scripts give (their sizes at the glow's distance: the
    // tangent of the angle from a disc's centre to its edge); 0 for a size or a distance the scripts do not give.
    glm::vec2 DiscSizes() const;

  private:
    enum
    {
        SUNGLOWVERTEX_FORMAT = D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1,
        SUNGLOW_FORCE_DWORD = 0x7FFFFFFF
    };

    struct SUNGLOWVERTEX
    {
        glm::vec3 vPos;
        uint32_t dwColor;
        float tu, tv;
    };

    struct sunglow_t
    {
        float fGlowSize;
        float fDist = 0.0f;
        float fSunSize = 0.0f, fMoonSize = 0.0f; // the discs' half sizes at fDist
        float fDecayTime;
        float fRotateSpeed;
        uint32_t dwColor;
        std::string sGlowTexture, sTechniqueZ, sTechniqueNoZ;
        std::string sSunTexture, sMoonTexture; // the drawn sky's discs (render::SetSkyDiscs)
    };

    struct flare_t
    {
        float fDist;            // distance from far
        float fSize;            // size
        uint32_t dwColor;       // color
        uint32_t dwSubTexIndex; // subtexture index
    };

    struct sunflares_t
    {

        float fSize;
        float fDist;
        float fFlareScale;
        uint32_t dwTexSizeX, dwTexSizeY;
        std::string sTexture, sTechnique;
        std::vector<flare_t> aFlares;
    };

    struct overflow_t
    {
        std::string sTexture, sTechnique;
        float fSize;
        float fStart;
        uint32_t dwColor;
    };


    overflow_t Overflow;
    sunglow_t Glow;
    sunflares_t Flares;
    COLLIDE *pCollide;
    WEATHER_BASE *pWeather;
    VRenderer *pRS;
    int32_t idRectBuf;

    std::vector<RS_RECT> aRSR;

    int32_t iNumFlares;
    float fFadeout, fAlpha, fAlphaFlare, fAlphaOverflow, fMaxOverflowAlphaValue;
    int32_t iSunGlowTex, iFlareTex, iOverflowTex;
    int32_t iSunTex = -1, iMoonTex = -1;
    bool bVisible, bVisibleFlare;
    bool bHaveGlow, bHaveFlare, bHaveOverflow;
    bool bMoon;
    float fMinAlphaValue;

    float fBottomClip;

    float LayerTrace(glm::vec3 &vSrc, entity_container_cref its) const;
    void GenerateSunGlow();
    void Release();

    void DrawRect(uint32_t dwColor, const glm::vec3 &pos, float fSize, float fAngle, const char *pcTechnique,
                  float fBottomClip) const;

    float GetSunFadeoutFactor() const;
};
