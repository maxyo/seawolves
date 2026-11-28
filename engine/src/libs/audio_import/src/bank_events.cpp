// The event data of an FMOD Studio bank. Every layout here was derived from bank bytes alone (no FMOD code or
// binaries); the chunk notes are in README.md "Bank events". Objects are lists whose chunks begin with the object's
// GUID; arrays are u16 (count << 1 | flag), then u16 element size when the count is not zero.
#include "riff.hpp"

#include <bit>
#include <format>
#include <unordered_map>

namespace storm::audio_import
{
namespace
{
using detail::Reader;

struct Chunk
{
    std::string id;
    ByteView body;
};
struct List
{
    std::string type;
    std::vector<Chunk> chunks;
};

// Every LIST with its direct data chunks, in file order.
void collect(Reader &reader, size_t end, std::vector<List> &lists, size_t owner, int depth)
{
    if (depth > 16)
        reader.fail("RIFF nesting too deep");
    while (reader.position() < end)
    {
        if (end - reader.position() < 8)
            reader.fail("partial RIFF chunk header");
        const std::string id = reader.fourcc();
        const uint32_t size = reader.u32();
        const size_t body = reader.position();
        if (size > end - body)
            reader.fail("RIFF chunk '" + id + "' exceeds its parent");
        if (id == "LIST")
        {
            if (size < 4)
                reader.fail("LIST chunk without a type");
            lists.push_back({reader.fourcc(), {}});
            collect(reader, body + size, lists, lists.size() - 1, depth + 1);
        }
        else
            lists[owner].chunks.push_back({id, reader.take(size)});
        reader.seek(std::min(end, body + size + (size & 1)));
    }
}

Guid guid(Reader &reader)
{
    Guid g;
    const ByteView b = reader.take(16);
    std::copy(b.begin(), b.end(), g.bytes.begin());
    return g;
}

float f32(Reader &reader)
{
    return std::bit_cast<float>(reader.u32());
}

// Returns the element views of an array; an element size other than `size` is an error.
std::vector<ByteView> array(Reader &reader, uint32_t size)
{
    const uint32_t count = reader.u16() >> 1;
    if (count == 0)
        return {};
    const uint16_t element = reader.u16();
    if (element != size)
        reader.fail(std::format("array element size {}, expected {}", element, size));
    std::vector<ByteView> out;
    for (uint32_t i = 0; i < count; ++i)
        out.push_back(reader.take(size));
    return out;
}

const Chunk *find(const List &list, const char *id)
{
    for (const auto &c : list.chunks)
        if (c.id == id)
            return &c;
    return nullptr;
}

const Chunk &require(const List &list, const char *id)
{
    if (const Chunk *c = find(list, id))
        return *c;
    throw ImportError(std::string("FMOD bank: ") + list.type + " list without its " + id + " chunk");
}

// A bus chunk (track or event master): u32, u32, two arrays of effect GUIDs, u16, then the volume in dB.
float busVolume(const List &list)
{
    Reader r(require(list, "BUS ").body, "FMOD bank BUS");
    r.u32();
    r.u32();
    array(r, 16);
    array(r, 16);
    r.u16();
    return f32(r);
}
} // namespace

BankEvents readBankEvents(ByteView bank)
{
    Reader top(bank, "FMOD bank");
    if (top.size() < 12 || top.fourcc() != "RIFF")
        top.fail("not a RIFF file");
    const uint32_t size = top.u32();
    if (size < 4 || size > top.remaining())
        top.fail("RIFF size does not match the file");
    if (top.fourcc() != "FEV ")
        top.fail("RIFF form is not 'FEV '");
    std::vector<List> lists{{"FEV ", {}}};
    collect(top, 8 + size, lists, 0, 0);

    auto key = [](const Guid &g) { return std::string(g.bytes.begin(), g.bytes.end()); };
    BankEvents out;
    std::unordered_map<std::string, uint32_t> instruments, tracks;
    std::unordered_map<std::string, BankWaveform> waveforms;
    std::unordered_map<std::string, std::pair<std::vector<BankPlacement>, std::optional<std::pair<uint32_t, uint32_t>>>>
        timelines;
    std::unordered_map<std::string, std::vector<BankCurvePoint>> curves;
    struct Controller
    {
        Guid target;
        uint32_t property;
        Guid curve;
    };
    std::unordered_map<std::string, Controller> controllers;
    std::vector<std::pair<uint32_t, Guid>> waveformOf;                               // instrument, waveform GUID
    std::vector<std::pair<uint32_t, std::vector<std::pair<Guid, float>>>> playlists; // instrument, entries
    std::vector<std::pair<Guid, std::vector<Guid>>> sheets;                          // parameter, controllers
    std::vector<std::pair<Guid, std::vector<Guid>>> timelineInstruments;             // timeline, placed instruments

    for (const List &list : lists)
    {
        if (list.type == "WAIT" || list.type == "MUIT")
        {
            const bool multi = list.type == "MUIT";
            BankInstrument instrument;
            instrument.kind = multi ? BankInstrument::Kind::Multi : BankInstrument::Kind::Waveform;
            Reader head(require(list, multi ? "MUIB" : "WAIB").body, multi ? "MUIB" : "WAIB");
            instrument.guid = guid(head);
            const uint32_t index = static_cast<uint32_t>(out.instruments.size());
            if (!multi)
                waveformOf.emplace_back(index, guid(head));
            Reader inst(require(list, "INST").body, "INST");
            guid(inst); // owner: the timeline, or zero inside a playlist
            instrument.volumeDb = f32(inst);
            instrument.pitchSemitones = f32(inst);
            instrument.loop = static_cast<int32_t>(inst.u32()) == -1; // loop count, -1: endless
            inst.u32();
            inst.u32();
            instrument.probability = f32(inst);
            inst.seek(84);
            if (inst.u16() != 0x18)
                inst.fail("unexpected instrument track field");
            instrument.track = guid(inst);
            if (multi)
            {
                Reader p(require(list, "PLST").body, "PLST");
                p.u32(); // entry count, repeated by the array
                p.u32(); // playlist mode
                std::vector<std::pair<Guid, float>> entries;
                for (ByteView e : array(p, 20))
                {
                    Reader er(e, "PLST entry");
                    const Guid g = guid(er);
                    entries.emplace_back(g, f32(er));
                }
                playlists.emplace_back(index, std::move(entries));
            }
            instruments[key(instrument.guid)] = index;
            out.instruments.push_back(instrument);
        }
        else if (list.type == "WAVS")
        {
            for (const Chunk &c : list.chunks)
            {
                if (c.id != "WAV ")
                    continue;
                Reader r(c.body, "WAV");
                const Guid g = guid(r);
                r.u32();
                BankWaveform w;
                w.image = r.u16();
                w.sample = r.u16();
                waveforms[key(g)] = w;
            }
        }
        else if (list.type == "TMLN")
        {
            Reader r(require(list, "TLNB").body, "TLNB");
            const Guid g = guid(r);
            std::vector<BankPlacement> placements;
            std::vector<Guid> placed;
            for (int a = 0; a < 2; ++a)
                for (ByteView e : array(r, 24))
                {
                    Reader er(e, "TLNB placement");
                    placed.push_back(guid(er));
                    BankPlacement p;
                    p.start = er.u32();
                    p.length = er.u32();
                    placements.push_back(p);
                }
            r.u16();
            std::optional<std::pair<uint32_t, uint32_t>> loop;
            for (ByteView e : array(r, 26))
            {
                Reader er(e, "TLNB loop region");
                guid(er);
                const uint32_t start = er.u32();
                er.u16();
                const uint32_t end = er.u32();
                if (end <= start)
                    er.fail("empty loop region");
                if (!loop) // later regions belong to transitions; the first one loops
                    loop = std::make_pair(start, end);
            }
            timelines[key(g)] = {std::move(placements), loop};
            timelineInstruments.emplace_back(g, std::move(placed));
        }
        else if (list.type == "GBUS" || list.type == "MBUS")
        {
            Reader r(require(list, list.type == "GBUS" ? "GBSB" : "MBSB").body, "bus");
            const Guid g = guid(r);
            tracks[key(g)] = static_cast<uint32_t>(out.tracks.size());
            out.tracks.push_back({g, busVolume(list)});
        }
        else if (list.type == "PMLO")
        {
            Reader r(require(list, "PMLB").body, "PMLB");
            guid(r);
            const Guid parameter = guid(r);
            std::vector<Guid> ids;
            if (const Chunk *c = find(list, "CTRO"))
            {
                Reader cr(c->body, "CTRO");
                for (ByteView e : array(cr, 16))
                {
                    Reader er(e, "CTRO entry");
                    ids.push_back(guid(er));
                }
            }
            sheets.emplace_back(parameter, std::move(ids));
        }
        else if (list.type == "PARM")
        {
            Reader r(require(list, "PRMB").body, "PRMB");
            BankParameter p;
            p.guid = guid(r);
            p.kind = r.u32();
            r.u32();
            const uint16_t length = r.u16();
            const ByteView name = r.take(length);
            p.name.assign(name.begin(), name.end());
            p.minimum = f32(r);
            p.maximum = f32(r);
            if (!(p.maximum > p.minimum))
                r.fail("parameter '" + p.name + "' has an empty range");
            out.parameters.push_back(std::move(p));
        }
        else if (list.type == "CTRS")
        {
            for (const Chunk &c : list.chunks)
            {
                if (c.id != "CTRL")
                    continue;
                Reader r(c.body, "CTRL");
                const Guid g = guid(r);
                Controller ctl;
                ctl.target = guid(r);
                ctl.curve = guid(r);
                ctl.property = r.u32();
                controllers[key(g)] = ctl;
            }
        }
        else if (list.type == "CRVS")
        {
            for (const Chunk &c : list.chunks)
            {
                if (c.id != "CURV")
                    continue;
                Reader r(c.body, "CURV");
                const Guid g = guid(r);
                guid(r);
                std::vector<BankCurvePoint> points;
                for (ByteView e : array(r, 16))
                {
                    Reader er(e, "CURV point");
                    BankCurvePoint p;
                    p.x = f32(er);
                    p.y = f32(er);
                    if (!points.empty() && p.x < points.back().x)
                        er.fail("curve points out of order");
                    points.push_back(p); // the shape and flag fields are not interpreted (README.md)
                }
                curves[key(g)] = std::move(points);
            }
        }
    }

    for (const auto &[index, waveform] : waveformOf)
    {
        auto it = waveforms.find(key(waveform));
        if (it == waveforms.end())
            throw ImportError("FMOD bank: instrument " + out.instruments[index].guid.toString() +
                              " plays a waveform the bank does not hold");
        out.instruments[index].waveform = it->second;
    }
    for (auto &[index, entries] : playlists)
        for (const auto &[g, weight] : entries)
        {
            auto it = instruments.find(key(g));
            if (it == instruments.end())
                throw ImportError("FMOD bank: playlist of " + out.instruments[index].guid.toString() +
                                  " names an instrument of an unsupported kind: " + g.toString());
            out.instruments[index].playlist.emplace_back(it->second, weight);
        }
    for (const auto &[parameter, ids] : sheets)
        for (const Guid &id : ids)
        {
            auto ctl = controllers.find(key(id));
            if (ctl == controllers.end())
                continue; // a sheet also lists the controllers of objects in other banks
            auto curve = curves.find(key(ctl->second.curve));
            if (curve == curves.end())
                throw ImportError("FMOD bank: automation " + id.toString() + " has no curve");
            out.automations.push_back({parameter, ctl->second.target, ctl->second.property, curve->second});
        }

    for (const List &list : lists)
    {
        if (list.type != "EVNT")
            continue;
        Reader r(require(list, "EVTB").body, "EVTB");
        BankEvent event;
        event.guid = guid(r);
        guid(r);
        const Guid timeline = guid(r);
        guid(r); // input bus
        event.master = guid(r);
        r.seek(r.size() - 8);
        event.minDistance = f32(r);
        event.maxDistance = f32(r);
        const auto t = timelines.find(key(timeline));
        if (t == timelines.end())
            throw ImportError("FMOD bank: event " + event.guid.toString() + " has no timeline");
        const auto placed = std::find_if(timelineInstruments.begin(), timelineInstruments.end(),
                                         [&](const auto &e) { return e.first == timeline; });
        for (size_t i = 0; i < placed->second.size(); ++i)
        {
            auto it = instruments.find(key(placed->second[i]));
            if (it == instruments.end())
                throw ImportError("FMOD bank: event " + event.guid.toString() +
                                  " places an instrument of an unsupported kind: " + placed->second[i].toString());
            BankPlacement p = t->second.first[i];
            p.instrument = it->second;
            event.placements.push_back(p);
        }
        event.loopRegion = t->second.second;
        out.events.push_back(std::move(event));
    }
    return out;
}
} // namespace storm::audio_import
