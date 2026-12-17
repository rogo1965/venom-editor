// VenomModel.h — one Venom data block (Single patch, Multi patch or Global settings):
// raw bytes + the table that says how to read/write each parameter.
#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <vector>
#include "VenomTypes.h"

namespace venom
{
struct RawEdit { int address; int value; };

class VenomModel
{
public:
    explicit VenomModel (ModelType t);

    ModelType type;
    const Def* defs = nullptr;
    int numDefs = 0;
    std::vector<juce::uint8> bytes;     // de-nybblized dump data

    static int sizeFor (ModelType t);   // 198 / 173 / 20
    static int nameStartFor (ModelType t); // 188 / 163 / -1

    int get (int defIndex) const;
    /** Writes value into bytes, appends the single-parameter edits needed to tell the Venom. */
    void set (int defIndex, int value, std::vector<RawEdit>* editsOut);
    int defaultValue (int defIndex) const;
    int indexOf (const juce::String& key) const;

    juce::String getName() const;
    void setName (const juce::String&, std::vector<RawEdit>* editsOut);

    static juce::String display (const Def& d, int value);
};
} // namespace venom
