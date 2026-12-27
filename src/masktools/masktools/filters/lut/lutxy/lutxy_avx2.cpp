/*
**   [HybridBob] Not in masktools: the expressions of the built-in bob calculated
**   directly instead of being looked up, 32 pixels at a time.
**
**   The table is still made from the expression. find_direct() runs the candidates
**   below over all 65536 pairs and takes one only if it gives exactly the table.
**
**   This program is free software; you can redistribute it and/or modify
**   it under the terms of the GNU General Public License as published by
**   the Free Software Foundation; either version 2 of the License, or
**   (at your option) any later version. See LICENSE.
*/
#include "lutxy.h"
#include <immintrin.h>
#include <cstring>

namespace Filtering { namespace MaskTools { namespace Filters { namespace Lut { namespace Dual {

namespace {

inline __m256i at_most(__m256i a, __m256i b) { return _mm256_cmpeq_epi8(_mm256_min_epu8(a, b), a); }

// x 129 < x y 128 < 128 y ? ?
struct GrowBack
{
  __m256i operator()(__m256i x, __m256i y) const
  {
    const __m256i half = _mm256_set1_epi8(char(128));
    return _mm256_blendv_epi8(_mm256_max_epu8(y, half), x, at_most(x, half));
  }
};

// x 127 > x y 128 > 128 y ? ?
struct GrowBackNegative
{
  __m256i operator()(__m256i x, __m256i y) const
  {
    const __m256i half = _mm256_set1_epi8(char(128));
    return _mm256_blendv_epi8(_mm256_min_epu8(y, half), x, at_most(half, x));
  }
};

// x 3 + y < x 3 + x 3 - y > x 3 - y ? ?
struct Limit
{
  __m256i operator()(__m256i x, __m256i y) const
  {
    const __m256i three = _mm256_set1_epi8(3);
    return _mm256_min_epu8(_mm256_max_epu8(y, _mm256_subs_epu8(x, three)), _mm256_adds_epu8(x, three));
  }
};

// x 7 + y < x 2 + x 7 - y > x 2 - x 51 * y 49 * + 100 / ? ?
struct Mix
{
  __m256i operator()(__m256i x, __m256i y) const
  {
    const __m256i two = _mm256_set1_epi8(2), seven = _mm256_set1_epi8(7), weights = _mm256_set1_epi16(49 * 256 + 51);
    auto part = [&](__m256i xy) {
      __m256i sum = _mm256_add_epi16(_mm256_maddubs_epi16(xy, weights), _mm256_set1_epi16(50));
      return _mm256_srli_epi16(_mm256_mulhi_epu16(sum, _mm256_set1_epi16(5243)), 3); // / 100
    };
    __m256i mixed = _mm256_packus_epi16(part(_mm256_unpacklo_epi8(x, y)), part(_mm256_unpackhi_epi8(x, y)));
    mixed = _mm256_blendv_epi8(_mm256_adds_epu8(x, two), mixed, at_most(_mm256_subs_epu8(y, x), seven));
    return _mm256_blendv_epi8(_mm256_subs_epu8(x, two), mixed, at_most(_mm256_subs_epu8(x, y), seven));
  }
};

// x x y - <sharpness> * +
struct Sharpen
{
  int factor, rounding; // 14 bits after the point
  __m256i operator()(__m256i x, __m256i y) const
  {
    const __m256i zero = _mm256_setzero_si256(), one = _mm256_set1_epi16(1);
    const __m256i f = _mm256_set1_epi32((rounding << 16) | (factor & 0xffff));
    auto part = [&](__m256i a, __m256i b) {
      const __m256i d = _mm256_sub_epi16(a, b);
      const __m256i lo = _mm256_srai_epi32(_mm256_madd_epi16(_mm256_unpacklo_epi16(d, one), f), 14);
      const __m256i hi = _mm256_srai_epi32(_mm256_madd_epi16(_mm256_unpackhi_epi16(d, one), f), 14);
      return _mm256_add_epi16(a, _mm256_packs_epi32(lo, hi));
    };
    return _mm256_packus_epi16(part(_mm256_unpacklo_epi8(x, zero), _mm256_unpacklo_epi8(y, zero)),
      part(_mm256_unpackhi_epi8(x, zero), _mm256_unpackhi_epi8(y, zero)));
  }
};

template<class Op>
void run(uint8_t* dst, ptrdiff_t dst_pitch, const uint8_t* src, ptrdiff_t src_pitch, int width, int height, const uint8_t* lut, const Op op)
{
  const int wide = width & ~31;
  for (int y = 0; y < height; ++y, dst += dst_pitch, src += src_pitch) {
    for (int x = 0; x < wide; x += 32)
      _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst + x), op(
        _mm256_loadu_si256(reinterpret_cast<const __m256i*>(dst + x)), _mm256_loadu_si256(reinterpret_cast<const __m256i*>(src + x))));
    for (int x = wide; x < width; ++x)
      dst[x] = lut[(dst[x] << 8) + src[x]];
  }
}

template<class Op>
bool same(const uint8_t* lut, const Op& op)
{
  uint8_t x[256], y[256];
  for (int i = 0; i < 256; ++i) y[i] = uint8_t(i);
  for (int i = 0; i < 256; ++i) {
    memset(x, i, 256);
    run(x, 256, y, 256, 256, 1, lut, op);
    if (memcmp(x, lut + i * 256, 256)) return false;
  }
  return true;
}

template<class Op>
void simple(uint8_t* dst, ptrdiff_t dst_pitch, const uint8_t* src, ptrdiff_t src_pitch, int width, int height, const uint8_t* lut, const Direct&)
{
  run(dst, dst_pitch, src, src_pitch, width, height, lut, Op());
}

void sharpen(uint8_t* dst, ptrdiff_t dst_pitch, const uint8_t* src, ptrdiff_t src_pitch, int width, int height, const uint8_t* lut, const Direct& d)
{
  run(dst, dst_pitch, src, src_pitch, width, height, lut, Sharpen{ d.factor, d.rounding });
}

int floor_div(int a, int b) { return a >= 0 ? a / b : -((-a + b - 1) / b); } // b > 0

// The factor and the rounding that reproduce the table, whichever way the expression
// rounded the halves
bool find_sharpen(const uint8_t* lut, Sharpen& s)
{
  for (int i = 0; i < 128; ++i) {
    s.rounding = 8192 + (i & 1 ? -(i / 2 + 1) : i / 2);
    int low = 0, high = 32767;
    for (int x = 0; x < 256 && low <= high; ++x)
      for (int y = 0; y < 256; ++y) {
        const int d = x - y, r = lut[(x << 8) + y];
        if (d == 0 || r == 0 || r == 255) continue;
        // (r - x) << 14 <= d * factor + rounding < (r - x + 1) << 14
        const int from = (r - x) * 16384 - s.rounding, to = from + 16383;
        const int a = d > 0 ? -floor_div(-from, d) : -floor_div(to, -d);
        const int b = d > 0 ? floor_div(to, d) : floor_div(-from, -d);
        if (a > low) low = a;
        if (b < high) high = b;
      }
    if (low > high) continue;
    s.factor = low;
    if (same(lut, s)) return true;
  }
  return false;
}

} // namespace

Direct find_direct(const uint8_t lut[65536])
{
  if (same(lut, GrowBack())) return { simple<GrowBack>, 0, 0 };
  if (same(lut, GrowBackNegative())) return { simple<GrowBackNegative>, 0, 0 };
  if (same(lut, Limit())) return { simple<Limit>, 0, 0 };
  if (same(lut, Mix())) return { simple<Mix>, 0, 0 };
  Sharpen s;
  if (find_sharpen(lut, s)) return { sharpen, s.factor, s.rounding };
  return { nullptr, 0, 0 };
}

} } } } }
