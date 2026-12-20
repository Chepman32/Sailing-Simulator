#include "SailingSharks.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "SailingTrial.h"
#include "SailingEncounter.h"
#include "SailingIslandCoast.h"
#include "SailingExplorer.h"
#include "SailingPlume.h"
#include "SailingSeabed.h"

namespace
{
FVector2D Tangent(FVector2D V) { return {-V.Y, V.X}; }
}

ASailingSharks::ASailingSharks()
{
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.TickGroup = TG_PostPhysics;
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Swimmers")));
    Body = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ReefSharkOne"));
    Body->SetupAttachment(GetRootComponent());
    Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Body->SetCastShadow(false);
    Body->SetRelativeScale3D(FVector(1.25));
    Body->SetVisibility(false);
    Blood=CreateDefaultSubobject<USailingPlume>(TEXT("WaterPlume"));
}

void ASailingSharks::BeginPlay()
{
    Super::BeginPlay();
    Body->SetStaticMesh(SharkMesh);
}

bool ASailingSharks::OpenWater(FVector2D Cm, const ASailingYachtPawn& Yacht, double DiveCm) const
{
    if (Yacht.HasCoralCoast() && Sailing::InPortWater(Cm*.01,14.)) return false;
    // A deck overhead, a reef crown or a beach all interrupt the same water column.
    return !GetWorld()->LineTraceTestByChannel(FVector(Cm, 8000), FVector(Cm, -235.-DiveCm), ECC_Visibility,
        FCollisionQueryParams(SCENE_QUERY_STAT(SharkWaterColumn), true, &Yacht));
}

void ASailingSharks::Tick(float Dt)
{
    Super::Tick(Dt);
    if (Blood) Blood->Advance(FMath::Min(Dt,.15f));
    auto* Yacht = Cast<ASailingYachtPawn>(UGameplayStatics::GetPlayerPawn(this,0));
    if (!Yacht || !SharkMesh || Dt<=0) return;
    const double Step = FMath::Min(double(Dt),.05);
    Sailing::FSharkMotion& Swim = S.Motion;
    const FVector2D Center(Yacht->GetActorLocation()), Travel(Yacht->GetVelocity());
    const FVector2D Bow = FVector2D(Yacht->GetActorForwardVector()).GetSafeNormal();
    const double Time = GetWorld()->GetTimeSeconds();
    auto& Explorer=Yacht->Explorer();
    // A reset can move the yacht by less than the width of the patrol.
    const double PlausibleTravel = Travel.Size()*Dt+600.;
    const bool Relocated = FVector2D::DistSquared(Center,PreviousYacht)>FMath::Square(PlausibleTravel);
    PreviousYacht = Center;
    const double Dive = Sailing::SharkDive(Time);
    constexpr double DiveDepthCm = 1550.;
    const double DepthCm = DiveDepthCm*Dive;
    const double Cycle = FMath::Fmod(Time,100.);
    // Complete the offshore leg and return to patrol range while still at depth.
    const double Offshore = FMath::SmoothStep(30.,44.,Cycle) * (1.-FMath::SmoothStep(77.,90.,Cycle));
    const double Passing = FMath::SmoothStep(5.,14.,Cycle) * (1.-FMath::SmoothStep(21.,30.,Cycle));
    const double Radius = 3070. - 285.*Passing + 4000.*Offshore;
    const double Cruise = 154. + 28.*Passing;
    if (Dive >= .999 && FMath::Abs(FVector2D::Distance(Center,Swim.Position)-Radius)>950.)
        S.bPlaced = false;
    if (Relocated)
    {
        S.bPlaced=false;
        S.AttackStart=-1.;
        S.AttackBlend=0.;
    }
    if (!S.bPlaced)
    {
        // A relocation at depth can precede the next position probe. Hide the
        // old body immediately, including during that short retry interval.
        Body->SetVisibility(false);
        if (!Relocated && Time < S.NextLook) return;
        S.NextLook = Time + .32;
        for (int32 J=0; J<16; ++J)
        {
            const FVector2D Ray = Bow.GetRotated(-42. + J*22.5);
            const FVector2D Place = Center + Radius*Ray;
            const FVector2D Entry = Travel + Tangent(Ray)*Cruise;
            const FVector2D Heading = Entry.IsNearlyZero() ? Tangent(Ray) : Entry.GetSafeNormal();
            if (!OpenWater(Place,*Yacht,DepthCm) || !OpenWater(Place+Heading*450,*Yacht,DepthCm)) continue;
            // Deep water on the other side of a moored ship is reachable only
            // by swimming around its ends. Start on the yacht's side instead.
            if (GetWorld()->LineTraceTestByChannel(FVector(Center,-80.),FVector(Place,-80.),ECC_Visibility,
                FCollisionQueryParams(SCENE_QUERY_STAT(SharkApproach),true,Yacht))) continue;
            Swim = {};
            Swim.Position = Place;
            Swim.Direction = Heading;
            Swim.Speed = FMath::Clamp(Entry.Size(),Sailing::SharkCruiseFloor,Sailing::SharkTopSpeed);
            S.FilteredSurfaceCm = 100.*Yacht->SurfaceHeightM(Place*.01);
            S.Turn=1;
            S.FollowVelocity=Travel;
            S.Avoidance=FVector2D::ZeroVector;
            S.HoldCourseUntil=0;
            S.bPlaced = S.bHasRoom = S.bForwardClear = true;
            break;
        }
        if (!S.bPlaced) return;
    }
    const FVector2D Offset = Swim.Position - Center;
    const double Range = Offset.Size();
    const FVector2D Radial = Range > 1 ? Offset/Range : Bow;
    S.FollowVelocity = FMath::Lerp(S.FollowVelocity,Travel,1.-FMath::Exp(-2.1*Step));
    const FVector2D Follow = S.FollowVelocity + Radial*FMath::Clamp((Radius-Range)*1.35,-460.,520.);
    const FVector2D Along = Tangent(Radial) * Cruise;
    if (Time >= S.NextLook)
    {
        S.NextLook = Time + .23;
        const double BrakingRoom = .23*Swim.Speed + FMath::Square(Swim.Speed)/(2.*Sailing::SharkBraking);
        S.bForwardClear = OpenWater(Swim.Position+Swim.Direction*FMath::Max(140.,BrakingRoom),*Yacht,DepthCm);
        auto ClearAhead = [&](FVector2D V)
        {
            const FVector2D Ahead = Swim.Position + V*.9 + V.GetSafeNormal()*310.;
            return OpenWater(Ahead,*Yacht,DepthCm) && OpenWater((Swim.Position+Ahead)*.5,*Yacht,DepthCm);
        };
        // Stick to a safe detour long enough to swim it, even when the yacht changes course.
        if (S.Avoidance.IsNearlyZero() || Time>=S.HoldCourseUntil || !ClearAhead(S.Avoidance))
        {
            S.Avoidance = FVector2D::ZeroVector;
            S.bHasRoom = ClearAhead(Follow+Along*S.Turn);
            if (!S.bHasRoom && ClearAhead(Follow-Along*S.Turn))
            {
                S.Turn = -S.Turn;
                S.Avoidance = Follow+Along*S.Turn;
                S.bHasRoom = true;
            }
            if (!S.bHasRoom)
            {
                const FVector2D AlongEdge = (Follow+Along*S.Turn).GetSafeNormal()*FMath::Max(175.,S.FollowVelocity.Size());
                double BestError=TNumericLimits<double>::Max();
                for (double Angle : {45.,-45.,75.,-75.,105.,-105.,145.,-145.,180.})
                {
                    const FVector2D V = AlongEdge.GetRotated(Angle*S.Turn);
                    const double Separation=FVector2D::Distance(Swim.Position+V*1.3,Center+S.FollowVelocity*1.3);
                    const double TurnCost=180.*(1.-FVector2D::DotProduct(Swim.Direction,V.GetSafeNormal()));
                    const double Error=FMath::Abs(Separation-Radius)+.48*FMath::Abs(Angle)+TurnCost;
                    if (Separation<2350 || Error>=BestError || !ClearAhead(V)) continue;
                    BestError=Error;
                    S.Avoidance=V;
                    S.bHasRoom=true;
                }
            }
            S.HoldCourseUntil=Time+.9;
        }
    }
    FVector2D Desired = S.Avoidance.IsNearlyZero() ? Follow+Along*S.Turn : S.Avoidance;
    const FVector Target=Explorer.GetComponentLocation()-FVector(0,0,39.);
    const bool bEligible=Explorer.Mode()==ESkipperMode::Swim && !Explorer.Incapacitated() &&
        (!Yacht->HasCoralCoast() || !Sailing::InPortWater(FVector2D(Target)*.01,4.));
    const double ToSwimmer=FVector::DistSquared(Target,Body->GetComponentLocation());
    if (!bEligible || ToSwimmer>FMath::Square(980.) || (S.AttackStart>=0. && Time-S.AttackStart>3.2))
    {
        if (S.AttackStart>=0.) S.NextAttack=Time+5.;
        S.AttackStart=-1.;
    }
    if (bEligible && S.AttackStart<0. && Time>=S.NextAttack && Body->IsVisible() &&
        ToSwimmer<=FMath::Square(500.) && OpenWater(FVector2D(Target),*Yacht))
        S.AttackStart=Time;
    const bool bCharging=S.AttackStart>=0.;
    const bool bRetreating=Time<S.RetreatUntil;
    if (bCharging)
        Desired=(FVector2D(Target)-Swim.Position).GetSafeNormal()*
            FMath::Lerp(200.,780.,FMath::SmoothStep(.14,.86,Time-S.AttackStart));
    else if (bRetreating)
        Desired=(Swim.Direction+Radial*.37).GetSafeNormal()*510.;
    S.AttackBlend=FMath::Lerp(S.AttackBlend,bCharging ? 1. : 0.,1.-FMath::Exp(-2.4*Step));
    const double CruiseClimb = DiveDepthCm*(Sailing::SharkDive(FMath::Max(0.,Time-.05))-Sailing::SharkDive(Time+.05))/.1;
    const double Climb=FMath::Lerp(CruiseClimb,FMath::Clamp((Target.Z+54.-Body->GetComponentLocation().Z)*2.2,-420.,450.),S.AttackBlend);
    const double SurfaceWeight = (1.-FMath::SmoothStep(.02,.20,Dive))*(1.-.79*S.AttackBlend);
    const FVector4f PreviousShape = Swim.SwimDeformation();
    const FVector2D LastPosition = Swim.Position;
    const bool bCanCharge=bCharging && OpenWater(Swim.Position+Swim.Direction*170.,*Yacht);
    Sailing::AdvanceSharkMotion(Swim,Desired,bCanCharge || (S.bHasRoom && S.bForwardClear),Climb,SurfaceWeight,Step);
    // A fast following shark can coast past a periodic steering probe. Keep its
    // whole body seaward, even during the submerged phase of the encounter.
    if (Yacht->HasCoralCoast() && Sailing::InPortWater(Swim.Position*.01,3.5))
    {
        Swim.Position = LastPosition;
        Swim.Speed = 0.;
        S.NextLook = Time;
    }

    // Keep the dorsal tip near the surface while letting the body ride through smaller waves.
    const double Surface = 100.*Yacht->SurfaceHeightM(Swim.Position*.01);
    S.FilteredSurfaceCm = FMath::Lerp(S.FilteredSurfaceCm,Surface,1.-FMath::Exp(-3.4*Step));
    const double Lag = S.FilteredSurfaceCm-Surface;
    const double NearSurface = Surface + Lag/FMath::Sqrt(1.+FMath::Square(Lag/11.));
    const double CruiseZ=FMath::Lerp(S.FilteredSurfaceCm,NearSurface,SurfaceWeight)+25.+2.*FMath::Sin(Time*.83)-DepthCm;
    const double StrikeZ=FMath::Min(Surface+23.,Target.Z+54.);
    const double Fin=FMath::Lerp(CruiseZ,StrikeZ,S.AttackBlend);
    const FRotator Rot(Swim.Pitch,FMath::RadiansToDegrees(FMath::Atan2(Swim.Direction.Y,Swim.Direction.X)),Swim.Bank);
    Body->SetWorldLocationAndRotation(FVector(Swim.Position,Fin),Rot);
    if (!Sailing::Seabed::ClearSwimVolume(*Yacht,*Body,{5.,115.,35.}))
    {
        Body->SetVisibility(false);
        S.bPlaced=false;
        S.AttackStart=-1.;
        S.AttackBlend=0.;
        return;
    }
    const FVector4f Shape = Swim.SwimDeformation();
    const float Frames[] = {Shape.X,Shape.Y,Shape.Z,Shape.W,PreviousShape.X,PreviousShape.Y,PreviousShape.Z,PreviousShape.W};
    Body->SetCustomPrimitiveDataFloatArray(0,MakeConstArrayView(Frames));
    Body->SetVisibility(Dive < .999 || S.AttackBlend>.03);
    if (!bCharging || !bEligible || Time-S.AttackStart<.27) return;
    const FVector Nose=Body->GetComponentTransform().TransformPosition(FVector(SharkMesh->GetBoundingBox().Max.X*.86,0.,-35.));
    if (FVector::DistSquared(Nose,Target)>FMath::Square(130.) ||
        FVector2D::DotProduct((FVector2D(Target)-Swim.Position).GetSafeNormal(),Swim.Direction)<.72) return;
    if (GetWorld()->LineTraceTestByChannel(Nose,Target,ECC_Visibility,
        FCollisionQueryParams(SCENE_QUERY_STAT(SharkStrike),true,Yacht))) return;
    Explorer.Injure(.43f);
    S.AttackStart=-1.;
    S.RetreatUntil=Time+2.35;
    S.NextAttack=Time+8.;
    const auto Sea=Yacht->SeaFrame();
    const FVector Flow=Sailing::SampleSea(FVector2D(Target)*.01,Sea.TimeS,Explorer.DepthM(),Sea.Scale,Yacht->HasCoralCoast()).VelocityMps*100.;
    for (int32 I=0; I<8; ++I)
    {
        const FVector Out(Tangent(Swim.Direction).GetRotated(I*137.5),0.);
        Blood->Emit(Target+Out*(8.+I*4.)+FVector(0.,0.,-I*5.),Flow*.40+Out*(9.+I*2.),
            11.f+I*2.4f,3.8f+I*.21f,.93f,FLinearColor(.31f,.014f,.024f));
    }
}
