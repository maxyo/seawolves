//*
//*  Author : Sergey Makeev aka Joker, 2003
//*
//*

#pragma once

#include "renderer.h"

#include "../../i_common/particle.h"
#include "../data_source/field_list.h"
#include "name_parser.h"
#include "particle_slots.h"

class ParticleSystem;
class ParticleManager;

class ModelProcessor
{
    VRenderer *pRS;
    ParticleManager *pMasterManager;
    GeomNameParser Parser;

    ParticleSlots<MDL_ParticleData> Slots;

    std::vector<MDL_ParticleData *> Particles;

  public:
    ModelProcessor(ParticleManager *pManager);

    void AddParticle(ParticleSystem *pSystem, const glm::vec3 &velocity_dir, const glm::vec3 &pos, const glm::mat4 &matWorld,
                     float EmitterTime, float EmitterLifeTime, FieldList *pFields, uint32_t *pActiveCount,
                     uint32_t dwGUID);

    void Process(float DeltaTime);
    void Draw();

    uint32_t GetCount() const;

    void DeleteWithGUID(uint32_t dwGUID, uint32_t GUIDRange = GUIDSTEP);

    void Clear();
};
