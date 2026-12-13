#pragma once
#ifndef MACROOSC_GUARD_OPTIMIZED_PITCH_TABLE_HPP
#define MACROOSC_GUARD_OPTIMIZED_PITCH_TABLE_HPP
#include <opxy/types.hpp>

namespace macroosc {
// All 1536 integer pitches in the top octave, including the original
// interpolation truncation. Callers retain their original octave scaling.
extern const opxy::u32 pitch_increments[1536];
}
#endif  // MACROOSC_GUARD_OPTIMIZED_PITCH_TABLE_HPP
