#include "SailingMooringComponent.h"

#include "SailingIslandCoast.h"
#include "SailingArchipelago.h"
#include "SailingShoreGuard.h"

namespace Sailing
{
void FMooring::Advance(double Dt)
{
    if (!Active()) return;
    if (bReleasing)
    {
        Strength=FMath::Max(0.,Strength-Dt/.5);
        if (Strength==0.) *this={};
    }
    else Strength=FMath::Min(1.,Strength+Dt/.8);
}

void FMooring::Apply(const FRigidState& Boat, FLoads& Loads) const
{
    if (!Active() || Strength<=0) return;
    const FVector2D Position(Boat.OriginM);
    const FVector2D Heading(Boat.Rotation.GetForwardVector().GetSafeNormal2D());
    const FVector2D TowardWall=FVector2D(0,1);
    for (const double End : {-1.,1.})
    {
        const FVector2D Lever=Heading*(End*4.2)+TowardWall*2.17;
        const FVector2D Bollard=CenterM+Bow*(End*6.55)+TowardWall*Meridian::BerthSetbackM;
        const FVector2D Line=Bollard-Position-Lever;
        const double Span=Line.Size();
        constexpr double SlackLength=3.04;
        const double Stretch=Span-SlackLength;
        if (Stretch<=0.) continue;
        const FVector2D Along=Line/Span;
        const FVector2D Speed=FVector2D(Boat.VelocityMps)+FVector2D(-Lever.Y,Lever.X)*Boat.AngularVelocityRad.Z;
        const double Tension=FMath::Clamp(15100.*Stretch-7800.*FVector2D::DotProduct(Speed,Along),0.,20000.);
        const FVector2D Force=Along*Tension*Strength;
        Loads.ForceN+=FVector(Force,0);
        Loads.TorqueNm.Z+=FVector2D::CrossProduct(Lever,Force);
    }
    const double Fender=Position.Y-CenterM.Y-.30;
    if (Fender>0)
        Loads.ForceN.Y-=Strength*FMath::Clamp(Fender*18000.+Boat.VelocityMps.Y*8000.,0.,20000.);
}

FMooringPose MooringStoppingPose(FMooringPose Pose, FVector2D VelocityMps, double YawRate)
{
    // Reserve room for control latency and use a lower brake rate than the drive can supply.
    Pose.PositionM += VelocityMps * (.25 + VelocityMps.Size() / (2. * 1.25));
    Pose.HeadingRad = FMath::UnwindRadians(Pose.HeadingRad + .55 * YawRate);
    return Pose;
}

bool MooringAtRest(FVector2D VelocityMps, double YawRate)
{
    return VelocityMps.SizeSquared() <= FMath::Square(.24) && FMath::Abs(YawRate) <= .095;
}

bool MooringReached(FMooringPose Pose, FMooringPose Target)
{
    return FVector2D::DistSquared(Pose.PositionM, Target.PositionM) <= FMath::Square(.26) &&
        FMath::Abs(FMath::UnwindRadians(Pose.HeadingRad - Target.HeadingRad)) <= FMath::DegreesToRadians(3.5);
}

void FMooringDrive::Apply(const FRigidState& Boat, FLoads& Loads) const
{
    if (Weight <= 0.) return;

    const FVector2D Bow(Boat.Rotation.GetForwardVector().GetSafeNormal2D());
    const FVector2D Offset = Target.PositionM - FVector2D(Boat.OriginM);
    FVector2D DesiredSpeed = (Offset * 1.08).GetClampedToMaxSize(MaxSpeedMps);
    // Allow small sideways corrections during docking and favour motion along the hull.
    const double Sway = FMath::Abs(FVector2D::CrossProduct(Bow, DesiredSpeed));
    DesiredSpeed *= .60 / FMath::Max(.60, Sway);
    const double AccelerationLimit = MaxSpeedMps > 0. ? 1.10 : 1.65;
    const FVector2D Demand = ((DesiredSpeed - FVector2D(Boat.VelocityMps)) * 2.65).GetClampedToMaxSize(AccelerationLimit);
    const FVector2D Assist = (Demand * MassKg - FVector2D(Loads.ForceN)).GetClampedToMaxSize(1.8 * MassKg);
    Loads.ForceN += FVector(Assist * Weight, 0.);

    const double Error = FMath::UnwindRadians(Target.HeadingRad - FMath::Atan2(Bow.Y, Bow.X));
    const double DesiredYawRate = MaxSpeedMps > 0. ? FMath::Clamp(Error * 1.6, -.42, .42) : 0.;
    constexpr double YawInertia = MassKg * (4. * (HullHalfLengthM * HullHalfLengthM + HullHalfBeamM * HullHalfBeamM)) / 12.;
    const double YawDemand = FMath::Clamp((DesiredYawRate - Boat.AngularVelocityRad.Z) * 2.75, -.59, .59);
    Loads.TorqueNm.Z += Weight * FMath::Clamp(YawDemand * YawInertia - Loads.TorqueNm.Z, -.68 * YawInertia, .68 * YawInertia);
}

namespace Meridian
{
FVector2D PierFootingM(int32 Index, FVector2D FromM)
{
    const auto& Cay=Islands::Cays()[Index];
    const FVector2D Head=OriginM+Cay.Pier();
    const FVector2D P=FromM-Head;
    const bool Yard=&Cay==&Islands::FirstStop(EMeridianService::Yard);
    const double Left=Yard ? Islands::YardPierReach : Islands::PierHalfLength;
    const FVector2D Tee(FMath::Clamp(P.X,-Left+.65,Islands::PierHalfLength-.65),
        FMath::Clamp(P.Y,-Islands::PierHalfWidth+.65,Islands::PierHalfWidth-.65));
    const FVector2D Walk(FMath::Clamp(P.X,-.88,.88),
        FMath::Clamp(P.Y,0.,Cay.Rim(-UE_HALF_PI).Y-Cay.Pier().Y-.65));
    return Head+(FVector2D::DistSquared(P,Tee)<FVector2D::DistSquared(P,Walk) ? Tee : Walk);
}

int32 NearbyPier(FVector2D FromM, double ReachM)
{
    const auto Cays=Islands::Cays();
    for (int32 I=0; I<Cays.Num(); ++I)
    {
        if (!Cays[I].HasPier()) continue;
        const FVector2D D=FromM-OriginM-Cays[I].Centre;
        if (D.SizeSquared()>FMath::Square(200.+ReachM)) continue;
        if (FVector2D::DistSquared(FromM,PierFootingM(I,FromM))<=FMath::Square(ReachM)) return I;
    }
    return INDEX_NONE;
}

FVector2D BerthCenter(int32 Index)
{
    const auto& Cay=Islands::Cays()[Index];
    return OriginM+Cay.Pier()-FVector2D(0.,Islands::PierHalfWidth+3.42);
}
}
}
