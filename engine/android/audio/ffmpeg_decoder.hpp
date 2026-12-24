#pragma once
#include "miniaudio.h"
#include <string>
namespace storm_audio
{
// Why the FFmpeg backend declined a file: the user data (ma_decoder_config::pCustomBackendUserData) a caller may hand
// to it. The backend writes the reason there, naming the container or the codec.
struct FfmpegRefusal
{
    std::string reason;
};
// A miniaudio decoding backend on the engine's FFmpeg for the containers and codecs miniaudio's own decoders do not
// open (WMA in ASF, Matroska/WebM audio, AVI audio). It recognises a file by its content. Give it to
// ma_decoder_config::ppCustomBackendVTables and to ma_resource_manager_config::ppCustomDecodingBackendVTables:
// miniaudio tries it after its own decoders (tools/android/patches/miniaudio-0.11.23-custom-decoders-last.patch), so
// files they open are opened as without it.
//
// The sound is the file's first audio stream, f32 at its own rate and channel count. Its length is the length the
// container declares; reads deliver exactly that many frames (a decoder that ends early is padded with silence, one
// that runs on is cut), so length, cursor, seek and loop agree. A seek decodes forward from the cursor or from the
// start: sample exact, at the cost of the distance.
ma_decoding_backend_vtable *ffmpegDecodingBackend();
} // namespace storm_audio
