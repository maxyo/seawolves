#pragma once
// The host tool's libvorbis encoder parts: the Vorbis setup table and WAV encoding (README.md).

#include "audio_import/audio_import.hpp"

namespace storm::audio_import
{
// Every distinct setup header the pinned libvorbis encoder makes for these channel counts and rates over its whole
// quality range (-0.1 .. 1.0 in hundredths).
std::vector<VorbisSetup> generateVorbisSetups(std::span<const uint32_t> channels, std::span<const uint32_t> rates);

// The formats of the built-in table: every FSB5 Vorbis sample of the banks seen is mono or stereo at 48 kHz, and
// libvorbis makes the same setups at 44.1 and 48 kHz; other formats fail naming their CRC.
inline constexpr uint32_t kTableChannels[] = {1, 2};
inline constexpr uint32_t kTableRates[] = {44100, 48000};

// The table as C++ initialisers for vorbis_setups.inc (VorbisSetupTable::builtIn).
std::string vorbisSetupSource(const std::vector<VorbisSetup> &setups);

struct WavInfo
{
    uint32_t channels = 0;
    uint32_t rate = 0;
    uint32_t bitsPerSample = 0;
    bool isFloat = false;
    uint64_t frames = 0;
};

WavInfo readWavInfo(ByteView wav);

// RIFF/WAVE PCM 8/16/24/32-bit integer or 32-bit float (also
// WAVE_FORMAT_EXTENSIBLE with those subformats) encoded with libvorbis VBR.
// quality is libvorbis' -0.1..1.0 scale.
Bytes encodeWavToVorbis(ByteView wav, float quality);
} // namespace storm::audio_import
