#include "logging.hpp"

#include <nlohmann/json.hpp>
#include <spdlog/details/os.h>
#include <spdlog/sinks/dist_sink.h>
#include <spdlog/spdlog.h>
#ifdef __ANDROID__
#include <spdlog/sinks/android_sink.h>
#endif

#include "diagnostic_facts.hpp"
#include "log_rotation.hpp"
#include "spdlog_sinks/syncable_sink.hpp"
#include "fs.h"

namespace
{

constexpr auto kLogExtension = ".log";
constexpr auto kErrorLoggerName = "error";

// A record of Logs/facts.log: one JSON object (diagnostic_facts.hpp).
class FactFormatter final : public spdlog::formatter
{
  public:
    void format(const spdlog::details::log_msg &msg, spdlog::memory_buf_t &dest) override
    {
        const std::string_view logger(msg.logger_name.data(), msg.logger_name.size());
        const auto *kind = storm::facts::Find(logger);
        const auto since = msg.time.time_since_epoch();
        const auto millis = std::chrono::duration_cast<std::chrono::milliseconds>(since).count() % 1000;
        const auto level = spdlog::level::to_string_view(msg.level);
        const nlohmann::json record{
            {"time", fmt::format("{}.{:03}", storm::logging::logTime(std::chrono::system_clock::to_time_t(msg.time)),
                                 millis)},
            {"pid", spdlog::details::os::pid()},
            {"logger", logger},
            {"group", storm::facts::GroupName(kind ? kind->group : storm::facts::Group::Event)},
            {"level", std::string_view(level.data(), level.size())},
            {"text", std::string_view(msg.payload.data(), msg.payload.size())}};
        // A line may quote a name that is not UTF-8 (a game's file): replaced, the record stays one valid line.
        const std::string text = record.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
        dest.append(text.data(), text.data() + text.size());
        dest.push_back('\n');
    }
    std::unique_ptr<spdlog::formatter> clone() const override
    {
        return std::make_unique<FactFormatter>();
    }
};

// Every line of a fact's logger and the warnings and errors of every other logger, into Logs/facts.log.
class FactsSink final : public spdlog::sinks::sink
{
  public:
    explicit FactsSink(std::shared_ptr<storm::logging::sinks::syncable_sink> file) : file_(std::move(file))
    {
        file_->set_formatter(std::make_unique<FactFormatter>());
    }
    void log(const spdlog::details::log_msg &msg) override
    {
        if (msg.level >= spdlog::level::warn ||
            storm::facts::Find(std::string_view(msg.logger_name.data(), msg.logger_name.size())))
            file_->log(msg);
    }
    void flush() override
    {
        file_->flush();
    }
    // The records keep their own form.
    void set_pattern(const std::string &) override
    {
    }
    void set_formatter(std::unique_ptr<spdlog::formatter>) override
    {
    }
  private:
    std::shared_ptr<storm::logging::sinks::syncable_sink> file_;
};

std::shared_ptr<FactsSink> factsSink()
{
    static const auto sink = [] {
        auto file = std::make_shared<storm::logging::sinks::syncable_sink>(
            (fs::GetLogsPath() / (std::string(storm::facts::kFileBase) + kLogExtension)).string(), true);
        // Registered under the file's name, so that the exit syncs and closes it as every log file
        // (LifecycleDiagnosticsService); nothing logs through this logger.
        spdlog::register_logger(std::make_shared<spdlog::logger>(std::string(storm::facts::kFileBase), file));
        return std::make_shared<FactsSink>(std::move(file));
    }();
    return sink;
}

} // namespace

namespace storm::logging
{

const PreviousSession &previousSession()
{
    static const PreviousSession previous = [] {
        PreviousSession taken;
        const auto logs = fs::GetLogsPath();
        taken.uncleanEnd = takeUncleanEnd(logs, taken.failures);
        for (auto &failure : rotatePreviousSessionLogs(logs))
            taken.failures.push_back(std::move(failure));
        return taken;
    }();
    return previous;
}

logger_ptr getOrCreateLogger(const std::string &name, const spdlog::level::level_enum level, const bool logcat)
{
    previousSession();
    auto logger = spdlog::get(name);
    if (logger)
    {
        return logger;
    }

    auto path = fs::GetLogsPath() / name;
    path += kLogExtension;

    logger = spdlog::create<sinks::syncable_sink>(name, path.string(), true);
    logger->set_level(level);
    if (name != kErrorLoggerName)
    {
        logger->sinks().push_back(factsSink());
        // Every logger's errors also go to error.log (only its file: logcat has them from this logger already), so
        // the one file a player is asked for holds every error, with the logger that wrote it.
        auto errors = std::make_shared<spdlog::sinks::dist_sink_st>(
            std::vector<spdlog::sink_ptr>{getOrCreateLogger(kErrorLoggerName)->sinks().front()});
        errors->set_level(spdlog::level::err);
        logger->sinks().push_back(std::move(errors));
    }
#ifdef __ANDROID__
    if (logcat)
        logger->sinks().push_back(std::make_shared<spdlog::sinks::android_sink_mt>("StormEngine"));
#else
    (void)logcat; // stdout/stderr carry nothing of these loggers off Android
#endif
    // Warnings and errors are flushed at once; everything else every kFlushPeriod (startPeriodicFlush), when the app
    // goes to the background, on a fatal error and by the crash handler: a flush per line costs the game thread.
    logger->flush_on(spdlog::level::warn);

    return logger;
}

std::vector<spdlog::sink_ptr> fileSinks(const std::string &name)
{
    std::vector<spdlog::sink_ptr> files;
    // Made here without logcat (its sources each have their own tag), unless it exists already.
    for (const auto &sink : getOrCreateLogger(name, spdlog::level::trace, false)->sinks())
    {
#ifdef __ANDROID__
        if (std::dynamic_pointer_cast<spdlog::sinks::android_sink_mt>(sink))
            continue;
#endif
        files.push_back(sink);
    }
    return files;
}

void registerFactLoggers()
{
    const auto system = getOrCreateLogger("system");
    for (const auto &kind : storm::facts::kKinds)
    {
        const std::string name(kind.logger);
        if (spdlog::get(name))
            continue;
        auto logger = std::make_shared<spdlog::logger>(name, system->sinks().begin(), system->sinks().end());
        logger->set_level(system->level());
        logger->flush_on(spdlog::level::warn);
        spdlog::register_logger(logger);
    }
}

void startPeriodicFlush()
{
    // spdlog's periodic worker: its own thread, not the game thread, which a hang stops.
    spdlog::flush_every(kFlushPeriod);
}

} // namespace storm::logging