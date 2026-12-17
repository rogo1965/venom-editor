// VenomTypes.h — shared types for the Venom parameter tables.
#pragma once
namespace venom
{
enum class ModelType { Single = 0, Multi = 1, Global = 2 };

/** What kind of control a parameter is. */
enum class Kind { Int, Choice, Bool };

/** How a parameter's value is stored in the raw (de-nybblized) dump bytes. */
enum class Enc
{
    Plain,        // byte = value
    Bool127,      // byte = 0 / 127
    Bit,          // one bit of a flags byte (optionally inverted)
    Cutoff14,     // 14-bit across raw (high 7) and raw2 (low 7)
    ModDest,      // mod destinations >= 18 are stored as 64 + (v - 18)
    ArpOct,       // single-mode arp octave; signed oddities on read
    MultiArpSrc,  // Multi arp source: 0x7F at raw = "Multi", else bit 2 of byte raw2 picks Single/Pattern
    Tempo16       // 16-bit tempo across raw (msb) / raw2 (lsb), 8-bit bytes
};

struct Def
{
    const char* key;
    const char* label;
    const char* tab;
    const char* section;
    Kind kind;
    Enc enc;
    int raw, raw2, bit, invert;
    int min, max, offset;           // displayed value = value - offset
    const char* const* choices;
    int numChoices;
};
} // namespace venom
