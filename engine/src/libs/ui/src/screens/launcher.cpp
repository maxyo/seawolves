// The application's own screens, outside the game: the launcher (game files, import,
// play), the download library and about / licences.
//
// The platform host publishes the state channel "launcher":
//   {screen: launcher|downloads|about, language: <game language name>, <screen>: {...}}
// with the raw data of that screen; every text the player reads is formatted here from the
// pack's string table.
//   launcher:  {phase: setup|ready|busy|browse, starting, hasGame (phase setup: a game is added to those there
//               are, «Назад» leads back to them), problem: ""|storage_away|list_waits (the list of
//               games is not on disk yet: it is full), result: {key, args}, exit: {reason, when,
//               textureQuality (with reason gpu_memory: the stored texture level, 0…2)},
//               belowMinimum (the phone misses the minimum requirements and the player has not closed the notice),
//               import: {recovering, cancelling, canCancel, stage, bytes, total, files,
//               choices: [{id, name, version, languages, defaultLanguage, bytes, files,
//               patches, place, missing, identified, patchSet, testedVersions}], password: {for, retry}},
//               offers: the ways to add a game and the pages this host has, of folder, archive, library, help, about
//               (absent: all of them),
//               games: [{id, name, version, bytes (absent: not counted), place, problem: ""|missing|unreadable|
//               not_game, selected, and as a choice below
//               identified, patchSet, testedVersions once they are read}] (phase ready), keeps: true (removing a game
//               only takes it off the list), browse: {path, up, loading, problem (as of a game), places: [{id, kind:
//               home|steam|disk, name, selected}], folders: [{id, name, game: absent or {name, version}}]} (phase
//               browse)} A copy (a choice) is identified by the engine's archive reader with the engine's own script
//               patch rule: identified (its identify files were read), patchSet ({id, version} of the set that
//               identifies it, null when none does), testedVersions (the versions of its game the APK's sets are for).
//   downloads: {loaded (the library was read once), sets: [{id, kind, name, state, downloaded, wanted, rate, peers,
//   stalled,
//               offline (the phone has no network), checked (0…1 of the hash check in state checking),
//               networkError, error (log only), errorKind (what the player reads), discovered:
//               ""|checking|game|none|undecided, main: <verb>, menu: [<verb>], busy}], error, errorKind, magnetDraft,
//               dialog: {kind: candidates|details|error (text, errorKind), ...}} (the app's DownloadLibraryState
//               defines states, verbs and candidates)
//   about:     {app: {version, code, commit, source,
//               renderBackend (after the game's first start)}, notices: [<file>], open: {file, text, truncated},
//               game: {name (empty: it names itself nowhere)} (whose saves these are; absent: there is none),
//               sources: [{former, name, saves (how many)}] (the restore asks where to take the saves from: beside a
//               file, those of the versions with a single game (former) and those of games that are not on the list),
//               saves: [{key, name, date}] (the save picker is open; newest first), source: {former, name} (they are
//               this place's, to copy them into the game's),
//               restore: {busy} | {conflict: {names, total}} | {result: {key, args}} (app SaveRestore; key: done,
//               done_many, partial, not_save, damaged, unsafe, no_space, picker_unavailable, failed)}
// What the player does goes back as Action{node "APP", verb, value} (text fields:
// node "PASSWORD" / "MAGNET", verb "edit"); the global back without a ← binding is
// Action{verb "back"}. The Android host is UiScreenActivity and its subclasses.
#include "../format.h"
#include "screen.h"
#include "../text_utf8.h"
#include "app_ui_names.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <optional>
#include <tuple>
#include <utility>

namespace storm::ui::screens
{

namespace
{

constexpr NodeRule kNodes[] = {{"APP", "state"}};
constexpr const char *kAppScreenPrefix = "app:";

// The application writes this state (Java): a field present with another type than the
// screen reads is its defect, reported once per field; the screen goes on with the default.
void WrongType(Bindings &bindings, const char *key, const char *expected, const Json &value)
{
    bindings.ErrorOnce(std::string("type ") + key,
                       std::string("launcher state: ") + key + " is " + value.type_name() + ", expected " + expected);
}

std::string Str(Bindings &bindings, const Json &object, const char *key)
{
    const auto found = object.find(key);
    if (found == object.end())
        return {};
    if (found->is_string())
        return found->get<std::string>();
    WrongType(bindings, key, "a string", *found);
    return {};
}

double Num(Bindings &bindings, const Json &object, const char *key)
{
    const auto found = object.find(key);
    if (found == object.end())
        return 0.0;
    if (found->is_number())
        return found->get<double>();
    WrongType(bindings, key, "a number", *found);
    return 0.0;
}

bool Flag(Bindings &bindings, const Json &object, const char *key)
{
    const auto found = object.find(key);
    if (found == object.end())
        return false;
    if (found->is_boolean())
        return found->get<bool>();
    WrongType(bindings, key, "a boolean", *found);
    return false;
}

const Json &Obj(Bindings &bindings, const Json &object, const char *key)
{
    static const Json none;
    const auto found = object.find(key);
    if (found == object.end())
        return none;
    if (found->is_object())
        return *found;
    if (!found->is_null()) // null: the application says there is none
        WrongType(bindings, key, "an object", *found);
    return none;
}

const Json &List(Bindings &bindings, const Json &object, const char *key)
{
    static const Json empty = Json::array();
    const auto found = object.find(key);
    if (found == object.end())
        return empty;
    if (found->is_array())
        return *found;
    WrongType(bindings, key, "an array", *found);
    return empty;
}

std::string Join(const Json &strings, const std::string &separator)
{
    std::string text;
    for (const Json &item : strings)
        if (item.is_string())
            text += (text.empty() ? "" : separator) + item.get<std::string>();
    return text;
}

// "осталось ~3 мин" (from an hour and a half "~2 ч") for `seconds` left; empty while unknown or beyond two
// days, where a rate says nothing about the end.
std::string TimeLeft(const Bindings &bindings, double seconds)
{
    if (!(seconds > 0) || seconds > 48 * 3600)
        return {};
    if (seconds < 60)
        return bindings.Text("launcher.left_minute");
    if (seconds >= 90 * 60)
        return Fill(bindings.Text("launcher.left_hours"),
                    {std::to_string(static_cast<long>(std::lround(seconds / 3600)))});
    return Fill(bindings.Text("launcher.left"), {std::to_string(static_cast<long>(std::ceil(seconds / 60)))});
}

// A transfer below this rate shows no speed and no time left: it says nothing about the end.
constexpr double kMinRate = 1024.0;

// "3,4 МБ/с", "512 КБ/с".
std::string Speed(const Bindings &bindings, double rate)
{
    const std::string amount =
        rate < kMiB ? Fill(bindings.Text("launcher.kb"), {std::to_string(static_cast<long>(rate / 1024))})
                    : Size(bindings, rate, rate);
    return Fill(bindings.Text("downloads.speed"), {amount});
}

// "1,2 из 12,7 ГБ": the done part in the unit of the total.
std::string SizeOf(const Bindings &bindings, double done, double total)
{
    return Fill(bindings.Text("downloads.size_of"),
                {Decimal(bindings, done / (total >= kGiB / 10 ? kGiB : kMiB)), Size(bindings, total)});
}

// A command the host receives as Action{node "APP", verb, value}.
Widget AppCommand()
{
    Widget widget;
    widget.node = "APP";
    widget.type = "state";
    return widget;
}

// Rate of a growing byte count, measured from the first sample of a run (a stage of an
// import, one download), for the time left.
class Rate
{
  public:
    double SecondsLeft(const std::string &run, double now, double done, double total)
    {
        if (run != run_ || done < start_bytes_)
        {
            run_ = run;
            start_time_ = now;
            start_bytes_ = done;
        }
        const double elapsed = now - start_time_;
        if (elapsed < 3.0 || done <= start_bytes_ || total <= done)
            return 0.0;
        return (total - done) * elapsed / (done - start_bytes_);
    }

  private:
    std::string run_;
    double start_time_ = 0.0, start_bytes_ = 0.0;
};

// --- launcher ------------------------------------------------------------------------

const char *const kStages[] = {"copying",    "reading",   "nested",    "choosing",
                               "installing", "verifying", "finishing", "deleting"};
// Their texts, "launcher.stage." + stage, named here for the pack build's key check.
[[maybe_unused]] const char *const kStageKeys[] = {
    StringKey("launcher.stage.copying"),    StringKey("launcher.stage.reading"),
    StringKey("launcher.stage.nested"),     StringKey("launcher.stage.choosing"),
    StringKey("launcher.stage.installing"), StringKey("launcher.stage.verifying"),
    StringKey("launcher.stage.finishing"),  StringKey("launcher.stage.deleting"),
};
// What the import's discovery found in a finished set's files (the app's SetDiscovery; never
// file names): "downloads.discovered." + result. "undecided" (password, missing volumes) says
// nothing; the import explains it.
const char *const kDiscovered[] = {StringKey("downloads.discovered.checking"), StringKey("downloads.discovered.game"),
                                   StringKey("downloads.discovered.none")};

} // namespace

// ArchiveInstaller.Failure (the application's import) sends its detail with every import_archive_* result.
std::span<const LauncherResult> LauncherResults()
{
    static constexpr LauncherResult kResults[] = {
        {StringKey("launcher.result.import_finished"), false},
        {StringKey("launcher.result.import_finished_former"), false},
        {StringKey("launcher.result.import_already_there"), false},
        {StringKey("launcher.result.storage_away"), false},
        {StringKey("launcher.result.list_waits"), false},
        {StringKey("launcher.result.import_cancelled"), false},
        {StringKey("launcher.result.import_no_space"), false},
        {StringKey("launcher.result.import_invalid_game"), false},
        {StringKey("launcher.result.import_failed"), false},
        {StringKey("launcher.result.import_recovery_failed"), false},
        {StringKey("launcher.result.import_archive_unsupported"), true},
        {StringKey("launcher.result.import_archive_unsupported_compression"), true},
        {StringKey("launcher.result.import_archive_encrypted"), true},
        {StringKey("launcher.result.import_archive_damaged"), true},
        {StringKey("launcher.result.import_archive_memory"), false},
        {StringKey("launcher.result.import_archive_limit"), true},
        {StringKey("launcher.result.import_archive_volumes"), true},
        {StringKey("launcher.result.import_archive_selection"), true},
        {StringKey("launcher.result.import_archive_no_game"), true},
        {StringKey("launcher.result.import_archive_too_deep"), true},
        {StringKey("launcher.result.picker_unavailable"), false},
        {StringKey("launcher.result.exit_game_first"), false},
        {StringKey("launcher.result.recovery_required"), false},
        {StringKey("launcher.result.start_failed"), false},
        {StringKey("launcher.result.import_interrupted"), false},
        {StringKey("launcher.result.game_deleted"), false},
        {StringKey("launcher.result.delete_failed"), false},
        {StringKey("launcher.result.folder_missing"), true},
        {StringKey("launcher.result.folder_unreadable"), true},
        {StringKey("launcher.result.folder_not_game"), true},
        {StringKey("launcher.result.list_damaged"), false},
        {StringKey("launcher.result.list_not_saved"), false},
    };
    return kResults;
}

namespace
{

// Short status for a finished import or a launcher message: {tone, lead, text}, null when none.
Json ResultNotice(Bindings &bindings, const Json &result, bool has_game)
{
    const std::string key = Str(bindings, result, "key");
    if (key.empty())
        return nullptr;
    const Json &args = List(bindings, result, "args");
    const auto arg = [&args](size_t i) -> std::string {
        if (i >= args.size())
            return {};
        return args[i].is_string() ? args[i].get<std::string>() : std::string();
    };
    const auto gib = [&args, &bindings](size_t i) {
        return i < args.size() && args[i].is_number() ? Decimal(bindings, args[i].get<double>()) : std::string("?");
    };
    Json notice = Json::object();
    if (key.starts_with("import_finished") || key == "game_deleted" || key == "textures_lowered")
        notice["tone"] = "ok";
    else if (key == "import_cancelled" || key == "import_already_there" || key == "picker_unavailable" ||
             key == "exit_game_first")
        notice["tone"] = "info";
    else if (key == "import_interrupted" || key == "list_damaged" || key == "list_waits")
        notice["tone"] = "warn"; // found and cleaned up at this start: said once, with what is left
    else
    {
        notice["tone"] = "danger";
        notice["lead"] = bindings.Text("launcher.failed");
    }
    // Every failed import keeps the game that was there; an interrupted one leaves it too.
    const bool kept =
        has_game && (key == "import_interrupted" || (notice["tone"] == "danger" && key.starts_with("import_")));
    const std::string table = "launcher.result." + key;
    const auto known = std::find_if(LauncherResults().begin(), LauncherResults().end(),
                                    [&table](const LauncherResult &r) { return table == r.key; });
    if (key == "import_no_space_need")
        notice["text"] = Fill(bindings.Text("launcher.result.import_no_space_need"), {gib(0), gib(1), gib(2)});
    else if (key == "start_no_space")
    {
        // The game did not start on a full storage (the app's GameActivity): the megabytes still to free.
        const std::string mib = !args.empty() && args[0].is_number()
                                    ? std::to_string(std::max(1LL, std::llround(args[0].get<double>())))
                                    : "?";
        notice["text"] = Fill(bindings.Text(StringKey("launcher.result.start_no_space")), {mib});
    }
    else if (key == "textures_lowered")
    {
        // The app stored the level under this one after the game ran out of GPU memory: the setting and its value now.
        static const char *const kLevels[] = {StringKey("settings.texture_quality.v0"),
                                              StringKey("settings.texture_quality.v1"),
                                              StringKey("settings.texture_quality.v2")};
        const int level = !args.empty() && args[0].is_number_integer() ? args[0].get<int>() : -1;
        if (level < 0 || level >= static_cast<int>(std::size(kLevels)))
            bindings.Error("launcher: textures_lowered without a level: " + args.dump());
        else
            notice["text"] = bindings.Text("settings.texture_quality") + ": " + bindings.Text(kLevels[level]);
    }
    else if (known != LauncherResults().end())
    {
        // The reader's detail (the damaged entry, the missing volumes, the clashing names) goes where the text puts
        // {1}, on a line of its own after the rest; it may be empty.
        std::string text = bindings.Text(table);
        const size_t detail = text.find("{1}");
        if (known->detail != (detail != std::string::npos))
            bindings.Error("launcher: result " + key +
                           (known->detail ? " carries a detail but its text has no {1}"
                                          : " carries no detail but its text has {1}"));
        else if (!known->detail && !arg(0).empty())
            bindings.Error("launcher: result " + key + " is not one with a detail, its detail is dropped: " + arg(0));
        if (kept)
        {
            const size_t line = detail == std::string::npos ? std::string::npos : text.rfind('\n', detail);
            text.insert(line == std::string::npos ? text.size() : line, " " + bindings.Text("launcher.kept"));
        }
        notice["text"] = StripWhitespace(Fill(text, {arg(0)}));
        return notice;
    }
    else
    {
        bindings.Error("launcher: unknown result key " + key);
        notice["text"] = key;
    }
    if (kept)
        notice["text"] = notice["text"].get<std::string>() + " " + bindings.Text("launcher.kept");
    return notice;
}

// A date and time («16.11.2026, 14:03») kept on one line: its spaces become no-break spaces.
std::string NoBreak(const std::string &text)
{
    std::string out;
    for (const char c : text)
        out += c == ' ' ? std::string("\xC2\xA0") : std::string(1, c);
    return out;
}

// The version number of a copy's version line («ver. 1.7.3 (26.11.21) x64» → «1.7.3»): the
// first run of digits and dots with a dot in it; the line itself when it has none.
std::string VersionNumber(const std::string &line)
{
    for (size_t at = 0; at < line.size(); ++at)
    {
        if (!std::isdigit(static_cast<unsigned char>(line[at])))
            continue;
        size_t end = at;
        while (end < line.size() && (std::isdigit(static_cast<unsigned char>(line[end])) || line[end] == '.'))
            ++end;
        while (end > at && line[end - 1] == '.')
            --end;
        if (line.substr(at, end - at).find('.') != std::string::npos)
            return line.substr(at, end - at);
        at = end;
    }
    const size_t first = line.find_first_not_of(' '), last = line.find_last_not_of(' ');
    return first == std::string::npos ? std::string() : line.substr(first, last - first + 1);
}

// A copy's name as the player reads it: the game's title with its version number once
// («Корсары: Каждому свое 1.7.3»), trimmed.
std::string RootName(Bindings &bindings, const Json &root)
{
    std::string name = Str(bindings, root, "name");
    const size_t first = name.find_first_not_of(' '), last = name.find_last_not_of(' ');
    name = first == std::string::npos ? std::string() : name.substr(first, last - first + 1);
    if (name.empty())
        name = bindings.Text("launcher.root_unnamed");
    const std::string version = VersionNumber(Str(bindings, root, "version"));
    if (!version.empty() && name.find(version) == std::string::npos)
        name += " " + version;
    return name;
}

// The game's language folders by name (RESOURCE/INI/texts/<name>, lower case).
std::string LanguageName(Bindings &bindings, const std::string &folder)
{
    static const char *const kLanguages[] = {
        StringKey("launcher.language.russian"),   StringKey("launcher.language.english"),
        StringKey("launcher.language.german"),    StringKey("launcher.language.spanish"),
        StringKey("launcher.language.french"),    StringKey("launcher.language.italian"),
        StringKey("launcher.language.polish"),    StringKey("launcher.language.czech"),
        StringKey("launcher.language.ukrainian"), StringKey("launcher.language.portuguese"),
        StringKey("launcher.language.brazilian"), StringKey("launcher.language.turkish"),
        StringKey("launcher.language.chinese"),   StringKey("launcher.language.japanese"),
        StringKey("launcher.language.korean")};
    const std::string key = "launcher.language." + folder;
    if (std::find_if(std::begin(kLanguages), std::end(kLanguages), [&key](const char *k) { return key == k; }) !=
        std::end(kLanguages))
        return bindings.Text(key);
    bindings.Error("launcher: no name for the game language '" + folder + "'");
    return folder;
}

// What is told of a game copy: languages (the game's own first), size, patched, place; one line, or a line each.
std::string RootDetail(Bindings &bindings, const Json &root, const char *between = " · ")
{
    std::vector<std::string> parts;
    std::vector<std::string> languages;
    for (const Json &language : List(bindings, root, "languages"))
        if (language.is_string())
        {
            const bool own = language.get<std::string>() == Str(bindings, root, "defaultLanguage");
            languages.insert(own ? languages.begin() : languages.end(),
                             LanguageName(bindings, language.get<std::string>()));
        }
    if (!languages.empty())
    {
        std::string list;
        for (const std::string &language : languages)
            list += (list.empty() ? "" : ", ") + language;
        parts.push_back(list);
    }
    if (Num(bindings, root, "bytes") > 0)
        parts.push_back(Size(bindings, Num(bindings, root, "bytes")));
    if (!List(bindings, root, "patches").empty())
        parts.push_back(bindings.Text("launcher.root_patched"));
    if (!Str(bindings, root, "place").empty())
        parts.push_back(Fill(bindings.Text("launcher.root_place"), {Str(bindings, root, "place")}));
    std::string text;
    for (const std::string &part : parts)
        text += (text.empty() ? "" : between) + part;
    return text;
}

// The versions the script fixes were made and tested for, when this copy is none of them (no set identifies
// it): «ver. 1.7.3 (26.11.21) x64». Empty for a copy a set identifies, one not read (installers, solid
// archives: unknown, not untested) and for a game the APK has no sets for. Not blocking: the copy can still be chosen
// and played, unpatched.
std::string UntestedVersions(Bindings &bindings, const Json &root)
{
    if (!Flag(bindings, root, "identified") || Obj(bindings, root, "patchSet").is_object())
        return {};
    return Join(List(bindings, root, "testedVersions"), " / ");
}

class LauncherScreen final : public Screen
{
  public:
    const char *Component() const override
    {
        return "s-launcher";
    }
    std::span<const NodeRule> Nodes() const override
    {
        return kNodes;
    }

  private:
    // Sends the activity's command `verb` (Action{node "APP"}).
    auto Sender(Bindings &bindings)
    {
        return [this, &bindings](const char *verb, const std::string &value = {}) {
            bindings.Send(command_, verb, value);
        };
    }

  public:
    Json Build(const Admission &, Bindings &bindings) override
    {
        const Json &state = Obj(bindings, bindings.Shared().app, "launcher");
        const Json &import = Obj(bindings, state, "import");
        const std::string phase = Str(bindings, state, "phase");

        Json view = Json::object();
        view["actions"] = Json::array();
        view["back"] = false;
        view["notices"] = Json::array();
        view["password"] = nullptr;
        view["question"] = nullptr;
        if (phase == "busy" || phase == "browse")
            deleting_.clear();
        if (!state.is_object() || (phase != "setup" && phase != "ready" && phase != "busy" && phase != "browse"))
        {
            bindings.Error("launcher: state without a known phase: " + state.dump());
            view["view"] = "setup";
            view["title"] = bindings.Text("launcher.app_name");
            return view;
        }

        if (phase == "busy" && !List(bindings, import, "choices").empty())
            return Choose(view, import, bindings);

        if (phase == "busy")
            return Busy(view, import, bindings);
        if (phase == "browse")
            return Browse(view, Obj(bindings, state, "browse"), bindings);
        Notices(view, state, bindings);
        if (phase == "ready")
            return Games(view, state, bindings);
        return Setup(view, state, bindings);
    }

  private:
    static bool Offers(Bindings &bindings, const Json &state, const char *what)
    {
        const Json &offers = List(bindings, state, "offers");
        return !state.contains("offers") || std::find(offers.begin(), offers.end(), what) != offers.end();
    }

    void About(Json &view, const Json &state, Bindings &bindings)
    {
        view["about"] = Offers(bindings, state, "about");
        if (!view["about"].get<bool>())
            return;
        view["actions"].push_back(Json{{"id", "about"}, {"icon", "info"}, {"label", bindings.Text("launcher.about")}});
        bindings.On("about", "", [send = Sender(bindings)](const Event &) { send("about"); });
    }

    // An import runs: its stage and progress, its cancel, the password it asks for.
    Json Busy(Json &view, const Json &import, Bindings &bindings)
    {
        const auto send = Sender(bindings);
        view["view"] = "busy";
        view["cancel"] = nullptr;
        view["title"] = bindings.Text("launcher.app_name");
        std::string title, status;
        double percent = -1;
        if (!import.is_object())
            bindings.Error("launcher: busy without an import");
        else
        {
            const std::string stage = Str(bindings, import, "stage");
            const double bytes = Num(bindings, import, "bytes"), total = Num(bindings, import, "total");
            if (Flag(bindings, import, "recovering"))
                title = bindings.Text("launcher.recovering");
            else if (Flag(bindings, import, "cancelling"))
                title = bindings.Text("launcher.cancelling");
            else if (std::find(std::begin(kStages), std::end(kStages), stage) != std::end(kStages))
                title = bindings.Text("launcher.stage." + stage);
            else
            {
                if (!stage.empty())
                    bindings.Error("launcher: unknown import stage " + stage);
                title = bindings.Text("launcher.stage.reading");
            }
            if ((stage == "copying" || stage == "reading" || stage == "installing") && total > 0)
            {
                percent = std::min(100.0, std::floor(bytes * 100 / total));
                status = SizeOf(bindings, bytes, total);
                const std::string left = TimeLeft(bindings, rate_.SecondsLeft(stage, bindings.Now(), bytes, total));
                if (!left.empty())
                    status += " · " + left;
            }
            else if (bytes > 0)
                status = Size(bindings, bytes);
            if (stage == "installing" && Num(bindings, import, "files") > 0)
                status += (status.empty() ? "" : " · ") +
                          Fill(bindings.Text("launcher.files_count"),
                               {std::to_string(static_cast<long long>(Num(bindings, import, "files")))});
            if (stage != "deleting") // a deletion is short and not undone half-way
            {
                view["cancel"] = Json{{"label", bindings.Text("common.cancel")},
                                      {"disabled", !Flag(bindings, import, "canCancel")},
                                      {"busy", bindings.Pending("cancel")}};
                bindings.On("cancel", "", [send](const Event &) { send("cancel"); });
            }
            const Json &password = Obj(bindings, import, "password");
            if (password.is_object())
                view["password"] = Password(password, bindings);
        }
        view["busy"] = Json{{"title", title}, {"status", status}, {"percent", percent}};
        return view;
    }

    // «The app closed with an error: <reason> (<when>)».
    std::string PreviousExit(const Json &exit, Bindings &bindings)
    {
        static const char *const kReasons[] = {
            StringKey("launcher.exit.native_crash"), StringKey("launcher.exit.crash"), StringKey("launcher.exit.anr"),
            StringKey("launcher.exit.low_memory"), StringKey("launcher.exit.resources")};
        const std::string reason = "launcher.exit." + Str(bindings, exit, "reason");
        const bool known = std::find_if(std::begin(kReasons), std::end(kReasons),
                                        [&reason](const char *k) { return reason == k; }) != std::end(kReasons);
        if (!known)
            bindings.Error("launcher: unknown exit reason " + Str(bindings, exit, "reason"));
        return Fill(
            bindings.Text("launcher.exit_previous"),
            {known ? bindings.Text(reason) : Str(bindings, exit, "reason"), NoBreak(Str(bindings, exit, "when"))});
    }

    // What the last run and the last import left to say, and the phone below the game's minimum.
    void Notices(Json &view, const Json &state, Bindings &bindings)
    {
        const auto send = Sender(bindings);
        const bool has_game = Flag(bindings, state, "hasGame");
        const Json result = ResultNotice(bindings, Obj(bindings, state, "result"), has_game);
        if (const std::string problem = Str(bindings, state, "problem");
            problem == "storage_away" || problem == "list_waits")
            view["notices"].push_back(bindings.Notice(ResultNotice(bindings, Json{{"key", problem}}, false)));
        else if (!problem.empty())
            bindings.Error("launcher: unknown storage problem " + problem);
        const Json &exit = Obj(bindings, state, "exit");
        if (exit.is_object())
        {
            // Out of GPU memory: the player can do something about this one, and does it here: one level less of the
            // game's texture quality, while there is a level under the stored one.
            const bool gpu_memory = Str(bindings, exit, "reason") == "gpu_memory";
            const std::string text = gpu_memory ? Fill(bindings.Text(StringKey("launcher.exit_gpu_memory")),
                                                       {NoBreak(Str(bindings, exit, "when"))})
                                                : PreviousExit(exit, bindings);
            Json notice{{"tone", "warn"}, {"text", text}};
            if (gpu_memory && Num(bindings, exit, "textureQuality") > 0)
            {
                notice["action"] =
                    Json{{"id", "textures-lower"}, {"label", bindings.Text(StringKey("launcher.textures_lower"))}};
                bindings.On("textures-lower", "", [send](const Event &) { send("textures-lower"); });
            }
            view["notices"].push_back(bindings.Notice(std::move(notice)));
        }
        if (!result.is_null())
            view["notices"].push_back(bindings.Notice(result));
        if (Flag(bindings, state, "belowMinimum"))
        {
            // The phone misses the game's minimum requirements (the app's MinimumRequirements): said until the player
            // closes it with its ×; play is never blocked.
            view["notices"].push_back(bindings.Notice(Json{{"tone", "warn"},
                                                           {"text", bindings.Text(StringKey("launcher.below_minimum"))},
                                                           {"dismiss", "below-minimum"}}));
            bindings.On("below-minimum", "", [send](const Event &) { send("below-minimum-dismiss"); });
        }
    }

    static std::string FolderProblem(Bindings &bindings, const std::string &problem)
    {
        static const char *const kProblems[] = {StringKey("launcher.problem.missing"),
                                                StringKey("launcher.problem.unreadable"),
                                                StringKey("launcher.problem.not_game")};
        const std::string key = "launcher.problem." + problem;
        if (std::find(std::begin(kProblems), std::end(kProblems), key) != std::end(kProblems))
            return bindings.Text(key);
        bindings.Error("launcher: unknown problem of a game's folder " + problem);
        return problem;
    }

    // The player's games on the front page: a tap chooses the one «Играть» starts, the sign at the row's end takes it
    // off after a question.
    Json Games(Json &view, const Json &state, Bindings &bindings)
    {
        const auto send = Sender(bindings);
        view["view"] = "ready";
        view["title"] = bindings.Text("launcher.app_name");
        // `starting`: the host checks the files before the game starts; «Играть» stays busy until the game is there.
        view["play"] = Json{{"label", bindings.Text("launcher.play")},
                            {"sub", ""},
                            {"disabled", true},
                            {"reason", ""},
                            {"busy", bindings.Pending("play") || Flag(bindings, state, "starting")}};
        Json rows = Json::array();
        const Json *asked = nullptr;
        for (const Json &game : List(bindings, state, "games"))
        {
            const std::string id = Str(bindings, game, "id"), problem = Str(bindings, game, "problem"),
                              why = problem.empty() ? std::string() : FolderProblem(bindings, problem),
                              place = Str(bindings, game, "place");
            std::string meta = why;
            if (problem.empty() && Num(bindings, game, "bytes") > 0)
                meta = Size(bindings, Num(bindings, game, "bytes"));
            if (problem.empty() && !UntestedVersions(bindings, game).empty())
                meta += (meta.empty() ? "" : " · ") + bindings.Text(StringKey("launcher.untested"));
            // The folder's own name stays whole: it tells two copies of a game apart.
            const size_t name = place.find_last_of("/\\");
            const std::string above = name == place.npos ? std::string() : place.substr(0, name);
            const std::string below = place.substr(above.size());
            if (!place.empty())
                meta += (meta.empty() ? "" : " · ") + above;
            const bool selected = Flag(bindings, game, "selected");
            if (selected)
            {
                view["play"]["sub"] = RootName(bindings, game);
                view["play"]["disabled"] = !problem.empty();
                view["play"]["reason"] = why;
            }
            if (id == deleting_)
                asked = &game;
            rows.push_back(Json{{"id", "game-" + id},
                                {"title", RootName(bindings, game)},
                                {"meta", meta},
                                {"metaEnd", below},
                                {"metaTone", problem.empty() ? "" : "danger"},
                                {"selected", selected}});
            bindings.On("game-" + id, "", [this, send, id, &bindings](const Event &event) {
                if (event.verb != "action")
                    return send("select", id);
                deleting_ = id;
                bindings.Rebuild();
            });
        }
        const bool keeps = Flag(bindings, state, "keeps");
        view["games"] = Json{{"rows", std::move(rows)},
                             {"remove", keeps ? "close" : "trash"},
                             {"removeLabel", bindings.Text(keeps ? StringKey("launcher.disconnect")
                                                                 : StringKey("launcher.delete_game"))}};
        if (asked)
            view["question"] = DeleteQuestion(*asked, keeps, bindings);
        else
            deleting_.clear();
        view["files"] = bindings.Text(StringKey("launcher.add_game"));
        bindings.On("play", "", [send](const Event &) { send("play"); });
        bindings.On("files", "", [send](const Event &) { send("add"); });
        About(view, state, bindings);
        return view;
    }

    // The computer's folders, to find a game in: its usual places beside the folders of the one that is open. A tap
    // on a folder opens it, on a game connects it.
    Json Browse(Json &view, const Json &browse, Bindings &bindings)
    {
        const auto send = Sender(bindings);
        view["view"] = "browse";
        view["title"] = bindings.Text("launcher.folder");
        view["back"] = true;
        bindings.On("header-back", "", [send](const Event &) { send("browse-close"); });
        Json places = Json::array(), folders = Json::array();
        for (const Json &place : List(bindings, browse, "places"))
        {
            const std::string id = Str(bindings, place, "id");
            places.push_back(
                Json{{"id", "place-" + id},
                     {"title", Str(bindings, place, "kind") == "home" ? bindings.Text(StringKey("launcher.home_folder"))
                                                                      : Str(bindings, place, "name")},
                     {"selected", Flag(bindings, place, "selected")}});
            bindings.On("place-" + id, "", [send, id](const Event &) { send("place", id); });
        }
        for (const Json &folder : List(bindings, browse, "folders"))
        {
            const std::string id = Str(bindings, folder, "id");
            const Json &game = Obj(bindings, folder, "game");
            folders.push_back(Json{{"id", "folder-" + id},
                                   {"title", Str(bindings, folder, "name")},
                                   {"meta", game.is_object() ? RootName(bindings, game) : std::string()},
                                   {"game", game.is_object()}});
            const char *verb = game.is_object() ? "connect" : "enter";
            bindings.On("folder-" + id, "", [send, verb, id](const Event &) { send(verb, id); });
        }
        const std::string problem = Str(bindings, browse, "problem");
        std::string empty;
        if (!problem.empty())
            empty = FolderProblem(bindings, problem);
        else if (folders.empty() && !Flag(bindings, browse, "loading"))
            empty = bindings.Text(StringKey("launcher.no_folders"));
        view["browse"] =
            Json{{"path", Str(bindings, browse, "path")},
                 {"up", Flag(bindings, browse, "up") ? bindings.Text(StringKey("launcher.folder_up")) : std::string()},
                 {"places", std::move(places)},
                 {"folders", std::move(folders)},
                 {"loading", Flag(bindings, browse, "loading")},
                 {"empty", empty}};
        bindings.On("folder-up", "", [send](const Event &) { send("up"); });
        return view;
    }

    Json Setup(Json &view, const Json &state, Bindings &bindings)
    {
        const auto send = Sender(bindings);
        view["view"] = "setup";
        view["title"] = bindings.Text("launcher.app_name");
        deleting_.clear();
        const bool adding = Flag(bindings, state, "hasGame");
        view["leave"] = adding ? bindings.Text("common.back") : std::string();
        if (adding)
            bindings.On("header-back", "", [send](const Event &) { send("add-close"); });
        const auto offered = [&](const char *what, const char *text) {
            return Offers(bindings, state, what) ? bindings.Text(text) : std::string();
        };
        view["setup"] =
            Json{{"prompt", bindings.Text(adding ? StringKey("launcher.add_game") : StringKey("launcher.need"))},
                 {"folder", bindings.Text("launcher.folder")},
                 {"archive", offered("archive", StringKey("launcher.archive"))},
                 {"archiveMeta", bindings.Text("launcher.archive_meta")},
                 {"help", offered("help", StringKey("launcher.help"))},
                 {"library", offered("library", StringKey("launcher.library"))}};
        bindings.On("folder", "", [send](const Event &) { send("folder"); });
        bindings.On("archive", "", [send](const Event &) { send("archive"); });
        bindings.On("help", "", [&bindings](const Event &) {
            bindings.Read(bindings.Text("launcher.help"), bindings.Text("launcher.help_text"));
        });
        bindings.On("library", "", [send](const Event &) { send("library"); });
        About(view, state, bindings);
        return view;
    }

    // «Удалить игру?»: which one and how large, and that the saves stay (they are not among the game's files).
    // `keeps`: the game's folder stays too, only the list forgets it; where it is tells two copies of a game apart.
    Json DeleteQuestion(const Json &asked, bool keeps, Bindings &bindings)
    {
        const auto close = [this, &bindings](const Event &) {
            deleting_.clear();
            bindings.Rebuild();
        };
        bindings.On("question-cancel", "", close);
        bindings.On("question-confirm", "", [this, &bindings](const Event &) {
            bindings.Send(command_, "delete-game", std::exchange(deleting_, {}));
            bindings.Rebuild();
        });
        bindings.Modal("question", close);
        std::string game = RootName(bindings, asked);
        if (Num(bindings, asked, "bytes") > 0)
            game += " · " + Size(bindings, Num(bindings, asked, "bytes"));
        const std::string place = keeps ? Str(bindings, asked, "place") : std::string();
        return Json{
            {"title",
             bindings.Text(keeps ? StringKey("launcher.disconnect_question") : StringKey("launcher.delete_question"))},
            {"game", game},
            {"text",
             (place.empty() ? place : place + '\n') +
                 bindings.Text(keeps ? StringKey("launcher.disconnect_keeps") : StringKey("launcher.delete_keeps"))},
            {"confirm", bindings.Text(keeps ? StringKey("launcher.disconnect") : StringKey("launcher.delete_game"))}};
    }

    // Several game copies found: a copy that lacks volumes says which and cannot be chosen; one that is not the
    // tested version has a mark, and chosen the panel beside the list says what that means (it can still be
    // installed); «Установить» installs the chosen one.
    Json Choose(Json &view, const Json &import, Bindings &bindings)
    {
        view["view"] = "choose";
        view["title"] = bindings.Text("launcher.title_choose");
        view["back"] = true;
        const Json &choices = List(bindings, import, "choices");
        bool chosen_found = false;
        for (const Json &root : choices)
            chosen_found =
                chosen_found || (Str(bindings, root, "id") == chosen_ && List(bindings, root, "missing").empty());
        if (!chosen_found)
        {
            chosen_.clear();
            for (const Json &root : choices)
                if (chosen_.empty() && List(bindings, root, "missing").empty())
                    chosen_ = Str(bindings, root, "id");
        }
        Json rows = Json::array();
        std::vector<std::string> ids;
        view["choose"] = Json{{"chosen", nullptr}, {"use", bindings.Text("launcher.use")}};
        for (const Json &root : choices)
        {
            const bool ready = List(bindings, root, "missing").empty();
            const std::string id = Str(bindings, root, "id");
            const std::string versions = ready ? UntestedVersions(bindings, root) : std::string();
            Json mark = "";
            if (!versions.empty())
                mark = Json{{"icon", "warning"}, {"iconOnly", true}, {"iconTone", "brass"}};
            rows.push_back(Json{
                {"cells", Json::array({Json{{"text", RootName(bindings, root)}, {"sub", RootDetail(bindings, root)}},
                                       std::move(mark)})},
                {"selected", id == chosen_},
                {"disabled", !ready},
                {"reason",
                 ready ? std::string()
                       : Fill(bindings.Text("launcher.root_missing"), {Join(List(bindings, root, "missing"), ", ")})}});
            if (id == chosen_)
                view["choose"]["chosen"] =
                    Json{{"title", RootName(bindings, root)},
                         {"meta", RootDetail(bindings, root, "\n")},
                         {"untested", versions.empty() ? std::string()
                                                       : Fill(bindings.Text("launcher.root_untested"), {versions})}};
            ids.push_back(id);
        }
        view["choose"]["columns"] =
            Json::array({Json{{"label", ""}, {"w", "1"}}, Json{{"label", ""}, {"w", "32px"}, {"align", "right"}}});
        view["choose"]["rows"] = std::move(rows);
        bindings.On("roots", "row", [this, &bindings, ids](const Event &event) {
            size_t index = 0;
            if (!EventNumber(bindings, event, index))
                return;
            if (index < ids.size())
            {
                chosen_ = ids[index];
                bindings.Rebuild();
            }
        });
        bindings.Ignore("roots", "select");
        bindings.On("install", "", [this, &bindings](const Event &) {
            if (!chosen_.empty())
                bindings.Send(command_, "choose", chosen_);
        });
        bindings.On("header-back", "", [this, &bindings](const Event &) { bindings.Send(command_, "cancel"); });
        return view;
    }

    // An encrypted archive: the password field opens the system keyboard (masked); the
    // accepted text is the answer (Action{node "PASSWORD", verb "edit"}). «Открыть» opens it too.
    Json Password(const Json &password, Bindings &bindings)
    {
        const auto edit = [this, &bindings](const Event &) {
            bindings.EditText({"password-field", "press", ""}, password_, bindings.Text("launcher.password"), false,
                              true);
        };
        bindings.On("password-field", "", edit);
        bindings.On("password-confirm", "", edit);
        bindings.On("password-cancel", "",
                    [this, &bindings](const Event &) { bindings.Send(command_, "password-cancel"); });
        bindings.Modal("password", nullptr); // asked in the middle of a running import: answered by its buttons
        return Json{{"title", bindings.Text(Flag(bindings, password, "retry") ? "launcher.password_wrong"
                                                                              : "launcher.password_title")},
                    {"subtitle", Str(bindings, password, "for")},
                    {"label", bindings.Text("launcher.password")},
                    {"confirm", bindings.Text("launcher.open")}};
    }

    Widget command_ = AppCommand();
    Widget password_ = [] {
        Widget widget;
        widget.node = "PASSWORD";
        widget.type = "edit";
        return widget;
    }();
    std::string chosen_;
    std::string deleting_; // the game whose removal is asked about
    Rate rate_;
};

// --- download library ------------------------------------------------------------------

const char *const kSetStates[] = {
    StringKey("downloads.state.copying"),     StringKey("downloads.state.inspecting"),
    StringKey("downloads.state.metadata"),    StringKey("downloads.state.awaiting-selection"),
    StringKey("downloads.state.downloading"), StringKey("downloads.state.pausing"),
    StringKey("downloads.state.paused"),      StringKey("downloads.state.complete"),
    StringKey("downloads.state.interrupted"), StringKey("downloads.state.error"),
    StringKey("downloads.state.checking"),
};
// Kinds of the metadata's candidates (file names only, never a verified game).
const char *const kCandidateKinds[] = {StringKey("downloads.kind.loose-game-candidate"),
                                       StringKey("downloads.kind.installer-candidate"),
                                       StringKey("downloads.kind.archive-candidate")};

// A failure of the download library in the player's words, by the kind the host names
// (DownloadProblem in the app); the host's message only goes to the log. A kind without
// words of ours is an error and reads as the general failure.
std::string Problem(Bindings &bindings, const std::string &kind)
{
    static const char *const kProblems[] = {
        StringKey("downloads.problem.storage-full"),    StringKey("downloads.problem.storage"),
        StringKey("downloads.problem.transfer"),        StringKey("downloads.problem.metadata"),
        StringKey("downloads.problem.magnet-prefix"),   StringKey("downloads.problem.magnet-damaged"),
        StringKey("downloads.problem.open-failed"),     StringKey("downloads.problem.too-large"),
        StringKey("downloads.problem.files-missing"),   StringKey("downloads.problem.refresh-first"),
        StringKey("downloads.problem.import-running"),  StringKey("downloads.problem.pause-first"),
        StringKey("downloads.problem.exit-game-first"), StringKey("downloads.problem.failed")};
    const std::string key = "downloads.problem." + kind;
    if (std::find_if(std::begin(kProblems), std::end(kProblems), [&key](const char *k) { return key == k; }) !=
        std::end(kProblems))
        return bindings.Text(key);
    bindings.Error("downloads: unknown problem kind '" + kind + "'");
    return bindings.Text("downloads.problem.failed");
}

// Verbs the host offers for a set: label key, and the icon when the verb is a bare glyph.
struct Verb
{
    const char *verb;
    const char *label;
    const char *icon; // inline as a glyph; null: a button
    const char *variant;
};
const Verb kVerbs[] = {
    {"import", StringKey("downloads.import"), nullptr, "primary"},
    {"choose", StringKey("downloads.choose"), nullptr, "secondary"},
    {"pause", StringKey("downloads.pause"), "pause", nullptr},
    {"resume", StringKey("downloads.resume"), "play", nullptr},
    {"details", StringKey("downloads.details"), nullptr, "secondary"},
    {"delete", StringKey("downloads.delete"), nullptr, "danger"},
};

const Verb *FindVerb(const std::string &verb)
{
    for (const Verb &known : kVerbs)
        if (verb == known.verb)
            return &known;
    return nullptr;
}

class DownloadsScreen final : public Screen
{
  public:
    const char *Component() const override
    {
        return "s-downloads";
    }
    std::span<const NodeRule> Nodes() const override
    {
        return kNodes;
    }

    Json Build(const Admission &, Bindings &bindings) override
    {
        const Json &state = Obj(bindings, bindings.Shared().app, "downloads");
        const Json &sets = List(bindings, state, "sets");
        magnet_.value = Str(bindings, state, "magnetDraft");
        Json view = Json::object();
        view["title"] = bindings.Text("downloads.title");
        // Until the host has read the library once there is nothing to say, not even that it is empty.
        const bool loaded = Flag(bindings, state, "loaded");
        view["empty"] = loaded && sets.empty();
        view["emptyText"] = bindings.Text("downloads.empty");
        // A failure with no set to show it on (adding one, the library itself).
        const std::string error = Str(bindings, state, "error");
        view["error"] = error.empty() ? std::string() : Problem(bindings, Str(bindings, state, "errorKind"));
        bindings.Shown("danger", error);
        view["actions"] =
            sets.empty()
                ? Json::array()
                : Json::array({Json{{"id", "add"}, {"icon", "plus"}, {"label", bindings.Text("downloads.add")}}});
        if (!loaded && !sets.empty())
            bindings.Error("downloads: sets before the library was read");
        view["sources"] = Sources(bindings);
        view["sheet"] = nullptr;
        view["dialog"] = nullptr;
        bindings.On("add", "", [this, &bindings](const Event &) {
            adding_ = true;
            bindings.Rebuild();
        });
        bindings.On("header-back", "", [this, &bindings](const Event &) { bindings.Send(command_, "back"); });

        Json rows = Json::array();
        bool menu_found = false;
        for (const Json &set : sets)
        {
            const std::string id = Str(bindings, set, "id");
            rows.push_back(Row(set, bindings));
            if (id == menu_)
            {
                menu_found = true;
                view["sheet"] = Menu(set, bindings);
            }
        }
        if (!menu_found)
            menu_.clear();
        view["sets"] = rows;
        // Questions of the host (candidate choice, details, error)
        // come first; the add sheet and the magnet field are this screen's own.
        const Json &dialog = Obj(bindings, state, "dialog");
        if (dialog.is_object())
            view["dialog"] = Dialog(dialog, bindings);
        else if (magnet_open_)
            view["dialog"] = Magnet(bindings);
        else if (adding_ && !sets.empty())
            view["dialog"] = Json{{"kind", "sources"},
                                  {"title", bindings.Text("downloads.add")},
                                  {"cancel", bindings.Text("common.cancel")}};
        if (view.contains("dialog") && !view["dialog"].is_null())
            bindings.Modal("dialog", [this, &bindings](const Event &) { CloseDialog(bindings); });
        bindings.On("dialog-cancel", "", [this, &bindings](const Event &) { CloseDialog(bindings); });
        bindings.On("dialog-close", "", [this, &bindings](const Event &) { CloseDialog(bindings); });
        return view;
    }

  private:
    void CloseDialog(Bindings &bindings)
    {
        const Json &dialog = Obj(bindings, Obj(bindings, bindings.Shared().app, "downloads"), "dialog");
        if (dialog.is_object())
            bindings.Send(command_, "dialog-close");
        magnet_open_ = adding_ = false;
        bindings.Rebuild();
    }

    // .torrent, magnet, archive: the empty list and the add sheet.
    Json Sources(Bindings &bindings)
    {
        Json rows = Json::array({Json{{"id", "source-torrent"},
                                      {"icon", "download"},
                                      {"title", bindings.Text("downloads.torrent")},
                                      {"meta", ""}},
                                 Json{{"id", "source-magnet"},
                                      {"icon", "magnet"},
                                      {"title", bindings.Text("downloads.magnet")},
                                      {"meta", ""}},
                                 Json{{"id", "source-archive"},
                                      {"icon", "archive"},
                                      {"title", bindings.Text("downloads.archive")},
                                      {"meta", bindings.Text("downloads.archive_meta")}}});
        bindings.On("source-torrent", "", [this, &bindings](const Event &) {
            adding_ = false;
            bindings.Send(command_, "add-torrent");
        });
        bindings.On("source-archive", "", [this, &bindings](const Event &) {
            adding_ = false;
            bindings.Send(command_, "add-archive");
        });
        bindings.On("source-magnet", "", [this, &bindings](const Event &) {
            adding_ = false;
            magnet_open_ = true;
            bindings.Rebuild();
        });
        return rows;
    }

    Json Row(const Json &set, Bindings &bindings)
    {
        const std::string id = Str(bindings, set, "id"), state = Str(bindings, set, "state"),
                          kind = Str(bindings, set, "kind");
        const double done = Num(bindings, set, "downloaded"), wanted = Num(bindings, set, "wanted"),
                     rate = Num(bindings, set, "rate");
        const std::string key = "downloads.state." + state;
        const bool known = std::find_if(std::begin(kSetStates), std::end(kSetStates),
                                        [&key](const char *k) { return key == k; }) != std::end(kSetStates);
        if (!known)
            bindings.Error("downloads: unknown set state " + state);
        std::string meta = known ? bindings.Text(key) : state;
        const std::string error = Str(bindings, set, "error");
        const std::string discovered = Str(bindings, set, "discovered");
        if (!discovered.empty() && discovered != "undecided")
        {
            const std::string found = "downloads.discovered." + discovered;
            if (std::find_if(std::begin(kDiscovered), std::end(kDiscovered),
                             [&found](const char *k) { return found == k; }) != std::end(kDiscovered))
                meta += " · " + bindings.Text(found);
            else
                bindings.Error("downloads: unknown discovery result " + discovered);
        }
        // The phone has no network: that is the reason nothing moves, not the peers.
        const bool offline = Flag(bindings, set, "offline") && (state == "metadata" || state == "downloading");
        const bool stalled = Flag(bindings, set, "stalled") && !offline;
        const double checked = std::clamp(Num(bindings, set, "checked"), 0.0, 1.0);
        if (offline)
            meta += " · " + bindings.Text("downloads.offline");
        else if (state == "downloading")
        {
            if (wanted > 0)
                meta += " · " + SizeOf(bindings, done, wanted);
            if (rate >= kMinRate && !stalled)
            {
                meta += " · " + Speed(bindings, rate);
                const std::string left = TimeLeft(bindings, wanted > done ? (wanted - done) / rate : 0.0);
                if (!left.empty())
                    meta += " · " + left;
            }
        }
        else if (state == "paused" && wanted > 0 && done < wanted)
            meta += " · " + SizeOf(bindings, done, wanted);
        else if (wanted > 0 || done > 0)
            meta += " · " + Size(bindings, wanted > 0 ? wanted : done);
        // Nothing moves: say why (no peers, or peers without data). An error is said in our words by its kind. The raw
        // texts (the latest network problem, the error's message) go to the log below, not on the row.
        if (stalled)
            meta += " · " + bindings.Text(Num(bindings, set, "peers") > 0 ? "downloads.stalled_no_data"
                                                                          : "downloads.stalled_no_peers");
        // An error replaces the state («Ошибка») and leads; the set's size follows as a fact of its own.
        if (!error.empty())
            meta = Problem(bindings, Str(bindings, set, "errorKind")) +
                   (wanted > 0 || done > 0 ? " · " + Size(bindings, wanted > 0 ? wanted : done) : std::string());
        // The set's problems, without the progress that changes every build.
        if (stalled)
            bindings.Shown("warn", Str(bindings, set, "name") + ": " +
                                       bindings.Text(Num(bindings, set, "peers") > 0 ? "downloads.stalled_no_data"
                                                                                     : "downloads.stalled_no_peers") +
                                       (Str(bindings, set, "networkError").empty()
                                            ? std::string()
                                            : ": " + Str(bindings, set, "networkError")));
        if (!error.empty())
            bindings.Shown("danger", Str(bindings, set, "name") + ": " + error);
        Json row =
            Json{{"id", id},
                 {"icon", state == "complete" ? "check"
                          : kind == "magnet"  ? "magnet"
                          : kind == "archive" ? "archive"
                                              : "download"},
                 {"title", Str(bindings, set, "name")},
                 {"meta", meta},
                 {"metaTone",
                  error.empty() && !stalled && !offline && state != "error" && state != "interrupted" ? "" : "danger"},
                 {"progress", state == "checking" ? std::max(1.0, std::floor(checked * 100))
                              : (state == "downloading" || state == "paused") && wanted > 0
                                  ? std::max(1.0, std::floor(done * 100 / wanted))
                                  : 0.0},
                 {"menu", !List(bindings, set, "menu").empty()},
                 {"busy", Flag(bindings, set, "busy") || bindings.Pending("set-" + id)},
                 {"action", ""},
                 {"actionLabel", ""},
                 {"button", nullptr}};
        const std::string main = Str(bindings, set, "main");
        const Verb *verb = main.empty() ? nullptr : FindVerb(main);
        if (!main.empty() && !verb)
            bindings.Error("downloads: unknown set verb " + main);
        if (verb && verb->icon)
        {
            row["action"] = verb->icon;
            row["actionLabel"] = bindings.Text(verb->label);
        }
        else if (verb)
        {
            // One set to install is the screen's deed; of several none is, and each is a word.
            const Json &sets = List(bindings, Obj(bindings, bindings.Shared().app, "downloads"), "sets");
            const bool alone = std::count_if(sets.begin(), sets.end(), [&bindings, &main](const Json &other) {
                                   return Str(bindings, other, "main") == main;
                               }) == 1;
            row["button"] = Json{{"id", "btn-" + id},
                                 {"label", bindings.Text(verb->label)},
                                 {"variant", alone ? verb->variant : "secondary"}};
            bindings.On("btn-" + id, "",
                        [this, &bindings, main, id](const Event &) { bindings.Send(command_, main, id); });
        }
        // The row reports its glyph as "action", its «⋯» as "menu"; the rest of it only shows the set (inert).
        bindings.On("set-" + id, "menu", [this, &bindings, id](const Event &) {
            menu_ = id;
            bindings.Rebuild();
        });
        if (!main.empty())
            bindings.On("set-" + id, "action",
                        [this, &bindings, main, id](const Event &) { bindings.Send(command_, main, id); });
        return row;
    }

    // «⋯» of a set: its rare actions; delete is confirmed by holding.
    Json Menu(const Json &set, Bindings &bindings)
    {
        const std::string id = Str(bindings, set, "id");
        Json actions = Json::array();
        for (const Json &item : List(bindings, set, "menu"))
        {
            const std::string verb = item.is_string() ? item.get<std::string>() : std::string();
            const Verb *known = FindVerb(verb);
            if (!known)
            {
                bindings.Error("downloads: unknown menu verb " + verb);
                continue;
            }
            const std::string element = "menu-" + verb;
            actions.push_back(Json{{"id", element},
                                   {"label", bindings.Text(known->label)},
                                   {"variant", known->variant ? known->variant : "secondary"},
                                   {"hold", verb == "delete"}});
            // Delete is held (the button's ring): its press reports only when the ring closed.
            bindings.On(element, "", [this, &bindings, verb, id](const Event &) {
                menu_.clear();
                bindings.Send(command_, verb, id);
            });
        }
        const auto close = [this, &bindings](const Event &) {
            menu_.clear();
            bindings.Rebuild();
        };
        bindings.Modal("sheet", close);
        bindings.On("sheet-close", "", close);
        return Json{{"title", Str(bindings, set, "name")}, {"actions", actions}};
    }

    Json Magnet(Bindings &bindings)
    {
        bindings.On("magnet-field", "", [this, &bindings](const Event &event) {
            bindings.EditText(event, magnet_, bindings.Text("downloads.magnet_label"), false);
        });
        bindings.On("dialog-confirm", "", [this, &bindings](const Event &event) {
            if (magnet_.value.empty())
            {
                bindings.EditText({"magnet-field", "press", ""}, magnet_, bindings.Text("downloads.magnet_label"),
                                  false);
                return;
            }
            magnet_open_ = false;
            bindings.Send(command_, "magnet");
            (void)event;
        });
        return Json{{"kind", "magnet"},
                    {"title", bindings.Text("downloads.magnet")},
                    {"label", bindings.Text("downloads.magnet_label")},
                    {"value", magnet_.value},
                    {"placeholder", "magnet:?xt=urn:btih:…"},
                    {"confirm", bindings.Text("downloads.add_confirm")},
                    {"cancel", bindings.Text("common.cancel")}};
    }

    Json Dialog(const Json &dialog, Bindings &bindings)
    {
        const std::string kind = Str(bindings, dialog, "kind"), id = Str(bindings, dialog, "id");
        if (kind == "candidates")
        {
            // One candidate of the metadata (with its volume hints), or every file: never combined.
            Json rows = Json::array();
            const Json &candidates = List(bindings, dialog, "candidates");
            const auto offer = [&](const std::string &element, const char *icon, const std::string &title,
                                   const Json &choice, int number) {
                rows.push_back(
                    Json{{"id", element},
                         {"icon", icon},
                         {"title", title},
                         {"meta", Fill(bindings.Text("downloads.details_total"),
                                       {std::to_string(static_cast<long long>(Num(bindings, choice, "files"))),
                                        Size(bindings, Num(bindings, choice, "bytes"))})}});
                bindings.On(element, "", [this, &bindings, id, number](const Event &) {
                    bindings.Send(command_, "download", id + ":" + std::to_string(number));
                });
            };
            for (size_t i = 0; i < candidates.size(); ++i)
            {
                const std::string key = "downloads.kind." + Str(bindings, candidates[i], "kind");
                const bool known =
                    std::find_if(std::begin(kCandidateKinds), std::end(kCandidateKinds),
                                 [&key](const char *k) { return key == k; }) != std::end(kCandidateKinds);
                if (!known)
                    bindings.Error("downloads: unknown candidate kind " + Str(bindings, candidates[i], "kind"));
                offer("candidate-" + std::to_string(i),
                      Str(bindings, candidates[i], "kind") == "loose-game-candidate" ? "load" : "archive",
                      Str(bindings, candidates[i], "label") + (known ? " · " + bindings.Text(key) : std::string()),
                      candidates[i], static_cast<int>(i));
            }
            offer("candidate-all", "download", bindings.Text("downloads.all_files"), Obj(bindings, dialog, "all"), -1);
            return Json{{"kind", "pick"},
                        {"title", bindings.Text("downloads.files_title")},
                        {"rows", rows},
                        {"cancel", bindings.Text("common.cancel")}};
        }
        if (kind == "details" || kind == "error")
        {
            std::string text;
            if (kind == "details")
            {
                for (const Json &path : List(bindings, dialog, "files"))
                    if (path.is_string())
                        text += path.get<std::string>() + "\n";
                text += Fill(bindings.Text("downloads.details_total"),
                             {std::to_string(static_cast<long long>(Num(bindings, dialog, "count"))),
                              Size(bindings, Num(bindings, dialog, "bytes"))});
            }
            else
            {
                text = Problem(bindings, Str(bindings, dialog, "errorKind"));
                bindings.Shown("danger", bindings.Text("downloads.error") + ": " + Str(bindings, dialog, "text"));
            }
            return Json{
                {"kind", "info"},
                {"title", kind == "details" ? Str(bindings, dialog, "title") : bindings.Text("downloads.error")},
                {"text", text},
                {"actions",
                 Json::array({Json{
                     {"id", "dialog-close"}, {"label", bindings.Text("common.close")}, {"variant", "primary"}}})}};
        }
        bindings.Error("downloads: unknown dialog " + kind);
        return nullptr;
    }

    Widget command_ = AppCommand();
    Widget magnet_ = [] {
        Widget widget;
        widget.node = "MAGNET";
        widget.type = "edit";
        return widget;
    }();
    std::string menu_;
    bool adding_ = false, magnet_open_ = false;
};

// --- about and licences ------------------------------------------------------------------

// A bundled notice file as the about screen lists it: the component's name as people know
// it, its licence, or what the file is when it is not the licence itself (kind, shown from
// about.notice_kind.*). Files are named <component>[-<licence>][-<kind>] with build prefixes
// (ui-, archive-, font-) and versions («archive-boost_1_90_0.txt» → «Boost 1.90.0»).
struct NoticeName
{
    std::string name, licence, kind;
};

NoticeName ParseNotice(std::string file)
{
    const auto ends = [&file](const std::string &tail) {
        return file.size() > tail.size() && file.compare(file.size() - tail.size(), std::string::npos, tail) == 0;
    };
    NoticeName notice;
    for (const char *prefix : {"ui-", "archive-", "font-"})
        if (file.rfind(prefix, 0) == 0)
            file = file.substr(std::char_traits<char>::length(prefix));
    for (const char *suffix : {".txt", ".rst", ".h", ".c"})
        if (ends(suffix))
            file.resize(file.size() - std::char_traits<char>::length(suffix));
    // Files beside a component's licence: what they are.
    static const std::pair<const char *, const char *> kKinds[] = {
        {"-NOTICE", "notice"},         {"-SOURCE", "source"},
        {"-PROVENANCE", "provenance"}, {"-ThirdPartyNotices", "third_party"},
        {"-configure", "build"},       {"-storm-patch", "patch"}};
    for (const auto &[tail, kind] : kKinds)
        if (ends(tail))
        {
            file.resize(file.size() - std::char_traits<char>::length(tail));
            notice.kind = kind;
            break;
        }
    static const std::pair<const char *, const char *> kLicenceFiles[] = {{"-LICENSE-APACHE", "Apache-2.0"},
                                                                          {"-LICENSE-MIT", "MIT"},
                                                                          {"-LICENSE", ""},
                                                                          {"-license", ""},
                                                                          {"-GPLv3", "GPL-3.0"}};
    static const char *const kLicences[] = {"BSD-2-Clause", "BSD-3-Clause", "Apache-2.0", "BSL-1.0", "LGPL-2.1",
                                            "GPL-3.0",      "CC0-1.0",      "MIT",        "FTL",     "OFL"};
    bool licenced = false;
    for (const auto &[tail, licence] : kLicenceFiles)
        if (!licenced && ends(tail))
        {
            file.resize(file.size() - std::char_traits<char>::length(tail));
            notice.licence = licence;
            licenced = true;
        }
    for (const char *licence : kLicences)
    {
        const std::string tail = std::string("-") + licence, head = std::string(licence) + "-";
        if (licenced)
            break;
        if (ends(tail))
            file.resize(file.size() - tail.size());
        else if (file.size() > head.size() && file.compare(0, head.size(), head) == 0)
            file = file.substr(head.size());
        else
            continue;
        notice.licence = licence;
        licenced = true;
    }
    // A version at the end: «boost_1_90_0», «bzip2-1.0.8».
    std::string version;
    size_t first = file.size();
    while (first > 0 && (std::isdigit(static_cast<unsigned char>(file[first - 1])) || file[first - 1] == '.' ||
                         file[first - 1] == '_'))
        --first;
    const size_t digits = first < file.size() && file[first] == '_' ? first + 1 : first;
    if (digits < file.size() && std::isdigit(static_cast<unsigned char>(file[digits])) && first > 0 &&
        (digits > first || file[first - 1] == '-'))
    {
        version = file.substr(digits);
        std::replace(version.begin(), version.end(), '_', '.');
        file.resize(digits > first ? first : first - 1);
    }
    // Names as the projects write them, and licences the file name does not carry.
    static const std::tuple<const char *, const char *, const char *> kNames[] = {
        {"storm", "Storm Engine", ""},
        {"GreatVibes", "Great Vibes", ""},
        {"BonaNova", "Bona Nova", ""},
        {"nlohmann-json", "nlohmann/json", ""},
        {"threejs", "three.js", ""},
        {"FidelityFX-FSR", "AMD FidelityFX FSR", ""},
        {"NDK-toolchain", "Android NDK", ""},
        {"MJP-Shadows", "MJP Shadows", ""},
        {"boost", "Boost", "BSL-1.0"},
        {"xz", "XZ Utils", "0BSD"},
        {"zlib", "zlib", "zlib"},
        {"libarchive", "libarchive", "BSD-2-Clause"},
        {"innoextract", "innoextract", "zlib"},
        {"bzip2", "bzip2", "bzip2"},
        {"miniaudio", "miniaudio", "MIT-0"},
        {"stb_vorbis", "stb_vorbis", "MIT"},
        {"SDL", "SDL", "zlib"},
        {"fmt", "fmt", "MIT"},
        {"spdlog", "spdlog", "MIT"},
    };
    notice.name = file;
    for (const auto &[stem, name, licence] : kNames)
        if (file == stem)
        {
            notice.name = name;
            if (notice.licence.empty() && notice.kind.empty())
                notice.licence = licence;
        }
    if (!version.empty())
        notice.name += " " + version;
    return notice;
}

// The row's name: our own notices are named in the player's language.
std::string NoticeTitle(const Bindings &bindings, const NoticeName &notice)
{
    return notice.name == "script-patches" ? bindings.Text("about.notice_script_patches") : notice.name;
}

// The row's value: the licence, or what the file is.
std::string NoticeValue(const Bindings &bindings, const NoticeName &notice)
{
    if (!notice.kind.empty())
    {
        static const char *const kKindKeys[] = {
            StringKey("about.notice_kind.notice"),     StringKey("about.notice_kind.source"),
            StringKey("about.notice_kind.provenance"), StringKey("about.notice_kind.third_party"),
            StringKey("about.notice_kind.build"),      StringKey("about.notice_kind.patch")};
        const std::string key = "about.notice_kind." + notice.kind;
        for (const char *known : kKindKeys)
            if (key == known)
                return bindings.Text(key);
    }
    return notice.licence;
}

class AboutScreen final : public Screen
{
  public:
    const char *Component() const override
    {
        return "s-about";
    }
    std::span<const NodeRule> Nodes() const override
    {
        return kNodes;
    }

    Json Build(const Admission &, Bindings &bindings) override
    {
        const Json &state = Obj(bindings, bindings.Shared().app, "about");
        const Json &app = Obj(bindings, state, "app");
        const Json &open = Obj(bindings, state, "open");
        const Json &saves = state.is_object() && state.contains("saves") ? state["saves"] : Json();
        Json view = Json::object();
        const bool choosing = state.is_object() && state.contains("sources");
        bindings.On("header-back", "", [this, &bindings, open, choosing, picking = saves.is_array()](const Event &) {
            bindings.Send(command_, open.is_object() ? "license-close"
                                    : picking        ? "save-close"
                                    : choosing       ? "source-close"
                                                     : "back");
        });
        // «Восстановить сохранение» runs on in the host: its question or result shows over whatever part of the
        // screen is open when it arrives.
        const Json &restore = Obj(bindings, state, "restore");
        view["dialog"] = RestoreDialog(restore, bindings);
        const Json &played = Obj(bindings, state, "game");
        const std::string game = played.is_object() ? RootName(bindings, played) : std::string();
        // Where saves of other places come from: they are copied into this game's.
        const auto place = [&bindings](const Json &source) {
            return bindings.Text(Flag(bindings, source, "former") ? StringKey("about.former_saves")
                                                                  : StringKey("about.other_saves"));
        };
        if (saves.is_array())
        {
            const Json &source = Obj(bindings, state, "source");
            const bool copying = source.is_object();
            const auto pick = [this, &bindings, copying](const std::string &key = {}) {
                bindings.Send(command_,
                              key.empty() ? (copying ? "source-all" : "share-all-saves")
                                          : (copying ? "source-save" : "share-save"),
                              key);
            };
            // «Отправить сохранение»: the player's saves, newest first; the host zips the picked
            // one and offers it to the share sheet (app SaveExport), or copies it from another place to
            // this game's (app SaveRestore). «Все сохранения» heads the list
            // when there is more than one: every save in one archive of the same format (a new phone).
            Json rows = Json::array();
            if (saves.size() > 1)
            {
                rows.push_back(Json{{"id", "save-all"},
                                    {"title", bindings.Text("about.share_all_saves")},
                                    {"meta", Fill(bindings.Text("about.saves_count"), {std::to_string(saves.size())})},
                                    {"icon", "archive"}});
                bindings.On("save-all", "", [pick](const Event &) { pick(); });
            }
            for (const Json &save : saves)
            {
                const std::string id = "save-" + std::to_string(rows.size()), key = Str(bindings, save, "key");
                rows.push_back(Json{{"id", id},
                                    {"title", Str(bindings, save, "name")},
                                    {"meta", Str(bindings, save, "date")},
                                    {"icon", "save"}});
                bindings.On(id, "", [pick, key](const Event &) { pick(key); });
            }
            view["title"] = copying ? place(source) : bindings.Text(StringKey("about.share_save"));
            view["license"] = nullptr;
            view["saves"] = Json{{"hint", copying ? Fill(bindings.Text("about.copy_saves_hint"), {game})
                                                  : bindings.Text("about.share_save_hint")},
                                 {"empty", bindings.Text("about.saves_empty")},
                                 {"rows", rows}};
            return view;
        }
        if (choosing)
        {
            Json rows = Json::array({Json{{"id", "restore-file"},
                                          {"title", bindings.Text("about.restore_file")},
                                          {"meta", ""},
                                          {"icon", "load"}}});
            bindings.On("restore-file", "",
                        [this, &bindings](const Event &) { bindings.Send(command_, "restore-file"); });
            for (const Json &source : List(bindings, state, "sources"))
            {
                const std::string number = std::to_string(rows.size() - 1), id = "source-" + number,
                                  name = Str(bindings, source, "name"),
                                  count = std::to_string(static_cast<long long>(Num(bindings, source, "saves")));
                rows.push_back(Json{
                    {"id", id},
                    {"title", place(source)},
                    {"meta", (name.empty() ? "" : name + " · ") + Fill(bindings.Text("about.saves_count"), {count})},
                    {"icon", "save"}});
                bindings.On(id, "",
                            [this, &bindings, number](const Event &) { bindings.Send(command_, "source", number); });
            }
            view["title"] = bindings.Text("about.restore_save");
            view["license"] = nullptr;
            view["saves"] =
                Json{{"hint", Fill(bindings.Text("about.copy_saves_hint"), {game})}, {"empty", ""}, {"rows", rows}};
            return view;
        }
        if (open.is_object())
        {
            // One notice, verbatim, on parchment; paragraphs as the file has them.
            const NoticeName notice = ParseNotice(Str(bindings, open, "file"));
            Json paragraphs = Json::array();
            if (Flag(bindings, open, "truncated"))
                paragraphs.push_back(bindings.Text("about.license_tail"));
            const std::string text = Str(bindings, open, "text");
            size_t start = 0;
            while (start < text.size())
            {
                size_t end = text.find("\n\n", start);
                if (end == std::string::npos)
                    end = text.size();
                std::string paragraph = text.substr(start, end - start);
                if (paragraph.find_first_not_of(" \t\r\n") != std::string::npos)
                    paragraphs.push_back(paragraph);
                start = end + 2;
            }
            view["title"] = bindings.Text("about.license");
            view["license"] = Json{{"name", NoticeTitle(bindings, notice)},
                                   {"kind", NoticeValue(bindings, notice)},
                                   {"paragraphs", paragraphs}};
            view["saves"] = nullptr;
            return view;
        }
        const auto short_commit = [](const std::string &commit) { return commit.substr(0, 7); };
        const auto short_url = [](std::string url) {
            if (url.rfind("https://", 0) == 0)
                url = url.substr(8);
            const size_t tree = url.find("/tree/");
            return tree == std::string::npos ? url : url.substr(0, tree);
        };
        view["title"] = bindings.Text("about.title");
        view["license"] = nullptr;
        view["name"] = bindings.Text("launcher.app_name");
        view["version"] =
            Fill(bindings.Text("about.version"),
                 {Str(bindings, app, "version"), std::to_string(static_cast<long long>(Num(bindings, app, "code")))});
        view["purpose"] = bindings.Text("about.purpose");
        view["facts"] = Json::array(
            {Json{{"k", bindings.Text("about.engine")}, {"v", "Storm Engine, GPL-3.0"}},
             Json{{"k", bindings.Text("about.commit")}, {"v", short_commit(Str(bindings, app, "commit"))}}});
        // The graphics API the game's last device ran and why (moved from the settings screen; absent before the game
        // started once).
        if (app.contains("renderBackend") && app["renderBackend"].is_string())
            view["facts"].push_back(
                Json{{"k", bindings.Text("about.render_backend")}, {"v", Str(bindings, app, "renderBackend")}});
        Json sources = Json::array();
        // One repository holds the application and the engine: one address, at the commit of this build.
        if (const std::string url = Str(bindings, app, "source"); url.rfind("https://", 0) != 0)
            bindings.Error("about: no source address");
        else
        {
            sources.push_back(
                Json{{"id", "source"}, {"title", bindings.Text("about.source")}, {"meta", short_url(url)}});
            bindings.On("source", "",
                        [this, &bindings, url](const Event &) { bindings.Send(command_, "open-url", url); });
        }
        view["sources"] = sources;
        // «Подробная диагностика»: the diagnostics that cost a frame something or repeat per texture (engine
        // storm/render/log.hpp), off by default. The host stores it; the game reads it when it comes to the foreground.
        // Drawn as tapped until the host's state says the same.
        const bool stored = Flag(bindings, app, "detailedDiagnostics");
        if (detailed_ == stored)
            detailed_.reset();
        view["detailed"] = Json{{"id", "diagnostics-detailed"},
                                {"label", bindings.Text("about.detailed_diagnostics")},
                                {"hint", bindings.Text("about.detailed_diagnostics_hint")},
                                {"on", detailed_.value_or(stored)}};
        bindings.On("diagnostics-detailed", "change", [this, &bindings](const Event &event) {
            detailed_ = event.value == "1";
            bindings.Send(command_, "diagnostics-detailed", *detailed_ ? "1" : "0");
            bindings.Rebuild();
        });
        // Diagnostics for a device without adb: the host writes our logs, device and build
        // facts to one file and offers it to the share sheet (app DiagnosticsExport).
        view["shareLog"] = Json{{"id", "share-log"}, {"title", bindings.Text("about.share_log")}};
        bindings.On("share-log", "", [this, &bindings](const Event &) { bindings.Send(command_, "share-log"); });
        view["shareSave"] = Json{{"id", "save-list"}, {"title", bindings.Text("about.share_save")}, {"meta", game}};
        bindings.On("save-list", "", [this, &bindings](const Event &) { bindings.Send(command_, "save-list"); });
        // «Восстановить сохранение»: the host opens the system file picker and restores the picked archive
        // or save file (app SaveRestore); its question and result come back as `restore` (RestoreDialog).
        const bool restoring = Flag(bindings, restore, "busy");
        // Without a game there is none to restore into.
        view["restoreSave"] = !played.is_object()
                                  ? Json()
                                  : Json{{"id", "save-restore"},
                                         {"title", bindings.Text("about.restore_save")},
                                         {"meta", restoring ? bindings.Text("about.restore.busy") : game}};
        bindings.On("save-restore", "", [this, &bindings, restoring](const Event &) {
            if (!restoring)
                bindings.Send(command_, "restore-pick");
        });
        view["saves"] = nullptr;
        view["note"] = bindings.Text("about.note");
        view["noticesTitle"] = bindings.Text("about.notices");
        // The engine's own licence first, then the components by name.
        // (title, value, kind, file): a component's licence before the files beside it.
        std::vector<std::tuple<std::string, std::string, std::string, std::string>> notices;
        for (const Json &file : List(bindings, state, "notices"))
            if (file.is_string())
            {
                const NoticeName notice = ParseNotice(file.get<std::string>());
                notices.emplace_back(NoticeTitle(bindings, notice), NoticeValue(bindings, notice), notice.kind,
                                     file.get<std::string>());
            }
        const auto key = [](const auto &notice) {
            const std::string &name = std::get<0>(notice);
            return std::make_pair(name == "Storm Engine" ? std::string(1, '\0') : Lower(name), std::get<2>(notice));
        };
        std::stable_sort(notices.begin(), notices.end(),
                         [&key](const auto &a, const auto &b) { return key(a) < key(b); });
        Json rows = Json::array();
        for (const auto &[name, value, kind, path] : notices)
        {
            const std::string id = "notice-" + std::to_string(rows.size());
            rows.push_back(Json{{"id", id}, {"title", name}, {"value", value}});
            bindings.On(id, "",
                        [this, &bindings, path = path](const Event &) { bindings.Send(command_, "license", path); });
        }
        view["notices"] = rows;
        return view;
    }

  private:
    // The restore's question (a save of that name is already there: replace / keep both / cancel) or its
    // result; null while there is neither.
    Json RestoreDialog(const Json &restore, Bindings &bindings)
    {
        const Json &conflict = Obj(bindings, restore, "conflict");
        if (conflict.is_object())
        {
            const Json &names = List(bindings, conflict, "names");
            const size_t total = static_cast<size_t>(Num(bindings, conflict, "total"));
            std::string title, text;
            if (names.size() == 1 && total == 1)
                title = Fill(bindings.Text("about.restore.conflict_one"),
                             {names[0].is_string() ? names[0].get<std::string>() : ""});
            else
            {
                title = Fill(bindings.Text("about.restore.conflict_many"),
                             {std::to_string(names.size()), std::to_string(total)});
                for (size_t i = 0; i < names.size() && i < 4; ++i)
                    text += (text.empty() ? "" : ", ") + (names[i].is_string() ? names[i].get<std::string>() : "");
                if (names.size() > 4)
                    text += ", …";
            }
            bindings.On("restore-cancel", "",
                        [this, &bindings](const Event &) { bindings.Send(command_, "restore-cancel"); });
            bindings.On("restore-replace", "",
                        [this, &bindings](const Event &) { bindings.Send(command_, "restore-replace"); });
            bindings.On("restore-keep", "",
                        [this, &bindings](const Event &) { bindings.Send(command_, "restore-keep"); });
            bindings.Modal("restore", [this, &bindings](const Event &) { bindings.Send(command_, "restore-cancel"); });
            return Json{{"icon", "save"},
                        {"title", title},
                        {"text", text},
                        {"actions", Json::array({Json{{"id", "restore-cancel"},
                                                      {"label", bindings.Text("common.cancel")},
                                                      {"variant", "quiet"}},
                                                 Json{{"id", "restore-replace"},
                                                      {"label", bindings.Text("about.restore.replace")},
                                                      {"variant", "dire"}},
                                                 Json{{"id", "restore-keep"},
                                                      {"label", bindings.Text("about.restore.keep_both")},
                                                      {"variant", "primary"}}})}};
        }
        const Json &result = Obj(bindings, restore, "result");
        if (!result.is_object())
            return nullptr;
        // The reasons the host gives (app SaveArchive.Refused, AboutScreen), each with its words.
        static const char *const kResults[] = {
            StringKey("about.restore.done"),     StringKey("about.restore.done_many"),
            StringKey("about.restore.partial"),  StringKey("about.restore.not_save"),
            StringKey("about.restore.damaged"),  StringKey("about.restore.unsafe"),
            StringKey("about.restore.no_space"), StringKey("about.restore.picker_unavailable"),
            StringKey("about.restore.failed")};
        const std::string key = "about.restore." + Str(bindings, result, "key");
        std::vector<std::string> args;
        for (const Json &arg : List(bindings, result, "args"))
            args.push_back(arg.is_string()   ? arg.get<std::string>()
                           : arg.is_number() ? std::to_string(static_cast<long long>(arg.get<double>()))
                                             : "");
        std::string text;
        for (const char *known : kResults)
            if (key == known)
                text = bindings.Text(key);
        if (text.empty())
        {
            bindings.Error("about: unknown restore result " + key);
            text = bindings.Text("about.restore.failed");
        }
        text = Fill(text, {args.size() > 0 ? args[0] : "", args.size() > 1 ? args[1] : ""});
        const bool done = key == "about.restore.done" || key == "about.restore.done_many";
        bindings.Shown(done ? "ok" : "danger", text);
        bindings.On("restore-close", "",
                    [this, &bindings](const Event &) { bindings.Send(command_, "restore-close"); });
        bindings.Modal("restore", [this, &bindings](const Event &) { bindings.Send(command_, "restore-close"); });
        return Json{{"icon", done ? "save" : "warning"},
                    {"title", bindings.Text(key == "about.restore.done_many" ? "about.restore.done_many_title"
                                            : done                           ? "about.restore.done_title"
                                                                             : "about.restore.failed_title")},
                    {"text", text},
                    {"actions",
                     Json::array({Json{
                         {"id", "restore-close"}, {"label", bindings.Text("common.close")}, {"variant", "primary"}}})}};
    }

    Widget command_ = AppCommand();
    std::optional<bool> detailed_; // «Подробная диагностика» as tapped, until the host's state has it
};

class LauncherConsumer final : public StateConsumer
{
  public:
    const char *Channel() const override
    {
        return app::channel::launcher;
    }
    void OnState(const Json &state, Router &router) override
    {
        const auto text = [&](const char *key) {
            const auto found = state.is_object() ? state.find(key) : state.end();
            return found != state.end() && found->is_string() ? found->get<std::string>() : std::string();
        };
        const std::string screen = text("screen");
        if (screen != "launcher" && screen != "downloads" && screen != "about")
        {
            router.ReportError("launcher channel: unknown screen '" + screen + "'");
            return;
        }
        router.Shared().app = state;
        if (screen != screen_)
        {
            screen_ = screen;
            ++opening_;
        }
        InterfaceModel model;
        // The application's screens live in their own id space: game interface ids are ini
        // file stems (the game's credits are "about"), which can never contain ':'.
        model.screen = kAppScreenPrefix + screen;
        model.engine = true;
        model.language = text("language");
        model.opening = opening_;
        model.revision = ++revision_;
        router.SetInterface(model);
    }

  private:
    std::string screen_;
    uint64_t opening_ = 0, revision_ = 0;
};

} // namespace

std::unique_ptr<Screen> CreateLauncherScreen()
{
    return std::make_unique<LauncherScreen>();
}

std::unique_ptr<Screen> CreateDownloadsScreen()
{
    return std::make_unique<DownloadsScreen>();
}

std::unique_ptr<Screen> CreateAboutScreen()
{
    return std::make_unique<AboutScreen>();
}

std::unique_ptr<StateConsumer> CreateLauncherConsumer()
{
    return std::make_unique<LauncherConsumer>();
}

} // namespace storm::ui::screens
