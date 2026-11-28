// The Vorbis setup table generated at build time by the host tool from the pinned libvorbis (CMakeLists.txt).
#include "audio_import/audio_import.hpp"

#include <zlib.h>

namespace storm::audio_import
{
namespace
{
#include "vorbis_setups.inc"
} // namespace

const VorbisSetupTable &VorbisSetupTable::builtIn()
{
    static const VorbisSetupTable table = [] {
        Bytes raw(kRawSize);
        uLongf size = kRawSize;
        if (uncompress(raw.data(), &size, kPacked, sizeof(kPacked)) != Z_OK || size != kRawSize)
            throw ImportError("the built-in Vorbis setup table does not inflate");
        return parse(raw);
    }();
    return table;
}
} // namespace storm::audio_import
