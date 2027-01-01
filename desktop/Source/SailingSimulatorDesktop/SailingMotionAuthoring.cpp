#include "SailingMotionAuthoring.h"

#if WITH_EDITOR
#include "Animation/AnimData/IAnimationDataController.h"
#include "Animation/AnimSequence.h"

bool USailingMotionAuthoring::CommitPerformance(UAnimSequence* Sequence,int32 SamplesPerSecond,int32 KeyCount)
{
    if (!Sequence) return false;
    // SetFrameRate edits the source model only. The populated notification
    // propagates that rate to the platform sampler before recompression.
    // This part of IAnimationDataController is not exposed to Python.
    auto& Controller=Sequence->GetController();
    Controller.NotifyPopulated();
    Controller.CloseBracket(false);
    return Sequence->GetSamplingFrameRate()==FFrameRate(SamplesPerSecond,1)
        && Sequence->GetNumberOfSampledKeys()==KeyCount;
}
#endif
