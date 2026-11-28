// storm-audio-import: FMOD Studio banks / WAV -> Ogg Vorbis (host tool).
#include "audio_import/encode.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>

namespace fs = std::filesystem;
using namespace storm::audio_import;

namespace
{
Bytes readFile(const fs::path &path)
{
    std::ifstream in(path, std::ios::binary);
    if (!in)
        throw ImportError("cannot open " + path.string());
    return Bytes(std::istreambuf_iterator<char>(in), {});
}

void writeFile(const fs::path &path, const void *data, size_t size)
{
    std::ofstream out(path, std::ios::binary);
    out.write(static_cast<const char *>(data), static_cast<std::streamsize>(size));
    if (!out)
        throw ImportError("cannot write " + path.string());
}

std::string fileName(const std::string &name)
{
    std::string out;
    for (char c : name)
        out += (std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-' || c == '.' || c == ' ') ? c : '_';
    return out.empty() || out[0] == '.' ? "_" + out : out;
}

// {"strings":[{"path":"...","guid":"{...}"},...]}, sorted by path.
nlohmann::ordered_json stringTableJson(std::vector<StringEntry> entries)
{
    std::ranges::sort(entries, {}, &StringEntry::path);
    nlohmann::ordered_json strings = nlohmann::ordered_json::array();
    for (const StringEntry &entry : entries)
        strings.push_back({{"path", entry.path}, {"guid", entry.guid.toString()}});
    return {{"strings", std::move(strings)}};
}

void writeJson(const fs::path &path, const nlohmann::ordered_json &json)
{
    const std::string text = json.dump(1) + "\n";
    writeFile(path, text.data(), text.size());
}

// The bank's event data with names from the string table, for reading the format.
nlohmann::ordered_json eventsJson(const Bytes &bank, const std::vector<StringEntry> &strings)
{
    const auto name = [&](const Guid &g) {
        for (const auto &s : strings)
            if (s.guid.bytes == g.bytes)
                return s.path;
        return g.toString();
    };
    const BankEvents data = readBankEvents(bank);
    nlohmann::ordered_json out = nlohmann::ordered_json::object();
    for (const auto &e : data.events)
    {
        nlohmann::ordered_json placements = nlohmann::ordered_json::array();
        for (const auto &p : e.placements)
            placements.push_back({{"instrument", p.instrument}, {"start", p.start}, {"length", p.length}});
        nlohmann::ordered_json ev = {
            {"master", e.master.toString()}, {"distance", {e.minDistance, e.maxDistance}}, {"placements", placements}};
        if (e.loopRegion)
            ev["loop"] = {e.loopRegion->first, e.loopRegion->second};
        out["events"][name(e.guid)] = ev;
    }
    for (const auto &i : data.instruments)
    {
        nlohmann::ordered_json in = {
            {"guid", i.guid.toString()},    {"volume", i.volumeDb}, {"pitch", i.pitchSemitones},
            {"probability", i.probability}, {"loop", i.loop},       {"track", i.track.toString()}};
        if (i.kind == BankInstrument::Kind::Waveform)
            in["waveform"] = {i.waveform.image, i.waveform.sample};
        else
            for (const auto &[index, weight] : i.playlist)
                in["playlist"].push_back({index, weight});
        out["instruments"].push_back(in);
    }
    for (const auto &t : data.tracks)
        out["tracks"][t.guid.toString()] = t.volumeDb;
    for (const auto &p : data.parameters)
        out["parameters"][p.name] = {{"kind", p.kind}, {"range", {p.minimum, p.maximum}}};
    for (const auto &a : data.automations)
    {
        nlohmann::ordered_json points = nlohmann::ordered_json::array();
        for (const auto &pt : a.points)
            points.push_back({pt.x, pt.y});
        out["automations"].push_back({{"parameter", name(a.parameter)},
                                      {"target", a.target.toString()},
                                      {"property", a.property},
                                      {"points", points}});
    }
    return out;
}

struct BankResult
{
    size_t samples = 0;
    size_t remuxed = 0;
};

// Remuxes every sample; failures are reported per sample and counted.
BankResult importBank(const fs::path &bankPath, const fs::path &outDir, const VorbisSetupTable &cache)
{
    const Bytes bank = readFile(bankPath);
    BankResult result;
    fs::create_directories(outDir);
    nlohmann::ordered_json samples = nlohmann::ordered_json::array();
    std::set<std::string> used;
    for (ByteView image : findFsb5(bank))
    {
        const Fsb5 fsb = parseFsb5(image);
        if (fsb.codec != static_cast<uint32_t>(Fsb5Codec::Vorbis))
            throw ImportError(bankPath.string() + ": FSB5 codec " + std::to_string(fsb.codec) +
                              " is not supported (only Vorbis)");
        for (const auto &sample : fsb.samples)
        {
            ++result.samples;
            const std::string file = fileName(sample.name) + ".ogg";
            std::string status = "ok";
            try
            {
                if (!used.insert(file).second)
                    throw ImportError("duplicate output name " + file);
                const Bytes ogg = remuxFsb5Vorbis(sample, cache);
                writeFile(outDir / file, ogg.data(), ogg.size());
                ++result.remuxed;
            }
            catch (const ImportError &error)
            {
                status = error.what();
                std::cerr << bankPath.filename().string() << ": " << sample.name << ": " << status << "\n";
            }
            nlohmann::ordered_json entry = {{"name", sample.name},
                                            {"file", file},
                                            {"channels", sample.channels},
                                            {"rate", sample.frequency},
                                            {"frames", sample.sampleCount}};
            if (sample.loop)
                entry["loop"] = {sample.loop->first, sample.loop->second};
            entry["status"] = status;
            samples.push_back(std::move(entry));
        }
    }
    if (result.samples != 0)
        writeJson(outDir / "manifest.json", {{"bank", bankPath.filename().string()}, {"samples", std::move(samples)}});
    return result;
}

int usage()
{
    std::cerr << "usage:\n"
                 "  storm-audio-import bank <file.bank> <out-dir>\n"
                 "  storm-audio-import strings <file.strings.bank> <out.json>\n"
                 "  storm-audio-import wav <in.wav> <out.ogg> [quality -0.1..1.0, default 0.5]\n"
                 "  storm-audio-import scan <banks-dir> <out-dir>\n"
                 "  storm-audio-import events <file.bank> <Master.strings.bank> <out.json>\n"
                 "  storm-audio-import setup-table <out.inc>\n";
    return 2;
}
} // namespace

int main(int argc, char **argv)
{
    if (argc < 3)
        return usage();
    const std::string command = argv[1];
    const auto started = std::chrono::steady_clock::now();
    try
    {
        if (command == "setup-table" && argc == 3)
        {
            const auto setups = generateVorbisSetups(kTableChannels, kTableRates);
            const std::string source = vorbisSetupSource(setups);
            writeFile(argv[2], source.data(), source.size());
            std::cout << "setups " << setups.size() << "\n";
            return 0;
        }
        if (command == "events" && argc == 5)
        {
            writeJson(argv[4], eventsJson(readFile(argv[2]), readStringTable(readFile(argv[3]))));
            return 0;
        }
        if (argc < 4)
            return usage();
        VorbisSetupTable cache;
        for (auto &setup : generateVorbisSetups(kTableChannels, kTableRates))
            cache.add(std::move(setup));
        if (command == "bank" && argc == 4)
        {
            const BankResult result = importBank(argv[2], argv[3], cache);
            std::cout << "samples " << result.samples << " remuxed " << result.remuxed << "\n";
            return result.samples == result.remuxed ? 0 : 1;
        }
        if (command == "strings" && argc == 4)
        {
            const auto entries = readStringTable(readFile(argv[2]));
            writeJson(argv[3], stringTableJson(entries));
            std::cout << "strings " << entries.size() << "\n";
            return 0;
        }
        if (command == "wav" && (argc == 4 || argc == 5))
        {
            const float quality = argc == 5 ? std::stof(argv[4]) : 0.5f;
            const Bytes ogg = encodeWavToVorbis(readFile(argv[2]), quality);
            writeFile(argv[3], ogg.data(), ogg.size());
            return 0;
        }
        if (command == "scan" && argc == 4)
        {
            const fs::path root = argv[2], out = argv[3];
            BankResult total;
            size_t banks = 0, strings = 0;
            for (const auto &entry : fs::recursive_directory_iterator(root))
            {
                if (!entry.is_regular_file() || entry.path().extension() != ".bank")
                    continue;
                ++banks;
                const fs::path relative = fs::relative(entry.path(), root);
                const std::string name = entry.path().filename().string();
                if (name.size() > 13 && name.ends_with(".strings.bank"))
                {
                    const auto entries = readStringTable(readFile(entry.path()));
                    fs::create_directories(out);
                    writeJson(out / (entry.path().stem().string() + ".json"), stringTableJson(entries));
                    strings += entries.size();
                    continue;
                }
                const BankResult result =
                    importBank(entry.path(), out / relative.parent_path() / entry.path().stem(), cache);
                std::cout << relative.string() << ": samples " << result.samples << " remuxed " << result.remuxed
                          << "\n";
                total.samples += result.samples;
                total.remuxed += result.remuxed;
            }
            const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
            std::cout << "banks " << banks << " samples " << total.samples << " remuxed " << total.remuxed
                      << " strings " << strings << " seconds " << seconds << "\n";
            return total.samples == total.remuxed ? 0 : 1;
        }
        return usage();
    }
    catch (const std::exception &error)
    {
        std::cerr << "error: " << error.what() << "\n";
        return 1;
    }
}
