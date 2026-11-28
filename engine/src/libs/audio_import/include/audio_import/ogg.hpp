#pragma once
// Ogg framing (RFC 3533) and the Vorbis comment header, written here because the engine links neither libogg nor
// libvorbis: the remux at run time only frames packets that already exist (README.md "Ogg").

#include "audio_import/audio_import.hpp"

namespace storm::audio_import
{
class OggWriter
{
  public:
    explicit OggWriter(uint32_t serial) : serial_(serial)
    {
    }
    // granule: the position after this packet, or -1 when the packet ends no frame (headers: 0).
    void packet(ByteView data, int64_t granule, bool endOfStream = false);
    // Ends the current page, so the next packet starts a new one (the headers' page).
    void flush();
    Bytes take();

  private:
    void emit(bool continued);
    uint32_t serial_, sequence_ = 0;
    bool started_ = false, continued_ = false, endOfStream_ = false;
    int64_t granule_ = -1;
    std::vector<uint8_t> lacing_;
    Bytes body_, out_;
};

// Vorbis comment header packet: vendor string and TAG=value comments.
Bytes vorbisCommentHeader(const std::vector<std::pair<std::string, std::string>> &comments);
} // namespace storm::audio_import
