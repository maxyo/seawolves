// Reads saves of the newer game's own engine and prints, per file, its counts and digests of its content, so that two
// engines' saves of one game can be compared. The files: the arguments, or every file under $STORM_HIGHSEAS_SAVES
// (the check save_highseas.corpus; Not Run without either). --variables also prints a digest per variable.
// The state digest covers the names, variables, values, attributes, references and events; it leaves out what
// differs between two engines saving the same game: the compression, the info string's padding, the header flags
// (a writer version's) and entity ids.
#include "storm/save_highseas/save_file.hpp"
#include "storm/save_highseas/sea_state.hpp"

#include "fnv_hash.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

namespace hs = storm::save_highseas;
namespace fs = std::filesystem;
using storm::hash::fnv1a;
using storm::hash::fnvRound;

namespace
{
struct Counts
{
    std::map<std::string, size_t> types; // variables and inline values by type
    size_t elements = 0, attributes = 0, held = 0, texts = 0, nullTexts = 0, depth = 0;
    std::map<std::string, size_t> references;
};

class Digest
{
  public:
    Digest(const hs::State &state, Counts &counts) : state_(state), counts_(counts)
    {
    }

    uint64_t Value(const hs::Value &value, uint64_t hash, size_t depth)
    {
        counts_.types[hs::typeName(value.type)]++;
        hash = fnvRound(fnvRound(hash, static_cast<uint64_t>(value.type)), value.array);
        std::visit(
            [&](const auto &list) {
                hash = fnvRound(hash, list.size());
                counts_.elements += list.size();
                for (const auto &element : list)
                    hash = Element(element, hash, depth);
            },
            value.elements);
        return hash;
    }

  private:
    uint64_t Element(int64_t v, uint64_t hash, size_t)
    {
        return fnvRound(hash, static_cast<uint64_t>(v));
    }
    uint64_t Element(double v, uint64_t hash, size_t)
    {
        uint64_t bits;
        std::memcpy(&bits, &v, sizeof(bits));
        return fnvRound(hash, bits);
    }
    uint64_t Element(uint64_t v, uint64_t hash, size_t)
    {
        return fnvRound(hash, v);
    }
    uint64_t Element(bool v, uint64_t hash, size_t)
    {
        return fnvRound(hash, v);
    }
    uint64_t Element(const hs::Text &text, uint64_t hash, size_t)
    {
        counts_.texts++;
        counts_.nullTexts += text.null();
        return text.null() ? fnvRound(hash, 0x6e756c6c) : fnv1a(text.view(), fnvRound(hash, text.view().size()));
    }
    uint64_t Element(const hs::Object &object, uint64_t hash, size_t depth)
    {
        return Attribute(object.root, hash, depth + 1);
    }
    uint64_t Element(const hs::Reference &reference, uint64_t hash, size_t depth)
    {
        static const char *kinds[] = {"empty", "by name", "inline", "earlier"};
        counts_.references[kinds[static_cast<int>(reference.kind)]]++;
        hash = fnvRound(hash, static_cast<uint64_t>(reference.kind));
        switch (reference.kind)
        {
        case hs::Reference::Kind::Empty:
            break;
        case hs::Reference::Kind::Variable:
            hash = fnvRound(Element(reference.variable, hash, depth), reference.element);
            break;
        case hs::Reference::Kind::Inline:
            hash = Value(state_.inlineValues[reference.inlineValue], hash, depth + 1);
            break;
        case hs::Reference::Kind::Earlier:
            hash = fnvRound(hash, reference.wild);
            break;
        }
        return Element(reference.path, hash, depth);
    }

    uint64_t Attribute(const hs::Attribute &attribute, uint64_t hash, size_t depth)
    {
        counts_.attributes++;
        counts_.depth = std::max(counts_.depth, depth);
        hash = fnv1a(state_.names[attribute.name].view(), hash);
        if (attribute.held)
        {
            counts_.held++;
            hash = Element(*attribute.held, hash, depth);
        }
        else
            hash = Element(attribute.text, hash, depth);
        hash = fnvRound(hash, attribute.children.size());
        for (const auto &child : attribute.children)
            hash = Attribute(child, hash, depth + 1);
        return hash;
    }

    const hs::State &state_;
    Counts &counts_;
};

std::string Hex(uint64_t value)
{
    char text[17];
    std::snprintf(text, sizeof(text), "%016llx", static_cast<unsigned long long>(value));
    return text;
}

bool Dump(const fs::path &path, bool variables)
{
    std::ifstream in(path, std::ios::binary);
    const std::vector<char> image((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    hs::SaveFile save;
    hs::Error error;
    std::printf("%s\n  %zu bytes", path.string().c_str(), image.size());
    if (!hs::parse(image, save, error))
    {
        std::printf("\n  REFUSED: %s\n", error.text.c_str());
        return false;
    }
    const auto &state = save.state;
    const char *info = save.info.data();
    const size_t infoLength = strnlen(info, save.info.size());
    size_t padding = 0;
    for (size_t i = infoLength; i < save.info.size(); ++i)
        padding += save.info[i] != '\0';
    const auto packed = [](hs::Compression c) { return c == hs::Compression::Zstd ? "zstd" : "zlib"; };
    static const char *pictures[] = {"none", "JPEG", "960x540 pixels"};
    std::printf(", info '%.*s' (%zu non-zero bytes after it), state %s %zu bytes, description %s\n",
                static_cast<int>(infoLength), info, padding, packed(save.stateCompression), state.bytes.size(),
                packed(save.descriptionCompression));
    uint64_t description = storm::hash::kFnvOffset;
    for (const auto &[key, value] : save.description.entries)
        description = fnv1a(value, fnv1a(key, description));
    std::printf("  description: %zu entries, picture %s %zu bytes, digest %s\n", save.description.entries.size(),
                pictures[static_cast<int>(save.description.pictureFormat)], save.description.picture.size(),
                Hex(description).c_str());

    Counts counts;
    Digest digest(state, counts);
    uint64_t hash = fnv1a(state.programDirectory.view());
    for (const auto &name : state.names)
        hash = fnv1a(name.view(), fnvRound(hash, name.view().size()));
    for (const auto &segment : state.segments)
        hash = fnv1a(segment.view(), hash);
    for (const auto &variable : state.variables)
    {
        const uint64_t one = digest.Value(variable.value, fnv1a(variable.name.view()), 0);
        hash = fnvRound(hash, one);
        if (variables)
            std::printf("    %-40.*s %-6s %s\n", static_cast<int>(variable.name.view().size()),
                        variable.name.view().data(), hs::typeName(variable.value.type), Hex(one).c_str());
    }
    std::printf("  state: %zu names, %zu segments, %zu variables, %zu inline values, %zu wild ids\n",
                state.names.size(), state.segments.size(), state.variables.size(), state.inlineValues.size(),
                state.wild.size());
    std::printf("  values by type:");
    for (const auto &[type, count] : counts.types)
        std::printf(" %s %zu", type.c_str(), count);
    std::printf("; %zu elements, %zu strings (%zu null)\n", counts.elements, counts.texts, counts.nullTexts);
    std::printf("  attributes: %zu nodes, %zu holding a value, deepest %zu\n", counts.attributes, counts.held,
                counts.depth);
    std::printf("  references:");
    for (const auto &[kind, count] : counts.references)
        std::printf(" %s %zu", kind.c_str(), count);
    size_t handlers = 0;
    for (const auto &event : save.events.handlers)
        handlers += event.handlers.size();
    std::printf("\n  events: %zu, %zu handlers, %zu posted\n", save.events.handlers.size(), handlers,
                save.events.posted.size());
    std::printf("  state digest %s\n", Hex(hash).c_str());
    if (!hs::convertSeaState(save.state, error))
    {
        std::printf("  REFUSED: %s\n", error.text.c_str());
        return false;
    }
    std::printf("  sea: %zu digits in this engine's layout\n", save.state.seaState.size());
    return true;
}
} // namespace

int main(int argc, char **argv)
{
    std::vector<fs::path> files;
    bool variables = false;
    for (int i = 1; i < argc; ++i)
        if (std::strcmp(argv[i], "--variables") == 0)
            variables = true;
        else
            files.emplace_back(argv[i]);
    if (files.empty())
    {
        const char *root = std::getenv("STORM_HIGHSEAS_SAVES");
        if (root == nullptr || !fs::is_directory(root))
        {
            std::puts("NOT_RUN: set STORM_HIGHSEAS_SAVES to a folder of the game's own saves, or name the files");
            return 77;
        }
        for (const auto &entry : fs::recursive_directory_iterator(root))
            if (entry.is_regular_file())
                files.push_back(entry.path());
        std::sort(files.begin(), files.end());
    }
    size_t refused = 0;
    for (const auto &file : files)
        refused += !Dump(file, variables);
    std::printf("%zu files, %zu refused\n", files.size(), refused);
    return refused == 0 && !files.empty() ? 0 : 1;
}
