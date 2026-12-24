// The look of a game (Config::theme): the host reads the theme's files of the pack in the place of the base's, reads
// the base without one, and says so when the pack has no theme of the name. Every game the engine knows has its theme.
#include "../../core/include/game_profile.hpp"
#include "fakes.h"
#include "storm_ui/ui.h"

#include <algorithm>

using namespace storm::ui;

namespace
{

// The pack, remembering what was read.
class Recorded final : public FileSource
{
  public:
    explicit Recorded(const std::string &root) : files_(DirectoryFiles(root))
    {
    }
    bool Read(const std::string &path, std::vector<uint8_t> &out) override
    {
        read.push_back(path);
        return files_->Read(path, out);
    }
    bool Has(const std::string &path) const
    {
        return std::find(read.begin(), read.end(), path) != read.end();
    }

    std::vector<std::string> read;

  private:
    std::unique_ptr<FileSource> files_;
};

// `themed`: whether the theme changes the base's look; `warned`: whether the pack has none of the name.
void Check(const std::string &pack, const std::string &theme, bool themed, bool warned)
{
    Recorded files(pack);
    NoBackend backend;
    std::vector<std::string> warnings;
    Config config;
    config.files = &files;
    config.backend = &backend;
    config.width = 800;
    config.height = 400;
    config.theme = theme;
    config.on_log = [&](LogLevel level, const std::string &line) {
        if (level == LogLevel::Warning)
            warnings.push_back(line);
    };
    std::string error;
    auto host = Host::Create(config, &error);
    Expect(host != nullptr, "theme '" + theme + "': the host starts: " + error);
    if (!host)
        return;
    double delay = 0;
    host->Prepare(delay);
    host->Frame();
    const std::string own = "themes/" + theme + "/";
    for (const char *path : {"kit.rcss", "textures/oak.jpg", "textures/plates.png"})
    {
        Expect(files.Has(own + path) == themed, "theme '" + theme + "': its own " + path);
        Expect(files.Has(path) != themed, "theme '" + theme + "': the base's " + path);
    }
    const bool said = std::any_of(warnings.begin(), warnings.end(), [&](const std::string &line) {
        return line.find("theme '" + theme + "'") != std::string::npos;
    });
    Expect(said == warned, "theme '" + theme + "': the log names a theme the pack has not");
}

} // namespace

int main(int argc, char **argv)
{
    if (argc != 2)
        return 2;
    Check(argv[1], "", false, false);
    Check(argv[1], "nobody", false, true);
    for (const storm::GameProfileFacts &game : storm::kGameProfiles)
        Check(argv[1], std::string(game.key), game.key != "legacy", false); // the base is made for it
    return Finish("theme");
}
