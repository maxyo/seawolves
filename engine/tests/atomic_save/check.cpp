// Host checks for src/libs/core/src/save_file.hpp: format compatibility with
// saves written by the original engine, corruption handling, and the
// invariant that an interrupted write never leaves the save name unloadable.
#include "save_file.hpp"

#include "../save_highseas/writer.hpp"

#include <chrono>
#include <cstdlib>
#include <iostream>
#include <random>

#include <catch2/catch.hpp>

namespace fs = std::filesystem;
using namespace storm::save;

static Bytes pseudoState(size_t size, unsigned seed)
{
    // Mixed entropy, roughly like serialized script variables.
    Bytes data(size);
    std::mt19937 rng(seed);
    static const char words[] = "Characters.id\0ship.cannons\0quest.main\0location\0items.blade1\0";
    for (size_t i = 0; i < size; ++i)
        data[i] = (rng() % 4 == 0) ? static_cast<char>(rng()) : words[(i + rng() % 3) % (sizeof(words) - 1)];
    return data;
}

static void put(const fs::path &path, const Bytes &data)
{
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(data.data(), static_cast<std::streamsize>(data.size()));
    file.close();
    REQUIRE(!file.fail());
}

static Bytes get(const fs::path &path)
{
    Bytes data;
    std::string error;
    REQUIRE(readFile(path, data, error));
    return data;
}

// Byte-for-byte what the original COMPILER::SaveState + SetSaveData produced.
static Bytes legacyImage(const Bytes &state, const Bytes &ext)
{
    Bytes image;
    Header header{};
    std::snprintf(header.sFileInfo, sizeof(header.sFileInfo), "legacy");
    append(image, &header, sizeof(header));
    const uint32_t rawSize = static_cast<uint32_t>(state.size());
    Bytes packed(state.size() * 2);
    uLongf packedLen = packed.size();
    REQUIRE(compress2(reinterpret_cast<Bytef *>(packed.data()), &packedLen,
                      reinterpret_cast<const Bytef *>(state.data()), rawSize, Z_BEST_COMPRESSION) == Z_OK);
    const uint32_t packed32 = static_cast<uint32_t>(packedLen);
    append(image, &rawSize, sizeof(rawSize));
    append(image, &packed32, sizeof(packed32));
    append(image, packed.data(), packedLen);
    if (!ext.empty())
    {
        header.dwExtDataOffset = static_cast<uint32_t>(image.size());
        header.dwExtDataSize = static_cast<uint32_t>(ext.size());
        Bytes extPacked(ext.size() * 2 + 64);
        uLongf extLen = extPacked.size();
        REQUIRE(compress2(reinterpret_cast<Bytef *>(extPacked.data()), &extLen,
                          reinterpret_cast<const Bytef *>(ext.data()), ext.size(), Z_BEST_COMPRESSION) == Z_OK);
        const uint32_t ext32 = static_cast<uint32_t>(extLen);
        append(image, &ext32, sizeof(ext32));
        append(image, extPacked.data(), extLen);
        std::memcpy(image.data(), &header, sizeof(header));
    }
    return image;
}

static bool validState(const Bytes &image, std::string &error)
{
    Bytes raw;
    return readState(image, raw, error);
}

static void formatChecks()
{
    const auto state = pseudoState(300000, 1);
    const auto ext = pseudoState(70000, 2);
    std::string error;
    Bytes raw, data;

    // Old files load.
    const auto legacy = legacyImage(state, ext);
    REQUIRE((readState(legacy, raw, error) && raw == state));
    REQUIRE((readExtData(legacy, data, error) && data == ext));
    const auto legacyPlain = legacyImage(state, {});
    REQUIRE((readState(legacyPlain, raw, error) && raw == state));
    REQUIRE((readExtData(legacyPlain, data, error) && data.empty()));

    // New files have the legacy layout: header, raw size, packed size, stream.
    Bytes image;
    REQUIRE(buildState("slot", state.data(), static_cast<uint32_t>(state.size()), image, error));
    Header header;
    std::memcpy(&header, image.data(), sizeof(header));
    REQUIRE((std::string(header.sFileInfo) == "slot" && header.dwExtDataOffset == 0 && header.dwExtDataSize == 0));
    uint32_t rawSize, packedSize;
    std::memcpy(&rawSize, image.data() + 40, 4);
    std::memcpy(&packedSize, image.data() + 44, 4);
    REQUIRE((rawSize == state.size() && packedSize == image.size() - 48));
    // ...and the original loader's exact call accepts them.
    Bytes legacyOut(rawSize);
    uLongf legacyLen = rawSize;
    REQUIRE(uncompress(reinterpret_cast<Bytef *>(legacyOut.data()), &legacyLen,
                       reinterpret_cast<const Bytef *>(image.data() + 48), packedSize) == Z_OK);
    REQUIRE((legacyLen == rawSize && legacyOut == state));

    const auto stateOnlySize = image.size();
    REQUIRE(appendExtData(image, "slot2", ext.data(), static_cast<uint32_t>(ext.size()), error));
    std::memcpy(&header, image.data(), sizeof(header));
    REQUIRE((header.dwExtDataOffset == stateOnlySize && header.dwExtDataSize == ext.size()));
    REQUIRE(std::string(header.sFileInfo) == "slot2");
    REQUIRE((readState(image, raw, error) && raw == state));
    REQUIRE((readExtData(image, data, error) && data == ext));

    // Long info strings are truncated, never overflow the 32 byte field.
    REQUIRE(buildState("0123456789012345678901234567890123456789", state.data(), 100, image, error));
    REQUIRE((image[31] == 0 && std::strlen(image.data()) == 31));
    REQUIRE(!buildState("x", state.data(), 0, image, error));
    REQUIRE(!buildState("x", nullptr, 10, image, error));
}

static void corruptionChecks()
{
    const auto state = pseudoState(200000, 3);
    const auto ext = pseudoState(5000, 4);
    std::string error;
    Bytes good, raw, data;
    REQUIRE(buildState("s", state.data(), static_cast<uint32_t>(state.size()), good, error));
    REQUIRE(appendExtData(good, "s", ext.data(), static_cast<uint32_t>(ext.size()), error));
    uint32_t packedSize;
    std::memcpy(&packedSize, good.data() + 44, 4);

    REQUIRE(!readState({}, raw, error));
    REQUIRE(!readState(Bytes(47, 'x'), raw, error));
    // Every truncation point inside the state is rejected.
    for (size_t size : {size_t(48), size_t(49), size_t(48 + packedSize / 2), size_t(48 + packedSize - 1)})
    {
        Bytes cut(good.begin(), good.begin() + size);
        REQUIRE((!readState(cut, raw, error) && raw.empty() && !error.empty()));
    }
    // Bit flips anywhere in the stream are caught by zlib (structure or Adler-32).
    std::mt19937 rng(5);
    for (int i = 0; i < 200; ++i)
    {
        auto damaged = good;
        damaged[48 + rng() % packedSize] ^= static_cast<char>(1 << (rng() % 8));
        REQUIRE(!readState(damaged, raw, error));
    }
    // Hostile size fields: no huge allocation, no out-of-bounds read.
    for (uint32_t bogus : {0u, 1u, 0x8000001u, 0xffffffffu})
    {
        auto damaged = good;
        std::memcpy(damaged.data() + 40, &bogus, 4);
        REQUIRE(!readState(damaged, raw, error));
        damaged = good;
        std::memcpy(damaged.data() + 44, &bogus, 4);
        REQUIRE(!readState(damaged, raw, error));
        damaged = good;
        std::memcpy(damaged.data() + 32, &bogus, 4); // ext offset
        if (bogus != 0x8000001u || damaged.size() < bogus)
            REQUIRE(!readExtData(damaged, data, error));
        damaged = good;
        std::memcpy(damaged.data() + 36, &bogus, 4); // ext size
        if (bogus != 0)
            REQUIRE(!readExtData(damaged, data, error));
    }
    // Damaged extended data does not make the state unloadable.
    auto damaged = good;
    damaged[damaged.size() - 3] ^= 0x40;
    REQUIRE((readState(damaged, raw, error) && raw == state));
    REQUIRE((!readExtData(damaged, data, error) && data.empty()));
    Bytes cut(good.begin(), good.end() - 10);
    REQUIRE((readState(cut, raw, error) && !readExtData(cut, data, error)));
}

// The description of a file on disk is read without the state, with the same validation.
static void fileDescriptionChecks(const fs::path &dir)
{
    const auto state = pseudoState(200000, 6);
    const auto ext = pseudoState(5000, 7);
    std::string error;
    Bytes image, data;
    REQUIRE(buildState("s", state.data(), static_cast<uint32_t>(state.size()), image, error));
    const auto file = dir / "description";
    put(file, image);
    REQUIRE((readExtDataFromFile(file, data, error) && data.empty()));
    REQUIRE(appendExtData(image, "s", ext.data(), static_cast<uint32_t>(ext.size()), error));
    put(file, image);
    REQUIRE((readExtDataFromFile(file, data, error) && data == ext));
    put(file, Bytes(image.begin(), image.end() - 10));
    REQUIRE((!readExtDataFromFile(file, data, error) && data.empty()));
    auto damaged = image;
    const uint32_t bogus = 0xffffffffu;
    std::memcpy(damaged.data() + 32, &bogus, 4);
    put(file, damaged);
    REQUIRE(!readExtDataFromFile(file, data, error));
    put(file, Bytes(20, 'x'));
    REQUIRE(!readExtDataFromFile(file, data, error));
    REQUIRE(!readExtDataFromFile(dir / "missing", data, error));
}

static void noLeftovers(const fs::path &target)
{
    REQUIRE(!fs::exists(withSuffix(target, kTempSuffix)));
    REQUIRE(!fs::exists(withSuffix(target, kBackupSuffix)));
}

static void atomicChecks(const fs::path &dir)
{
    std::string error;
    const auto target = dir / "Player One" / "quick save";
    fs::create_directories(target.parent_path());
    const auto stateA = pseudoState(120000, 10), stateB = pseudoState(150000, 11);
    Bytes imageA, imageB, image, raw;
    REQUIRE(buildState("A", stateA.data(), static_cast<uint32_t>(stateA.size()), imageA, error));
    REQUIRE(buildState("B", stateB.data(), static_cast<uint32_t>(stateB.size()), imageB, error));

    // First write, then replacement.
    REQUIRE(writeAtomic(target, imageA, validState, error));
    REQUIRE(get(target) == imageA);
    noLeftovers(target);
    REQUIRE(writeAtomic(target, imageB, validState, error));
    REQUIRE(get(target) == imageB);
    noLeftovers(target);
    REQUIRE((loadWithRecovery(target, image, raw, error) == Source::Primary && raw == stateB));

    // A rejected image never reaches the target.
    Bytes garbage(1000, 'g');
    REQUIRE((!writeAtomic(target, garbage, validState, error) && !error.empty()));
    REQUIRE(get(target) == imageB);
    noLeftovers(target);

    // Unwritable location: reported, nothing created.
    REQUIRE(!writeAtomic(dir / "missing-directory" / "save", imageA, validState, error));
    REQUIRE(!fs::exists(dir / "missing-directory"));

    // Process death after each step: the save name always loads, as the old
    // or the new version, and the next save cleans up.
    for (const char *step : {"temp-written", "backup-made", "renamed"})
    {
        put(target, imageA);
        fs::remove(withSuffix(target, kBackupSuffix));
        fs::remove(withSuffix(target, kTempSuffix));
        const std::string at = step;
        REQUIRE(!writeAtomic(target, imageB, validState, error, [&](const char *s) { return at == s; }));
        REQUIRE(loadWithRecovery(target, image, raw, error) == Source::Primary);
        REQUIRE(raw == (at == "renamed" ? stateB : stateA));
        if (at != "temp-written")
        {
            // The previous version is still on disk under the backup name.
            Bytes backupRaw;
            REQUIRE((readState(get(withSuffix(target, kBackupSuffix)), backupRaw, error) && backupRaw == stateA));
        }
        REQUIRE(writeAtomic(target, imageB, validState, error));
        REQUIRE(get(target) == imageB);
        noLeftovers(target);
    }

    // The rename is refused (the folder stops taking changes once the new file is written): the
    // failure is reported and the previous save keeps the name.
    if (geteuid() == 0)
        std::cout << "SKIP: root renames in a read-only folder, the refused rename is not checked\n";
    else
    {
        put(target, imageA);
        const auto folder = target.parent_path();
        const auto freeze = [&](const char *step) {
            if (std::string(step) == "backup-made")
                fs::permissions(folder, fs::perms::owner_read | fs::perms::owner_exec);
            return false;
        };
        error.clear();
        const bool replaced = writeAtomic(target, imageB, validState, error, freeze);
        fs::permissions(folder, fs::perms::owner_all);
        REQUIRE((!replaced && !error.empty()));
        REQUIRE((loadWithRecovery(target, image, raw, error) == Source::Primary && raw == stateA));
        REQUIRE(writeAtomic(target, imageB, validState, error));
        REQUIRE(get(target) == imageB);
        noLeftovers(target);
    }

    // Torn primary (e.g. written by an older build that died mid-write) with a
    // backup next to it: the backup is promoted.
    put(target, Bytes(imageB.begin(), imageB.begin() + imageB.size() / 2));
    put(withSuffix(target, kBackupSuffix), imageA);
    REQUIRE((loadWithRecovery(target, image, raw, error) == Source::Backup && raw == stateA));
    REQUIRE((get(target) == imageA && !fs::exists(withSuffix(target, kBackupSuffix))));
    // Missing primary, intact backup.
    fs::rename(target, withSuffix(target, kBackupSuffix));
    REQUIRE((loadWithRecovery(target, image, raw, error) == Source::Backup && raw == stateA));
    REQUIRE(fs::exists(target));
    // Nothing usable: clean failure, no exception, outputs empty.
    put(target, Bytes(60, '\0'));
    put(withSuffix(target, kBackupSuffix), Bytes(10, 'x'));
    REQUIRE((loadWithRecovery(target, image, raw, error) == Source::None && raw.empty() && !error.empty()));
    fs::remove(withSuffix(target, kBackupSuffix));
    REQUIRE(loadWithRecovery(dir / "absent", image, raw, error) == Source::None);

    REQUIRE((isAuxiliaryName("slot.storm-tmp") && isAuxiliaryName("a b.storm-bak")));
    REQUIRE((!isAuxiliaryName("slot") && !isAuxiliaryName("storm-bak") && !isAuxiliaryName("slot.storm-bak2")));
}

template <typename Operation> static double milliseconds(Operation operation, int repeat)
{
    double best = 1e30;
    for (int i = 0; i < repeat; ++i)
    {
        const auto begin = std::chrono::steady_clock::now();
        operation();
        best =
            std::min(best, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count());
    }
    return best;
}

static void timing(const Bytes &state, const fs::path &dir, const char *label)
{
    std::string error;
    for (int level : {Z_BEST_COMPRESSION, kCompressionLevel})
    {
        Bytes image;
        const double ms = milliseconds(
            [&] { REQUIRE(buildState("t", state.data(), static_cast<uint32_t>(state.size()), image, error, level)); },
            3);
        Bytes raw;
        REQUIRE((readState(image, raw, error) && raw == state));
        std::cout << label << ": level " << level << " -> " << image.size() << " bytes, compress " << ms << " ms\n";
        if (level == kCompressionLevel)
        {
            const double write =
                milliseconds([&] { REQUIRE(writeAtomic(dir / "timing", image, validState, error)); }, 3);
            std::cout << label << ": atomic write (temp+fsync+verify+rename) " << write << " ms\n";
        }
    }
}

TEST_CASE("atomic_save")
{
    const fs::path dir = fs::temp_directory_path();
    formatChecks();
    corruptionChecks();
    atomicChecks(dir);
    fileDescriptionChecks(dir);
    timing(pseudoState(5 * 1024 * 1024, 42), dir, "synthetic 5 MiB state");
}

// Caribbean Legend's own engine packs both parts as zstd frames (its older builds as zlib): the container unpacks a
// frame that is the whole part, to at most the declared size and keeping the size it decodes to, as that engine's
// loader does, and refuses any other part. The verdicts are checked, not the words of the refusal.
namespace
{
// A zstd frame of compressed blocks (level 19, no checksum) of zstdText(): the fixture writer's frames are stored
// blocks.
const unsigned char kCompressedFrame[] = {
    0x28, 0xb5, 0x2f, 0xfd, 0x60, 0xc8, 0x03, 0xbd, 0x05, 0x00, 0x02, 0x0a, 0x19, 0x12, 0xb0, 0x19, 0x1b, 0xc4,
    0x49, 0x20, 0x60, 0x70, 0x12, 0x11, 0xda, 0x92, 0x76, 0xfa, 0xe2, 0x12, 0x07, 0x03, 0x23, 0xd4, 0x96, 0x75,
    0xac, 0x6a, 0x50, 0x6e, 0x4d, 0xad, 0xda, 0x17, 0xb5, 0x8a, 0xea, 0x5e, 0x89, 0x92, 0xaa, 0xc7, 0x3c, 0x62,
    0x3a, 0x08, 0x2e, 0x38, 0xf3, 0xd9, 0x05, 0x4f, 0x5b, 0x1d, 0xdd, 0x97, 0xe8, 0xe4, 0x5e, 0xde, 0x85, 0x89,
    0xc1, 0xd9, 0x99, 0x6d, 0x97, 0xcf, 0xab, 0xdf, 0x75, 0xa9, 0x2d, 0xe6, 0x0f, 0xf3, 0xc1, 0xd5, 0x99, 0xed,
    0xfa, 0xac, 0xbb, 0x1d, 0x81, 0x86, 0x50, 0x8c, 0x61, 0x19, 0x80, 0x58, 0x06, 0x64, 0x86, 0x29, 0x8e, 0xa1,
    0x21, 0x92, 0x21, 0x41, 0x02, 0x4e, 0xa8, 0x11, 0xf0, 0x71, 0xd7, 0xff, 0x0d, 0xb0, 0xa3, 0x54, 0x1b, 0x11,
    0x28, 0x04, 0x28, 0xd0, 0x09, 0x4f, 0x7d, 0x10, 0x30, 0x77, 0x24, 0xde, 0x5d, 0x94, 0x55, 0x3f, 0x73, 0x76,
    0x9c, 0x06, 0x9e, 0xea, 0x6b, 0xb2, 0x2d, 0x99, 0x91, 0x6a, 0xb7, 0x8f, 0x5b, 0x9c, 0x5d, 0x2d, 0xdb, 0x2a,
    0xc2, 0x6b, 0x80, 0xa1, 0x8a, 0x85, 0xa7, 0xa9, 0x93, 0x18, 0x54, 0xa2, 0x19, 0x09, 0x49, 0xe4, 0x9c, 0x64,
    0x4a, 0x9b, 0x12, 0x04, 0x62, 0x26, 0x99, 0x20, 0xc3, 0xf1, 0x80, 0xad, 0x02,
};

std::string zstdText()
{
    std::string text;
    for (int i = 0; i < 40; ++i)
        text += "state " + std::to_string(i) + " of a save, value " + std::to_string(i * i) + "; ";
    return text;
}

// A file image of `packed` as its state, declared `rawSize` bytes, and a small zlib description.
Bytes zstdImage(const Bytes &packed, uint32_t rawSize)
{
    Bytes image;
    Header header{};
    append(image, &header, sizeof(header));
    append(image, &rawSize, sizeof(rawSize));
    const auto packedSize = static_cast<uint32_t>(packed.size());
    append(image, &packedSize, sizeof(packedSize));
    append(image, packed.data(), packed.size());
    return image;
}
} // namespace

TEST_CASE("a part packed as one zstd frame unpacks within its declared size; any other part is refused")
{
    const Bytes state = pseudoState(300000, 7), description = fixture::Description("savever=150\r", {});
    Bytes raw, data;
    std::string error;
    SECTION("stored blocks, both parts")
    {
        const Bytes image = fixture::File(state, description);
        REQUIRE(readState(image, raw, error));
        CHECK(raw == state);
        REQUIRE(readExtData(image, data, error));
        CHECK(data == description);
    }
    const Bytes frame = fixture::Zstd(state);
    const auto size = static_cast<uint32_t>(state.size());
    SECTION("compressed blocks")
    {
        const std::string text = zstdText();
        const Bytes compressed(std::begin(kCompressedFrame), std::end(kCompressedFrame));
        REQUIRE(readState(zstdImage(compressed, static_cast<uint32_t>(text.size())), raw, error));
        CHECK(std::string(raw.begin(), raw.end()) == text);
    }
    SECTION("a frame shorter than the declared size: the size it decodes to")
    {
        REQUIRE(readState(zstdImage(frame, size + 100), raw, error));
        CHECK(raw == state);
    }
    SECTION("a frame longer than the declared size")
    {
        CHECK(!readState(zstdImage(frame, size - 1), raw, error));
    }
    SECTION("two frames")
    {
        Bytes two = frame;
        const Bytes second = fixture::Zstd(Bytes(10, 'x'));
        two.insert(two.end(), second.begin(), second.end());
        CHECK(!readState(zstdImage(two, size + 10), raw, error));
    }
    SECTION("a frame and a skippable frame")
    {
        Bytes skippable = frame;
        const unsigned char skip[] = {0x50, 0x2a, 0x4d, 0x18, 0x04, 0x00, 0x00, 0x00, 'p', 'a', 'd', '!'};
        skippable.insert(skippable.end(), std::begin(skip), std::end(skip));
        CHECK(!readState(zstdImage(skippable, size), raw, error));
    }
    SECTION("a byte after the frame")
    {
        Bytes trailing = frame;
        trailing.push_back(0);
        CHECK(!readState(zstdImage(trailing, size), raw, error));
    }
    SECTION("a frame cut short")
    {
        Bytes cut = frame;
        cut.pop_back();
        CHECK(!readState(zstdImage(cut, size), raw, error));
    }
    SECTION("a frame that does not state its size")
    {
        // The same stored blocks under a frame header without the content size (descriptor 0x00, window byte).
        Bytes unsized = frame;
        unsized[4] = 0x00;
        unsized.erase(unsized.begin() + 5, unsized.begin() + 9);
        unsized.insert(unsized.begin() + 5, static_cast<char>(0x58)); // window 2^21
        CHECK(!readState(zstdImage(unsized, size), raw, error));
    }
}

// The picture of a dark scene packs without any such bound: a save made there is read back.
TEST_CASE("a description with a black picture is read")
{
    const Bytes state = {'s', 't', 'a', 't', 'e'}, description(960 * 540 * 4, '\0');
    Bytes image, read;
    std::string error;
    REQUIRE(buildState("save", state.data(), static_cast<uint32_t>(state.size()), image, error));
    REQUIRE(appendExtData(image, "save", description.data(), static_cast<uint32_t>(description.size()), error));
    REQUIRE(readExtData(image, read, error));
    CHECK((read == description));
}

// A state may unpack to at most kMaxPackRatio times its packed size: a declaration beyond is refused before anything
// is allocated, one at the cap is read.
TEST_CASE("a state declared beyond the packing ratio of a save is refused")
{
    const Bytes state(64000, 'r');
    Bytes packed(compressBound(static_cast<uLong>(state.size())));
    uLongf packedSize = packed.size();
    REQUIRE(compress2(reinterpret_cast<Bytef *>(packed.data()), &packedSize,
                      reinterpret_cast<const Bytef *>(state.data()), state.size(), 9) == Z_OK);
    packed.resize(packedSize);
    // Padding stored after the stream raises the packed size to exactly a 64th of the state.
    const size_t atCap = state.size() / kMaxPackRatio;
    REQUIRE(packed.size() < atCap);
    Bytes raw;
    std::string error;
    SECTION("at the cap")
    {
        packed.resize(atCap, '\0');
        REQUIRE(readState(zstdImage(packed, static_cast<uint32_t>(state.size())), raw, error));
        CHECK(raw == state);
    }
    SECTION("one byte beyond it")
    {
        packed.resize(atCap - 1, '\0');
        CHECK(!readState(zstdImage(packed, static_cast<uint32_t>(state.size())), raw, error));
    }
}
