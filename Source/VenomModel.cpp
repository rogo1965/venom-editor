#include "VenomModel.h"
#include "VenomDefs.h"

namespace venom
{
int VenomModel::sizeFor (ModelType t)
{
    switch (t) { case ModelType::Single: return 198; case ModelType::Multi: return 173; case ModelType::Global: return 20; }
    return 0;
}

int VenomModel::nameStartFor (ModelType t)
{
    switch (t) { case ModelType::Single: return 188; case ModelType::Multi: return 163; case ModelType::Global: return -1; }
    return -1;
}

VenomModel::VenomModel (ModelType t) : type (t), bytes ((size_t) sizeFor (t), 0)
{
    switch (t)
    {
        case ModelType::Single: defs = kSingleDefs; numDefs = kSingleDefsCount; break;
        case ModelType::Multi:  defs = kMultiDefs;  numDefs = kMultiDefsCount;  break;
        case ModelType::Global: defs = kGlobalDefs; numDefs = kGlobalDefsCount; break;
    }
    for (int i = 0; i < numDefs; ++i)
        set (i, defaultValue (i), nullptr);
    if (t == ModelType::Single) bytes[24] |= 0x40;
    if (t != ModelType::Global) setName ("Init", nullptr);
}

int VenomModel::defaultValue (int i) const
{
    const auto& d = defs[i];
    if (d.kind == Kind::Int && d.offset > d.min && d.offset <= d.max) return d.offset; // centre detents
    if (juce::String (d.key).endsWith ("volume") || juce::String (d.key) == "progvolume") return juce::jmin (100, d.max);
    if (juce::String (d.key).endsWith ("sustain")) return 127;
    return d.min;
}

int VenomModel::indexOf (const juce::String& key) const
{
    for (int i = 0; i < numDefs; ++i)
        if (key == defs[i].key) return i;
    return -1;
}

static int processArpOctave (juce::uint8 raw)
{
    const int o = (juce::int8) raw;
    if (o >= 60 && o <= 68) return o;
    if (o >= -4 && o <= 4) return 64 + o;
    return 64;
}

int VenomModel::get (int i) const
{
    const auto& d = defs[i];
    const auto b = [this] (int idx) { return (int) bytes[(size_t) idx]; };
    int v = 0;
    switch (d.enc)
    {
        case Enc::Plain:       v = d.kind == Kind::Bool ? (b (d.raw) != 0 ? 1 : 0) : b (d.raw); break;
        case Enc::Bool127:     v = b (d.raw) >= 64 ? 1 : 0; break;
        case Enc::Bit:         v = ((b (d.raw) >> d.bit) & 1) ^ (d.invert ? 1 : 0); break;
        case Enc::Cutoff14:    v = ((b (d.raw) & 0x7F) << 7) | (b (d.raw2) & 0x7F); break;
        case Enc::ModDest:     v = b (d.raw) >= 64 ? b (d.raw) - 64 + 18 : b (d.raw); break;
        case Enc::ArpOct:      v = processArpOctave (bytes[(size_t) d.raw]); break;
        case Enc::MultiArpSrc: v = b (d.raw) == 0x7F ? 0 : (((b (d.raw2) >> 2) & 1) ? 1 : 2); break;
        case Enc::Tempo16:     v = (b (d.raw) << 8) | b (d.raw2); break;
    }
    return juce::jlimit (d.min, d.max, v);
}

void VenomModel::set (int i, int value, std::vector<RawEdit>* edits)
{
    const auto& d = defs[i];
    const int v = juce::jlimit (d.min, d.max, value);
    auto put = [this, edits] (int idx, int val)
    {
        bytes[(size_t) idx] = (juce::uint8) (val & 0xFF);
        if (edits) edits->push_back ({ idx, val });
    };

    switch (d.enc)
    {
        case Enc::Plain:   put (d.raw, v); break;
        case Enc::Bool127: put (d.raw, v ? 127 : 0); break;
        case Enc::Bit:
        {
            int byte = bytes[(size_t) d.raw];
            const int bitVal = (v ? 1 : 0) ^ (d.invert ? 1 : 0);
            byte = (byte & ~(1 << d.bit)) | (bitVal << d.bit);
            if (type == ModelType::Single && d.raw == 24) byte |= 0x40; // oscflags: bit 6 always set
            put (d.raw, byte & 0x7F);
            break;
        }
        case Enc::Cutoff14: put (d.raw, (v >> 7) & 0x7F); put (d.raw2, v & 0x7F); break;
        case Enc::ModDest:  put (d.raw, v >= 18 ? v - 18 + 64 : v); break;
        case Enc::ArpOct:   put (d.raw, v); break;
        case Enc::MultiArpSrc:
        {
            int src = bytes[(size_t) d.raw2];
            src = (src & ~4) | (v == 1 ? 4 : 0);
            put (d.raw2, src);
            put (d.raw, v == 0 ? 0x7F : 0);
            break;
        }
        case Enc::Tempo16:
            bytes[(size_t) d.raw]  = (juce::uint8) ((v >> 8) & 0xFF);
            bytes[(size_t) d.raw2] = (juce::uint8) (v & 0xFF);
            if (edits) edits->push_back ({ d.raw, v }); // the Venom takes the whole tempo on the MSB address
            break;
    }
}

juce::String VenomModel::getName() const
{
    const int s = nameStartFor (type);
    if (s < 0) return {};
    juce::String n;
    for (int i = 0; i < 10; ++i)
    {
        auto c = (juce::juce_wchar) (bytes[(size_t) (s + i)] & 0x7F);
        n << (c < 32 ? juce::juce_wchar (' ') : c);
    }
    return n.trimEnd();
}

void VenomModel::setName (const juce::String& name, std::vector<RawEdit>* edits)
{
    const int s = nameStartFor (type);
    if (s < 0) return;
    auto padded = name.paddedRight (' ', 10).substring (0, 10);
    for (int i = 0; i < 10; ++i)
    {
        auto c = (int) padded[i];
        if (c < 32 || c > 126) c = ' ';
        bytes[(size_t) (s + i)] = (juce::uint8) c;
        if (edits) edits->push_back ({ s + i, c });
    }
}

juce::String VenomModel::display (const Def& d, int v)
{
    if (d.kind == Kind::Choice && d.choices != nullptr && juce::isPositiveAndBelow (v, d.numChoices))
        return juce::String (d.choices[v]).trim();
    if (d.kind == Kind::Bool)
        return v ? "On" : "Off";

    const juce::String key (d.key);
    if (key.endsWith ("scaling"))
        return juce::String (v <= 64 ? ((v - 64) * 100) / 64 : ((v - 64) * 100) / 63) + "%";
    if (key.contains ("keylow") || key.contains ("keyhigh") || key.endsWith ("rootnote"))
        return juce::MidiMessage::getMidiNoteName (v, true, true, 3);
    if (key.endsWith ("pan"))
        return v == 64 ? "C" : (v < 64 ? "L" + juce::String (64 - v) : "R" + juce::String (v - 64));
    if (key.endsWith ("channel") && key.startsWith ("part"))
        return v >= 16 ? "Global" : juce::String (v + 1);
    if (key.endsWith ("program") && key.startsWith ("part"))
        return juce::String (v + 1).paddedLeft ('0', 3);
    if (key == "cutoff")
        return juce::String (v);

    const int shown = v - d.offset;
    return (d.offset > 0 && shown > 0 ? "+" : "") + juce::String (shown);
}
} // namespace venom
