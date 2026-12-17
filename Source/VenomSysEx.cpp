#include "VenomSysEx.h"
#include "VenomModel.h"
#include "VenomLibrary.h"

namespace venom
{
namespace
{
    juce::MidiMessage fromFull (const std::vector<juce::uint8>& full)
    {
        jassert (full.size() >= 2 && full.front() == 0xF0 && full.back() == 0xF7);
        return juce::MidiMessage::createSysExMessage (full.data() + 1, (int) full.size() - 2);
    }

    std::vector<juce::uint8> header (juce::uint8 cmd)
    {
        return { 0xF0, 0x00, 0x01, 0x05, 0x21, kDeviceId, cmd };
    }

    juce::uint8 typeByte (ModelType t)
    {
        switch (t) { case ModelType::Single: return 0x01; case ModelType::Multi: return 0x02; case ModelType::Global: return 0x00; }
        return 0x01;
    }
}

int dumpSizeFor (ModelType t)
{
    switch (t) { case ModelType::Single: return 239; case ModelType::Multi: return 210; case ModelType::Global: return 36; }
    return 0;
}

juce::uint8 checksum (const juce::uint8* data, int start, int end)
{
    int sum = 0;
    for (int i = start; i < end; ++i) sum += data[i];
    return (juce::uint8) ((0 - sum) & 0x7F);
}

std::vector<juce::uint8> pack7 (const juce::uint8* data, int size)
{
    std::vector<juce::uint8> out;
    for (int i = 0; i < size; i += 7)
    {
        const int n = juce::jmin (7, size - i);
        juce::uint8 hi = 0;
        for (int x = 0; x < n; ++x) hi |= (juce::uint8) (((data[i + x] >> 7) & 1) << x);
        out.push_back (hi);
        for (int x = 0; x < n; ++x) out.push_back ((juce::uint8) (data[i + x] & 0x7F));
    }
    return out;
}

std::vector<juce::uint8> unpack7 (const juce::uint8* data, int size, int outSize)
{
    std::vector<juce::uint8> out ((size_t) outSize, 0);
    int j = 0;
    for (int i = 0; i < size && j < outSize; i += 8)
    {
        const juce::uint8 hi = data[i];
        for (int x = 0; x < 7 && j + x < outSize && i + x + 1 < size; ++x)
            out[(size_t) (j + x)] = (juce::uint8) ((data[i + x + 1] & 0x7F) | (((hi >> x) & 1) << 7));
        j += 7;
    }
    return out;
}

bool isVenomSysEx (const juce::MidiMessage& m)
{
    if (! m.isSysEx() || m.getSysExDataSize() < 5) return false;
    auto* d = m.getSysExData();
    return d[0] == 0x00 && d[1] == 0x01 && d[2] == 0x05 && d[3] == 0x21;
}

juce::MidiMessage makeParamEdit (ModelType t, int address, int value)
{
    if (t == ModelType::Global && address >= 5) address -= 1; // documented-address bug, see Edisyn
    const juce::uint8 cmd = t == ModelType::Single ? 0x09 : t == ModelType::Multi ? 0x0A : 0x08;
    auto v = header (0x02);
    v.insert (v.end(), { cmd,
                         (juce::uint8) ((address >> 7) & 0x7F), (juce::uint8) (address & 0x7F),
                         (juce::uint8) ((value >> 7) & 0x7F),   (juce::uint8) (value & 0x7F), 0xF7 });
    return fromFull (v);
}

juce::MidiMessage makeRequest (ModelType t)
{
    auto v = header (0x01);
    v.insert (v.end(), { 0x00, typeByte (t), 0x00, 0xF7 });
    return fromFull (v);
}

juce::MidiMessage makeDump (ModelType t, const std::vector<juce::uint8>& data)
{
    auto v = header (0x02);
    v.insert (v.end(), { 0x00, typeByte (t), 0x00 });
    auto packed = pack7 (data.data(), (int) data.size());
    v.insert (v.end(), packed.begin(), packed.end());
    while ((int) v.size() < dumpSizeFor (t) - 2) v.push_back (0x00); // global dump has one pad byte
    v.push_back (checksum (v.data(), 6, (int) v.size()));
    v.push_back (0xF7);
    jassert ((int) v.size() == dumpSizeFor (t));
    return fromFull (v);
}

juce::MidiMessage makeCancel()
{
    auto v = header (0x7D);
    v.push_back (0xF7);
    return fromFull (v);
}

juce::MidiMessage makeSelectPatch (ModelType t, int bank, int number)
{
    const int b = t == ModelType::Multi ? 0x40 + juce::jlimit (0, 1, bank) : juce::jlimit (0, 3, bank);
    auto v = header (0x02);
    v.insert (v.end(), { 0x15, 0x00, 0x0D, (juce::uint8) b, (juce::uint8) juce::jlimit (0, 127, number), 0xF7 });
    return fromFull (v);
}

std::vector<juce::MidiMessage> makeSwitchMode (ModelType t)
{
    std::vector<juce::MidiMessage> out;
    auto a = header (0x02);
    a.insert (a.end(), { 0x15, 0x00, 0x01, 0x00, (juce::uint8) (t == ModelType::Multi ? 1 : 0), 0xF7 });
    out.push_back (fromFull (a));
    if (t == ModelType::Multi)
    {
        auto b = header (0x02);
        b.insert (b.end(), { 0x15, 0x00, 0x02, 0x00, 0x00, 0xF7 });
        out.push_back (fromFull (b));
    }
    return out;
}

std::optional<ParsedDump> parseDump (const juce::MidiMessage& m)
{
    if (! isVenomSysEx (m)) return std::nullopt;
    const auto* raw = m.getRawData();
    const int size = m.getRawDataSize();
    if (size < 14 || raw[0] != 0xF0 || raw[size - 1] != 0xF7) return std::nullopt;
    if (raw[6] != 0x02) return std::nullopt;

    // stored patches (librarian): single 240 bytes with its own layout, multi 210 bytes
    if (raw[7] == 0x01 && size == 240)
    {
        int sum = 0;
        for (int i = 6; i < size - 1; ++i) sum += raw[i];
        ParsedDump p { ModelType::Single, storedToEditSingle (unpack7 (raw + 10, size - 12, 199)), (sum & 0x7F) == 0 };
        p.stored = true; p.bank = juce::jlimit (0, 3, raw[8] - 1); p.number = raw[9];
        return p;
    }
    if (raw[7] == 0x02 && size == 210)
    {
        ParsedDump p { ModelType::Multi, unpack7 (raw + 10, size - 12, 173), true };
        p.stored = true; p.bank = juce::jlimit (0, 1, raw[8] - 1); p.number = raw[9];
        return p;
    }
    if (raw[7] != 0x00) return std::nullopt;

    ModelType t;
    switch (raw[8])
    {
        case 0x01: t = ModelType::Single; break;
        case 0x02: t = ModelType::Multi;  break;
        case 0x00: t = ModelType::Global; break;
        default: return std::nullopt;
    }
    const bool sizeOk = size == dumpSizeFor (t) || (t == ModelType::Global && size >= 33 && size <= 40);
    if (! sizeOk) return std::nullopt;

    int sum = 0;
    for (int i = 6; i < size - 1; ++i) sum += raw[i];

    ParsedDump p { t, unpack7 (raw + 10, size - 12, VenomModel::sizeFor (t)), (sum & 0x7F) == 0 };
    return p;
}
} // namespace venom
