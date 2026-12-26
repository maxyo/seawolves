#pragma once

#include "core.h"
#include "../xdefines.h"
#include "entity.h"
#include "storm_glm.h"
#include "renderer.h"

#include <optional>

class MODEL;
class NODE;

class InterfaceBackScene : public Entity
{
    struct LightParam
    {
        bool bUse;

        int32_t indexLight;
        D3DLIGHT9 lightSource;
        D3DLIGHT9 lightOldSource;

        uint32_t dwFlareColor;
        float fMinFlareColor;
        float fMaxFlareColor;

        D3DCOLORVALUE colorMin, colorMax;
        float fColorTimer;
        float fColorPeriod;
        float fAddPeriod;
        float fAddPeriodMax;

        float fRangeMin, fRangeMax;
        float fRangeTimer;
        float fRangePeriod;

        MODEL *pModel;
        entid_t eiModel{};

        glm::vec3 vLightPos;
        NODE *pLightSrcNode;

        LightParam()
        {
            bUse = false;
            pModel = nullptr;
            pLightSrcNode = nullptr;
            fColorTimer = 0.0f;
        }

        ~LightParam();
        void UpdateParams(float fTime);
    };

  public:
    InterfaceBackScene();
    ~InterfaceBackScene() override;

    bool Init() override;
    void Execute(uint32_t Delta_Time);
    // `models`: the stage its models are drawn with (Stage::loading_realize behind the loading screen).
    void Realize(uint32_t Delta_Time, Stage models = Stage::realize);
    // The menu's items over the finished scene (BackSceneMenu), in a frame that drew the scene.
    void DrawMenu(uint32_t Delta_Time, Stage models);
    uint64_t ProcessMessage(MESSAGE &message) override;

    // The title's scene is prepared behind the loading screen like a location (BeginScenePipelines "mainmenu" in
    // LoadModel): the loading frames place its camera and draw its models, so the textures and pipelines they need
    // are made before the scene and the title menu are shown.
    void ProcessStage(Stage stage, uint32_t delta) override
    {
        switch (stage)
        {
        case Stage::execute:
            Execute(delta);
            break;
        case Stage::loading_prepare:
            if (m_ship.model)
                FollowShip();
            m_pRS->SetCamera(m_vCamPos, m_vCamAng, m_fCamPerspective);
            break;
        case Stage::loading_realize:
            Realize(0, Stage::loading_realize);
            break;
        case Stage::realize:
            Realize(delta);
            break;
        }
    }

  protected:
    VRenderer *m_pRS;

    entid_t m_eiModel;
    MODEL *m_pModel;
    entid_t m_eiLocators;
    MODEL *m_pLocators;

    FXYPOINT m_pntOldMouse;
    glm::vec3 m_vCamPos;
    glm::vec3 m_vCamAng;
    float m_fCamPerspective;

    std::vector<LightParam *> m_aLights;

    struct MenuDescr
    {
        bool bSelectable;
        entid_t eiActive;
        MODEL *pActive;
        entid_t eiPassive;
        MODEL *pPassive;
        std::string sEventName;

        MenuDescr()
            : eiActive(0), eiPassive(0)
        {
            pActive = nullptr;
            pPassive = nullptr;
            bSelectable = false;
        }

        ~MenuDescr();
        void Set(glm::mat4 *pMtx, const char *pcActiveName, const char *pcPassiveName, const char *pcEvent,
                 const char *pcPathName, const char *pcTechniqueName);
    };

    std::vector<MenuDescr *> m_aMenuDescr;
    entid_t m_eiMenu{};          // the BackSceneMenu that draws them, while there are any
    bool m_bMenuPending = false; // the scene was drawn in this frame, its menu not yet
    int32_t m_nSelectMenuIndex;

    // A scene on a sailing ship: the camera, the hero and the animated models that name a locator of the ship move
    // with its hull.
    struct ShipPlace
    {
        entid_t model{};
        glm::vec3 cameraPos{};
        glm::vec3 cameraAng{};
        entid_t hero{};
        glm::mat4 heroPlace{1.0f};
    };
    ShipPlace m_ship;

    MODEL *ShipModel() const;
    bool PutHeroOnShip(entid_t hero);
    void FollowShip();

    void LoadModel(const char *pcModelName);
    void SetCameraPosition(const char *pcLocatorName);
    void SetShipPosition(const char *pcLocName, ATTRIBUTES *pAChar) const;

    bool FindLocator(const char *pcLocName, glm::mat4 *pMtx, glm::vec3 *pPos, float *pYAng) const;
    void SetLocatorPosition(MODEL *pModel, const char *pcLocName, glm::vec3 &pos, NODE *&pNodPtr);

    void ReleaseMenuList();
    void CreateMenuList(int32_t nStartIndex, ATTRIBUTES *pAMenu);
    void ChooseNextMenu();
    void ChoosePrevMenu();
    void SetNewMenu(int32_t nNewSelectIndex);
    void SetMenuSelectableState(int32_t nMenuIndex, bool bSelectable);
    void ExecuteMenu(int32_t nMenuIndex);

    int32_t CheckMousePos(float fX, float fY);

    void InitLight(ATTRIBUTES *pAParam);
    void SetLight();
    void RestoreLight();
    void FlareShow(int32_t idx);

    void InitAniModel(ATTRIBUTES *pAParam);
    void InitStaticModel(ATTRIBUTES *pAParam);

    struct AniModelDescr
    {
        entid_t ei;
        MODEL *pModel;

        bool bUseTFactor;
        uint32_t dwTFactor;

        std::optional<glm::mat4> shipPlace; // where it stands on the ship

        AniModelDescr()
            : ei(0), dwTFactor(0)
        {
            pModel = nullptr;
            bUseTFactor = false;
        }

        ~AniModelDescr()
        {
            core.EraseEntity(ei);
            pModel = nullptr;
        }
    };

    std::vector<AniModelDescr *> m_apAniModel;

    // a fly is a migratory bird!
    struct Particle
    {
        glm::vec3 pos;
        float angle;
        float size;
        float alpha;
    };

    struct ParticleEx : public Particle
    {
        uint32_t color;
        float frame;
    };

    struct ParticleFly : public ParticleEx
    {
        float ax, ay;
        float kx, ky;
        float a, k;
    };

    struct LampFlys
    {
        glm::vec3 pos;
        float radius;
        int32_t start;
        int32_t num;
    };

    struct Vertex
    {
        glm::vec3 pos;
        uint32_t color;
        float u, v;
    };

    std::vector<LampFlys> flys;
    int32_t numFlys;
    int32_t maxFlys;
    std::vector<ParticleFly> fly;
    int32_t numFly;
    int32_t flyTex;
    Vertex buffer[256 * 6];

    glm::vec3 m_vFlarePos;
    float m_fFlareSize;
    int32_t m_nFlareTexture;

    void AddLampFlys(glm::vec3 &pos);
    void ProcessedFlys(float dltTime);
    void DrawParticles(void *prts, int32_t num, int32_t size, int32_t texture, const char *tech, bool isEx = false,
                       int32_t numU = 0);
};

// Draws the title menu's items after everything else of the REALIZE layer. The scripts put the sea, the rain and the
// particles of the title's scene after its InterfaceBackScene: the items end the 3D scene (VRenderer::MakePostProcess),
// so drawn by the back scene itself they left those outside its tone curve and colour grade.
class BackSceneMenu : public Entity
{
  public:
    bool Init() override;
    uint64_t ProcessMessage(MESSAGE &message) override; // the InterfaceBackScene whose items it draws
    void ProcessStage(Stage stage, uint32_t delta) override;

  private:
    entid_t m_eiScene{};
};
