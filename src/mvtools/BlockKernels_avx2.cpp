/*
**   [HybridBob] Not in mvtools: AVX2 versions of the 8 bit block functions that take
**   most of the time with blocks of 16 and 8 pixels. Same results as the originals.
**
**   This program is free software; you can redistribute it and/or modify
**   it under the terms of the GNU General Public License as published by
**   the Free Software Foundation; either version 2 of the License, or
**   (at your option) any later version. See LICENSE.
*/
#include "BlockKernels_avx2.h"
#include <immintrin.h>

namespace {

inline __m128i load(const void* p) { return _mm_loadu_si128(static_cast<const __m128i*>(p)); }
inline __m256i load256(const void* p) { return _mm256_loadu_si256(static_cast<const __m256i*>(p)); }

template<int height>
unsigned int sad16(const uint8_t* src, int src_pitch, const uint8_t* ref, int ref_pitch)
{
  __m256i sum = _mm256_setzero_si256();
  const ptrdiff_t sp = src_pitch, rp = ref_pitch;
  for (int y = 0; y < height; y += 2) {
    // the search works with a packed copy of the source block
    const __m256i s = sp == 16 ? load256(src) : _mm256_inserti128_si256(_mm256_castsi128_si256(load(src)), load(src + sp), 1);
    const __m256i r = _mm256_inserti128_si256(_mm256_castsi128_si256(load(ref)), load(ref + rp), 1);
    sum = _mm256_add_epi32(sum, _mm256_sad_epu8(s, r));
    src += sp * 2;
    ref += rp * 2;
  }
  const __m128i half = _mm_add_epi32(_mm256_castsi256_si128(sum), _mm256_extracti128_si256(sum, 1));
  return unsigned(_mm_cvtsi128_si32(half) + _mm_extract_epi32(half, 2));
}

// dst += (src * window + 32) >> 6, for a window from 0 to 2048
template<int width, int height>
void overlaps(uint16_t* dst, int dst_pitch, const unsigned char* src, int src_pitch, short* win, int win_pitch)
{
  for (int y = 0; y < height; ++y) {
    if constexpr (width == 8) {
      const __m128i s = _mm_slli_epi16(_mm_cvtepu8_epi16(_mm_loadl_epi64(reinterpret_cast<const __m128i*>(src))), 7);
      const __m128i r = _mm_mulhrs_epi16(s, _mm_slli_epi16(load(win), 2));
      _mm_storeu_si128(reinterpret_cast<__m128i*>(dst), _mm_adds_epu16(load(dst), r));
    }
    else for (int x = 0; x < width; x += 16) {
      const __m256i s = _mm256_slli_epi16(_mm256_cvtepu8_epi16(load(src + x)), 7);
      const __m256i r = _mm256_mulhrs_epi16(s, _mm256_slli_epi16(load256(win + x), 2));
      _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst + x), _mm256_adds_epu16(load256(dst + x), r));
    }
    dst += dst_pitch;
    src += src_pitch;
    win += win_pitch;
  }
}

template<int size>
inline __m256i block_sad(const uint8_t* src, const uint8_t* ref, ptrdiff_t pitch)
{
  __m256i sum = _mm256_setzero_si256();
  if constexpr (size == 16)
    for (int y = 0; y < 16; y += 2)
      sum = _mm256_add_epi32(sum, _mm256_sad_epu8(load256(src + y * 16),
        _mm256_inserti128_si256(_mm256_castsi128_si256(load(ref + y * pitch)), load(ref + (y + 1) * pitch), 1)));
  else
    for (int y = 0; y < 32; ++y)
      sum = _mm256_add_epi32(sum, _mm256_sad_epu8(load256(src + y * 32), load256(ref + y * pitch)));
  return sum;
}

inline __m256i set8(const int* v) { return _mm256_setr_epi32(v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7]); }

template<int size>
int best_candidate(Candidates& c, int& min_cost, int& sad)
{
  const __m256i never = _mm256_set1_epi32(0x7fffffff), limit = _mm256_set1_epi32(min_cost);
  const __m256i index = _mm256_setr_epi32(0, 1, 2, 3, 4, 5, 6, 7);
  const __m256i x = set8(c.x), y = set8(c.y);
  const __m256i dx = _mm256_sub_epi32(_mm256_set1_epi32(c.predictor_x), x), dy = _mm256_sub_epi32(_mm256_set1_epi32(c.predictor_y), y);
  __m256i distance = _mm256_add_epi32(_mm256_mullo_epi32(dx, dx), _mm256_mullo_epi32(dy, dy));
  distance = _mm256_srai_epi32(_mm256_mullo_epi32(distance, _mm256_set1_epi32(c.lambda)), 8);
  __m256i outside = _mm256_or_si256(
    _mm256_or_si256(_mm256_cmpgt_epi32(_mm256_set1_epi32(c.min_x), x), _mm256_cmpgt_epi32(x, _mm256_set1_epi32(c.max_x - 1))),
    _mm256_or_si256(_mm256_cmpgt_epi32(_mm256_set1_epi32(c.min_y), y), _mm256_cmpgt_epi32(y, _mm256_set1_epi32(c.max_y - 1))));
  const __m256i check = _mm256_cmpgt_epi32(index, _mm256_set1_epi32(c.unchecked - 1));
  distance = _mm256_and_si256(distance, check);
  outside = _mm256_or_si256(_mm256_and_si256(outside, check), _mm256_cmpgt_epi32(index, _mm256_set1_epi32(c.count - 1)));
  if (const int mask = _mm256_movemask_ps(_mm256_castsi256_ps(outside)))
    for (int i = 0; i < 8; ++i)
      if (mask >> i & 1) c.ref[i] = c.safe_ref;

  const ptrdiff_t pitch = c.ref_pitch;
  auto two = [&](int i) {
    return _mm256_or_si256(block_sad<size>(c.src, c.ref[i], pitch), _mm256_slli_epi64(block_sad<size>(c.src, c.ref[i + 1], pitch), 32));
  };
  auto four = [&](int i) {
    const __m256i a = two(i), b = two(i + 2);
    return _mm256_add_epi32(_mm256_unpacklo_epi64(a, b), _mm256_unpackhi_epi64(a, b));
  };
  __m256i sads;
  // Without motion all the predictors are the same
  const __m256i differ = _mm256_or_si256(_mm256_xor_si256(x, _mm256_broadcastd_epi32(_mm256_castsi256_si128(x))),
    _mm256_xor_si256(y, _mm256_broadcastd_epi32(_mm256_castsi256_si128(y))));
  if (_mm256_testz_si256(differ, _mm256_cmpgt_epi32(_mm256_set1_epi32(c.count), index))) {
    const __m256i one = block_sad<size>(c.src, c.ref[0], pitch);
    const __m128i half = _mm_add_epi32(_mm256_castsi256_si128(one), _mm256_extracti128_si256(one, 1));
    sads = _mm256_broadcastd_epi32(_mm_add_epi32(half, _mm_unpackhi_epi64(half, half)));
  }
  else {
    const __m256i a = four(0), b = four(4);
    sads = _mm256_add_epi32(_mm256_permute2x128_si256(a, b, 0x20), _mm256_permute2x128_si256(a, b, 0x31));
  }

  __m256i cost = _mm256_add_epi32(sads, _mm256_srai_epi32(_mm256_mullo_epi32(sads, set8(c.penalty)), 8));
  cost = _mm256_add_epi32(cost, distance);
  // a distance that is too much on its own is the end of a candidate, whatever the sum may wrap around to
  const __m256i possible = _mm256_andnot_si256(outside, _mm256_cmpgt_epi32(limit, distance));
  cost = _mm256_blendv_epi8(never, cost, possible);

  __m128i low = _mm_min_epi32(_mm256_castsi256_si128(cost), _mm256_extracti128_si256(cost, 1));
  low = _mm_min_epi32(low, _mm_shuffle_epi32(low, 0x4e));
  low = _mm_min_epi32(low, _mm_shuffle_epi32(low, 0xb1));
  const int lowest = _mm_cvtsi128_si32(low);
  if (lowest >= min_cost) return -1;
  const __m256i found = _mm256_cmpeq_epi32(cost, _mm256_broadcastd_epi32(low));
  const int best = int(_tzcnt_u32(unsigned(_mm256_movemask_ps(_mm256_castsi256_ps(found)))));
  min_cost = lowest;
  sad = _mm256_cvtsi256_si32(_mm256_permutevar8x32_epi32(sads, _mm256_castsi128_si256(_mm_cvtsi32_si128(best))));
  return best;
}

} // namespace

void copy16_avx2(uint8_t* dst, int, const uint8_t* src, int src_pitch)
{
  for (int y = 0; y < 16; y += 2)
    _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst + y * 16), _mm256_inserti128_si256(
      _mm256_castsi128_si256(load(src + y * ptrdiff_t(src_pitch))), load(src + (y + 1) * ptrdiff_t(src_pitch)), 1));
}

SADFunction* get_sad16_avx2(int height)
{
  switch (height) {
  case 8: return sad16<8>;
  case 16: return sad16<16>;
  case 32: return sad16<32>;
  }
  return nullptr;
}

OverlapsFunction* get_overlaps_avx2(int width, int height)
{
  switch (width * 100 + height) {
  case 808: return overlaps<8, 8>;
  case 816: return overlaps<8, 16>;
  case 1608: return overlaps<16, 8>;
  case 1616: return overlaps<16, 16>;
  case 1632: return overlaps<16, 32>;
  case 3232: return overlaps<32, 32>;
  }
  return nullptr;
}

BestCandidateFunction* get_best_candidate_avx2(int width, int height)
{
  if (width == 16 && height == 16) return best_candidate<16>;
  if (width == 32 && height == 32) return best_candidate<32>;
  return nullptr;
}
