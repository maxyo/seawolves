#include "storm/fx/sea_depth.hpp"

#include "gpu_util.hpp"

#include <algorithm>

namespace storm::fx
{
using namespace detail;

SeaDepth::~SeaDepth()
{
    Shutdown();
}

bool SeaDepth::Prepare(int &budget)
{
    if (bgfx::isValid(program_))
        return true;
    if (budget <= 0)
        return false;
    program_ = LoadProgram("vs_fx_screen", "fs_fx_sea_depth");
    copy_program_ = LoadProgram("vs_fx_screen", "fs_fx_copy");
    --budget;
    return true;
}

bool SeaDepth::Capture(bgfx::ViewId view, bgfx::TextureHandle scene_depth, uint16_t width, uint16_t height,
                       float near_plane, float far_plane)
{
    if (!bgfx::isValid(scene_depth) || width == 0 || height == 0)
        return false;
    // Per pixel of the scene: a coarser capture gave the pixels next to an object its distance (fringes).
    const uint16_t w = std::max<uint16_t>(width, 1), h = std::max<uint16_t>(height, 1);
    if (!bgfx::isValid(target_) || width_ != w || height_ != h)
    {
        Destroy(target_);
        target_ = bgfx::createFrameBuffer(w, h, bgfx::TextureFormat::RGBA8, BGFX_TEXTURE_RT | kClampPoint);
        width_ = w;
        height_ = h;
    }
    if (!bgfx::isValid(program_))
        program_ = LoadProgram("vs_fx_screen", "fs_fx_sea_depth");
    if (!bgfx::isValid(s_depth_))
    {
        s_depth_ = bgfx::createUniform("s_fxSceneDepth", bgfx::UniformType::Sampler);
        u_capture_ = bgfx::createUniform("u_fxCapture", bgfx::UniformType::Vec4);
    }
    if (!bgfx::isValid(target_) || !bgfx::isValid(program_) || !bgfx::isValid(s_depth_) || !bgfx::isValid(u_capture_))
        return false;
    SetupView(view, "fx sea depth", target_, w, h, true);
    const float capture[4] = {near_plane * far_plane, far_plane, far_plane - near_plane, 1.0f / far_plane};
    bgfx::setUniform(u_capture_, capture);
    bgfx::setTexture(1, s_depth_, scene_depth, kClampPoint);
    return SubmitScreenTriangle(view, program_, BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A);
}

bgfx::TextureHandle SeaDepth::Texture() const
{
    if (!bgfx::isValid(target_))
        return BGFX_INVALID_HANDLE;
    return bgfx::getTexture(target_);
}

bool SeaDepth::CaptureColour(bgfx::ViewId view, bgfx::TextureHandle scene_colour, uint16_t width, uint16_t height)
{
    if (!bgfx::isValid(scene_colour) || width == 0 || height == 0)
        return false;
    // Per pixel of the scene, as the depth: the floor's pebbles seen through the edge are a few pixels each.
    if (!bgfx::isValid(colour_target_) || colour_width_ != width || colour_height_ != height)
    {
        Destroy(colour_target_);
        colour_target_ =
            bgfx::createFrameBuffer(width, height, bgfx::TextureFormat::RGBA8, BGFX_TEXTURE_RT | kClampPoint);
        colour_width_ = width;
        colour_height_ = height;
    }
    if (!bgfx::isValid(copy_program_))
        copy_program_ = LoadProgram("vs_fx_screen", "fs_fx_copy");
    if (!bgfx::isValid(s_scene_))
        s_scene_ = bgfx::createUniform("s_fxScene", bgfx::UniformType::Sampler);
    if (!bgfx::isValid(colour_target_) || !bgfx::isValid(copy_program_) || !bgfx::isValid(s_scene_))
        return false;
    SetupView(view, "fx sea scene", colour_target_, width, height, true);
    bgfx::setTexture(0, s_scene_, scene_colour, kClampPoint);
    return SubmitScreenTriangle(view, copy_program_, BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A);
}

bool SeaDepth::PrepareReflection(uint16_t side)
{
    if (bgfx::isValid(reflection_) && reflection_side_ == side)
        return false;
    DestroyReflection();
    reflection_ = bgfx::createTextureCube(side, false, 1, bgfx::TextureFormat::RGBA8, BGFX_TEXTURE_RT | kClampPoint);
    for (uint8_t i = 0; i < 6 && bgfx::isValid(reflection_); ++i)
    {
        bgfx::Attachment attachment;
        attachment.init(reflection_, bgfx::Access::Write, i);
        reflection_faces_[i] = bgfx::createFrameBuffer(1, &attachment, false);
    }
    reflection_side_ = side;
    return true;
}

void SeaDepth::ClearReflectionFace(bgfx::ViewId view, uint8_t face)
{
    if (face >= 6 || !bgfx::isValid(reflection_faces_[face]))
        return;
    SetupView(view, "fx sea reflection depth", reflection_faces_[face], reflection_side_, reflection_side_, false);
    bgfx::setViewClear(view, BGFX_CLEAR_COLOR, 0xffffffffu);
    bgfx::touch(view);
}

bool SeaDepth::CaptureReflectionFace(bgfx::ViewId view, bgfx::TextureHandle face_depth, uint16_t side, uint8_t face,
                                     float near_plane, float far_plane)
{
    if (!bgfx::isValid(face_depth) || face >= 6 || side != reflection_side_)
        return false;
    if (!bgfx::isValid(program_))
        program_ = LoadProgram("vs_fx_screen", "fs_fx_sea_depth");
    if (!bgfx::isValid(s_depth_))
    {
        s_depth_ = bgfx::createUniform("s_fxSceneDepth", bgfx::UniformType::Sampler);
        u_capture_ = bgfx::createUniform("u_fxCapture", bgfx::UniformType::Vec4);
    }
    if (!bgfx::isValid(reflection_faces_[face]) || !bgfx::isValid(program_) || !bgfx::isValid(s_depth_) ||
        !bgfx::isValid(u_capture_))
        return false;
    SetupView(view, "fx sea reflection depth", reflection_faces_[face], side, side, false);
    const float capture[4] = {near_plane * far_plane, far_plane, far_plane - near_plane, 1.0f / far_plane};
    bgfx::setUniform(u_capture_, capture);
    bgfx::setTexture(1, s_depth_, face_depth, kClampPoint);
    return SubmitScreenTriangle(view, program_, BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A);
}

bgfx::TextureHandle SeaDepth::Reflection() const
{
    return reflection_;
}

void SeaDepth::DestroyReflection()
{
    for (auto &face : reflection_faces_)
        Destroy(face);
    Destroy(reflection_);
    reflection_side_ = 0;
}

bgfx::TextureHandle SeaDepth::Colour() const
{
    if (!bgfx::isValid(colour_target_))
        return BGFX_INVALID_HANDLE;
    return bgfx::getTexture(colour_target_);
}

void SeaDepth::Shutdown()
{
    DestroyReflection();
    Destroy(colour_target_);
    Destroy(copy_program_);
    Destroy(s_scene_);
    colour_width_ = colour_height_ = 0;
    Destroy(target_);
    Destroy(program_);
    Destroy(s_depth_);
    Destroy(u_capture_);
    width_ = height_ = 0;
}

} // namespace storm::fx
