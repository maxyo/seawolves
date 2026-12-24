#include "t_butterflies.h"

#include "core.h"
#include "shared/messages.h"
#include "v_file_service.h"

#pragma warning(disable : 4244)

TButterflies::TButterflies() : enabled(false), yDefineTime(0)
{
}

TButterflies::~TButterflies()
{
    renderService->TextureRelease(texture);

    delete ivManager;
}

void TButterflies::LoadSettings()
{
    auto ini = fio->OpenIniFile(ANIMALS_INI_FILENAME);
    if (!ini)
        return;

    butterfliesCount = ini->GetInt(ANIMALS_BUTTERFLIES_SECTION, "count", BUTTERFLY_COUNT);
    maxDistance = ini->GetFloat(ANIMALS_BUTTERFLIES_SECTION, "distance", BUTTERFLY_DISTANCE);

    // DEBUG!
}

void TButterflies::Init()
{
    LoadSettings();

    renderService = static_cast<VRenderer *>(core.GetService("renderer"));
    if (!renderService)
        throw std::runtime_error("!Butterflies: No service 'renderer'");

    collide = static_cast<COLLIDE *>(core.GetService("coll"));
    if (!collide)
        throw std::runtime_error("!Butterflies: No service COLLIDE");

    ivManager =
        new IVBufferManager(renderService, BUTTERFLY_VERTEX_TYPE, sizeof(tButterflyVertex), BUTTERFLY_INDICES,
                            BUTTERFLY_VERTICES, butterfliesCount);

    for (auto i = 0; i < butterfliesCount; i++)
        butterflies[i].Initialize(glm::vec3(0.0f, 0.0f, 0.0f), maxDistance, ivManager->ReserveElement(), rand() % 4,
                                  rand() % 4);

    texture = renderService->TextureCreate("butter.tga");
}

uint64_t TButterflies::ProcessMessage(int32_t _code, MESSAGE &message)
{
    const uint32_t outValue = 0;
    switch (_code)
    {
    case MSG_ANIMALS_BUTTERFLIES_SHOW:
        enabled = true;
        break;

    case MSG_ANIMALS_BUTTERFLIES_HIDE:
        enabled = false;
        break;

    case MSG_ANIMALS_BUTTERFLIES_XYZ: {
        static glm::vec3 affectVector(0.f, 0.f, 0.f);
        affectVector.x = message.Float();
        affectVector.z = message.Float();
        for (auto i = 0; i < butterfliesCount; i++)
        {
            butterflies[i].Effect(affectVector);
        }
    }
    break;
    }
    return outValue;
}

std::optional<uint64_t> TButterflies::ProcessPlantMessage(MESSAGE &message)
{
    return plants.Receive(message);
}

void TButterflies::Execute(uint32_t _dTime)
{
    if (!plants.Empty())
    {
        plants.Forget([](entid_t model) { return core.GetEntityPointer(model) != nullptr; });
        plants.Advance(static_cast<float>(_dTime) / 1000.0f);
    }

    if (!enabled)
        return;

    // re-set center
    glm::vec3 pos, ang;
    float persp;
    renderService->GetCamera(pos, ang, persp);
    butterflies[0].SetCenter(pos);
    int i;

    const auto its = core.GetEntityIds(SHADOW);

    // redefine minY
    yDefineTime += _dTime;
    if (yDefineTime > Y_REDEFINE_TIME)
    {
        for (i = 0; i < butterfliesCount; i++)
        {
            static const auto ALL_Y = 1000.0f;
            auto topVector = butterflies[i].GetPosition();
            auto bottomVector = butterflies[i].GetPosition();
            topVector.y = ALL_Y;
            bottomVector.y = -ALL_Y;

            const auto ray = collide->Trace(its, topVector, bottomVector, nullptr, 0);
            if (ray <= 1.0f)
                butterflies[i].SetMinY(-ALL_Y + (1.f - ray) * 2.f * ALL_Y);
            else
                butterflies[i].SetMinY(-ALL_Y);
        }
    }

    // recalculate & redraw
    ivManager->LockBuffers();

    for (i = 0; i < butterfliesCount; i++)
    {
        butterflies[i].Calculate(_dTime, collide, its);
        butterflies[i].Draw(ivManager);
    }

    ivManager->UnlockBuffers();
}

void TButterflies::Realize(uint32_t dTime, bool plantsByDay)
{
    if (!enabled && plants.Empty())
        return;

    const glm::mat4 wMatrix;

    renderService->SetTransform(D3DTS_WORLD, static_cast<D3DMATRIX *>(storm::math::d3dMatrix(wMatrix)));
    renderService->TextureSet(0, texture);
    if (enabled)
        ivManager->DrawBuffers("Butterfly");
    DrawPlants(plantsByDay);
}

void TButterflies::DrawPlants(bool day)
{
    if (plants.Empty())
        return;
    glm::vec3 camera, angles;
    float perspective;
    renderService->GetCamera(camera, angles, perspective);
    const auto poses = plants.Poses(camera, day);
    if (poses.empty())
        return;
    std::vector<tButterflyVertex> triangles;
    triangles.reserve(poses.size() * BUTTERFLY_INDICES);
    for (const auto &pose : poses)
    {
        tButterflyVertex wings[BUTTERFLY_VERTICES];
        MapButterflyWings(wings, static_cast<float>(pose.kind % 4) * SINGLE_SIZE,
                          static_cast<float>(pose.kind / 4) * SINGLE_SIZE);
        PlaceButterflyWings(wings, pose.position, pose.direction, pose.wing);
        for (const uint16_t index : kButterflyIndices)
            triangles.push_back(wings[index]);
    }
    renderService->DrawPrimitiveUP(D3DPT_TRIANGLELIST, BUTTERFLY_VERTEX_TYPE,
                                   static_cast<uint32_t>(triangles.size() / 3), triangles.data(),
                                   sizeof(tButterflyVertex), "Butterfly");
}
