#pragma once

#include "SailingChart.h"

namespace Sailing::Missions
{
struct FTarget
{
    FVector2D PositionM;
    FString Title;
    TOptional<double> ElevationM={};
};

TOptional<FTarget> Target(const ASailingYachtPawn& Yacht,ESailingMission Kind,int32 Index);
int32 NearestCache(const ASailingYachtPawn& Yacht);
}
