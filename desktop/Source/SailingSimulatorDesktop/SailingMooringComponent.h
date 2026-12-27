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

struct FMooringPose
{
    FVector2D PositionM = FVector2D::ZeroVector;
    double HeadingRad = 0.;
    FVector2D Bow() const { return {FMath::Cos(HeadingRad), FMath::Sin(HeadingRad)}; }
};

struct FMooringDrive
{
    FMooringPose Target;
    double MaxSpeedMps = 0.;
    double Weight = 0.;
    void Apply(const FRigidState& Boat, FLoads& Loads) const;
};

FMooringPose MooringStoppingPose(FMooringPose Pose, FVector2D VelocityMps, double YawRate);
bool MooringAtRest(FVector2D VelocityMps, double YawRate);
bool MooringReached(FMooringPose Pose, FMooringPose Target);

namespace Meridian
{
    inline constexpr double BerthSetbackM=3.85;
    // Keep the boarding edge fixed while the pontoon extends towards open water.
    inline constexpr double PontoonBerthEdgeSetbackM=7.35;
    inline constexpr double PontoonWidthM=5.0;
    inline constexpr double FloatSetbackM=PontoonBerthEdgeSetbackM+PontoonWidthM*.5;
    inline constexpr double PontoonOuterSetbackM=PontoonBerthEdgeSetbackM+PontoonWidthM;
    inline constexpr double PontoonDeckM=.46;
    inline constexpr double PontoonRampWidthM=2.7;
    inline constexpr double PontoonRampOffsetM=8.0;
    inline constexpr double QuayLadderLeftM=2.9, QuayLadderRightM=13.;
    inline constexpr double WestVisitorPierX=-367., EastVisitorPierX=-146.;
    inline constexpr double VisitorPierWidthM=7.0;
    inline constexpr double VisitorDeckM=.62;
    FVector2D BerthCenter(int32 Index);
    inline constexpr double MooringReachM = 30.;
    // Nearest inset point on the walk, tee or shipyard extension in world metres.
    FVector2D PierFootingM(int32 Index, FVector2D FromM);
    int32 NearbyPier(FVector2D FromM, double ReachM);
}
}
