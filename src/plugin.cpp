/*
**   HybridBob: 24p telecined to 60i with titles in true 60i on top (or at the bottom)
**   of it. Both become 60p: the film part by picking matching fields according to the
**   3:2 pattern, the titles by a motion compensated bob.
**
**   This program is free software; you can redistribute it and/or modify
**   it under the terms of the GNU General Public License as published by
**   the Free Software Foundation; either version 2 of the License, or
**   (at your option) any later version. See LICENSE.
*/
#include <windows.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include "avisynth.h"
#include "bob.h"
#include "pool.h"
#include "vertical.h"
#include "nnedi3/nnedi3.h"

#undef clamp

const AVS_Linkage* AVS_linkage = nullptr;

void RegisterMvtools(IScriptEnvironment*, const AVS_Linkage* const);
void RegisterMasktools(IScriptEnvironment*, const AVS_Linkage* const);
void RegisterRgtools(IScriptEnvironment*, const AVS_Linkage* const);

namespace {

// What the film part shows in the output frame n: a frame of DoubleWeave(), or one of
// the bobbed frames at the ends, where the pattern has no matching fields.
class Pattern
{
  // offsets into five consecutive frames of DoubleWeave(), and whether they apply from
  // the first frame on, one frame late (FIRST in front) or one frame early
  static constexpr int offsets[5][5] = {
    { 0, 0, 0, 3, 3 }, { 0, 0, 2, 2, 2 }, { 0, 0, 0, 2, 2 }, { 1, 1, 1, 4, 4 }, { 1, 1, 3, 3, 3 } };
  static constexpr int shift[5] = { 0, 0, 1, -1, -1 };
  int phase, frames;

public:
  enum { FIRST = -1, LAST = -2 };
  Pattern(int p, int n) : phase(p), frames(n) {}
  bool needs_first() const { return phase == 3 || phase == 4; }
  bool needs_last() const { return phase == 2 || phase == 3; }
  int operator()(int n) const
  {
    if (needs_first() && n == 0) return FIRST;
    if (needs_last() && n == frames - 1) return LAST;
    n += shift[phase];
    return std::min(n / 5 * 5 + offsets[phase][n % 5], frames - 1);
  }
};

class HybridBob : public GenericVideoFilter
{
  PClip text, first, last;
  Pattern pattern;
  const int base_top, text_top, base_height; // in luma lines; base_top in the source, text_top in the output
  bool has_v8;

  static void copy(PVideoFrame& dst, int dst_top, const PVideoFrame& src, int src_top, int height,
    const VideoInfo& vi, int start = 0, int step = 1)
  {
    static const int planes[] = { PLANAR_Y, PLANAR_U, PLANAR_V, PLANAR_A };
    for (int i = 0; i < vi.NumComponents(); ++i) {
      const int p = planes[i], sub = i == 1 || i == 2 ? vi.GetPlaneHeightSubsampling(p) : 0;
      const ptrdiff_t dp = dst->GetPitch(p), sp = src->GetPitch(p);
      const int lines = height >> sub, size = dst->GetRowSize(p);
      BYTE* d = dst->GetWritePtr(p) + (dst_top >> sub) * dp;
      const BYTE* s = src->GetReadPtr(p) + (src_top >> sub) * sp;
      for (int y = start; y < lines; y += step) memcpy(d + y * dp, s + y * sp, size);
    }
  }

public:
  HybridBob(PClip source, PClip _text, PClip _first, PClip _last, Pattern _pattern, int text_height, bool top, bool v8, IScriptEnvironment* env)
    : GenericVideoFilter(source), text(_text), first(_first), last(_last), pattern(_pattern),
    base_top(top ? text_height : 0), text_top(top ? 0 : vi.height - text_height), base_height(vi.height - text_height), has_v8(v8)
  {
    const VideoInfo& t = text->GetVideoInfo();
    if (t.width != vi.width || t.height != text_height || !t.IsSameColorspace(vi) || t.num_frames != vi.num_frames * 2)
      env->ThrowError("HybridBob: bob_func must double the frame rate and keep size and format");
    vi.num_frames *= 2;
    vi.MulDivFPS(2, 1);
  }

  PVideoFrame __stdcall GetFrame(int n, IScriptEnvironment* env) override
  {
    n = std::min(std::max(n, 0), vi.num_frames - 1);
    PVideoFrame title = text->GetFrame(n, env);
    const int m = pattern(n);
    PVideoFrame a, dst;
    auto create = [&] { dst = has_v8 ? env->NewVideoFrameP(vi, &a) : env->NewVideoFrame(vi); };
    if (m < 0) {
      a = (m == Pattern::FIRST ? first : last)->GetFrame(0, env);
      create();
      copy(dst, base_top, a, 0, base_height, vi);
    }
    else {
      const int k = m >> 1;
      a = child->GetFrame(k, env);
      create();
      if (m & 1) {
        // the second field of this frame with the first one of the next
        PVideoFrame b = child->GetFrame(std::min(k + 1, vi.num_frames / 2 - 1), env);
        const int second = child->GetParity(k) ? 1 : 0;
        copy(dst, base_top, a, base_top, base_height, vi, second, 2);
        copy(dst, base_top, b, base_top, base_height, vi, 1 - second, 2);
      }
      else copy(dst, base_top, a, base_top, base_height, vi);
    }
    copy(dst, text_top, title, 0, vi.height - base_height, vi);
    if (has_v8) env->propSetInt(env->getFramePropsRW(dst), "_FieldBased", 0, PROPAPPENDMODE_REPLACE);
    return dst;
  }

  bool __stdcall GetParity(int n) override { return child->GetParity(n >> 1) ^ (n & 1); }

  int __stdcall SetCacheHints(int cachehints, int) override
  {
    return cachehints == CACHE_GET_MTMODE ? MT_NICE_FILTER : 0;
  }
};

AVSValue __cdecl CreateHybridBob(AVSValue args, void*, IScriptEnvironment* env)
{
  enum { CLIP, FRAME_REF, TXT_AREA, BOB_FUNC, TOP, SHOW, PRESET };
  PClip clip = args[CLIP].AsClip();
  const VideoInfo& vi = clip->GetVideoInfo();
  bool v8 = true;
  try { env->CheckVersion(8); }
  catch (const AvisynthError&) { v8 = false; }

  if (!vi.HasVideo() || !vi.IsPlanar() || !(vi.IsYUV() || vi.IsYUVA() || vi.IsY()))
    env->ThrowError("HybridBob: the clip must be planar YUV");
  if (vi.IsFieldBased()) env->ThrowError("HybridBob: the clip must be frame based");
  if (args[BOB_FUNC].Defined() && args[PRESET].Defined())
    env->ThrowError("HybridBob: use either bob_func or preset, not both");
  const int area = args[TXT_AREA].AsInt(vi.height == 1080 ? 256 : vi.height / 4);
  const int text_height = std::abs(area % 2 == 0 ? area : area - 1);
  if (text_height < 2 || text_height >= vi.height)
    env->ThrowError("HybridBob: txt_area must be at least 2 and less than the height of the clip");
  if (vi.num_frames < 3) env->ThrowError("HybridBob: the clip is too short");
  const int frame_ref = args[FRAME_REF].AsInt();
  if (frame_ref < 0) env->ThrowError("HybridBob: frame_ref must not be negative");
  const bool top = args[TOP].AsBool(false);
  const char* bob_func = args[BOB_FUNC].AsString(nullptr);
  const char* preset = args[PRESET].AsString("Fast");
  const Pattern pattern(frame_ref % 5, vi.num_frames * 2);
  const int base_height = vi.height - text_height;

  auto bob = [&](PClip c) -> PClip {
    if (!bob_func) return Bob(c, preset, env);
    AVSValue a[2] = { c, bob_func };
    AVSValue r = env->Invoke("Eval", AVSValue(a, 2));
    if (!r.IsClip()) env->ThrowError("HybridBob: bob_func did not return a clip");
    return r.AsClip();
  };
  auto crop = [&](int y, int height) {
    AVSValue a[5] = { clip, 0, y, vi.width, height };
    return env->Invoke("Crop", AVSValue(a, 5)).AsClip();
  };
  // Scripts call this five times for the five phases, on the same clip. The bobs are
  // the same for all of them and by far the greatest part of the work, so make them once.
  // The variable keeps the clip alive, therefore its address stays unique.
  auto shared = [&](const char* what, int y, auto make) -> PClip {
    if (bob_func || !v8) return make();
    char name[128];
    std::snprintf(name, sizeof(name), "HybridBob_%s_%p_%d_%d_%s", what, static_cast<void*>(clip.operator->()), y, text_height, preset);
    for (char* p = name; *p; ++p)
      *p = *p == ' ' ? '_' : char(tolower(static_cast<unsigned char>(*p)));
    AVSValue known = env->GetVarDef(name);
    if (known.IsClip()) return known.AsClip();
    PClip made = make();
    env->SetGlobalVar(env->SaveString(name), made);
    return made;
  };
  const int base_y = top ? text_height : 0;
  // a frame of the film part that has no partner: a clip of its own, bobbed
  auto end = [&](bool at_end) {
    AVSValue woven = env->Invoke("DoubleWeave", crop(base_y, base_height));
    AVSValue a[3] = { woven, at_end ? vi.num_frames * 2 - 1 : 0, -1 };
    return bob(env->Invoke("Trim", AVSValue(a, 3)).AsClip());
  };

  PClip text = shared("text", top ? 0 : base_height, [&] { return bob(crop(top ? 0 : base_height, text_height)); });
  if (args[SHOW].AsBool(false)) {
    AVSValue a[2] = { text, 32.0 };
    const char* names[2] = { nullptr, "gain_v" };
    text = env->Invoke("ColorYUV", AVSValue(a, 2), names).AsClip();
  }
  PClip first, last;
  if (pattern.needs_first()) first = shared("first", base_y, [&] { return end(false); });
  if (pattern.needs_last()) last = shared("last", base_y, [&] { return end(true); });
  return new HybridBob(clip, text, first, last, pattern, text_height, top, v8, env);
}

const VerticalFunctions& vertical_for(int cpu)
{
  return cpu & CPUF_AVX2 ? vertical_avx2 : cpu & CPUF_AVX ? vertical_avx : cpu & CPUF_SSE4_1 ? vertical_sse41 : vertical_sse2;
}

// The first "planes" planes; the others are left undefined
class Vertical : public GenericVideoFilter
{
  const int radius, planes;
  void (*const process)(uint8_t*, ptrdiff_t, const uint8_t*, ptrdiff_t, int, int, int);
  const bool has_v8;

public:
  Vertical(PClip c, int _radius, bool expand, int _planes, bool v8, IScriptEnvironment* env)
    : GenericVideoFilter(c), radius(_radius), planes(std::min(_planes, vi.NumComponents())),
    process(vertical_for(env->GetCPUFlags()).process[vi.ComponentSize() == 2][expand]), has_v8(v8) {}

  PVideoFrame __stdcall GetFrame(int n, IScriptEnvironment* env) override
  {
    static const int id[] = { PLANAR_Y, PLANAR_U, PLANAR_V };
    PVideoFrame src = child->GetFrame(n, env);
    PVideoFrame dst = has_v8 ? env->NewVideoFrameP(vi, &src) : env->NewVideoFrame(vi);
    for (int i = 0; i < planes; ++i)
      process(dst->GetWritePtr(id[i]), dst->GetPitch(id[i]), src->GetReadPtr(id[i]), src->GetPitch(id[i]),
        src->GetRowSize(id[i]) / vi.ComponentSize(), src->GetHeight(id[i]), radius);
    return dst;
  }

  int __stdcall SetCacheHints(int cachehints, int) override { return cachehints == CACHE_GET_MTMODE ? MT_NICE_FILTER : 0; }
};

AVSValue __cdecl CreateVertical(AVSValue args, void*, IScriptEnvironment* env)
{
  bool v8 = true;
  try { env->CheckVersion(8); }
  catch (const AvisynthError&) { v8 = false; }
  return new Vertical(args[0].AsClip(), args[1].AsInt(), args[2].AsBool(), args[3].AsBool() ? 3 : 1, v8, env);
}

AVSValue __cdecl CreateBob(AVSValue args, void*, IScriptEnvironment* env)
{
  return Bob(args[0].AsClip(), args[1].AsString("Fast"), env);
}

AVSValue __cdecl CreateNnedi3(AVSValue args, void*, IScriptEnvironment* env)
{
  const bool chroma = !args[0].AsClip()->GetVideoInfo().IsY();
  return new nnedi3(args[0].AsClip(), args[1].AsInt(), false, true, chroma, chroma, chroma, args[2].AsInt(), args[3].AsInt(),
    1, 0, 2, 1, 0, 15, false, 1, false, true, env);
}

} // namespace

extern "C" __declspec(dllexport) const char* __stdcall AvisynthPluginInit3(IScriptEnvironment* env, const AVS_Linkage* const vectors)
{
  AVS_linkage = vectors;
  RegisterMvtools(env, vectors);
  RegisterMasktools(env, vectors);
  RegisterRgtools(env, vectors);
  static const PooledFilter nnedi3_filter = { "HybridBob_nnedi3", "c[field]i[nsize]i[nns]i", CreateNnedi3, nullptr };
  AddPooledFunction(env, &nnedi3_filter);
  env->AddFunction("HybridBob_Vertical", "c[radius]i[expand]b[chroma]b", CreateVertical, nullptr);
  env->AddFunction("HybridBob_Bob", "c[preset]s", CreateBob, nullptr);
  env->AddFunction("HybridBob", "ci[txt_area]i[bob_func]s[top]b[show]b[preset]s", CreateHybridBob, nullptr);
  return "HybridBob";
}
