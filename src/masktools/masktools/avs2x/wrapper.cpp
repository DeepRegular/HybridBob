#include "../filters/lut/lutxy/lutxy.h"
#include "../filters/logic/logic.h"
#include "../filters/morphologic/expand/expand.h"
#include "../filters/morphologic/inpand/inpand.h"
#include "../filters/support/adddiff/adddiff.h"
#include "../filters/support/makediff/makediff.h"
#include "../filters/support/clamp/clamp.h"

#include "../../avs2x/filter.h" // Filtering::Avisynth2x namespace

using namespace Filtering;
using namespace Filtering::MaskTools::Filters;

const AVS_Linkage *AVS_linkage = nullptr;

// [HybridBob] only what the bob needs
void RegisterMasktools(IScriptEnvironment* env, const AVS_Linkage* const vectors) {
    AVS_linkage = vectors;

   try {
     env->CheckVersion(8);
     Avisynth2x::has_at_least_v8 = true;
   }
   catch (const AvisynthError &) {
     Avisynth2x::has_at_least_v8 = false;
   }


   Avisynth2x::Filter<Morphologic::Inpand::Inpand>::create( env );
   Avisynth2x::Filter<Morphologic::Expand::Expand>::create( env );
   Avisynth2x::Filter<Lut::Dual::Lutxy>::create( env );
   Avisynth2x::Filter<Logic::Logic>::create( env );
   Avisynth2x::Filter<Support::MakeDiff::MakeDiff>::create( env );
   Avisynth2x::Filter<Support::AddDiff::AddDiff>::create( env );
   Avisynth2x::Filter<Support::Clamp::Clamp>::create( env );
}
