#include "SailingPickup.h"
#include "Engine/World.h"

bool Sailing::FPickupAim::TargetsMarker(const UWorld& World,FVector Centre,double RadiusCm,double ReachCm) const
{
    if (FVector::DistSquared(Centre,ReachOrigin)>FMath::Square(ReachCm)) return false;
    const FVector Offset=Centre-Eye;
    const double Along=FVector::DotProduct(Forward,Offset);
    const double Tolerance=FMath::Min(RadiusCm+Along*.065,Along*.28);
    return Along>0. && Offset.SizeSquared()-Along*Along<=FMath::Square(Tolerance) &&
        !World.LineTraceTestByChannel(Eye,Centre,ECC_Visibility,FCollisionQueryParams(SCENE_QUERY_STAT(SailingMarkerAim),true));
}

double Sailing::FPickupAim::AlignmentTo(const UWorld& World,FVector Point,double ReachCm) const
{
    if (FVector::DistSquared(Point,ReachOrigin)>FMath::Square(ReachCm)) return 0.;
    const FVector Offset=Point-Eye;
    const double Along=FVector::DotProduct(Forward,Offset);
    if (Along<=0.) return 0.;

    // The ellipse covers the central 35% of viewport width and height.
    const FVector Right=FVector::CrossProduct(FVector::UpVector,Forward).GetSafeNormal();
    const FVector Up=FVector::CrossProduct(Forward,Right);
    const double Projected=Along*TanHalfFov;
    const FVector2D Screen(FVector::DotProduct(Offset,Right)/Projected, FVector::DotProduct(Offset,Up)*AspectRatio/Projected);
    const double DistanceSquared=Screen.SizeSquared();
    if (DistanceSquared>FMath::Square(.35)) return 0.;

    const FCollisionQueryParams Query(SCENE_QUERY_STAT(SailingPickup),true);
    if (World.LineTraceTestByChannel(Eye,Point,ECC_Visibility,Query) ||
        World.LineTraceTestByChannel(Eye,Point,ECC_Pawn,Query)) return 0.;
    return 1./(1.+DistanceSquared);
}
