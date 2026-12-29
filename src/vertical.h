#pragma once
#include <cstddef>
#include <cstdint>

// The highest (or lowest) of the 2 * radius + 1 pixels above and below, which is what
// that many passes of mt_expand (mt_inpand) with mode="vertical" give. radius: 1 to 3
struct VerticalFunctions
{
  // [two bytes per pixel][expand]
  void (*process[2][2])(uint8_t* dst, ptrdiff_t dst_pitch, const uint8_t* src, ptrdiff_t src_pitch, int width, int height, int radius);
};
extern const VerticalFunctions vertical_sse2, vertical_sse41, vertical_avx, vertical_avx2;
