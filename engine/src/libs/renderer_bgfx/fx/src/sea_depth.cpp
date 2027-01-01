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

bool SeaDepth::Cover(bgfx::ViewId view, bgfx::TextureHandle scene_depth, uint16_t width, uint16_t height,
                     const glm::mat4 &clip, const std::array<glm::vec4, 2> &planes)
{
    if (!bgfx::isValid(cover_program_))
        cover_program_ = LoadProgram("vs_fx_near", "fs_fx_sea_cover");
    if (!bgfx::isValid(s_depth_))
        s_depth_ = bgfx::createUniform("s_fxSceneDepth", bgfx::UniformType::Sampler);
    if (!bgfx::isValid(u_cover_))
        u_cover_ = bgfx::createUniform("u_fxCover", bgfx::UniformType::Vec4, 3);
    if (!bgfx::isValid(cover_program_) || !bgfx::isValid(s_depth_) || !bgfx::isValid(u_cover_))
        return false;
    // The planes over (u, v, depth, 1) of the depth texture: their sign there is the sign at the surface, which is
    // before the camera (w > 0).
    const bgfx::Caps &caps = *bgfx::getCaps();
    glm::mat4 from_texture(1.0f);
    from_texture[0][0] = 2.0f, from_texture[3][0] = -1.0f;
    from_texture[1][1] = caps.originBottomLeft ? 2.0f : -2.0f, from_texture[3][1] = -from_texture[1][1] * 0.5f;
    if (caps.homogeneousDepth)
        from_texture[2][2] = 2.0f, from_texture[3][2] = -1.0f;
    const glm::dmat4 to_world = glm::inverse(glm::dmat4(clip)) * glm::dmat4(from_texture);
    const std::array<glm::vec4, 3> cover{
        glm::vec4(glm::dvec4(planes[0]) * to_world), glm::vec4(glm::dvec4(planes[1]) * to_world),
        glm::vec4(1.5f / static_cast<float>(width), 1.5f / static_cast<float>(height), 0.0f, 0.0f)};
    bgfx::setUniform(u_cover_, cover.data(), 3);
    bgfx::setTexture(1, s_depth_, scene_depth, kClampPoint);
    return SubmitScreenTriangle(view, cover_program_, BGFX_STATE_WRITE_Z | BGFX_STATE_DEPTH_TEST_ALWAYS);
}

bgfx::TextureHandle SeaDepth::Texture() const
{
    if (!bgfx::isValid(target_))
        return BGFX_INVALID_HANDLE;
    return bgfx::getTexture(target_);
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

void SeaDepth::Shutdown()
{
    DestroyReflection();
    Destroy(target_);
    Destroy(program_);
    Destroy(s_depth_);
    Destroy(u_capture_);
    Destroy(cover_program_);
    Destroy(u_cover_);
    width_ = height_ = 0;
}

} // namespace storm::fx
