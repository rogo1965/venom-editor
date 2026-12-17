// VenomLibrary.h — patch librarian helpers: stored-patch format, .syx files, store commands.
//
// The Venom's *stored* single patch (dump 02 01 <bank 1-4> <n>, 240 bytes, 199 data bytes) has a
// different layout from the edit buffer (Edisyn, MAudioVenom.java parameters240):
//   - osc2 waveform byte (29) is repeated once (extra byte at 30)
//   - the 16 mod slots are interleaved source/destination/amount instead of three blocks of 16
//   - arp octave is stored signed (-4..+4) instead of 60..68, and the name starts at 189
// Writable banks: Singles C and D, Multis B.
#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <vector>
#include "VenomTypes.h"

namespace venom
{
std::vector<juce::uint8> editToStoredSingle (const std::vector<juce::uint8>& edit198);
std::vector<juce::uint8> storedToEditSingle (const std::vector<juce::uint8>& stored199);

juce::MidiMessage makeStoredSingleDump (int bank0to3, int number, const std::vector<juce::uint8>& edit198);
juce::MidiMessage makeStoredMultiDump (int bank0to1, int number, const std::vector<juce::uint8>& data173);
juce::MidiMessage makeStoredRequest (ModelType, int bank, int number);
/** Documented "Store Patch" command: saves the current edit buffer into bank/number. */
juce::MidiMessage makeStoreCommand (ModelType, int bank, int number);

bool isWritableBank (ModelType, int bank);
juce::String bankName (ModelType, int bank);           // "C", "Multi B" ...
juce::String nameFromData (ModelType, const std::vector<juce::uint8>& data);

struct SyxEntry
{
    ModelType type;
    int bank = -1, number = -1;                         // -1 = edit buffer dump (no slot)
    std::vector<juce::uint8> data;                      // edit-buffer layout
};
/** Reads every Single / Multi dump in a .syx file (edit-buffer or stored, any number of them). */
std::vector<SyxEntry> readSyxFile (const juce::File&, juce::String& error);
bool writeSyxFile (const juce::File&, const std::vector<juce::MidiMessage>&);
} // namespace venom
