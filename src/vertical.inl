/*
**   See vertical.h. Compiled several times, for the instruction set of the including file.
**
**   This program is free software; you can redistribute it and/or modify
**   it under the terms of the GNU General Public License as published by
**   the Free Software Foundation; either version 2 of the License, or
**   (at your option) any later version. See LICENSE.
*/
#include "vertical.h"

namespace {

template<bool expand, typename V>
inline V pick(V a, V b) { return expand ? (V)(a > b ? a : b) : (V)(a < b ? a : b); }

template<typename V> inline V load(const void* p) { V v; __builtin_memcpy(&v, p, sizeof(V)); return v; }
template<typename V> inline void store(void* p, V v) { __builtin_memcpy(p, &v, sizeof(V)); }

struct Rows
{
  const uint8_t *before, *common[6], *after;
  uint8_t *dst[2];
};

template<typename V, bool expand, int radius>
inline int run(const Rows& r, int x, int end)
{
  for (; x + int(sizeof(V)) <= end; x += sizeof(V)) {
    V m = load<V>(r.common[0] + x);
    for (int i = 1; i < radius * 2; ++i) m = pick<expand>(m, load<V>(r.common[i] + x));
    const V p = pick<expand>(m, load<V>(r.before + x)), q = pick<expand>(m, load<V>(r.after + x));
    store(r.dst[1] + x, q);
    store(r.dst[0] + x, p);
  }
  return x;
}

template<typename T, bool expand, int radius>
void rows(uint8_t* dst, ptrdiff_t dst_pitch, const uint8_t* src, ptrdiff_t src_pitch, int width, int height)
{
  typedef T Vector __attribute__((vector_size(VECTOR_BYTES)));
  auto row = [&](int y) { return src + ptrdiff_t(y < 0 ? 0 : y >= height ? height - 1 : y) * src_pitch; };
  // two rows at a time: all pixels but the first and the last one count for both
  for (int y = 0; y < height; y += 2) {
    const bool single = y + 1 == height; // then both results are the same
    Rows r;
    r.before = row(y - radius);
    for (int i = 0; i < radius * 2; ++i) r.common[i] = row(y - radius + 1 + i);
    r.after = single ? r.before : row(y + 1 + radius);
    r.dst[0] = dst + y * dst_pitch;
    r.dst[1] = single ? r.dst[0] : r.dst[0] + dst_pitch;
    const int size = width * int(sizeof(T));
    run<T, expand, radius>(r, run<Vector, expand, radius>(r, 0, size), size);
  }
}

template<typename T, bool expand>
void process(uint8_t* dst, ptrdiff_t dst_pitch, const uint8_t* src, ptrdiff_t src_pitch, int width, int height, int radius)
{
  if (radius == 1) rows<T, expand, 1>(dst, dst_pitch, src, src_pitch, width, height);
  else if (radius == 2) rows<T, expand, 2>(dst, dst_pitch, src, src_pitch, width, height);
  else rows<T, expand, 3>(dst, dst_pitch, src, src_pitch, width, height);
}

} // namespace

extern const VerticalFunctions VERTICAL = {
  { { process<uint8_t, false>, process<uint8_t, true> }, { process<uint16_t, false>, process<uint16_t, true> } } };
