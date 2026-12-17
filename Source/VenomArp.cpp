#include "VenomArp.h"
#include "VenomSysEx.h"
#include <map>
#include <set>

namespace venom
{
//==============================================================================
std::vector<juce::uint8> encodeEvents (const std::vector<ArpEvent>& events)
{
    std::vector<juce::uint8> out;
    for (auto& e : events)
    {
        if ((int) out.size() + 8 > kMaxPatternBytes) break;   // leave room for end marker
        const int f1 = (e.type == ArpEvent::Note || e.type == ArpEvent::Bend) ? 1 : 0;
        const int f2 = (e.type == ArpEvent::Controller || e.type == ArpEvent::Bend) ? 1 : 0;
        const int t = juce::jlimit (0, 65535, e.time);
        out.push_back ((juce::uint8) ((e.b & 0x7F) | (f1 << 7)));
        out.push_back ((juce::uint8) ((e.a & 0x7F) | (f2 << 7)));
        out.push_back ((juce::uint8) (t & 0xFF));
        out.push_back ((juce::uint8) ((t >> 8) & 0xFF));
    }
    out.insert (out.end(), { 0, 0, 0, 0 });
    return out;
}

std::vector<ArpEvent> decodeEvents (const std::vector<juce::uint8>& d)
{
    std::vector<ArpEvent> ev;
    for (size_t i = 0; i + 3 < d.size(); i += 4)
    {
        const int type = ((d[i + 1] >> 7) << 1) | (d[i] >> 7);
        const int time = d[i + 2] | (d[i + 3] << 8);
        if (type == 0) break;                 // end marker
        if (time >= 768) continue;            // Venom firmware junk marker (see Edisyn)
        ev.push_back ({ time, type, d[i + 1] & 0x7F, d[i] & 0x7F });
    }
    return ev;
}

std::vector<juce::uint8> encodeHeader (const ArpHeader& h)
{
    std::vector<juce::uint8> d (20, 0);
    d[0] = h.enable ? 127 : 0;
    d[1] = h.sourceSingle ? 127 : 0;
    d[2] = (juce::uint8) juce::jlimit (0, 1, h.bank);
    d[3] = (juce::uint8) juce::jlimit (0, 127, h.number);
    d[4] = (juce::uint8) juce::jlimit (0, 2, h.mode);
    d[5] = (juce::uint8) juce::jlimit (0, 6, h.noteOrder);
    d[6] = (juce::uint8) juce::jlimit (60, 68, h.octave);
    d[7] = h.bipolar ? 127 : 0;
    d[8] = h.latch ? 127 : 0;
    d[9] = (juce::uint8) juce::jlimit (0, 127, h.rootNote);
    auto name = h.name.paddedRight (' ', 10).substring (0, 10);
    for (int i = 0; i < 10; ++i)
    {
        int c = (int) name[i];
        d[(size_t) (10 + i)] = (juce::uint8) ((c < 32 || c > 126) ? ' ' : c);
    }
    return d;
}

ArpHeader decodeHeader (const std::vector<juce::uint8>& d)
{
    ArpHeader h;
    if (d.size() < 20) return h;
    h.enable = d[0] >= 64;
    h.sourceSingle = d[1] >= 64;
    h.bank = d[2] & 1;
    h.number = d[3] & 0x7F;
    h.mode = juce::jlimit (0, 2, (int) d[4]);
    h.noteOrder = juce::jlimit (0, 6, (int) d[5]);
    h.octave = d[6] == 0 ? 64 : juce::jlimit (60, 68, (int) d[6]);
    h.bipolar = d[7] >= 64;
    h.latch = d[8] >= 64;
    h.rootNote = d[9] & 0x7F;
    juce::String n;
    for (int i = 10; i < 20; ++i) n << (juce::juce_wchar) juce::jmax (32, (int) (d[(size_t) i] & 0x7F));
    h.name = n.trimEnd();
    return h;
}

//==============================================================================
namespace
{
    juce::MidiMessage build (std::initializer_list<juce::uint8> addr, const std::vector<juce::uint8>& data)
    {
        std::vector<juce::uint8> v { 0xF0, 0x00, 0x01, 0x05, 0x21, kDeviceId, 0x02 };
        v.insert (v.end(), addr);
        auto packed = pack7 (data.data(), (int) data.size());
        v.insert (v.end(), packed.begin(), packed.end());
        v.push_back (checksum (v.data(), 6, (int) v.size()));
        v.push_back (0xF7);
        return juce::MidiMessage::createSysExMessage (v.data() + 1, (int) v.size() - 2);
    }
}

juce::MidiMessage makeArpHeaderDump (int target, const ArpHeader& h)
{
    const auto data = encodeHeader (h);
    if (target < 0) return build ({ 0x03, (juce::uint8) (h.bank + 1), (juce::uint8) h.number }, data);
    return build ({ 0x00, (juce::uint8) (0x08 + juce::jlimit (0, 4, target)), 0x00 }, data);
}

juce::MidiMessage makeArpPatternDump (int target, const ArpHeader& h, const std::vector<ArpEvent>& ev)
{
    const auto data = encodeEvents (ev);
    if (target < 0) return build ({ 0x04, (juce::uint8) (h.bank + 1), (juce::uint8) h.number }, data);
    return build ({ 0x00, (juce::uint8) (0x0D + juce::jlimit (0, 4, target)), 0x00 }, data);
}

juce::MidiMessage makeArpRequest (bool pattern, int target, int bank, int number)
{
    juce::uint8 a1, a2, a3;
    if (target < 0) { a1 = pattern ? 0x04 : 0x03; a2 = (juce::uint8) (bank + 1); a3 = (juce::uint8) number; }
    else            { a1 = 0x00; a2 = (juce::uint8) ((pattern ? 0x0D : 0x08) + target); a3 = 0x00; }
    const juce::uint8 msg[] = { 0x00, 0x01, 0x05, 0x21, kDeviceId, 0x01, a1, a2, a3 };
    return juce::MidiMessage::createSysExMessage (msg, (int) sizeof (msg));
}

std::optional<ParsedArp> parseArpDump (const juce::MidiMessage& m)
{
    if (! isVenomSysEx (m)) return std::nullopt;
    const auto* raw = m.getRawData();
    const int size = m.getRawDataSize();
    if (size < 14 || raw[6] != 0x02) return std::nullopt;

    ParsedArp p;
    if (raw[7] == 0x03 || raw[7] == 0x04)
    {
        p.isPattern = raw[7] == 0x04;
        p.stored = true;
        p.bank = juce::jlimit (0, 1, raw[8] - 1);
        p.number = raw[9];
    }
    else if (raw[7] == 0x00 && raw[8] >= 0x08 && raw[8] <= 0x11)
    {
        p.isPattern = raw[8] >= 0x0D;
        p.editBuffer = raw[8] - (p.isPattern ? 0x0D : 0x08);
    }
    else return std::nullopt;

    const int n = size - 12;
    const int outSize = (n / 8) * 7 + juce::jmax (0, (n % 8) - 1);
    p.data = unpack7 (raw + 10, n, outSize);
    return p;
}

//==============================================================================
ImportResult importMidiFile (const juce::File& file, const ImportOptions& o)
{
    ImportResult r;
    juce::FileInputStream in (file);
    juce::MidiFile mf;
    if (! in.openedOk() || ! mf.readFrom (in)) { r.warnings.add ("Could not read this MIDI file."); return r; }

    const int ppq = mf.getTimeFormat();
    if (ppq <= 0) { r.warnings.add ("This MIDI file uses SMPTE timing, which can't be imported."); return r; }
    if (ppq != 96) r.warnings.add ("File uses " + juce::String (ppq) + " ppq; converted to the Venom's 96 ppq.");

    juce::MidiMessageSequence all;
    for (int t = 0; t < mf.getNumTracks(); ++t)
        all.addSequence (*mf.getTrack (t), 0.0);
    all.updateMatchedPairs();

    r.lengthTicks = juce::jlimit (24, 768, o.lengthCount * (o.eighths ? 48 : 96));
    const double startTick = (double) (o.startBar - 1) * 4.0 * ppq;
    const double endTick = startTick + r.lengthTicks * ppq / 96.0;

    auto toVenom = [&] (double tick)
    {
        int t = (int) std::floor ((tick - startTick) * 96.0 / ppq + 0.5);
        if (o.quantizeTicks > 0) t = ((t + o.quantizeTicks / 2) / o.quantizeTicks) * o.quantizeTicks;
        return t;
    };

    std::vector<ArpEvent> ev;
    std::set<int> controllers;
    bool droppedCC = false, cutNotes = false;

    for (int i = 0; i < all.getNumEvents(); ++i)
    {
        const auto* e = all.getEventPointer (i);
        const auto& m = e->message;
        if (o.channel > 0 && m.getChannel() != o.channel) continue;
        const double tick = m.getTimeStamp();

        if (m.isNoteOn())
        {
            if (tick < startTick || tick >= endTick) continue;
            int t = toVenom (tick);
            if (t >= r.lengthTicks) continue;
            ev.push_back ({ juce::jmax (0, t), ArpEvent::Note, m.getNoteNumber(), juce::jmax (1, (int) m.getVelocity()) });
            // matching note off (clipped to the pattern end)
            double offTick = e->noteOffObject != nullptr ? e->noteOffObject->message.getTimeStamp() : tick + ppq / 4.0;
            int toff = toVenom (offTick);
            if (toff >= r.lengthTicks) { toff = r.lengthTicks - 1; cutNotes = true; }
            if (toff <= t) toff = juce::jmin (t + 1, r.lengthTicks - 1);
            ev.push_back ({ toff, ArpEvent::Note, m.getNoteNumber(), 0 });
            r.lowestNote = r.lowestNote < 0 ? m.getNoteNumber() : juce::jmin (r.lowestNote, m.getNoteNumber());
        }
        else if (o.includeControllers && (m.isController() || m.isPitchWheel()))
        {
            if (tick < startTick || tick >= endTick) continue;
            const int key = m.isPitchWheel() ? 1000 : m.getControllerNumber();
            if (! m.isPitchWheel() && (key == 0 || key == 32 || key >= 120)) continue; // bank select / mode msgs
            if (! controllers.count (key) && controllers.size() >= 5) { droppedCC = true; continue; }
            controllers.insert (key);
            const int t = juce::jlimit (0, r.lengthTicks - 1, toVenom (tick));
            if (m.isPitchWheel())
            {
                const int v = m.getPitchWheelValue();
                ev.push_back ({ t, ArpEvent::Bend, v & 0x7F, (v >> 7) & 0x7F });
            }
            else
                ev.push_back ({ t, ArpEvent::Controller, m.getControllerNumber(), m.getControllerValue() });
        }
    }

    // sort: by time, note-offs before note-ons at the same tick
    std::stable_sort (ev.begin(), ev.end(), [] (const ArpEvent& x, const ArpEvent& y)
    {
        if (x.time != y.time) return x.time < y.time;
        auto rank = [] (const ArpEvent& e) { return e.type == ArpEvent::Note ? (e.b == 0 ? 0 : 2) : 1; };
        return rank (x) < rank (y);
    });

    const int maxEvents = kMaxPatternBytes / 4 - 1;
    if ((int) ev.size() > maxEvents)
    {
        r.warnings.add ("Too many events (" + juce::String ((int) ev.size()) + "); only the first " + juce::String (maxEvents) + " fit.");
        ev.resize ((size_t) maxEvents);
    }
    if (droppedCC) r.warnings.add ("The Venom allows max 5 different controllers per pattern; extra ones were dropped.");
    if (cutNotes)  r.warnings.add ("Some notes were longer than the pattern and were shortened.");
    if (ev.empty()) r.warnings.add ("No notes found in that range / channel.");

    r.events = std::move (ev);
    r.ok = ! r.events.empty();
    return r;
}

bool exportMidiFile (const std::vector<ArpEvent>& ev, const juce::File& file, const juce::String& trackName)
{
    juce::MidiMessageSequence seq;
    auto name = juce::MidiMessage::textMetaEvent (3, trackName);
    seq.addEvent (name, 0);
    seq.addEvent (juce::MidiMessage::tempoMetaEvent (500000), 0);
    seq.addEvent (juce::MidiMessage::timeSignatureMetaEvent (4, 4), 0);
    int last = 0;
    for (auto& e : ev)
    {
        juce::MidiMessage m;
        if (e.type == ArpEvent::Note)
            m = e.b > 0 ? juce::MidiMessage::noteOn (1, e.a, (juce::uint8) e.b) : juce::MidiMessage::noteOff (1, e.a);
        else if (e.type == ArpEvent::Controller)
            m = juce::MidiMessage::controllerEvent (1, e.a, e.b);
        else
            m = juce::MidiMessage::pitchWheel (1, e.a | (e.b << 7));
        seq.addEvent (m, e.time);
        last = juce::jmax (last, e.time);
    }
    seq.addEvent (juce::MidiMessage::endOfTrack(), juce::jmax (768, last + 1));
    seq.updateMatchedPairs();

    juce::MidiFile mf;
    mf.setTicksPerQuarterNote (96);
    mf.addTrack (seq);
    file.deleteFile();
    juce::FileOutputStream out (file);
    return out.openedOk() && mf.writeTo (out);
}
} // namespace venom
