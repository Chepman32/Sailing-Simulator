#include "SailingCrabs.h"
#include "SailingCoastalVisibility.h"
#include "SailingFinds.h"
#include "SailingIslandCoast.h"
#include "SailingSeabed.h"
#include "SailingTrial.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
constexpr double PatchCm=475.;
constexpr double HomeRangeCm=200.;
constexpr double AnimationRadiusCm=1350.;
bool Habitat(int32 Kind,double Z)
{
    return Kind==0 ? Z>=-16 && Z<=315 : Z< -40 && Z>Sailing::Seabed::TraceFloorCm;
}

FVector2D CrabHome(FIntPoint Cell, FRandomStream& R)
{
    R.Initialize(HashCombineFast(GetTypeHash(Cell.X),GetTypeHash(Cell.Y))^0x7d93ce1b);
    return FVector2D((Cell.X+R.FRandRange(.15f,.85f))*PatchCm,(Cell.Y+R.FRandRange(.15f,.85f))*PatchCm);
}
}
USailingCrabs::USailingCrabs()
{
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Red(TEXT("/Game/Coastal/Meshes/SM_CrabRed"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Blue(TEXT("/Game/Coastal/Meshes/SM_CrabBlue"));
    Models[0]=Red.Object; Models[1]=Blue.Object;
}
void USailingCrabs::Populate()
{
    HabitatBed=GetOwner()->FindComponentByClass<USailingSeabed>();
    static_assert((Side / 2) * PatchCm - HomeRangeCm >= Sailing::CoastalVisibility::RetireCm);
    for (int32 I=0; I<2; ++I)
    {
        auto* Mesh=NewObject<UInstancedStaticMeshComponent>(GetOwner());
        Meshes[I]=Mesh;
        Mesh->SetMobility(EComponentMobility::Movable);
        Mesh->SetStaticMesh(Models[I]);
        Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Mesh->SetGenerateOverlapEvents(false);
        Mesh->SetCanEverAffectNavigation(false);
        Mesh->SetAffectDistanceFieldLighting(false);
        // A moving school updates hundreds of instances. Their centimetre-sized
        // shells receive bounced light and cast direct shadows, but contribute
        // negligibly to the Lumen surface cache for the whole sea.
        Mesh->SetAffectDynamicIndirectLighting(false);
        Sailing::CoastalVisibility::SetDetailRange(*Mesh);
        Mesh->NumCustomDataFloats=4;
        Mesh->SetHasPerInstancePrevTransforms(true);
        Mesh->SetVisibility(false);
        Mesh->RegisterComponent();
        for (int32 J=0; J<Side*Side; ++J)
            InstanceIds[I][J]=Mesh->AddInstanceById(FTransform(FQuat::Identity,FVector::ZeroVector,FVector::ZeroVector));
    }
}

void USailingCrabs::Place(FCrab& C,FIntPoint Cell)
{
    C={};
    C.Cell=Cell;
    if (CollectedCells.Contains(Cell)) return;
    FRandomStream R;
    const FVector2D XY=CrabHome(Cell,R);
    if (!Sailing::Seabed::HabitatGround(*GetOwner(),XY,C.Home,C.Normal)) return;
    const bool Land=Habitat(0,C.Home.Z);
    if (!Land && !Habitat(1,C.Home.Z)) return;
    C.Species=Land ? 0 : 1;
    C.Position=C.Home;
    C.Course=C.Heading=R.FRandRange(-UE_PI,UE_PI);
    C.Width=Land ? R.FRandRange(.16,.26) : R.FRandRange(.28,.53);
    if (!Land && HabitatBed && HabitatBed->OverlapsReef(C.Home,55.*C.Width))
    {
        C.Species=INDEX_NONE;
        return;
    }
    C.Speed=Land ? R.FRandRange(12,23) : R.FRandRange(7,16);
    C.Phase=R.FRandRange(0,2*UE_PI);
    C.Gait=R.FRandRange(0,2*UE_PI);
    C.Decision=R.FRandRange(.5,3.5);
    C.bMoving=R.FRand()>.36;
}

void USailingCrabs::Scuttle(FCrab& C,FVector Eye,float Step)
{
    const FVector2D Away(C.Position-Eye);
    const FVector2D Home(C.Home-C.Position);
    C.Blocked=FMath::Max(0.f,C.Blocked-Step);
    C.Decision-=Step;
    if (C.Decision<=0)
    {
        C.bMoving=!C.bMoving;
        C.Decision=1.4f+1.05f*(1+FMath::Sin(C.Phase+Elapsed*.63f));
        C.Course=Home.SizeSquared()>135.*135. ? FMath::Atan2(Home.Y,Home.X) :
            C.Course+.64f*FMath::Sin(C.Phase+Elapsed);
    }
    const bool Flee=C.Blocked<=0 && Away.SizeSquared()<170.*170. && FMath::Abs(Eye.Z-C.Position.Z)<220.;
    if (Flee) C.Course=FMath::Atan2(Away.Y,Away.X);

    // The same sideways stance can lead with either set of legs. Reverse the stride
    // instead of spinning the shell through a half turn when the observer crosses it.
    float Turn=FMath::UnwindRadians(C.Course-C.Heading);
    const float Lead=FMath::Abs(Turn)>UE_HALF_PI ? -1.f : 1.f;
    if (Lead<0) Turn-=FMath::Sign(Turn)*UE_PI;
    const float Rate=C.Species==0 ? 4.6f : 2.8f;
    C.Heading=FMath::UnwindRadians(C.Heading+FMath::Clamp(Turn,-Rate*Step,Rate*Step));
    const float Target=Flee ? 2.7f : C.bMoving ? 1.f : 0.f;
    const float Demand=Lead*Target*C.Speed*FMath::Max(0.f,FMath::Cos(Turn));
    C.StrideSpeed=FMath::FInterpConstantTo(C.StrideSpeed,Demand,Step,C.Speed*(Flee ? 13.f : 7.f));
    const float Travel=C.StrideSpeed*Step;
    if (!FMath::IsNearlyZero(Travel))
    {
        const FVector2D Heading(FMath::Cos(C.Heading),FMath::Sin(C.Heading));
        const FVector2D NextXY=FVector2D(C.Position)+Heading*Travel;
        FVector Next,Up;
        if (FVector2D::DistSquared(NextXY,FVector2D(C.Home))<=FMath::Square(HomeRangeCm) &&
            SailingCoastalGround(*GetOwner(),NextXY,Next,Up,C.Position.Z+30.) &&
            Habitat(C.Species,Next.Z) && FMath::Abs(Next.Z-C.Position.Z)<FMath::Max(1.,1.5*FMath::Abs(Travel)) &&
            (C.Species==0 || !HabitatBed || !HabitatBed->OverlapsReef(Next,55.*C.Width)))
        {
            C.Position=Next;
            C.Normal=FMath::Lerp(C.Normal,Up,1.-FMath::Exp(-18.*Step)).GetSafeNormal();
            C.Gait=FMath::UnwindRadians(C.Gait+UE_TWO_PI*Travel/(C.Width*36.f));
        }
        else
        {
            C.Course=Home.SizeSquared()>100. ? FMath::Atan2(Home.Y,Home.X) : C.Course+UE_PI*.73f;
            C.bMoving=false;
            C.StrideSpeed=0;
            C.Decision=.24f;
            C.Blocked=1.2f;
        }
    }
    C.Effort=FMath::FInterpConstantTo(C.Effort,FMath::Min(1.f,FMath::Abs(C.StrideSpeed)/C.Speed),Step,7.f);
}

void USailingCrabs::Advance(const ASailingYachtPawn& Yacht,float Dt)
{
    if (!Meshes[0]) return;
    const FVector Eye=Yacht.CoastalViewLocation();
    Elapsed+=Dt;
    const float Step=FMath::Min(.08f,Dt);
    const int32 X=FMath::FloorToInt(Eye.X/PatchCm), Y=FMath::FloorToInt(Eye.Y/PatchCm);
    bool InView[2]{};
    for (int32 Dy=-Side/2; Dy<=Side/2; ++Dy)
    for (int32 Dx=-Side/2; Dx<=Side/2; ++Dx)
    {
        const FIntPoint Cell(X+Dx,Y+Dy);
        const int32 I=((Cell.X%Side+Side)%Side)+Side*((Cell.Y%Side+Side)%Side);
        auto& C=Animals[I];
        if (Cell!=C.Cell)
        {
            if (C.Species!=INDEX_NONE && C.bVisible)
                Meshes[C.Species]->UpdateInstanceTransform(I,FTransform(FQuat::Identity,C.Position,FVector::ZeroVector),false,false,true);
            Place(C,Cell);
        }
        if (C.Species==INDEX_NONE) continue;
        const double RangeSq=FVector::DistSquared(Eye,C.Position);
        const bool Visible=RangeSq<FMath::Square(Sailing::CoastalVisibility::RetireCm);
        InView[C.Species]|=Visible;
        const bool Animate=RangeSq<FMath::Square(AnimationRadiusCm);
        if (!Animate && !C.bAnimated && Visible==C.bVisible) continue;
        auto* Mesh=Meshes[C.Species].Get();
        FTransform Previous;
        const bool History=C.bVisible && Visible && Mesh->GetInstanceTransform(I,Previous);
        const float OldGait=C.Gait, OldEffort=C.Effort;
        if (Animate) Scuttle(C,Eye,Step);
        else C.Effort=C.StrideSpeed=0;
        const FVector BodyForward(FMath::Sin(C.Heading),-FMath::Cos(C.Heading),0);
        const auto Rotation=FRotationMatrix::MakeFromZX(C.Normal,BodyForward).ToQuat();
        const double Sole=Models[C.Species] ? Models[C.Species]->GetBoundingBox().Min.Z*C.Width : 0.;
        const FTransform Pose(Rotation,C.Position+C.Normal*(.25-Sole),FVector(Visible ? C.Width : 0.f));
        // Velocity must describe both rigid travel and leg deformation. New slots and
        // the last frozen frame outside the animation radius have zero motion.
        const bool Moving=History && Animate;
        const float Animation[]={C.Gait,C.Effort,Moving ? OldGait : C.Gait,Moving ? OldEffort : C.Effort};
        Mesh->SetCustomData(I,Animation,false);
        Mesh->SetPreviousTransformById(InstanceIds[C.Species][I],Moving ? Previous : Pose);
        Mesh->UpdateInstanceTransform(I,Pose,false,false,!History);
        C.bVisible=Visible;
        C.bAnimated=Animate;
    }
    for (int32 K=0; K<2; ++K) Meshes[K]->SetVisibility(InView[K]);
}

bool USailingCrabs::Nearest(bool Underwater,FVector From,FVector& Found) const
{
    double Distance=UE_DOUBLE_BIG_NUMBER;
    for (const auto& C : Animals)
    {
        if (C.Species!=(Underwater ? 1 : 0)) continue;
        const double D=FVector::DistSquared(From,C.Position);
        if (D<Distance) {Distance=D; Found=C.Position;}
    }
    return Distance<UE_DOUBLE_BIG_NUMBER;
}

TOptional<FVector> USailingCrabs::OrderCrab(FVector From, FVector Beach) const
{
    if (!Models[0] || !Meshes[0]) return {};
    // Outside the active patch, shortlist likely cells from the coastal survey.
    // Check the same physical floor used by Place before marking a specific crab.
    const FIntPoint Centre(FMath::FloorToInt(Beach.X/PatchCm), FMath::FloorToInt(Beach.Y/PatchCm));
    struct FCandidate { FVector2D XY; double DistSq; };
    TArray<FCandidate, TInlineAllocator<128>> Pending;
    for (int32 Y = -5; Y <= 5; ++Y)
    for (int32 X = -5; X <= 5; ++X)
    {
        const FIntPoint Cell = Centre + FIntPoint(X, Y);
        const int32 Slot=((Cell.X%Side+Side)%Side)+Side*((Cell.Y%Side+Side)%Side);
        if (Animals[Slot].Cell == Cell || CollectedCells.Contains(Cell)) continue;
        FRandomStream Random;
        const FVector2D XY = CrabHome(Cell, Random);
        const auto Coast = Sailing::Meridian::SampleCoast(XY * .01);
        if (Coast.Coverage > .9 && (Coast.GroundM < -.2 || Coast.GroundM > 3.2)) continue;
        Pending.Add({XY, FVector2D::DistSquared(XY, FVector2D(From))});
    }
    Pending.Sort([](const FCandidate& A, const FCandidate& B) { return A.DistSq < B.DistSq; });
    for (int32 I = 0; I < FMath::Min(8, Pending.Num()); ++I)
    {
        FVector Home, Normal;
        if (Sailing::Seabed::HabitatGround(*GetOwner(),Pending[I].XY,Home,Normal) && Habitat(0, Home.Z))
            return Home;
    }
    return {};
}

Sailing::FPickupTarget USailingCrabs::Target(const Sailing::FPickupAim& Aim, ESailingCrab& Kind) const
{
    Sailing::FPickupTarget Best;
    const double EyeToReach = FVector::Dist(Aim.Eye, Aim.ReachOrigin);
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(Animals); ++Index)
    {
        const FCrab& Crab = Animals[Index];
        if (!Crab.bVisible || !Models[Crab.Species]) continue;
        const auto Species = ESailingCrab(Crab.Species);
        constexpr double ReachCm = 300.;
        const FBox& Bounds = Models[Crab.Species]->GetBoundingBox();
        const double Radius = Bounds.GetExtent().Size() * Crab.Width;
        if (FVector::DistSquared(Crab.Position, Aim.ReachOrigin) >
            FMath::Square(ReachCm + Radius + Bounds.GetCenter().Size() * Crab.Width + .45)) continue;

        FTransform Pose;
        if (!Meshes[Crab.Species]->GetInstanceTransform(Index, Pose, true)) continue;
        const FVector Start = Pose.InverseTransformPosition(Aim.Eye);
        const FVector End = Pose.InverseTransformPosition(Aim.Eye + Aim.Forward * (EyeToReach + ReachCm));
        FVector Contact, Normal;
        float Time;
        const bool bDirect = FMath::LineExtentBoxIntersection(Bounds, Start, End, FVector::ZeroVector, Contact, Normal, Time);
        const FVector Point = Pose.TransformPosition(bDirect ? Contact : Bounds.GetCenter());
        const double Alignment=Aim.AlignmentTo(*GetWorld(),Point,ReachCm);
        if (Alignment<=0.) continue;
        const Sailing::FPickupTarget Candidate{Index,Alignment,FVector::DistSquared(Aim.Eye,Point)};
        if (Candidate.IsCloserToAimThan(Best))
        {
            Best=Candidate;
            Kind=Species;
        }
    }
    return Best;
}

bool USailingCrabs::Collect(int32 Index)
{
    if (Index < 0 || Index >= UE_ARRAY_COUNT(Animals)) return false;
    FCrab& Crab = Animals[Index];
    if (!Crab.bVisible || Crab.Species == INDEX_NONE) return false;
    CollectedCells.Add(Crab.Cell);
    Meshes[Crab.Species]->UpdateInstanceTransform(Index,
        FTransform(FQuat::Identity, Crab.Position, FVector::ZeroVector), false, false, true);
    Crab.Species = INDEX_NONE;
    Crab.bVisible = false;
    return true;
}
