#include "SailingPickup.h"
#include "Engine/World.h"

double Sailing::FPickupAim::AlignmentTo(const UWorld& World, FVector Centre, double RadiusCm, double ReachCm) const
{
    if (FVector::DistSquared(Centre, ReachOrigin) > FMath::Square(ReachCm)) return 0.;
    const FVector Offset = Centre - Eye;
    const double Along = FVector::DotProduct(Forward, Offset);
    if (Along <= 0.) return 0.;
    const double SidewaysSq = Offset.SizeSquared() - Along * Along;
    const double AimTolerance = FMath::Min(RadiusCm + Along * .065, Along * .28);
    if (SidewaysSq > FMath::Square(AimTolerance)) return 0.;

    const FCollisionQueryParams Query(SCENE_QUERY_STAT(SailingPickup), true);
    if (World.LineTraceTestByChannel(Eye, Centre, ECC_Visibility, Query)) return 0.;
    return Along / Offset.Size();
}
