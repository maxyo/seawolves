// Instanced draws (storm/render/instances.hpp, renderer_bgfx README "Instances"): the instance buffers and the
// shim's binding of a draw's instances.
#include "storm/render/instances.hpp"

#include "effects/effects.hpp"
#include "shim/device.hpp"
#include "shim/perf.hpp"
#include "storm/render/log.hpp"

#include <algorithm>
#include <stdexcept>
#include <cstring>
#include <vector>

namespace storm::render
{

class InstanceBuffer
{
  public:
    explicit InstanceBuffer(uint32_t vec4s) : vec4s_(vec4s)
    {
    }
    ~InstanceBuffer()
    {
        release();
        std::erase(live(), this);
    }

    void update(std::span<const glm::vec4> records)
    {
        records_.assign(records.begin(), records.end());
        dirty_ = true;
    }
    // The GPU copy, made or updated now. Invalid when there is nothing to draw.
    bgfx::DynamicVertexBufferHandle handle()
    {
        if (records_.empty())
            return BGFX_INVALID_HANDLE;
        const uint32_t count = static_cast<uint32_t>(records_.size() / vec4s_);
        if (bgfx::isValid(handle_) && count > capacity_)
            release();
        if (!bgfx::isValid(handle_))
        {
            // Instance data reaches the program's i_data0.. by the layout's stride alone, one vector per 16 bytes;
            // an attribute holds at most four floats (a wider one leaves the stride short).
            bgfx::VertexLayout layout;
            layout.begin().skip(static_cast<uint8_t>(16 * vec4s_)).end();
            capacity_ = std::max(count, capacity_);
            handle_ = bgfx::createDynamicVertexBuffer(capacity_, layout);
            dirty_ = true;
        }
        if (dirty_ && bgfx::isValid(handle_))
        {
            bgfx::update(handle_, 0, bgfx::copy(records_.data(), static_cast<uint32_t>(records_.size() * 16)));
            dirty_ = false;
        }
        return handle_;
    }
    uint32_t vec4s() const
    {
        return vec4s_;
    }
    void release()
    {
        if (bgfx::isValid(handle_))
            bgfx::destroy(handle_);
        handle_ = BGFX_INVALID_HANDLE;
    }
    static std::vector<InstanceBuffer *> &live()
    {
        static std::vector<InstanceBuffer *> buffers;
        return buffers;
    }

  private:
    uint32_t vec4s_;
    std::vector<glm::vec4> records_;
    bgfx::DynamicVertexBufferHandle handle_ = BGFX_INVALID_HANDLE;
    uint32_t capacity_ = 0;
    bool dirty_ = false;
};

std::shared_ptr<InstanceBuffer> MakeInstanceBuffer(uint32_t vec4s)
{
    if (vec4s == 0 || vec4s > kMaxInstanceVec4s)
        throw std::invalid_argument(fmt::format("instance records of {} vectors (1..{})", vec4s, kMaxInstanceVec4s));
    auto buffer = std::make_shared<InstanceBuffer>(vec4s);
    InstanceBuffer::live().push_back(buffer.get());
    return buffer;
}

void UpdateInstanceBuffer(InstanceBuffer &buffer, std::span<const glm::vec4> records)
{
    buffer.update(records);
}

void SetEffectsInstances(const EffectsInstances *instances)
{
    if (shim::Device *device = shim::Device::current)
        device->instances = instances;
}

} // namespace storm::render

namespace storm::shim
{
namespace
{
bgfx::UniformHandle u_impostor = BGFX_INVALID_HANDLE;
}

void ReleaseInstanceBuffers()
{
    u_impostor = BGFX_INVALID_HANDLE; // gone with bgfx::shutdown
    for (render::InstanceBuffer *buffer : render::InstanceBuffer::live())
        buffer->release();
}

uint32_t Device::instanced_variant(uint32_t vs_id) const
{
    static const uint32_t lit = shader_id_by_name("vs_ff_lit"), impostor = shader_id_by_name("vs_ff_lit_impostor");
    return vs_id == lit && instances->kind == render::EffectsInstances::Kind::Impostor ? impostor : UINT32_MAX;
}

bool Device::bind_instances()
{
    render::InstanceBuffer *buffer = instances->buffer;
    const bgfx::DynamicVertexBufferHandle handle = buffer ? buffer->handle() : bgfx::DynamicVertexBufferHandle{};
    if (!bgfx::isValid(handle) || instances->count == 0)
    {
        skip_draw("instanced draw without instances");
        return false;
    }
    if (instances->kind == render::EffectsInstances::Kind::Impostor)
    {
        if (!bgfx::isValid(u_impostor))
            u_impostor = bgfx::createUniform("u_fxImpostor", bgfx::UniformType::Vec4, 2 * render::kImpostorViews + 1);
        const render::ImpostorViews &views = *instances->impostor;
        glm::vec4 values[2 * render::kImpostorViews + 1];
        std::copy(views.extent.begin(), views.extent.end(), values);
        std::copy(views.uv.begin(), views.uv.end(), values + render::kImpostorViews);
        values[2 * render::kImpostorViews] = {views.fade_end, 1.f / std::max(views.fade_length, 1e-3f), 0.f, 0.f};
        bgfx::setUniform(u_impostor, values, 2 * render::kImpostorViews + 1);
    }
    bgfx::setInstanceDataBuffer(handle, instances->first, instances->count);
    ++perf().instanced_draws;
    perf().instances += instances->count;
    return true;
}

} // namespace storm::shim
