#include "removegrain.h"

const AVS_Linkage *AVS_linkage = nullptr;

// [HybridBob] only RemoveGrain, under a name of its own
void RegisterRgtools(IScriptEnvironment* env, const AVS_Linkage* const vectors) {
    AVS_linkage = vectors;
    env->AddFunction("HybridBob_RemoveGrain", "c[mode]i[modeU]i[modeV]i[planar]b[opt]i", Create_RemoveGrain, 0);
}
