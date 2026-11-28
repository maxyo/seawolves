#pragma once
// FMOD Studio banks: samples into standalone Ogg Vorbis, string table, event data.
// Formats and provenance: README.md. Every malformed or
// unsupported input throws ImportError; nothing is skipped silently.

#include <array>
#include <compare>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace storm::audio_import
{
using Bytes = std::vector<uint8_t>;
using ByteView = std::span<const uint8_t>;

struct ImportError : std::runtime_error
{
    using std::runtime_error::runtime_error;
};

// ---- FMOD Studio bank (RIFF "FEV ") ----------------------------------------

// The FSB5 images listed by the bank's SNDH table, in table order. Banks
// without sample data (Master, strings) return an empty list.
std::vector<ByteView> findFsb5(ByteView bank);

struct Guid
{
    std::array<uint8_t, 16> bytes{}; // FMOD_GUID layout: u32, u16, u16, u8[8], little endian
    std::string toString() const;    // {xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx}
    bool zero() const
    {
        return bytes == std::array<uint8_t, 16>{};
    }
    auto operator<=>(const Guid &) const = default;
};

struct StringEntry
{
    std::string path; // "event:/...", "bus:/...", "bank:/...", "snapshot:/...", ...
    Guid guid;
};

// Path/GUID pairs of the bank's STDT string table (Master.strings.bank),
// ordered by FMOD string index. Throws if the bank has no string table.
std::vector<StringEntry> readStringTable(ByteView bank);

// ---- FSB5 -------------------------------------------------------------------

enum class Fsb5Codec : uint32_t
{
    Pcm8 = 1,
    Pcm16 = 2,
    Pcm24 = 3,
    Pcm32 = 4,
    PcmFloat = 5,
    Mpeg = 11,
    Vorbis = 15,
};

struct Fsb5Sample
{
    std::string name; // from the name table, or the decimal index when the bank has none
    uint32_t frequency = 0;
    uint32_t channels = 0;
    uint32_t sampleCount = 0;                          // PCM frames
    std::optional<std::pair<uint32_t, uint32_t>> loop; // as stored: start, end
    std::optional<uint32_t> vorbisSetupCrc;            // CRC-32 of the Vorbis setup packet
    std::vector<uint32_t> chunkTypes;                  // every metadata chunk type, in order
    ByteView data;
};

struct Fsb5
{
    uint32_t version = 0;
    uint32_t codec = 0; // Fsb5Codec value as stored
    std::vector<Fsb5Sample> samples;
};

Fsb5 parseFsb5(ByteView image);

// ---- Vorbis -----------------------------------------------------------------

// CRC-32 (zlib), as FSB5 keeps it of the Vorbis setup packet.
uint32_t crc32(ByteView data);

// One Vorbis setup header as the libvorbis encoder makes it. FSB5 Vorbis keeps
// only the CRC-32 of its setup packet; the packet is a function of the encoder
// settings (libvorbis version, channels, rate band, quality band), never of the
// audio, so a table of encoder outputs restores it (README.md "Vorbis setup
// headers"). blockFlags holds the long/short flag of each mode, which the
// granule positions need.
struct VorbisSetup
{
    uint32_t channels = 0;
    uint8_t blockSizeExponents = 0; // identification header byte: short | long << 4
    std::vector<bool> blockFlags;
    Bytes setup;
};

class VorbisSetupTable
{
  public:
    // Adds a setup; a second entry with the same CRC must be identical.
    void add(VorbisSetup setup);
    // Throws ImportError naming the CRC when the table has no such setup.
    const VorbisSetup &find(uint32_t channels, uint32_t setupCrc) const;
    size_t size() const
    {
        return setups_.size();
    }
    // The table built into this program at build time (vorbis_setups.inc), inflated on first use.
    static const VorbisSetupTable &builtIn();
    // The serialised form the build step writes (u8 channels, u8 block sizes, u8 mode count, a flag byte per mode,
    // u32 size, setup packet; repeated).
    static VorbisSetupTable parse(ByteView raw);

  private:
    std::map<std::pair<uint32_t, uint32_t>, VorbisSetup> setups_; // (channels, CRC)
};

// Standalone Ogg Vorbis stream for an FSB5 Vorbis sample. The audio packets are
// copied unchanged; the last granule position is the FSB5 sample count so
// decoders trim the encoder padding. Name and loop points become comments
// (TITLE, LOOPSTART, LOOPEND).
Bytes remuxFsb5Vorbis(const Fsb5Sample &sample, const VorbisSetupTable &setups);

// ---- Bank events -------------------------------------------------------------
// The event data of an FMOD Studio bank, as far as the bytes say it (README.md
// "Bank events"). Indices refer to the vectors of BankEvents.

struct BankWaveform
{
    uint32_t image = 0;  // FSB5 image of this bank (findFsb5 order)
    uint32_t sample = 0; // sample index in that image
};

struct BankInstrument
{
    enum class Kind
    {
        Waveform,
        Multi, // plays one playlist entry, picked by weight
    };
    Kind kind = Kind::Waveform;
    Guid guid;
    BankWaveform waveform;                            // Waveform
    std::vector<std::pair<uint32_t, float>> playlist; // Multi: instrument index, weight in percent
    float volumeDb = 0, pitchSemitones = 0;
    float probability = 100; // percent chance that a placement plays at all
    bool loop = false;       // loops its sound until the event stops
    Guid track;              // the event track it plays on (zero: none)
};

struct BankPlacement
{
    uint32_t instrument = 0;
    uint32_t start = 0, length = 0; // timeline frames at 48 kHz
};

struct BankCurvePoint
{
    float x = 0, y = 0;
};

// A property of a track, an event master track or an instrument driven by a
// parameter. Property 0 is volume in dB; other properties are effect settings.
struct BankAutomation
{
    Guid parameter, target;
    uint32_t property = 0;
    std::vector<BankCurvePoint> points; // ascending x
};

struct BankParameter
{
    Guid guid;
    std::string name;
    uint32_t kind = 0; // 0: set by the game; 16: the listener distance
    float minimum = 0, maximum = 1;
};

struct BankTrack
{
    Guid guid;
    float volumeDb = 0;
};

struct BankEvent
{
    Guid guid;
    Guid master; // the event's master track
    std::vector<BankPlacement> placements;
    std::optional<std::pair<uint32_t, uint32_t>> loopRegion; // timeline frames
    float minDistance = 1, maxDistance = 20;
};

struct BankEvents
{
    std::vector<BankEvent> events;
    std::vector<BankInstrument> instruments;
    std::vector<BankTrack> tracks;
    std::vector<BankParameter> parameters;
    std::vector<BankAutomation> automations;
};

BankEvents readBankEvents(ByteView bank);
} // namespace storm::audio_import
