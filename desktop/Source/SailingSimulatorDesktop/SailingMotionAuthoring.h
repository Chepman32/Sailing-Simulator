#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"
#include "SailingMotionAuthoring.generated.h"

class UAnimSequence;

/** Editor bridge for the animation controller's native population event. */
UCLASS()
class USailingMotionAuthoring final : public UBlueprintFunctionLibrary
{
    GENERATED_BODY()

public:
#if WITH_EDITOR
    UFUNCTION(BlueprintCallable, Category = "Sailing|Editor")
    static bool CommitPerformance(UAnimSequence* Sequence,int32 SamplesPerSecond,int32 KeyCount);
#endif
};
