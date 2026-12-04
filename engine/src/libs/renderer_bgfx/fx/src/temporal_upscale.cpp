#include "storm/fx/temporal_upscale.hpp"

#include "gpu_util.hpp"
#include "storm/fx/temporal.hpp"
#include "storm/render/log.hpp"

#include <bx/math.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <tuple>

// The library's table of the largest upscale bias (src/components/fsr2 at the pin).
#include "ffxm_fsr2_maximum_bias.h"

namespace storm::fx
{
using namespace detail;

namespace
{
enum Program
{
    kLuminance,
    kReconstruct,
    kDepthClip,
    kLock,
    kAccumulate,
};
constexpr const char *kPrograms[] = {"cs_fx_asr_luminance", "fs_fx_asr_reconstruct", "fs_fx_asr_depth_clip",
                                     "cs_fx_asr_lock", "fs_fx_asr_accumulate"};

// The samplers of fx_asr.sh, by the name each pass's register is declared with.
enum Sampler
{
    kColor,
    kDepth,
    kVelocity,
    kPrepared,
    kHistory,
    kLumaHistory,
    kLockStatus,
    kLockLuma,
    kDilatedMotion,
    kPreviousMotion,
    kDilatedDepth,
    kReactive,
    kMips,
    kExposure,
    kLanczos,
    kBias,
};
constexpr const char *kSamplers[] = {"r_input_color_jittered",
                                     "r_input_depth",
                                     "r_input_motion_vectors",
                                     "r_prepared_input_color",
                                     "r_internal_upscaled_color",
                                     "r_luma_history",
                                     "r_lock_status",
                                     "r_lock_input_luma",
                                     "r_dilated_motion_vectors",
                                     "r_previous_dilated_motion_vectors",
                                     "r_dilatedDepth",
                                     "r_dilated_reactive_masks",
                                     "r_imgMips",
                                     "r_auto_exposure",
                                     "r_lanczos_lut",
                                     "r_upsample_maximum_bias_lut"};

// The shading change's level of the luminance pyramid (FFXM_FSR2_SHADING_CHANGE_MIP_LEVEL).
constexpr uint8_t kShadingChangeMip = 4;
constexpr uint64_t kWriteAll = BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A;
constexpr uint64_t kTarget = BGFX_TEXTURE_RT | kClampLinear;

bgfx::TextureHandle Target(uint16_t w, uint16_t h, bgfx::TextureFormat::Enum format)
{
    return bgfx::createTexture2D(w, h, false, 1, format, kTarget);
}

bgfx::FrameBufferHandle Attach(std::initializer_list<bgfx::TextureHandle> textures)
{
    std::vector<bgfx::TextureHandle> list(textures);
    return bgfx::createFrameBuffer(static_cast<uint8_t>(list.size()), list.data(), false);
}

float Lanczos2(float x)
{
    if (std::abs(x) < 1e-6f)
        return 1.0f;
    const float pi = bx::kPi;
    return (std::sin(pi * x) / (pi * x)) * (std::sin(0.5f * pi * x) / (0.5f * pi * x));
}

// The auto exposure's state after a reset: no previous mean (the next frame takes its own).
void ResetExposure(bgfx::TextureHandle exposure)
{
    const uint16_t texel[4] = {bx::halfFromFloat(-1.0f), bx::halfFromFloat(1e8f), 0, 0};
    bgfx::updateTexture2D(exposure, 0, 0, 0, 0, 1, 1, bgfx::copy(texel, sizeof(texel)));
}

uint16_t Bind(bgfx::ViewId view, const char *name)
{
    bgfx::setViewName(view, name);
    bgfx::setViewMode(view, bgfx::ViewMode::Sequential);
    bgfx::setViewClear(view, BGFX_CLEAR_NONE);
    bgfx::setViewTransform(view, nullptr, nullptr);
    return view;
}
} // namespace

TemporalUpscale::TemporalUpscale()
{
    programs_.fill(BGFX_INVALID_HANDLE);
    samplers_.fill(BGFX_INVALID_HANDLE);
    for (auto *pair : {&dilated_motion_, &history_, &lock_status_, &luma_history_})
        pair->fill(BGFX_INVALID_HANDLE);
    reconstruct_fb_.fill(BGFX_INVALID_HANDLE);
    accumulate_fb_.fill(BGFX_INVALID_HANDLE);
}

TemporalUpscale::~TemporalUpscale()
{
    Shutdown();
}

bool TemporalUpscale::Prepare(int &budget)
{
    if (programs_made_)
        return true;
    for (int i = 0; i < static_cast<int>(programs_.size()); ++i)
    {
        if (bgfx::isValid(programs_[i]))
            continue;
        if (budget <= 0)
            return false;
        programs_[i] =
            kPrograms[i][0] == 'c' ? LoadComputeProgram(kPrograms[i]) : LoadProgram("vs_fx_screen", kPrograms[i]);
        --budget;
    }
    programs_made_ = true;
    return true;
}

void TemporalUpscale::DestroyTargets()
{
    for (auto *fbs : {&reconstruct_fb_, &accumulate_fb_})
        for (auto &fb : *fbs)
            Destroy(fb);
    Destroy(clip_fb_);
    for (auto *pair : {&dilated_motion_, &history_, &lock_status_, &luma_history_})
        for (auto &texture : *pair)
            Destroy(texture);
    for (auto *texture : {&previous_depth_, &dilated_depth_, &lock_luma_, &reactive_, &prepared_, &luminance_,
                          &new_locks_, &output_, &exposure_, &spd_counter_, &lanczos_, &maximum_bias_})
        Destroy(*texture);
    render_width_ = render_height_ = display_width_ = display_height_ = 0;
}

bool TemporalUpscale::EnsureTargets(const Input &in)
{
    if (bgfx::isValid(output_) && render_width_ == in.render_width && render_height_ == in.render_height &&
        display_width_ == in.display_width && display_height_ == in.display_height)
        return true;
    DestroyTargets();
    const uint16_t rw = in.render_width, rh = in.render_height, dw = in.display_width, dh = in.display_height;
    // The reconstruction takes the nearest depth by an atomic minimum over the far plane's bits.
    std::vector<uint32_t> far(size_t(rw) * rh, 0x3f800000u);
    previous_depth_ = bgfx::createTexture2D(rw, rh, false, 1, bgfx::TextureFormat::R32U, BGFX_TEXTURE_COMPUTE_WRITE,
                                            bgfx::copy(far.data(), uint32_t(far.size() * 4)));
    dilated_depth_ = Target(rw, rh, bgfx::TextureFormat::R32F);
    lock_luma_ = Target(rw, rh, bgfx::TextureFormat::R16F);
    for (int i = 0; i < 2; ++i)
    {
        dilated_motion_[i] = Target(rw, rh, bgfx::TextureFormat::RG16F);
        reconstruct_fb_[i] = Attach({dilated_depth_, dilated_motion_[i], lock_luma_});
    }
    reactive_ = Target(rw, rh, bgfx::TextureFormat::RG8);
    prepared_ = Target(rw, rh, bgfx::TextureFormat::RGBA16F);
    clip_fb_ = Attach({reactive_, prepared_});
    luminance_ = bgfx::createTexture2D(std::max<uint16_t>(1, rw / 2), std::max<uint16_t>(1, rh / 2), true, 1,
                                       bgfx::TextureFormat::R32F, BGFX_TEXTURE_COMPUTE_WRITE | kClampLinear);
    std::vector<float> no_locks(size_t(dw) * dh, 0.0f);
    new_locks_ = bgfx::createTexture2D(dw, dh, false, 1, bgfx::TextureFormat::R32F, BGFX_TEXTURE_COMPUTE_WRITE,
                                       bgfx::copy(no_locks.data(), uint32_t(no_locks.size() * 4)));
    output_ = Target(dw, dh, bgfx::TextureFormat::RGBA8);
    for (int i = 0; i < 2; ++i)
    {
        history_[i] = Target(dw, dh, bgfx::TextureFormat::RGBA16F);
        lock_status_[i] = Target(dw, dh, bgfx::TextureFormat::RG16F);
        luma_history_[i] = Target(dw, dh, bgfx::TextureFormat::RGBA8);
        accumulate_fb_[i] = Attach({history_[i], lock_status_[i], luma_history_[i], output_});
    }
    exposure_ = bgfx::createTexture2D(1, 1, false, 1, bgfx::TextureFormat::RGBA16F, BGFX_TEXTURE_COMPUTE_WRITE);
    const uint32_t zero = 0;
    spd_counter_ = bgfx::createTexture2D(1, 1, false, 1, bgfx::TextureFormat::R32U, BGFX_TEXTURE_COMPUTE_WRITE,
                                         bgfx::copy(&zero, 4));
    // The library's tables: Lanczos 2 over [0, 2] in 128 texels, and the largest bias, both SNORM.
    int16_t lanczos[128];
    for (int i = 0; i < 128; ++i)
        lanczos[i] = static_cast<int16_t>(std::lround(Lanczos2(2.0f * float(i) / 127.0f) * 32767.0f));
    lanczos_ = bgfx::createTexture2D(128, 1, false, 1, bgfx::TextureFormat::R16S, kClampLinear,
                                     bgfx::copy(lanczos, sizeof(lanczos)));
    int16_t bias[FFXM_FSR2_MAXIMUM_BIAS_TEXTURE_WIDTH * FFXM_FSR2_MAXIMUM_BIAS_TEXTURE_HEIGHT];
    for (size_t i = 0; i < std::size(bias); ++i)
        bias[i] = static_cast<int16_t>(std::lround(ffxmFsr2MaximumBias[i] / 2.0f * 32767.0f));
    maximum_bias_ =
        bgfx::createTexture2D(FFXM_FSR2_MAXIMUM_BIAS_TEXTURE_WIDTH, FFXM_FSR2_MAXIMUM_BIAS_TEXTURE_HEIGHT, false, 1,
                              bgfx::TextureFormat::R16S, kClampLinear, bgfx::copy(bias, sizeof(bias)));
    bool made = bgfx::isValid(previous_depth_) && bgfx::isValid(luminance_) && bgfx::isValid(new_locks_) &&
                bgfx::isValid(clip_fb_) && bgfx::isValid(exposure_) && bgfx::isValid(spd_counter_);
    for (int i = 0; i < 2; ++i)
        made = made && bgfx::isValid(reconstruct_fb_[i]) && bgfx::isValid(accumulate_fb_[i]);
    if (!made)
    {
        DestroyTargets();
        return false;
    }
    render_width_ = rw, render_height_ = rh, display_width_ = dw, display_height_ = dh;
    fresh_ = true;
    return true;
}

void TemporalUpscale::SetConstants(const Input &in)
{
    const float rw = in.render_width, rh = in.render_height, dw = in.display_width, dh = in.display_height;
    // The jitter sequence's length follows a change of the ratio one phase a frame, as the library's does.
    const float phases = static_cast<float>(JitterPhases(in.render_width, in.display_width));
    if (frame_ == 0 || jitter_phases_ == 0.0f)
        jitter_phases_ = phases;
    else if (phases > jitter_phases_)
        jitter_phases_ += 1.0f;
    else if (phases < jitter_phases_)
        jitter_phases_ -= 1.0f;
    // A D3D projection: m22 = f / (f - n), m32 = -n f / (f - n).
    const float near_plane = -in.proj32 / in.proj22, far_plane = in.proj32 / (1.0f - in.proj22);
    const float q = far_plane / (near_plane - far_plane);
    const float mip_div = float(2 << kShadingChangeMip);
    const float c[32] = {
        rw,
        rh,
        rw,
        rh, // render size, the largest render size
        dw,
        dh,
        rw,
        rh, // display size, the input's texture size
        std::floor(rw / mip_div),
        std::floor(rh / mip_div),
        float(kShadingChangeMip),
        float(frame_),
        -q,
        q * near_plane,
        1.0f / in.proj00,
        1.0f / in.proj11, // device depth to view space
        in.jitter[0],
        in.jitter[1],
        1.0f,
        1.0f, // jitter, motion vectors in uv already
        rw / dw,
        rh / dh,
        0.0f,
        0.0f, // downscale, no jitter in the vectors
        1.0f,
        1.0f,
        1.0f / in.proj00,
        jitter_phases_, // exposure 1: the picture is exposed
        std::clamp(in.delta_seconds, 0.0f, 1.0f),
        0.0f,
        1.0f,
        0.0f,
    };
    std::memcpy(constants_.data(), c, sizeof(c));
}

bgfx::TextureHandle TemporalUpscale::Submit(bgfx::ViewId &view, const Input &in)
{
    bool ready = bgfx::isValid(in.color) && bgfx::isValid(in.depth) && bgfx::isValid(in.velocity);
    for (const bgfx::ProgramHandle program : programs_)
        ready = ready && bgfx::isValid(program);
    if (!ready || !EnsureTargets(in))
    {
        if (render::Once(reported_))
            render::Log().error("fx: temporal anti-aliasing: its programs or targets could not be made: the frame is "
                                "upscaled by FSR 1");
        return BGFX_INVALID_HANDLE;
    }
    if (!bgfx::isValid(u_asr_))
    {
        u_asr_ = bgfx::createUniform("u_fxAsr", bgfx::UniformType::Vec4, 8);
        u_spd_ = bgfx::createUniform("u_fxAsrSpd", bgfx::UniformType::Vec4, 2);
        static_assert(std::size(kSamplers) == std::tuple_size_v<decltype(samplers_)>);
        for (size_t i = 0; i < std::size(kSamplers); ++i)
            samplers_[i] = bgfx::createUniform(kSamplers[i], bgfx::UniformType::Sampler);
    }

    const bool reset = in.reset || fresh_;
    fresh_ = false;
    if (reset)
        frame_ = 0;
    SetConstants(in);
    const uint32_t cur = parity_, prev = parity_ ^ 1u;
    const uint16_t rw = render_width_, rh = render_height_, dw = display_width_, dh = display_height_;

    if (reset)
    {
        // No history: the previous frame's accumulation targets start empty, the exposure has no mean.
        Bind(view, "fx asr reset");
        bgfx::setViewFrameBuffer(view, accumulate_fb_[prev]);
        bgfx::setViewRect(view, 0, 0, dw, dh);
        bgfx::setViewClear(view, BGFX_CLEAR_COLOR, 0x00000000);
        bgfx::touch(view++);
        ResetExposure(exposure_);
    }

    // The luminance pyramid: one dispatch of the single-pass downsampler over 64x64 tiles.
    const uint32_t groups_x = (rw - 1u) / 64u + 1u, groups_y = (rh - 1u) / 64u + 1u;
    const float mips = std::min(std::floor(std::log2(float(std::max(rw, rh)))), 12.0f);
    const float spd[8] = {mips, float(groups_x * groups_y), 0.0f, 0.0f, float(rw), float(rh), 0.0f, 0.0f};
    Bind(view, "fx asr luminance");
    bgfx::setUniform(u_asr_, constants_.data(), 8);
    bgfx::setUniform(u_spd_, spd, 2);
    bgfx::setTexture(0, samplers_[kColor], in.color, kClampLinear);
    bgfx::setImage(1, spd_counter_, 0, bgfx::Access::ReadWrite, bgfx::TextureFormat::R32U);
    bgfx::setImage(2, luminance_, kShadingChangeMip, bgfx::Access::ReadWrite, bgfx::TextureFormat::R32F);
    bgfx::setImage(3, luminance_, 5, bgfx::Access::ReadWrite, bgfx::TextureFormat::R32F);
    bgfx::setImage(4, exposure_, 0, bgfx::Access::ReadWrite, bgfx::TextureFormat::RGBA16F);
    bgfx::dispatch(view++, programs_[kLuminance], groups_x, groups_y, 1);

    // The dilated motion and depth, the locks' luma, the previous depth reconstructed.
    SetupView(view, "fx asr reconstruct", reconstruct_fb_[cur], rw, rh);
    bgfx::setUniform(u_asr_, constants_.data(), 8);
    bgfx::setTexture(0, samplers_[kVelocity], in.velocity, kClampPoint);
    bgfx::setTexture(1, samplers_[kDepth], in.depth, kClampPoint);
    bgfx::setTexture(2, samplers_[kColor], in.color, kClampLinear);
    bgfx::setImage(3, previous_depth_, 0, bgfx::Access::ReadWrite, bgfx::TextureFormat::R32U);
    SubmitScreenTriangle(view++, programs_[kReconstruct], kWriteAll);

    // Where the history cannot be trusted, and the prepared input.
    SetupView(view, "fx asr depth clip", clip_fb_, rw, rh);
    bgfx::setUniform(u_asr_, constants_.data(), 8);
    bgfx::setImage(0, previous_depth_, 0, bgfx::Access::Read, bgfx::TextureFormat::R32U);
    bgfx::setTexture(1, samplers_[kDilatedMotion], dilated_motion_[cur], kClampLinear);
    bgfx::setTexture(2, samplers_[kDilatedDepth], dilated_depth_, kClampLinear);
    bgfx::setTexture(5, samplers_[kPreviousMotion], dilated_motion_[prev], kClampLinear);
    bgfx::setTexture(6, samplers_[kVelocity], in.velocity, kClampPoint);
    bgfx::setTexture(7, samplers_[kColor], in.color, kClampLinear);
    bgfx::setTexture(8, samplers_[kDepth], in.depth, kClampPoint);
    SubmitScreenTriangle(view++, programs_[kDepthClip], kWriteAll);

    // The thin features' locks; the previous depth cleared for the next frame.
    Bind(view, "fx asr lock");
    bgfx::setUniform(u_asr_, constants_.data(), 8);
    bgfx::setTexture(0, samplers_[kLockLuma], lock_luma_, kClampPoint);
    bgfx::setImage(1, new_locks_, 0, bgfx::Access::ReadWrite, bgfx::TextureFormat::R32F);
    bgfx::setImage(2, previous_depth_, 0, bgfx::Access::ReadWrite, bgfx::TextureFormat::R32U);
    bgfx::dispatch(view++, programs_[kLock], (rw + 7u) / 8u, (rh + 7u) / 8u, 1);

    // The accumulation into this frame's history and the upscaled picture.
    SetupView(view, "fx asr accumulate", accumulate_fb_[cur], dw, dh);
    bgfx::setUniform(u_asr_, constants_.data(), 8);
    bgfx::setTexture(1, samplers_[kReactive], reactive_, kClampLinear);
    bgfx::setTexture(2, samplers_[kDilatedMotion], dilated_motion_[cur], kClampLinear);
    bgfx::setTexture(3, samplers_[kHistory], history_[prev], kClampLinear);
    bgfx::setTexture(4, samplers_[kLockStatus], lock_status_[prev], kClampLinear);
    bgfx::setTexture(5, samplers_[kPrepared], prepared_, kClampLinear);
    bgfx::setTexture(6, samplers_[kLanczos], lanczos_, kClampLinear);
    bgfx::setTexture(7, samplers_[kBias], maximum_bias_, kClampLinear);
    bgfx::setTexture(8, samplers_[kMips], luminance_, kClampLinear);
    bgfx::setTexture(9, samplers_[kExposure], exposure_, kClampPoint);
    bgfx::setTexture(10, samplers_[kLumaHistory], luma_history_[prev], kClampLinear);
    bgfx::setImage(12, new_locks_, 0, bgfx::Access::ReadWrite, bgfx::TextureFormat::R32F);
    SubmitScreenTriangle(view++, programs_[kAccumulate], kWriteAll);

    ++frame_;
    parity_ = prev;
    return output_;
}

void TemporalUpscale::Shutdown()
{
    DestroyTargets();
    for (auto &program : programs_)
        Destroy(program);
    programs_made_ = false;
    Destroy(u_asr_);
    Destroy(u_spd_);
    for (auto &sampler : samplers_)
        Destroy(sampler);
}

} // namespace storm::fx
