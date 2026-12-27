#pragma once
#include "avisynth.h"

// The built-in bob: QTGMC(preset=...) with its other settings at their defaults.
PClip Bob(PClip input, const char* preset, IScriptEnvironment* env);
