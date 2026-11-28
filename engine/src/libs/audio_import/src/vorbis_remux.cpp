// FSB5 Vorbis -> Ogg Vorbis. The packet framing (u16 size + packet, 0 ends)
// and granule rule follow python-fsb5 (MIT, Simon Pinfold); see README.md.
#include "audio_import/ogg.hpp"
#include "audio_import/reader.hpp"

#include <bit>
#include <format>
#include <zlib.h>

namespace storm::audio_import
{
namespace
{
Bytes identificationHeader(uint32_t channels, uint32_t rate, uint8_t blockSizes)
{
    Bytes out{1, 'v', 'o', 'r', 'b', 'i', 's', 0, 0, 0, 0, static_cast<uint8_t>(channels)};
    for (int i = 0; i < 4; ++i)
        out.push_back(static_cast<uint8_t>(rate >> 8 * i));
    out.resize(out.size() + 12); // maximum, nominal and minimum bitrate: unset
    out.push_back(blockSizes);
    out.push_back(1); // framing bit
    return out;
}
} // namespace

uint32_t crc32(ByteView data)
{
    // crc32_z is missing from Android's platform zlib before API 28: feed crc32 in uInt-sized pieces.
    uLong crc = ::crc32(0, nullptr, 0);
    for (size_t at = 0; at < data.size();)
    {
        const uInt piece = static_cast<uInt>(std::min<size_t>(data.size() - at, 1u << 30));
        crc = ::crc32(crc, data.data() + at, piece);
        at += piece;
    }
    return static_cast<uint32_t>(crc);
}

void VorbisSetupTable::add(VorbisSetup setup)
{
    const uint32_t crc = crc32(setup.setup);
    auto [it, added] = setups_.try_emplace({setup.channels, crc}, setup);
    if (!added && (it->second.setup != setup.setup || it->second.blockFlags != setup.blockFlags ||
                   it->second.blockSizeExponents != setup.blockSizeExponents))
        throw ImportError(std::format("two different Vorbis setups share the CRC {:08x}", crc));
}

VorbisSetupTable VorbisSetupTable::parse(ByteView raw)
{
    VorbisSetupTable table;
    detail::Reader r(raw, "Vorbis setup table");
    while (r.remaining() != 0)
    {
        VorbisSetup s;
        s.channels = r.u8();
        s.blockSizeExponents = r.u8();
        const uint8_t modes = r.u8();
        for (uint8_t m = 0; m < modes; ++m)
            s.blockFlags.push_back(r.u8() != 0);
        const ByteView setup = r.take(r.u32());
        s.setup.assign(setup.begin(), setup.end());
        table.add(std::move(s));
    }
    return table;
}

const VorbisSetup &VorbisSetupTable::find(uint32_t channels, uint32_t setupCrc) const
{
    if (auto it = setups_.find({channels, setupCrc}); it != setups_.end())
        return it->second;
    throw ImportError(std::format("no Vorbis setup with CRC {:08x} for {} channels in the table of {} setups", setupCrc,
                                  channels, setups_.size()));
}

Bytes remuxFsb5Vorbis(const Fsb5Sample &sample, const VorbisSetupTable &setups)
{
    const std::string what = "FSB5 Vorbis sample '" + sample.name + "'";
    if (!sample.vorbisSetupCrc)
        throw ImportError(what + " has no VORBISDATA chunk");
    const VorbisSetup &setup = setups.find(sample.channels, *sample.vorbisSetupCrc);
    const unsigned modeBits = std::bit_width(setup.blockFlags.size() - 1);

    std::vector<std::pair<std::string, std::string>> comments{{"TITLE", sample.name}};
    if (sample.loop)
    {
        comments.emplace_back("LOOPSTART", std::to_string(sample.loop->first));
        comments.emplace_back("LOOPEND", std::to_string(sample.loop->second));
    }

    // Audio packets: u16 little-endian size, payload; size 0 or the end stops.
    std::vector<ByteView> packets;
    detail::Reader reader(sample.data, what.c_str());
    while (reader.remaining() >= 2)
    {
        const uint16_t size = reader.u16();
        if (size == 0)
            break;
        packets.push_back(reader.take(size));
    }
    if (packets.empty())
        throw ImportError(what + " contains no audio packets");

    OggWriter writer(crc32(ByteView(reinterpret_cast<const uint8_t *>(sample.name.data()), sample.name.size())));
    writer.packet(identificationHeader(sample.channels, sample.frequency, setup.blockSizeExponents), 0);
    writer.flush(); // the identification header has the first page to itself
    writer.packet(vorbisCommentHeader(comments), 0);
    writer.packet(setup.setup, 0);
    writer.flush();

    int64_t granule = 0;
    uint32_t previousBlock = 0;
    for (size_t i = 0; i < packets.size(); ++i)
    {
        const ByteView packet = packets[i];
        const uint32_t mode = (packet[0] >> 1) & ((1u << modeBits) - 1);
        if ((packet[0] & 1) != 0 || mode >= setup.blockFlags.size())
            throw ImportError(what + ": audio packet " + std::to_string(i) + " is not a valid Vorbis audio packet");
        const uint32_t block =
            1u << (setup.blockFlags[mode] ? setup.blockSizeExponents >> 4 : setup.blockSizeExponents & 15);
        if (previousBlock != 0)
            granule += (previousBlock + block) / 4;
        previousBlock = block;
        const bool last = i + 1 == packets.size();
        if (last)
        {
            // The encoder pads the final block; the FSB5 header holds the exact length.
            if (sample.sampleCount > granule)
                throw ImportError(what + ": FSB5 length " + std::to_string(sample.sampleCount) +
                                  " exceeds the decodable " + std::to_string(granule) + " frames");
            granule = sample.sampleCount;
        }
        writer.packet(packet, granule, last);
    }
    return writer.take();
}
} // namespace storm::audio_import
