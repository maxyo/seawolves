#pragma once

#include "renderer.h"
#include "vma.hpp"

class xiBaseVideo : public Entity
{
  public:
    virtual void SetShowVideo(bool bShowVideo)
    {
    }

    // Largest frame worth decoding: the pixels of the rectangle the frames are drawn into (default: the screen).
    virtual void SetOutputBounds(int width, int height)
    {
    }

    // Renderer texture id of the current frame, -1 if there is none.
    virtual int32_t GetCurrentVideoTexture()
    {
        return -1;
    }
};
