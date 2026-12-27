#pragma once
// [HybridBob] see BlockKernels_avx2.cpp. nullptr: no version for this size
#include "types.h"
#include "overlap.h"

// Writes the packed copy of a block for best_candidate in the pieces that it reads
void copy16_avx2(uint8_t* dst, int dst_pitch, const uint8_t* src, int src_pitch);

SADFunction* get_sad16_avx2(int height);
OverlapsFunction* get_overlaps_avx2(int width, int height);

// Up to 8 candidates of the motion search at once. Finds the first one with the lowest
// cost, as comparing them one after the other does, but without a branch for each.
struct Candidates
{
  int count, unchecked;           // the first ones are taken without looking at limits and distance
  int x[8], y[8], penalty[8];     // penalty: in 1/256 of the SAD
  const uint8_t* ref[8];
  const uint8_t* src;             // packed: the pitch is the width
  const uint8_t* safe_ref;        // readable, in place of the candidates out of limits
  int ref_pitch;
  int predictor_x, predictor_y, lambda;
  int min_x, min_y, max_x, max_y; // max: exclusive
};
// The index of the best candidate if it costs less than min_cost, else -1
typedef int (BestCandidateFunction)(Candidates& c, int& min_cost, int& sad);
BestCandidateFunction* get_best_candidate_avx2(int width, int height);
