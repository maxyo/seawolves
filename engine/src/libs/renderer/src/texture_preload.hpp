#pragma once
// The textures of the preloading (core/preload.hpp): those a place reads in the middle of play, a passer-by's clothes
// or a window's frame, are held from its loading screen to the next place's. Learnt only: no rules name them.

#include "preload.hpp"
#include "renderer.h"

#include <string>
#include <vector>

namespace storm::render
{
class TexturePreload final : public preload::Provider
{
  public:
    TexturePreload(VRenderer &renderer, preload::Kind kind) : renderer_(renderer), kind_(kind)
    {
        preload::Register(kind_, this);
    }
    ~TexturePreload() override
    {
        preload::Register(kind_, nullptr);
    }
    std::vector<Found> Find(std::string_view) override
    {
        return {};
    }
    bool Prepare(const std::string &name) override
    {
        const int32_t texture = renderer_.TextureCreate(name.c_str(), kind_ == preload::Kind::MaterialMap);
        if (texture >= 0)
            held_.push_back(texture);
        return texture >= 0;
    }
    void Cancel() override
    {
        for (const int32_t texture : held_)
            renderer_.TextureRelease(texture);
        held_.clear();
    }

  private:
    VRenderer &renderer_;
    preload::Kind kind_;
    std::vector<int32_t> held_;
};
} // namespace storm::render
