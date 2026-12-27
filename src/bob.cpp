/*
**   The bob of HybridBob: the processing of QTGMC 3.396 (Vit, based on TempGaussMC
**   by Didee; mod by Dogway and A.SONY / realfinder) for interlaced input, with the
**   presets from "Slower" to "Super Fast" and all other settings at their defaults.
**
**   Written as a filter graph over the filters built into this DLL (HybridBob_*)
**   and those of AviSynth+ itself. Everything is made through env->Invoke, so that
**   AviSynth+ puts its caches and its guards for multithreading in between.
**
**   This program is free software; you can redistribute it and/or modify
**   it under the terms of the GNU General Public License as published by
**   the Free Software Foundation; either version 2 of the License, or
**   (at your option) any later version. See LICENSE.
*/
#include "bob.h"
#include <windows.h>
#include <algorithm>
#include <cstdio>
#include <initializer_list>
#include <vector>

namespace {

struct Arg
{
  const char* name; // nullptr: by position
  AVSValue value;
  Arg(const char* n, AVSValue v) : name(n), value(v) {}
  Arg(AVSValue v) : name(nullptr), value(v) {}
  Arg(PClip v) : name(nullptr), value(v) {}
  Arg(int v) : name(nullptr), value(v) {}
  Arg(bool v) : name(nullptr), value(v) {}
  Arg(double v) : name(nullptr), value(v) {}
};

struct Preset
{
  const char* name;
  int tr0, tr1, tr2, rep0, rep2;
  int nnsize, nneurons;
  int slmode, sbb, srchclippp, subpel;
  int blocksize, overlap, search, searchparam, pelsearch;
  bool chromamotion;
};

const Preset presets[] = {
  //              TR0 TR1 TR2 Rep0 Rep2  NNSize NNeurons  SLMode Sbb PP SubPel  Block Overlap Search Param Pel  Chroma
  { "Slower",     2,  2,  1,  4,   4,    1,     1,        2,     1,  3, 2,      16,   8,      4,     2,    2,   true  },
  { "Slow",       2,  1,  1,  4,   4,    1,     1,        2,     0,  3, 2,      16,   8,      4,     2,    2,   false },
  { "Medium",     2,  1,  1,  3,   4,    5,     1,        2,     0,  3, 1,      16,   8,      4,     2,    1,   false },
  { "Fast",       2,  1,  0,  3,   4,    5,     0,        2,     0,  2, 1,      16,   8,      4,     2,    1,   false },
  { "Faster",     1,  1,  0,  0,   4,    4,     0,        2,     0,  2, 1,      32,   16,     4,     2,    1,   false },
  { "Very Fast",  1,  1,  0,  0,   4,    4,     0,        2,     0,  2, 1,      32,   8,      4,     1,    1,   false },
  { "Super Fast", 1,  1,  0,  0,   3,    4,     0,        0,     0,  1, 1,      32,   8,      0,     1,    1,   false },
};

class Builder
{
  IScriptEnvironment* const env;

public:
  explicit Builder(IScriptEnvironment* e) : env(e) {}

  PClip call(const char* function, std::initializer_list<Arg> args) const
  {
    std::vector<AVSValue> values;
    std::vector<const char*> names;
    for (const Arg& a : args) {
      values.push_back(a.value);
      names.push_back(a.name);
    }
    return env->Invoke(function, AVSValue(values.data(), int(values.size())), names.data()).AsClip();
  }

  // mt_* on all planes, or with the chroma left undefined
  PClip pair(const char* function, PClip a, PClip b, int chroma) const
  {
    return call(function, { a, b, { "U", chroma }, { "V", chroma } });
  }
  PClip logic(PClip a, PClip b, const char* mode, int chroma) const
  {
    return call("HybridBob_mt_logic", { a, b, { "mode", mode }, { "U", chroma }, { "V", chroma } });
  }
  PClip lutxy(PClip a, PClip b, const char* expr, int use_expr, int chroma) const
  {
    return call("HybridBob_mt_lutxy", { a, b, { "expr", expr }, { "use_expr", use_expr }, { "U", chroma }, { "V", chroma } });
  }
  PClip vertical(bool expand, PClip c, int radius, bool chroma) const
  {
    return call("HybridBob_Vertical", { c, radius, expand, chroma });
  }
  PClip remove_grain(PClip c, int mode) const { return call("HybridBob_RemoveGrain", { c, mode }); }
  PClip remove_grain(PClip c, int mode, int chroma) const { return call("HybridBob_RemoveGrain", { c, mode, chroma }); }
  PClip merge(PClip a, PClip b, double weight) const { return call("Merge", { a, b, weight }); }
  PClip gauss(PClip c, double p) const
  {
    const VideoInfo& vi = c->GetVideoInfo();
    const double epsilon = 0.0001;
    return call("GaussResize", { c, vi.width, vi.height, 0.0, 0.0, vi.width + epsilon, vi.height + epsilon, { "p", p } });
  }

  // Bob whose chroma does not shimmer with 4:2:0: every plane on its own
  PClip simple_bob(PClip c, double b, double c_, bool luma_only) const
  {
    const VideoInfo vi = c->GetVideoInfo();
    if (!vi.Is420()) {
      if (luma_only && !vi.IsY()) c = call("ConvertToY", { c });
      return call("Bob", { c, b, c_, vi.height });
    }
    const double shift = c->GetParity(0) ? 0.25 : -0.25;
    PClip fields = call("SeparateFields", { c });
    PClip half[2] = { call("SelectEven", { fields }), call("SelectOdd", { fields }) };
    auto plane = [&](const char* extract, int w, int h) {
      PClip r[2];
      for (int i = 0; i < 2; ++i) {
        PClip p = call(extract, { half[i] });
        r[i] = call("AssumeFrameBased", { call("BicubicResize", { p, w, h, b, c_, 0.0, i ? -shift : shift, double(w), double(h / 2) }) });
      }
      return call("Interleave", { r[0], r[1] });
    };
    PClip y = plane("ConvertToY", vi.width, vi.height);
    if (!luma_only)
      y = call("YToUV", { plane("ExtractU", vi.width / 2, vi.height / 2), plane("ExtractV", vi.width / 2, vi.height / 2), y });
    return call(c->GetParity(0) ? "AssumeTFF" : "AssumeBFF", { y });
  }

  // Of the changes from reference to processed, keep the thin horizontal ones, which are
  // repairs of bob shimmer, and undo the rest: shrink the differences vertically until
  // the thin ones are gone, let the others grow back and take them out.
  PClip keep_shimmer_fixes(PClip processed, PClip reference, int distance, bool chroma) const
  {
    const int uv = chroma ? 3 : 1;
    PClip diff = pair("HybridBob_mt_makediff", reference, processed, 3);
    auto choke = [&](bool negative) {
      PClip c = vertical(negative, diff, distance > 5 ? 3 : distance > 2 ? 2 : 1, chroma);
      if (distance % 3 != 0) {
        const int rg = chroma ? 20 : -1;
        PClip soft = call("HybridBob_RemoveGrain", { c, 20, rg, rg });
        c = logic(c, soft, negative ? "max" : "min", uv);
      }
      if (distance == 2 || distance == 5) c = remove_grain(c, 4);
      return vertical(!negative, c, distance > 4 ? 3 : distance > 1 ? 2 : 1, chroma);
    };
    PClip restore = lutxy(diff, choke(false), "x 129 scalef < x y range_half < range_half y ? ?", 2, uv);
    restore = lutxy(restore, choke(true), "x 127 scalef > x y range_half > range_half y ? ?", 1, uv);
    return pair("HybridBob_mt_adddiff", processed, restore, chroma ? 3 : 2);
  }

  PClip build(PClip input, const Preset& s) const
  {
    const VideoInfo& vi = input->GetVideoInfo();
    const int w = vi.width, h = vi.height;
    auto pad = [&](int size) {
      const int step = s.blocksize - s.overlap;
      return std::max(size - ((size - s.overlap) / step * step + s.overlap), 8);
    };
    const int hpad = pad(w), vpad = pad(h);
    const int radius = std::max(s.tr1, 1);

    // --- the interpolated frames, the base of the output
    PClip edi = call("HybridBob_nnedi3", { input, { "field", -2 }, { "nsize", s.nnsize }, { "nns", s.nneurons } });

    // --- the clip for the motion search: a bob, smoothed over time to get rid of the shimmer
    const bool chroma = s.chromamotion && !vi.IsY();
    PClip bobbed = simple_bob(input, 0.0, 0.5, !chroma);
    auto soften = [&](int r) { return call("TemporalSoften", { bobbed, r, 255, s.chromamotion ? 255 : 0, 28, 2 }); };
    PClip smooth = s.tr0 == 1 ? merge(soften(1), bobbed, 0.25)
      : merge(merge(soften(1), soften(2), 0.357), bobbed, 0.125);
    if (s.rep0) smooth = keep_shimmer_fixes(smooth, bobbed, s.rep0, chroma);
    PClip search;
    if (s.srchclippp == 1) {
      search = call("BilinearResize", { smooth, w / 2, h / 2 });
      search = chroma ? remove_grain(search, 12) : remove_grain(search, 12, -1);
      search = call("BilinearResize", { search, w, h });
    }
    else {
      search = merge(gauss(chroma ? remove_grain(smooth, 12) : remove_grain(smooth, 12, -1), 2.0), smooth, 0.1);
      if (s.srchclippp == 3) {
        const int uv = chroma ? 3 : 1;
        PClip tweaked = lutxy(smooth, bobbed, "x 3 scalef + y < x 3 scalef + x 3 scalef - y > x 3 scalef - y ? ?", 2, uv);
        search = lutxy(search, tweaked, "x 7 scalef + y < x 2 scalef + x 7 scalef - y > x 2 scalef - x 51 * y 49 * + 100 / ? ?", 2, uv);
      }
    }
    // The search does not look at the chroma, but the smaller levels of the super clip
    // depend on the format. Any chroma will do.
    if (!chroma && !vi.IsY()) {
      PClip blank = call("BlankClip", { edi });
      search = call("CombinePlanes", { search, blank, { "planes", "YUV" }, { "source_planes", "YUV" }, { "sample_clip", blank } });
    }

    // --- motion vectors
    PClip super = call("HybridBob_MSuper", { search, { "pel", s.subpel }, { "sharp", 2 }, { "hpad", hpad }, { "vpad", vpad },
      { "chroma", s.chromamotion }, { "mt", false } });
    PClip vectors[2][2]; // [distance - 1][backward, forward]
    for (int d = 0; d < radius; ++d)
      for (int k = 0; k < 2; ++k)
        vectors[d][k] = call("HybridBob_MAnalyse", { super, { "isb", k == 0 }, { "delta", d + 1 }, { "blksize", s.blocksize },
          { "overlap", s.overlap }, { "search", s.search }, { "searchparam", s.searchparam }, { "pelsearch", s.pelsearch },
          { "truemotion", false }, { "lambda", 100 * s.blocksize * s.blocksize / 64 }, { "lsad", 400 }, { "pnew", 25 },
          { "plevel", 0 }, { "global", true }, { "dct", 0 }, { "chroma", s.chromamotion }, { "mt", false } });

    const int scd1 = 180, scd2 = 98;
    auto fine_super = [&](PClip c) {
      return call("HybridBob_MSuper", { c, { "pel", s.subpel }, { "sharp", 2 }, { "levels", 1 }, { "hpad", hpad }, { "vpad", vpad }, { "mt", false } });
    };
    auto degrain = [&](PClip c, PClip sup, int d, int thsad) {
      return call("HybridBob_MDegrain1", { c, sup, vectors[d][0], vectors[d][1], { "thSAD", thsad }, { "thSCD1", scd1 }, { "thSCD2", scd2 }, { "mt", false } });
    };

    // --- smooth over time along the motion
    PClip edi_super = fine_super(edi);
    PClip basic = degrain(edi, edi_super, 0, 640);
    if (s.tr1 > 1) basic = merge(basic, degrain(edi, edi_super, 1, 640), 0.2);
    basic = merge(basic, edi, s.tr1 > 1 ? 0.0625 : 0.25);

    // --- sharpen what that has blurred
    const bool limit = s.slmode == 2;
    const double sharpness = (limit ? 2 : 1) * (0.2 + s.tr1 * 0.15 + s.tr2 * 0.25);
    char expr[64];
    std::snprintf(expr, sizeof(expr), "x x y - %f * +", sharpness);
    PClip blurred = remove_grain(call("Merge", { vertical(true, basic, 1, true), vertical(false, basic, 1, true) }), 12);
    PClip out = lutxy(basic, blurred, env->SaveString(expr), 1, 3);
    if (s.sbb == 1)
      out = pair("HybridBob_mt_makediff", out, gauss(remove_grain(pair("HybridBob_mt_makediff", out, basic, 1), 12, -1), 5.0), 2);
    if (limit) {
      PClip most = edi, least = edi;
      for (int k = 1; k >= 0; --k) {
        PClip near_ = call("HybridBob_MCompensate", { edi, edi_super, vectors[0][k], { "thSCD1", scd1 }, { "thSCD2", scd2 }, { "mt", false } });
        most = logic(most, near_, "max", 3);
        least = logic(least, near_, "min", 3);
      }
      out = call("HybridBob_mt_clamp", { out, most, least, 0, 0, { "U", 3 }, { "V", 3 } });
    }

    // --- the last, light smoothing, and the removal of unwanted changes
    if (s.tr2) out = degrain(out, fine_super(out), 0, 256);
    return keep_shimmer_fixes(out, edi, s.rep2, true);
  }
};

} // namespace

PClip Bob(PClip input, const char* name, IScriptEnvironment* env)
{
  const VideoInfo& vi = input->GetVideoInfo();
  if (!vi.HasVideo() || !vi.IsPlanar() || !(vi.IsYUV() || vi.IsY()) || vi.BitsPerComponent() > 16)
    env->ThrowError("HybridBob: the built-in bob needs planar YUV with 8 to 16 bits");
  for (const Preset& p : presets)
    if (!lstrcmpiA(name, p.name)) return Builder(env).build(input, p);
  env->ThrowError("HybridBob: preset must be one of \"Slower\", \"Slow\", \"Medium\", \"Fast\", \"Faster\", \"Very Fast\", \"Super Fast\"");
  return nullptr;
}
