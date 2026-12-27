/*
**   AviSynth+ makes one instance per thread of a filter that is MT_MULTI_INSTANCE,
**   but not of a filter that was made inside the constructor of another plugin
**   function. There it makes the whole outer function once per thread instead, here an
**   entire QTGMC with caches of its own, each of them repeating the work of the others.
**
**   So the filters of that kind bring their instances along: a frame takes an idle one,
**   or makes a new one if all are busy. To AviSynth+ they are MT_NICE_FILTER.
**
**   This program is free software; you can redistribute it and/or modify
**   it under the terms of the GNU General Public License as published by
**   the Free Software Foundation; either version 2 of the License, or
**   (at your option) any later version. See LICENSE.
*/
#include <mutex>
#include <vector>
#include "pool.h"

namespace {

class Pool : public IClip
{
  const PooledFilter* const filter;
  const std::vector<AVSValue> args;
  IScriptEnvironment* const main_env;
  // Never works. The vector clips of mvtools lead the filters after them to data inside
  // of the instance, which must neither go away nor change.
  PClip first;
  VideoInfo vi;
  std::mutex mutex;
  std::vector<PClip> idle;

  static std::vector<AVSValue> copy(const AVSValue& a)
  {
    std::vector<AVSValue> r;
    for (int i = 0; i < a.ArraySize(); ++i) r.push_back(a[i]);
    return r;
  }

  PClip make()
  {
    static std::mutex one_at_a_time;
    std::lock_guard<std::mutex> lock(one_at_a_time);
    return filter->create(AVSValue(args.data(), int(args.size())), filter->user_data, main_env).AsClip();
  }

public:
  Pool(const PooledFilter* f, const AVSValue& a, IScriptEnvironment* env) : filter(f), args(copy(a)), main_env(env)
  {
    first = make();
    vi = first->GetVideoInfo();
  }

  PVideoFrame __stdcall GetFrame(int n, IScriptEnvironment* env) override
  {
    PClip worker;
    {
      std::lock_guard<std::mutex> lock(mutex);
      if (!idle.empty()) {
        worker = idle.back();
        idle.pop_back();
      }
    }
    if (!worker) worker = make();
    PVideoFrame frame = worker->GetFrame(n, env); // after an exception the instance is not used again
    std::lock_guard<std::mutex> lock(mutex);
    idle.push_back(worker);
    return frame;
  }

  bool __stdcall GetParity(int n) override { return first->GetParity(n); }
  void __stdcall GetAudio(void* buf, int64_t start, int64_t count, IScriptEnvironment* env) override { first->GetAudio(buf, start, count, env); }
  const VideoInfo& __stdcall GetVideoInfo() override { return vi; }
  int __stdcall SetCacheHints(int cachehints, int) override { return cachehints == CACHE_GET_MTMODE ? MT_NICE_FILTER : 0; }
};

AVSValue __cdecl CreatePool(AVSValue args, void* filter, IScriptEnvironment* env)
{
  return new Pool(static_cast<const PooledFilter*>(filter), args, env);
}

} // namespace

void AddPooledFunction(IScriptEnvironment* env, const PooledFilter* filter)
{
  env->AddFunction(filter->name, filter->params, CreatePool, const_cast<PooledFilter*>(filter));
}
