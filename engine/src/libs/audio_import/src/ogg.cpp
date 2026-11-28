// Ogg pages per RFC 3533: 27-byte header, lacing values, CRC-32 with polynomial 0x04c11db7 (not zlib's reflected one).
#include "audio_import/ogg.hpp"

#include <array>

namespace storm::audio_import
{
namespace
{
// A page closes once its body reaches this size, as libogg's pageout does (4096).
constexpr size_t kPageBody = 4096;

uint32_t oggCrc(const Bytes &page)
{
    static const auto table = [] {
        std::array<uint32_t, 256> t{};
        for (uint32_t i = 0; i < 256; ++i)
        {
            uint32_t r = i << 24;
            for (int b = 0; b < 8; ++b)
                r = r & 0x80000000u ? r << 1 ^ 0x04c11db7u : r << 1;
            t[i] = r;
        }
        return t;
    }();
    uint32_t crc = 0;
    for (const uint8_t byte : page)
        crc = crc << 8 ^ table[(crc >> 24 ^ byte) & 0xff];
    return crc;
}

void put32(Bytes &out, uint32_t value)
{
    for (int i = 0; i < 4; ++i)
        out.push_back(static_cast<uint8_t>(value >> 8 * i));
}
} // namespace

void OggWriter::emit(bool continued)
{
    Bytes page{'O', 'g', 'g', 'S', 0};
    uint8_t flags = continued_ ? 1 : 0;
    if (!started_)
        flags |= 2;
    if (endOfStream_)
        flags |= 4;
    page.push_back(flags);
    put32(page, static_cast<uint32_t>(granule_));
    put32(page, static_cast<uint32_t>(static_cast<uint64_t>(granule_) >> 32));
    put32(page, serial_);
    put32(page, sequence_++);
    put32(page, 0); // CRC, filled below
    page.push_back(static_cast<uint8_t>(lacing_.size()));
    page.insert(page.end(), lacing_.begin(), lacing_.end());
    page.insert(page.end(), body_.begin(), body_.end());
    const uint32_t crc = oggCrc(page);
    for (int i = 0; i < 4; ++i)
        page[22 + i] = static_cast<uint8_t>(crc >> 8 * i);
    out_.insert(out_.end(), page.begin(), page.end());
    started_ = true;
    continued_ = continued;
    granule_ = -1;
    lacing_.clear();
    body_.clear();
}

void OggWriter::packet(ByteView data, int64_t granule, bool endOfStream)
{
    size_t left = data.size();
    const uint8_t *p = data.data();
    for (;;)
    {
        // A packet is a run of 255-byte segments ended by a shorter one (possibly 0).
        const size_t segment = std::min<size_t>(left, 255);
        lacing_.push_back(static_cast<uint8_t>(segment));
        body_.insert(body_.end(), p, p + segment);
        p += segment;
        left -= segment;
        const bool done = segment < 255;
        if (done)
        {
            granule_ = granule;
            endOfStream_ = endOfStream;
        }
        if (lacing_.size() == 255 || (body_.size() >= kPageBody && !done))
            emit(!done);
        if (done)
            break;
    }
    if (body_.size() >= kPageBody || endOfStream)
        emit(false);
}

void OggWriter::flush()
{
    if (!lacing_.empty())
        emit(false);
}

Bytes OggWriter::take()
{
    flush();
    return std::move(out_);
}

Bytes vorbisCommentHeader(const std::vector<std::pair<std::string, std::string>> &comments)
{
    const std::string vendor = "storm audio_import";
    Bytes out{3, 'v', 'o', 'r', 'b', 'i', 's'};
    put32(out, static_cast<uint32_t>(vendor.size()));
    out.insert(out.end(), vendor.begin(), vendor.end());
    put32(out, static_cast<uint32_t>(comments.size()));
    for (const auto &[tag, value] : comments)
    {
        const std::string entry = tag + "=" + value;
        put32(out, static_cast<uint32_t>(entry.size()));
        out.insert(out.end(), entry.begin(), entry.end());
    }
    out.push_back(1); // framing bit
    return out;
}
} // namespace storm::audio_import
