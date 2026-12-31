#pragma once

#include "cannon_trace.h"
#include "sea_height_field.hpp"

namespace storm::render
{
struct EffectsWaveSource;
}

class SEA_BASE : public CANNON_TRACE_BASE
{
  public:
    virtual float WaveXZ(float x, float z, glm::vec3 *vNormal = nullptr) = 0;
    // What WaveXZ computes its heights from this frame (the coast foam samples it on the GPU: CoastFoam); false
    // when there is none. An implementation whose WaveXZ is more than this field must change both.
    virtual bool HeightField(SeaHeightField &field) = 0;
    // A hull on the water this frame: the sea hands this frame's hulls to the renderer's wakes when it draws
    // (storm::render::SetEffectsSeaFrame). Execute stage.
    virtual void AddWaveSource(const storm::render::EffectsWaveSource &source) = 0;
    // True when the sea draws the foam of the places' surf itself (a game's FFT shore foam): the coast foam's strands
    // are not drawn then.
    virtual bool DrawsShoreFoam() const = 0;
};
