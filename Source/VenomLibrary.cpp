#include "VenomLibrary.h"
#include "VenomSysEx.h"
#include "VenomModel.h"

namespace venom
{
namespace
{
    constexpr int kEdit = 198, kStored = 199;
    std::vector<juce::uint8> header (juce::uint8 cmd) { return { 0xF0, 0x00, 0x01, 0x05, 0x21, kDeviceId, cmd }; }
    juce::MidiMessage fromFull (const std::vector<juce::uint8>& v) { return juce::MidiMessage::createSysExMessage (v.data() + 1, (int) v.size() - 2); }
}

std::vector<juce::uint8> editToStoredSingle (const std::vector<juce::uint8>& e)
{
    std::vector<juce::uint8> s ((size_t) kStored, 0);
    for (int i = 0; i < 30; ++i) s[(size_t) i] = e[(size_t) i];
    s[30] = e[29];                                            // repeated osc2 waveform
    for (int i = 30; i < 52; ++i) s[(size_t) i + 1] = e[(size_t) i];
    for (int k = 0; k < 16; ++k)
    {
        s[(size_t) (53 + 3 * k)] = e[(size_t) (52 + k)];
        s[(size_t) (54 + 3 * k)] = e[(size_t) (68 + k)];
        s[(size_t) (55 + 3 * k)] = e[(size_t) (84 + k)];
    }
    for (int i = 100; i < kEdit; ++i) s[(size_t) i + 1] = e[(size_t) i];
    s[185] = (juce::uint8) (juce::int8) ((int) e[184] - 64);  // arp octave signed
    return s;
}

std::vector<juce::uint8> storedToEditSingle (const std::vector<juce::uint8>& s)
{
    std::vector<juce::uint8> e ((size_t) kEdit, 0);
    if ((int) s.size() < kStored) return e;
    for (int i = 0; i < 30; ++i) e[(size_t) i] = s[(size_t) i];
    for (int i = 30; i < 52; ++i) e[(size_t) i] = s[(size_t) i + 1];
    for (int k = 0; k < 16; ++k)
    {
        e[(size_t) (52 + k)] = s[(size_t) (53 + 3 * k)];
        e[(size_t) (68 + k)] = s[(size_t) (54 + 3 * k)];
        e[(size_t) (84 + k)] = s[(size_t) (55 + 3 * k)];
    }
    for (int i = 100; i < kEdit; ++i) e[(size_t) i] = s[(size_t) i + 1];
    const int o = (juce::int8) s[185];                         // -4..+4 (or already 60..68)
    e[184] = (juce::uint8) ((o >= 60 && o <= 68) ? o : (o >= -4 && o <= 4 ? 64 + o : 64));
    return e;
}

juce::MidiMessage makeStoredSingleDump (int bank, int number, const std::vector<juce::uint8>& edit)
{
    auto data = editToStoredSingle (edit);
    auto v = header (0x02);
    v.insert (v.end(), { 0x01, (juce::uint8) (juce::jlimit (0, 3, bank) + 1), (juce::uint8) juce::jlimit (0, 127, number) });
    auto packed = pack7 (data.data(), (int) data.size());
    v.insert (v.end(), packed.begin(), packed.end());
    v.push_back (checksum (v.data(), 6, (int) v.size()));
    v.push_back (0xF7);
    jassert (v.size() == 240);
    return fromFull (v);
}

juce::MidiMessage makeStoredMultiDump (int bank, int number, const std::vector<juce::uint8>& data)
{
    auto v = header (0x02);
    v.insert (v.end(), { 0x02, (juce::uint8) (juce::jlimit (0, 1, bank) + 1), (juce::uint8) juce::jlimit (0, 127, number) });
    auto packed = pack7 (data.data(), (int) data.size());
    v.insert (v.end(), packed.begin(), packed.end());
    v.push_back (checksum (v.data(), 6, (int) v.size()));
    v.push_back (0xF7);
    return fromFull (v);
}

juce::MidiMessage makeStoredRequest (ModelType t, int bank, int number)
{
    auto v = header (0x01);
    v.insert (v.end(), { (juce::uint8) (t == ModelType::Multi ? 0x02 : 0x01), (juce::uint8) (bank + 1), (juce::uint8) number, 0xF7 });
    return fromFull (v);
}

juce::MidiMessage makeStoreCommand (ModelType t, int bank, int number)
{
    auto v = header (0x06);
    v.insert (v.end(), { (juce::uint8) (t == ModelType::Multi ? 0x02 : 0x01), (juce::uint8) (bank + 1), (juce::uint8) number, 0xF7 });
    return fromFull (v);
}

bool isWritableBank (ModelType t, int bank) { return t == ModelType::Multi ? bank == 1 : bank >= 2; }

juce::String bankName (ModelType t, int bank)
{
    return (t == ModelType::Multi ? "Multi " : "") + juce::String::charToString ((juce::juce_wchar) ('A' + bank));
}

juce::String nameFromData (ModelType t, const std::vector<juce::uint8>& d)
{
    const int s = VenomModel::nameStartFor (t);
    if (s < 0 || (int) d.size() < s + 10) return {};
    juce::String n;
    for (int i = 0; i < 10; ++i) n << (juce::juce_wchar) juce::jmax (32, (int) (d[(size_t) (s + i)] & 0x7F));
    return n.trimEnd();
}

std::vector<SyxEntry> readSyxFile (const juce::File& f, juce::String& error)
{
    std::vector<SyxEntry> out;
    juce::MemoryBlock mb;
    if (! f.loadFileAsData (mb)) { error = "Could not read the file."; return out; }
    const auto* b = (const juce::uint8*) mb.getData();
    const int n = (int) mb.getSize();
    int skipped = 0;

    for (int i = 0; i < n; ++i)
    {
        if (b[i] != 0xF0) continue;
        int j = i + 1;
        while (j < n && b[j] != 0xF7) ++j;
        if (j >= n) break;
        const int size = j - i + 1;
        const auto* m = b + i;
        i = j;

        const bool venom = size > 12 && m[1] == 0x00 && m[2] == 0x01 && m[3] == 0x05 && m[4] == 0x21 && m[6] == 0x02;
        if (! venom) { ++skipped; continue; }

        SyxEntry e;
        if (m[7] == 0x00 && m[8] == 0x01 && size == 239)       { e.type = ModelType::Single; e.data = unpack7 (m + 10, size - 12, 198); }
        else if (m[7] == 0x00 && m[8] == 0x02 && size == 210)  { e.type = ModelType::Multi;  e.data = unpack7 (m + 10, size - 12, 173); }
        else if (m[7] == 0x01 && size == 240)
        {
            e.type = ModelType::Single; e.bank = juce::jlimit (0, 3, m[8] - 1); e.number = m[9];
            e.data = storedToEditSingle (unpack7 (m + 10, size - 12, 199));
        }
        else if (m[7] == 0x02 && size == 210)
        {
            e.type = ModelType::Multi; e.bank = juce::jlimit (0, 1, m[8] - 1); e.number = m[9];
            e.data = unpack7 (m + 10, size - 12, 173);
        }
        else { ++skipped; continue; }   // arp data, global etc.
        out.push_back (std::move (e));
    }
    if (out.empty())
        error = skipped > 0 ? "No Venom Single or Multi patches found in this file (it has other SysEx)." : "No SysEx data in this file.";
    return out;
}

bool writeSyxFile (const juce::File& f, const std::vector<juce::MidiMessage>& msgs)
{
    f.deleteFile();
    juce::FileOutputStream out (f);
    if (! out.openedOk()) return false;
    for (auto& m : msgs) out.write (m.getRawData(), (size_t) m.getRawDataSize());
    return true;
}
} // namespace venom
