#pragma once

#include "CoreMinimal.h"

namespace Sailing
{
struct FRigidState;
struct FLoads;

struct FMooring
{
    int32 Berth=INDEX_NONE;
    FVector2D CenterM=FVector2D::ZeroVector;
    FVector2D Bow=FVector2D(1,0);
    double Strength=0;
    bool bReleasing=false;
    bool Active() const { return Berth!=INDEX_NONE; }
    void Advance(double Dt);
    void Apply(const FRigidState& Boat, FLoads& Loads) const;
};

namespace Meridian
{
    inline constexpr double BerthSetbackM=3.85;
    inline constexpr double FloatSetbackM=8.8;
    inline constexpr double PontoonDeckM=.46;
    inline constexpr double VisitorDeckM=.62;
    FVector2D BerthCenter(int32 Index);
    bool CanMoor(FVector2D Position, FVector2D Heading, FVector2D Velocity, int32 Berth);
}
}
