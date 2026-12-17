// VenomArp.h — Venom arpeggiator patterns: MIDI file import/export and SysEx.
//
// Pattern data (User Guide p.92, CORRECTED by Edisyn's hardware tests):
//   4 bytes per event, sent in this order:
//     byte0 = B | F1<<7      byte1 = A | F2<<7      byte2 = time LSB     byte3 = time MSB
//   F2F1: 01 = note (A = note, B = velocity, 0 = note off)
//         10 = controller (A = CC number, B = value)
//         11 = pitch bend (A = LSB, B = MSB)
//   time = ticks from pattern start, 96 per quarter note, max 2 bars (768 ticks)
//   end marker = 00 00 00 00. Max 1024 bytes (255 events + end). Max 5 different controllers.
//
// Header (20 bytes, p.102): enable, src, bank, pattern, mode, note order, octave (64=0),
//   bipolar, latch, root note, name[10]
//
// Addresses: edit buffers  02 00 <08+k> 00 (header)   02 00 <0D+k> 00 (pattern)   k: 0 Single, 1-4 Multi parts
//            stored         02 03 <bank+1> <n>         02 04 <bank+1> <n>        (only bank B is writable)
#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <optional>
#include <vector>

namespace venom
{
struct ArpEvent
{
    enum Type { Note = 1, Controller = 2, Bend = 3 };
    int time = 0;   // ticks, 96 ppq
    int type = Note;
    int a = 0, b = 0;
};

struct ArpHeader
{
    bool enable = true;
    bool sourceSingle = false;  // false = use the pattern's own settings
    int bank = 1, number = 0;   // 0 = A, 1 = B
    int mode = 1;               // 0 Standard, 1 Phrase, 2 Drum
    int noteOrder = 0;
    int octave = 64;            // 60..68 = -4..+4
    bool bipolar = false, latch = false;
    int rootNote = 60;
    juce::String name { "Pattern" };
};

struct ImportOptions
{
    int channel = 0;            // 0 = all channels, else 1..16
    int startBar = 1;           // 4/4 assumed
    int lengthCount = 8;        // number of units
    bool eighths = false;       // false = quarter notes
    bool includeControllers = true;
    int quantizeTicks = 0;      // 0 = off, else grid in ticks (e.g. 24 = 1/16)
};

struct ImportResult
{
    std::vector<ArpEvent> events;
    juce::StringArray warnings;
    int lengthTicks = 768;
    int lowestNote = -1;
    bool ok = false;
};

ImportResult importMidiFile (const juce::File&, const ImportOptions&);
bool exportMidiFile (const std::vector<ArpEvent>&, const juce::File&, const juce::String& trackName);

constexpr int kMaxPatternBytes = 1024;
std::vector<juce::uint8> encodeEvents (const std::vector<ArpEvent>&);   // incl. end marker
std::vector<ArpEvent> decodeEvents (const std::vector<juce::uint8>&);
std::vector<juce::uint8> encodeHeader (const ArpHeader&);
ArpHeader decodeHeader (const std::vector<juce::uint8>&);

/** target: -1 = stored location (header.bank / header.number), 0 = Single edit buffer, 1..4 = Multi part. */
juce::MidiMessage makeArpHeaderDump (int target, const ArpHeader&);
juce::MidiMessage makeArpPatternDump (int target, const ArpHeader&, const std::vector<ArpEvent>&);
juce::MidiMessage makeArpRequest (bool pattern, int target, int bank, int number);

struct ParsedArp
{
    bool isPattern = false;
    bool stored = false;
    int bank = 0, number = 0, editBuffer = 0;
    std::vector<juce::uint8> data;
};
std::optional<ParsedArp> parseArpDump (const juce::MidiMessage&);
} // namespace venom
