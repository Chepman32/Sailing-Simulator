#pragma once

#include "CoreMinimal.h"

class UWorld;

namespace Sailing
{
struct FPickupTarget
{
    int32 Index = INDEX_NONE;
    double Alignment = 0.;
};

struct FPickupAim
{
    FVector Eye;
    FVector Forward;
    FVector ReachOrigin;

    // Use the centre of the physical object, with a small angular allowance for aiming at its edge.
    double AlignmentTo(const UWorld& World, FVector Centre, double RadiusCm, double ReachCm) const;
};
}
