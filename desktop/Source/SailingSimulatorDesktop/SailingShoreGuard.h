#pragma once

#include "SailingPhysics.h"

class UWorld;

namespace Sailing
{
inline constexpr double HullHalfLengthM = 5.5;
inline constexpr double HullHalfBeamM = 2.7;
inline constexpr double PontoonRadiusM = .70;

struct FShoreContact
{
    double ClearanceM = TNumericLimits<double>::Max();
    FVector2D Seaward = FVector2D::ZeroVector;
    FVector2D HullOffsetM = FVector2D::ZeroVector;
    bool bBerthWall = false;
};

// Keel-depth obstacles for navigation and mean-water shorelines for coastal sound.
// The game thread builds it once. Fixed-step physics only reads these polygons.
class FShoreMap
{
public:
    explicit FShoreMap(UWorld& World);
    static constexpr double BeachWidthM = 15.;
    bool CanPlant(FVector2D RootM) const;
    bool ByPier(FVector2D CenterM) const;
    FShoreContact AtPier(FVector2D CenterM, FVector2D Bow) const;
    FShoreContact AtHull(FVector2D CenterM, FVector2D Bow) const;
    bool CorridorClear(FVector2D StartM, FVector2D EndM, double MarginM) const;
    bool OffshoreLane(FVector2D StartM, FVector2D EndM, double MarginM) const;
    // Zero on land and inside the marina. Distances above LimitM are clamped.
    double OffshoreDistanceM(FVector2D ListenerM, double LimitM) const;

private:
    struct FEdge
    {
        FVector2D Start, Delta;
        double InverseLengthSquared;
        bool bBerthWall;
    };
    struct FBarrier
    {
        FBox2D Bounds{ForceInit};
        TArray<FEdge> Edges;
    };
    static bool ClearOf(TConstArrayView<FBarrier> Polygons, FVector2D StartM, FVector2D EndM, double MarginM);
    TArray<FBarrier> Barriers, Shorelines;
    TArray<FBox2D> PierFenders;
    struct FWaterObstacle { FVector2D Center; double Radius; };
    TArray<FWaterObstacle> WaterObstacles;
    static void AddBarrier(TArray<FBarrier>& Polygons, TConstArrayView<FVector2D> Rim, bool bMeridian = false);
};

struct FShoreGuard
{
    // Returns true when the hull has failed to clear the shallows under its own motion.
    bool Constrain(const FShoreMap& Map, const FRigidState& Boat, const FHelm& Helm, double Dt, FLoads& Loads);
private:
    int32 PassingSide = 0;
    double GroundedSeconds = 0;
    double StalledSeconds = 0;
};
}
