#pragma once
#include "avisynth.h"

// A filter that keeps state while it works, and how to make it
struct PooledFilter
{
  const char* name;
  const char* params;
  AVSValue (__cdecl* create)(AVSValue args, void* user_data, IScriptEnvironment* env);
  void* user_data;
};

// Registers it so that it can be used by several threads at the same time (see pool.cpp).
// The description has to stay where it is.
void AddPooledFunction(IScriptEnvironment* env, const PooledFilter* filter);
