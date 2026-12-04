#include "storm/fx/velocity.hpp"

#include "gpu_util.hpp"

namespace storm::fx
{
using namespace detail;

Velocity::~Velocity()
{
    Shutdown();
}

bool Velocity::Prepare(int &budget)
{
    if (bgfx::isValid(program_))
        return true;
    if (budget <= 0)
        return false;
    program_ = LoadProgram("vs_fx_screen", "fs_fx_velocity");
    --budget;
    return true;
}

void Velocity::SetFrame(uint16_t width, uint16_t height, float y_sign, bool homogeneous_depth,
                        const std::array<float, 2> &jitter_pixels)
{
    if (!bgfx::isValid(u_frame_))
    {
        u_frame_ = bgfx::createUniform("u_fxMotionFrame", bgfx::UniformType::Vec4, 2);
        u_motion_ = bgfx::createUniform("u_fxMotion", bgfx::UniformType::Mat4);
        s_depth_ = bgfx::createUniform("s_fxSceneDepth", bgfx::UniformType::Sampler);
    }
    frame_ = {1.0f / static_cast<float>(width),
              1.0f / static_cast<float>(height),
              y_sign,
              homogeneous_depth ? 1.0f : 0.0f,
              jitter_pixels[0] / static_cast<float>(width),
              jitter_pixels[1] / static_cast<float>(height),
              0.0f,
              0.0f};
    bgfx::setUniform(u_frame_, frame_.data(), 2);
}

void Velocity::SetMotion(const std::array<float, 16> &motion)
{
    bgfx::setUniform(u_motion_, motion.data());
    bgfx::setUniform(u_frame_, frame_.data(), 2);
}

bool Velocity::EnsureTexture(uint16_t width, uint16_t height)
{
    if (bgfx::isValid(texture_) && width_ == width && height_ == height)
        return true;
    Destroy(copy_target_);
    Destroy(target_);
    Destroy(texture_);
    copy_depth_ = 0;
    texture_ =
        bgfx::createTexture2D(width, height, false, 1, bgfx::TextureFormat::RG16F, BGFX_TEXTURE_RT | kClampPoint);
    if (!bgfx::isValid(texture_))
        return false;
    target_ = bgfx::createFrameBuffer(1, &texture_, false);
    width_ = width;
    height_ = height;
    return bgfx::isValid(target_);
}

bool Velocity::SubmitCamera(bgfx::ViewId view, bgfx::TextureHandle scene_depth, uint16_t width, uint16_t height,
                            const std::array<float, 16> &motion)
{
    if (!bgfx::isValid(program_) || !bgfx::isValid(u_frame_) || !EnsureTexture(width, height))
        return false;
    SetupView(view, "fx velocity", target_, width, height);
    SetMotion(motion);
    bgfx::setTexture(0, s_depth_, scene_depth, kClampPoint);
    return SubmitScreenTriangle(view, program_, BGFX_STATE_WRITE_R | BGFX_STATE_WRITE_G);
}

bgfx::FrameBufferHandle Velocity::CopyTarget(bgfx::TextureHandle scene_depth, uint64_t depth_key, uint16_t width,
                                             uint16_t height)
{
    if (!EnsureTexture(width, height))
        return BGFX_INVALID_HANDLE;
    if (!bgfx::isValid(copy_target_) || copy_depth_ != depth_key)
    {
        Destroy(copy_target_);
        const bgfx::TextureHandle attachments[2] = {texture_, scene_depth};
        copy_target_ = bgfx::createFrameBuffer(2, attachments, false);
        copy_depth_ = depth_key;
    }
    return copy_target_;
}

void Velocity::Shutdown()
{
    Destroy(copy_target_);
    Destroy(target_);
    Destroy(texture_);
    copy_depth_ = 0;
    width_ = height_ = 0;
    Destroy(program_);
    Destroy(s_depth_);
    Destroy(u_motion_);
    Destroy(u_frame_);
}

} // namespace storm::fx
