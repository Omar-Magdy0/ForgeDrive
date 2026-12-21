#pragma once
#include "DaqTypes.h"
namespace Daq::Packing {
// Each selector has a base slot width and optionally a contiguous run of
// wider slots. This also represents all mixed-width Simple-16 patterns.
struct Selector {
  uint8_t  slots, bits;
  uint8_t  start = 0, end = 0;
  unsigned Bits(size_t i) const { return bits + unsigned(i >= start && i < end); }
};
inline constexpr Selector simple8b[] = {{240, 0}, {120, 0}, {60, 1}, {30, 2}, {20, 3}, {15, 4}, {12, 5}, {10, 6},
                                        {8, 7},   {7, 8},   {6, 10}, {5, 12}, {4, 15}, {3, 20}, {2, 30}, {1, 60}};
inline constexpr Selector simple9[]  = {{28, 1}, {14, 2}, {9, 3}, {7, 4}, {5, 5}, {4, 7}, {3, 9}, {2, 14}, {1, 28}};
inline constexpr Selector simple16[] = {{28, 1},      {21, 1, 0, 7}, {21, 1, 7, 14}, {21, 1, 14, 21}, {14, 2}, {9, 3, 0, 1}, {8, 3, 1, 5}, {7, 4},
                                        {6, 4, 0, 4}, {6, 4, 2, 6},  {5, 5, 0, 3},   {5, 5, 2, 5},    {4, 7},  {3, 9, 0, 1}, {2, 14},      {1, 28}};
struct Layout {
  const Selector* selectors;
  unsigned        size, bytes;
};
constexpr Layout Words(DaqPacking packing) {
  if (packing == DaqPacking_Simple9) return {simple9, 9, 4};
  if (packing == DaqPacking_Simple16) return {simple16, 16, 4};
  return {simple8b, 16, 8};
}
} // namespace Daq::Packing
