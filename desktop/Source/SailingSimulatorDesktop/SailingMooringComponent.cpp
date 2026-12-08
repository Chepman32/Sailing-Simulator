#include "SailingMooringComponent.h"

#include "SailingIslandCoast.h"
#include "SailingArchipelago.h"
#include "SailingPhysics.h"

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

namespace Meridian
{
FVector2D BerthCenter(int32 Index)
{
    const auto& Cay=Islands::Cays()[Index];
    return OriginM+Cay.Pier()-FVector2D(0.,Islands::PierHalfWidth+3.42);
}

bool CanMoor(FVector2D Position, FVector2D Heading, FVector2D Velocity, int32 Berth)
{
    const FVector2D Offset=Position-BerthCenter(Berth);
    return FMath::Abs(Offset.X)<=3. && Offset.Y>=-.38 && Offset.Y<=.40 &&
        FMath::Abs(Heading.X)>=.9659258 && Velocity.SizeSquared()<=FMath::Square(.65) && FMath::Abs(Velocity.Y)<=.35;
}
}
}
