// Round-trip tests for the Venom SysEx + model layer. Run: VenomSysExTest
#include <juce_core/juce_core.h>
#include "../Source/VenomSysEx.h"
#include "../Source/VenomModel.h"
#include "../Source/VenomArp.h"
#include "../Source/VenomLibrary.h"

static int failures = 0;
#define CHECK(cond) do { if (! (cond)) { ++failures; std::cerr << "FAIL: " #cond " (line " << __LINE__ << ")\n"; } } while (0)

int main()
{
    using namespace venom;

    auto m = makeParamEdit (ModelType::Single, 108, 99);
    const auto* r = m.getRawData();
    CHECK (m.getRawDataSize() == 13);
    CHECK (r[6] == 0x02 && r[7] == 0x09 && r[9] == 108 && r[11] == 99);
    auto g = makeParamEdit (ModelType::Global, 5, 3);   // global channel -> address 4
    CHECK (g.getRawData()[7] == 0x08 && g.getRawData()[9] == 4);

    for (auto t : { ModelType::Single, ModelType::Multi, ModelType::Global })
    {
        VenomModel model (t);
        for (size_t i = 0; i < model.bytes.size(); ++i) model.bytes[i] = (juce::uint8) ((i * 37 + 11) & 0xFF);
        auto dump = makeDump (t, model.bytes);
        CHECK (dump.getRawDataSize() == dumpSizeFor (t));
        auto parsed = parseDump (dump);
        CHECK (parsed.has_value());
        if (parsed) { CHECK (parsed->type == t); CHECK (parsed->data == model.bytes); CHECK (parsed->checksumOk); }

        // every parameter: set -> get round trip at min and max
        VenomModel fresh (t);
        for (int i = 0; i < fresh.numDefs; ++i)
            for (int v : { fresh.defs[i].min, fresh.defs[i].max })
            {
                fresh.set (i, v, nullptr);
                if (fresh.get (i) != v) { ++failures; std::cerr << "param " << fresh.defs[i].key << " " << v << " -> " << fresh.get (i) << "\n"; }
            }
        std::cout << "model " << (int) t << ": " << fresh.numDefs << " params\n";
    }

    VenomModel s (ModelType::Single);
    s.setName ("AlienPad", nullptr);
    CHECK (s.getName() == "AlienPad");

    // --- arp patterns: encode/decode, sysex round trip, MIDI file import/export ---
    {
        std::vector<ArpEvent> ev { { 0, ArpEvent::Note, 60, 100 }, { 48, ArpEvent::Note, 60, 0 },
                                   { 96, ArpEvent::Controller, 1, 64 }, { 100, ArpEvent::Bend, 0x12, 0x40 } };
        auto bytes = encodeEvents (ev);
        CHECK (bytes.size() == 20);
        CHECK (bytes[0] == (100 | 0x80) && bytes[1] == 60 && bytes[2] == 0 && bytes[3] == 0);   // note: F1 set
        CHECK (bytes[8] == 64 && bytes[9] == (1 | 0x80) && bytes[10] == 96);                   // CC: F2 set
        auto back = decodeEvents (bytes);
        CHECK (back.size() == 4 && back[2].type == ArpEvent::Controller && back[3].type == ArpEvent::Bend && back[3].b == 0x40);

        ArpHeader h; h.number = 5; h.name = "MyRiff"; h.rootNote = 48;
        auto pd = makeArpPatternDump (-1, h, ev);
        auto p = parseArpDump (pd);
        CHECK (p && p->isPattern && p->stored && p->bank == 1 && p->number == 5);
        if (p) CHECK (decodeEvents (p->data).size() == 4);
        auto hd = makeArpHeaderDump (0, h);
        CHECK (hd.getRawDataSize() == 35);
        auto ph = parseArpDump (hd);
        CHECK (ph && ! ph->isPattern && ! ph->stored);
        if (ph) { auto h2 = decodeHeader (ph->data); CHECK (h2.name == "MyRiff" && h2.rootNote == 48 && h2.number == 5); }

        // MIDI file at 480 ppq -> import at 96 ppq
        juce::MidiMessageSequence seq;
        for (int i = 0; i < 16; ++i)
        {
            seq.addEvent (juce::MidiMessage::noteOn (1, 48 + (i % 4) * 3, (juce::uint8) 90), i * 240);
            seq.addEvent (juce::MidiMessage::noteOff (1, 48 + (i % 4) * 3), i * 240 + 200);
        }
        seq.addEvent (juce::MidiMessage::noteOn (2, 30, (juce::uint8) 90), 0);   // other channel
        seq.addEvent (juce::MidiMessage::noteOff (2, 30), 100);
        juce::MidiFile mf; mf.setTicksPerQuarterNote (480); mf.addTrack (seq);
        auto f = juce::File::createTempFile (".mid");
        { juce::FileOutputStream out (f); mf.writeTo (out); }
        ImportOptions o; o.channel = 1;
        auto r = importMidiFile (f, o);
        CHECK (r.ok && r.events.size() == 32);
        if (r.ok) { CHECK (r.events[0].time == 0 && r.events[1].time == 40 && r.events.back().time == 15 * 48 + 40); CHECK (r.lowestNote == 48); }
        o.channel = 0; o.eighths = true; o.lengthCount = 4;   // 4 eighths = 192 ticks
        auto r2 = importMidiFile (f, o);
        CHECK (r2.lengthTicks == 192);
        for (auto& e : r2.events) CHECK (e.time < 192);
        auto f2 = juce::File::createTempFile (".mid");
        CHECK (exportMidiFile (r.events, f2, "x"));
        ImportOptions o3;
        auto r3 = importMidiFile (f2, o3);
        CHECK (r3.events.size() == r.events.size());
        f.deleteFile(); f2.deleteFile();
        std::cout << "arp: ok\n";
    }

    // --- librarian: stored single layout round trip, files ---
    {
        std::vector<juce::uint8> e (198);
        for (int i = 0; i < 198; ++i) e[(size_t) i] = (juce::uint8) ((i * 7 + 3) & 0x7F);
        e[184] = 62;                                   // arp octave -2
        auto s = editToStoredSingle (e);
        CHECK (s.size() == 199 && s[30] == s[29] && s[54] == e[68] && s[55] == e[84] && s[56] == e[53]);
        CHECK ((juce::int8) s[185] == -2);
        CHECK (storedToEditSingle (s) == e);
        auto m = makeStoredSingleDump (2, 17, e);
        CHECK (m.getRawDataSize() == 240);
        auto pd = parseDump (m);
        CHECK (pd && pd->stored && pd->bank == 2 && pd->number == 17 && pd->data == e && pd->checksumOk);

        std::vector<juce::uint8> mu (173, 5);
        auto f = juce::File::createTempFile (".syx");
        CHECK (writeSyxFile (f, { makeStoredSingleDump (3, 0, e), makeStoredSingleDump (3, 1, e), makeDump (ModelType::Multi, mu) }));
        juce::String err;
        auto entries = readSyxFile (f, err);
        CHECK (entries.size() == 3 && entries[1].number == 1 && entries[1].bank == 3 && entries[1].data == e && entries[2].type == ModelType::Multi);
        auto sm = makeStoredMultiDump (1, 9, mu);
        auto pm = parseDump (sm);
        CHECK (pm && pm->stored && pm->type == ModelType::Multi && pm->number == 9 && pm->data == mu);
        CHECK (makeStoreCommand (ModelType::Single, 2, 5).getRawData()[6] == 0x06);
        f.deleteFile();
        std::cout << "library: ok\n";
    }

    std::cout << (failures == 0 ? "All SysEx tests passed\n" : "SysEx tests FAILED\n");
    return failures == 0 ? 0 : 1;
}
