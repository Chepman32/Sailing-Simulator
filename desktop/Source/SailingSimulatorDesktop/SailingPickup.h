#pragma once

#include "CoreMinimal.h"

class UWorld;

namespace Sailing
{
struct FPickupTarget
{
    int32 Index = INDEX_NONE;
    double Alignment = 0.;
    double DistanceSquared = UE_DOUBLE_BIG_NUMBER;

    bool IsCloserToAimThan(const FPickupTarget& Other) const
    {
        return Index!=INDEX_NONE && (Other.Index==INDEX_NONE || Alignment>Other.Alignment+UE_DOUBLE_SMALL_NUMBER ||
            (FMath::IsNearlyEqual(Alignment,Other.Alignment,UE_DOUBLE_SMALL_NUMBER) && DistanceSquared<Other.DistanceSquared));
    }
};

struct FPickupAim
{
    FVector Eye;
    FVector Forward;
    FVector ReachOrigin;

    double TanHalfFov = 1.;
    double AspectRatio = 16./9.;

    double AlignmentTo(const UWorld& World,FVector Point,double ReachCm) const;
    bool TargetsMarker(const UWorld& World,FVector Centre,double RadiusCm,double ReachCm) const;
};
}
