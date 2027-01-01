#pragma once

#include "CoreMinimal.h"

class UWorld;

namespace Sailing
{
// Completes once on the game thread, with an empty array if no frame is available.
void CaptureSaveThumbnail(UWorld* World, TFunction<void(TArray<FColor>)> OnReady);
}
