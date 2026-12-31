#pragma once
// bgfx's callback for the application's own screens, where nothing but a fatal error is of interest: it ends the
// process, said first.

#include <bgfx/bgfx.h>

#include <cstdarg>
#include <cstdint>
#include <cstdlib>

namespace storm::render
{
struct QuietCallback final : bgfx::CallbackI
{
    using Say = void (*)(const char *file, uint16_t line, const char *message);

    explicit QuietCallback(Say say) : say_(say)
    {
    }
    void fatal(const char *file, uint16_t line, bgfx::Fatal::Enum, const char *message) override
    {
        say_(file, line, message);
        std::abort();
    }
    void traceVargs(const char *, uint16_t, const char *, va_list) override
    {
    }
    void profilerBegin(const char *, uint32_t, const char *, uint16_t) override
    {
    }
    void profilerBeginLiteral(const char *, uint32_t, const char *, uint16_t) override
    {
    }
    void profilerEnd() override
    {
    }
    uint32_t cacheReadSize(uint64_t) override
    {
        return 0;
    }
    bool cacheRead(uint64_t, void *, uint32_t) override
    {
        return false;
    }
    void cacheWrite(uint64_t, const void *, uint32_t) override
    {
    }
    void screenShot(const char *, uint32_t, uint32_t, uint32_t, bgfx::TextureFormat::Enum, const void *, uint32_t,
                    bool) override
    {
    }
    void captureBegin(uint32_t, uint32_t, uint32_t, bgfx::TextureFormat::Enum, bool) override
    {
    }
    void captureEnd() override
    {
    }
    void captureFrame(const void *, uint32_t) override
    {
    }

  private:
    Say say_;
};
} // namespace storm::render
