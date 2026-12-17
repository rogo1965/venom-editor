// VenomSysEx.h — message builders / parsers for the M-Audio Venom.
//
// Protocol (Venom User Guide SysEx appendix, corrected by Edisyn's MAudioVenom*.java, Apache-2.0):
//   Header  F0 00 01 05 21 7F <cmd> ...  F7      cmd 01 = request, 02 = write, 7D = cancel
//   Single param edit  02 09 aMSB aLSB vMSB vLSB
//   Multi  param edit  02 0A ...
//   Global param edit  02 08 ...   (addresses >= 5 are sent as address-1: doc bug)
//   Request edit buffer: 01 00 <01 single | 02 multi | 00 global> 00
//   Edit-buffer dump:    02 00 <type> 00 <7-bit packed data> <chk> F7
//       sizes: single 239 (198 data bytes), multi 210 (173), global 36 (20)
//   Checksum = (-sum of bytes from <cmd> up to checksum) & 7F
//   Undocumented (Vyzex): 02 15 00 0D <bank> <prog>   select single patch (bank 0-3)
//                         02 15 00 0D <0x40+bank> <prog> select multi patch (bank 0-1)
//                         02 15 00 01 00 <0 single | 1 multi>  switch front panel mode
//                         02 15 00 02 00 00                     sent after switching to multi
#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <optional>
#include <vector>
#include "VenomTypes.h"

namespace venom
{
constexpr juce::uint8 kDeviceId = 0x7F;

int dumpSizeFor (ModelType t);

juce::MidiMessage makeParamEdit (ModelType t, int address, int value);
juce::MidiMessage makeRequest (ModelType t);
juce::MidiMessage makeDump (ModelType t, const std::vector<juce::uint8>& data);
juce::MidiMessage makeCancel();
juce::MidiMessage makeSelectPatch (ModelType t, int bank, int number);
std::vector<juce::MidiMessage> makeSwitchMode (ModelType t);

struct ParsedDump { ModelType type; std::vector<juce::uint8> data; bool checksumOk; bool stored = false; int bank = -1, number = -1; };
std::optional<ParsedDump> parseDump (const juce::MidiMessage& m);

bool isVenomSysEx (const juce::MidiMessage& m);

// low-level helpers (exposed for unit tests)
juce::uint8 checksum (const juce::uint8* data, int start, int end);
std::vector<juce::uint8> pack7 (const juce::uint8* data, int size);
std::vector<juce::uint8> unpack7 (const juce::uint8* data, int size, int outSize);
} // namespace venom
