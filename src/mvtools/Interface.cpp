// Set of tools based on Motion Compensation

// Author: Manao
// Copyright(c)2006 A.G.Balakhnin aka Fizick - some modifications, additions (see releases history in provided documentation)
// See legal notice in Copying.txt for more information

// Avisynth: www.avisynth.org

// This program is free software; you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation; either version 2 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program; if not, write to the Free Software
// Foundation, Inc., 675 Mass Ave, Cambridge, MA 02139, USA, or visit
// http://www.gnu.org/copyleft/gpl.html .

// Use MVClip / MVFilter helpers
#include "MVCompensate.h"

#include "MVDegrain3.h"
#include "ClipFnc.h"
#include "Stacked16.h"
#include "SuperParams.h"
#include "Yuy2Planar.h"

// Analysing filter
#include "MVAnalyse.h"
#include "MVSuper.h"

// Test & helpers filters

#include <avisynth.h>
#include <stdint.h>



// YUY2 source: the filter is made on its YV16 conversion, the result goes back to YUY2 (Yuy2Planar.h)
template <typename Make>
static AVSValue yuy2_wrapped(const PClip& source, bool planar, IScriptEnvironment* env, Make make)
{
  const bool yuy2 = source->GetVideoInfo().IsYUY2();
  PClip result = make(yuy2_to_yv16(source, planar, env));
  if (yuy2)
    return yv16_to_yuy2(result, planar, env);
  return result;
}

// 16 bit float (half, AviSynth+ V15) clips: BitsPerComponent() 16 and ComponentSize() 2 as 16 bit integer, the filters
// would process them as 16 bit integer. Refused until they have half code (FLOAT16_PLAN.md). Every clip argument is
// checked: source, super, mask and tclip / cclip; vector clips are never half. MSuper takes half (float work frame).
static void refuse_half_clips(const AVSValue& args, const char* name, IScriptEnvironment* env)
{
  for (int i = 0; i < args.ArraySize(); i++)
    if (args[i].IsClip() && args[i].AsClip()->GetVideoInfo().IsFloat16())
      env->ThrowError("%s: 16 bit float (half) clips are not supported", name);
}


AVSValue __cdecl Create_MVCompensate(AVSValue args, void* user_data, IScriptEnvironment* env)
{
  const sad_t thsad = args[5].AsInt(10000);   // thSAD

  const bool planar = args[11].AsBool(false);
  return yuy2_wrapped(args[0].AsClip(), planar, env, [&](const PClip& source) -> PClip {
  return new MVCompensate(
    source,       // source
    args[1].AsClip(),       // super
    args[2].AsClip(),       // vec
    args[3].AsBool(true),
    args[4].AsFloat(0),     // recursion
    thsad,                  // thSAD
    args[6].AsBool(false),  // fields
    args[7].AsFloat(100), //time in percent
    args[8].AsInt(MV_DEFAULT_SCD1),
    args[9].AsInt(MV_DEFAULT_SCD2),
    args[10].AsBool(true),
    args[12].AsBool(true),  // mt
    args[13].AsInt(0),		// tr
    args[14].AsBool(true),	// center
    args[15].IsClip() ? yuy2_to_yv16(args[15].AsClip(), planar, env) : 0, // cclip
    args[16].AsInt(thsad),  // thSAD2  todo sad_t float
    env
  ); });
}


AVSValue __cdecl Create_MVAnalyse(AVSValue args, void* user_data, IScriptEnvironment* env)
{
  refuse_half_clips(args, "MAnalyse", env);
  int blksize = args[1].AsInt(8);       // block size horizontal
  int blksizeV = args[2].AsInt(blksize); // block size vertical

  int lambda;
  int lsad;
  int pnew;
  int plevel;
  bool global;
  int overlap = args[18].AsInt(0);

  bool truemotion = args[11].AsBool(true); // preset added in v0.9.13
  if (truemotion)
  {
    lambda = args[8].AsInt(1000 * blksize*blksizeV / 64);
    lsad = args[12].AsInt(1200);
    pnew = args[15].AsInt(50); // relative to 256 in v1.5.8
    plevel = args[13].AsInt(1);
    global = args[14].AsBool(true);
  }
  else // old versions 0.9.9.1 compatibility mode
  {
    lambda = args[8].AsInt(0);
    lsad = args[12].AsInt(400);
    pnew = args[15].AsInt(0);
    plevel = args[13].AsInt(0);
    global = args[14].AsBool(false);
  }

  return new MVAnalyse(
    args[0].AsClip(),       // super
    blksize,
    blksizeV,                // v.1.7
    args[3].AsInt(0),       // levels skip
    args[4].AsInt(4),       // search type
    args[5].AsInt(2),       // search parameter
    args[6].AsInt(0),       // search parameter at finest level
    args[7].AsBool(false),  // is backward
    lambda,                  // lambda
    args[9].AsBool(true),   // chroma = true since v1.0.1
    args[10].AsInt(1),       // delta frame
    lsad,                    // lsad - SAD limit for lambda using - added by Fizick (was internal fixed to 400 since v0.9.7)
    plevel,                  // plevel - exponent for lambda scaling on level size  - added by Fizick
    global,                  // use global motion predictor - added by Fizick
    pnew,                    // pnew - cost penalty for new candidate vector - added by Fizick
    args[16].AsInt(pnew),    // pzero - v1.10.3
    args[17].AsInt(0),       // pglobal
    overlap,                 // overlap horizontal
    args[19].AsInt(overlap), // overlap vertical - v1.7
    args[20].AsString(""),   // outfile - v1.2.6
    args[21].AsInt(0),       // dct
    args[22].AsInt(0),       // divide
    args[23].AsInt(0),       // sadx264
    args[24].AsInt(10000),   // badSAD
    args[25].AsInt(24),      // badrange
    args[26].AsBool(true),   // isse
    args[27].AsBool(true),   // meander blocks scan
    args[28].AsBool(false),  // temporal predictor
    args[29].AsBool(false),  // try many
    args[30].AsBool(false),  // multi
    args[31].AsBool(true),   // mt
    args[32].AsInt(0),   // scaleCSAD
    args[33].AsInt(3),   // search_coarse default EXHAUSTIVE - svp
    args[34].AsBool(false),   // trymanyall default false
    env
  );
}








// lsb=true: the out16=true result in the stacked 16 bit format (Stacked16), the source checks of both
static void check_lsb_source(const VideoInfo& vi, bool out16, const char* name, IScriptEnvironment* env)
{
  if (out16)
    env->ThrowError("%s : cannot specify both lsb and out16 flag", name);
  if (!vi.IsY8() && !vi.IsYV12() && !vi.IsYV16() && !vi.IsYV24())
    env->ThrowError("%s : lsb=true needs an 8 bit Y8, YV12, YV16 or YV24 source (or use out16=true)", name);
}

// out16=true outputs Y16, YUV420P16, YUV422P16 or YUV444P16, unknown to classic Avisynth 2.6 (lsb=true works there)
static void check_out16_host(bool out16, const char* name, IScriptEnvironment* env)
{
  if (out16 && !ClipFnc::host_has_high_bit_depth(env))
    env->ThrowError("%s : out16=true needs Avisynth+ (16 bit formats), use lsb=true", name);
}

AVSValue __cdecl Create_MVDegrainX(AVSValue args, void* user_data, IScriptEnvironment* env)
{
  int level = (int)(intptr_t)user_data;

  int plane_param_index = 6; // base: MDegrain1
  int thsad_param_index = 4;
  int limit_param_index = 7;

  int param_index_shift = 0;
  switch (level) {
  case 6: param_index_shift = 10; break; // new PF 170105 MDegrain6
  case 5: param_index_shift = 8; break; // new PF 160926 MDegrain5
  case 4: param_index_shift = 6; break; // new PF 160926 MDegrain4
  case 3: param_index_shift = 4; break;
  case 2: param_index_shift = 2; break;
  }

  int plane = args[plane_param_index + param_index_shift].AsInt(4);
  int YUVplanes;

  switch (plane)
  {
  case 0:
    YUVplanes = 1;
    break;
  case 1:
    YUVplanes = 2;
    break;
  case 2:
    YUVplanes = 4;
    break;
  case 3:
    YUVplanes = 6;
    break;
  case 4:
  default:
    YUVplanes = 7;
  }

  int thSAD = args[thsad_param_index + param_index_shift].AsInt(400);  // thSAD

  // change limit. 2.7.25-: use 255 as default for all bit depth. v42: float
  const float limit = args[limit_param_index + param_index_shift].AsFloatf(255.f);
  const bool lsb = args[13 + param_index_shift].AsBool(false);
  const bool out16 = args[15 + param_index_shift].AsBool(false);
  if (lsb)
    check_lsb_source(args[0].AsClip()->GetVideoInfo(), out16, "MDegrainX", env);
  check_out16_host(out16, "MDegrainX", env);
  if (out16 && args[0].AsClip()->GetVideoInfo().IsYUY2())
    env->ThrowError("MDegrainX : only Y8, YV12, YV16 or YV24 allowed for out16");
  const bool planar = args[12 + param_index_shift].AsBool(false);
  return yuy2_wrapped(args[0].AsClip(), planar, env, [&](const PClip& source) -> PClip {
  PClip degrain = new MVDegrainX(
    source,                 // source
    args[1].AsClip(),       // super
    args[2].AsClip(),       // mvbw
    args[3].AsClip(),       // mvfw
    level >= 2 ? args[4].AsClip() : nullptr,       // mvbw2
    level >= 2 ? args[5].AsClip() : nullptr,       // mvfw2
    level >= 3 ? args[6].AsClip() : nullptr,       // mvbw3
    level >= 3 ? args[7].AsClip() : nullptr,       // mvfw3
    level >= 4 ? args[8].AsClip() : nullptr,       // mvbw4
    level >= 4 ? args[9].AsClip() : nullptr,       // mvfw4
    level >= 5 ? args[10].AsClip() : nullptr,       // mvbw5
    level >= 5 ? args[11].AsClip() : nullptr,       // mvfw5
    level >= 6 ? args[12].AsClip() : nullptr,       // mvbw6
    level >= 6 ? args[13].AsClip() : nullptr,       // mvfw6
    thSAD,                  // thSAD
    args[5 + param_index_shift].AsInt(thSAD),   // thSAD
    YUVplanes,              // YUV planes
    limit,                  // limit
    args[8 + param_index_shift].AsFloatf(limit),  // limitC
    args[9 + param_index_shift].AsInt(MV_DEFAULT_SCD1), // thSCD1
    args[10 + param_index_shift].AsInt(MV_DEFAULT_SCD2), // thSCD2
    args[11 + param_index_shift].AsBool(true),  // isse
    args[14 + param_index_shift].AsBool(true),  // mt
    out16 || lsb,           // out16
    level,
    env
  );
  if (lsb)
    return new Stacked16(degrain, env);
  return degrain; });
}




AVSValue __cdecl Create_MVSuper(AVSValue args, void*, IScriptEnvironment* env)
{
  // YUY2: the super clip is made from YV16 (Yuy2Planar.h) and stays YV16, flagged for MShow
  const bool planar = args[10].AsBool(false);
  return new MVSuper(
    yuy2_to_yv16(args[0].AsClip(), planar, env), // source
    args[1].AsInt(8),      // hpad
    args[2].AsInt(8),      // vpad
    args[3].AsInt(2),      // pel
    args[4].AsInt(0),      // levels
    args[5].AsBool(true),  // chroma
    args[6].AsInt(2),      // sharp
    args[7].AsInt(2),      // rfilter
    (args[8].Defined() ? yuy2_to_yv16(args[8].AsClip(), planar, env) : 0), // pelclip
    args[9].AsBool(true),   // isse2
    args[11].AsBool(true), // mt
    args[0].AsClip()->GetVideoInfo().IsYUY2(), // yuy2_source
    args[12].AsInt(0),     // edgepad
    args[13].AsInt(args[12].AsInt(0)), // edgepadV
    env
  );
}

// [HybridBob] only what the bob needs, under names of its own, so that an
// installed mvtools2 is neither replaced nor used
#include "../pool.h"
const AVS_Linkage *AVS_linkage = 0;

void RegisterMvtools(IScriptEnvironment* env, const AVS_Linkage* const vectors) {
  AVS_linkage = vectors;
  static const PooledFilter filters[] = {
    { "HybridBob_MSuper", "c[hpad]i[vpad]i[pel]i[levels]i[chroma]b[sharp]i[rfilter]i[pelclip]c[isse]b[planar]b[mt]b[edgepad]i[edgepadV]i", Create_MVSuper, 0 },
    { "HybridBob_MAnalyse", "c[blksize]i[blksizeV]i[levels]i[search]i[searchparam]i[pelsearch]i[isb]b[lambda]i[chroma]b[delta]i[truemotion]b[lsad]i[plevel]i[global]b[pnew]i[pzero]i[pglobal]i[overlap]i[overlapV]i[outfile]s[dct]i[divide]i[sadx264]i[badSAD]i[badrange]i[isse]b[meander]b[temporal]b[trymany]b[multi]b[mt]b[scaleCSAD]i[search_coarse]i[trymanyall]b", Create_MVAnalyse, 0 },
    { "HybridBob_MCompensate", "ccc[scbehavior]b[recursion]f[thSAD]i[fields]b[time]f[thSCD1]i[thSCD2]i[isse]b[planar]b[mt]b[tr]i[center]b[cclip]c[thSAD2]i", Create_MVCompensate, 0 },
    { "HybridBob_MDegrain1", "cccc[thSAD]i[thSADC]i[plane]i[limit]f[limitC]f[thSCD1]i[thSCD2]i[isse]b[planar]b[lsb]b[mt]b[out16]b", Create_MVDegrainX, (void *)1 },
  };
  for (const PooledFilter& f : filters) AddPooledFunction(env, &f);
}
