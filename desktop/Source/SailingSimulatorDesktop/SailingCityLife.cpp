#include "SailingMegaIsland.h"
#include "SailingBodyCollision.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "SailingMeridianAudio.h"

#include "Animation/AnimSequence.h"
#include "Algo/BinarySearch.h"
#include "Components/CapsuleComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "EngineUtils.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "SailingExplorer.h"
#include "SailingHarbourFX.h"
#include "SailingTrial.h"
#include "SailingWeather.h"

using namespace Sailing::Meridian;
namespace
{
const TCHAR* const PeopleRoles[]={TEXT("Walker"),TEXT("Worker"),TEXT("Resident"),TEXT("Office")};
constexpr double ResidentRadius=29., ResidentHalfHeight=84.;
constexpr double PedestrianClearance=ResidentRadius+24.;

bool ReachesPedestrian(FVector From,FVector To,FVector Feet)
{
    if (Feet.Z+174.<FMath::Min(From.Z,To.Z) || Feet.Z>FMath::Max(From.Z,To.Z)+2.*ResidentHalfHeight) return false;
    From.Z=To.Z=Feet.Z;
    const double RadiusSq=FMath::Square(PedestrianClearance);
    if (FVector::DistSquared(Feet,From)<RadiusSq)
        return FVector::DotProduct(To-From,From-Feet)<=0.;
    return FVector::DistSquared(Feet,FMath::ClosestPointOnSegment(Feet,From,To))<RadiusSq;
}
}

void ASailingMegaIsland::StreamPerformances()
{
    TArray<FSoftObjectPath> ClipPaths;
    for (const TCHAR* Role : PeopleRoles)
        for (int32 Action=0;Action<PerformanceCount;++Action)
        {
            const TCHAR* Family=PerformanceName(EPerformance(Action));
            for (int32 Take=1;Take<=TakesPerAction;++Take)
            {
                const FString Name=FString::Printf(TEXT("A_%s_%02d"),Family,Take);
                ClipPaths.Emplace(FString::Printf(TEXT("/Game/MegaIsland/People/Motion/%s/%s/%s.%s"),Role,Family,*Name,*Name));
            }
        }
    MotionLoad=UAssetManager::GetStreamableManager().RequestAsyncLoad(ClipPaths,FStreamableDelegate::CreateWeakLambda(this,[this,ClipPaths]{
        Performances.Reserve(ClipPaths.Num());
        int32 Missing=0;
        for (const auto& Path : ClipPaths)
        {
            auto* Clip=Cast<UAnimSequence>(Path.ResolveObject());
            Performances.Add(Clip);
            Missing+=Clip==nullptr;
        }
        if (Missing) UE_LOG(LogTemp,Error,TEXT("Missing %d Meridian performances"),Missing);
    }));
}

FTransform ASailingMegaIsland::VehiclePose(UStaticMeshComponent& Mesh, FVector PositionCm, FVector SizeM, FRotator Heading)
{
    const FBox Bounds=Mesh.GetStaticMesh()->GetBoundingBox();
    const bool bAcross=Bounds.GetSize().Y>Bounds.GetSize().X;
    if (bAcross) Swap(SizeM.X,SizeM.Y);
    const FVector Scale=SizeM*100./Bounds.GetSize().ComponentMax(FVector(1.));
    const FQuat Rotation=bAcross ? Heading.Quaternion()*FQuat(FVector::UpVector,-UE_HALF_PI) : Heading.Quaternion();
    const FVector Low(Bounds.GetCenter().X,Bounds.GetCenter().Y,Bounds.Min.Z);
    return FTransform(Rotation,PositionCm-Rotation.RotateVector(Low*Scale),Scale);
}

void ASailingMegaIsland::FPath::Build(const FRoad& Road, double Offset, bool bReverse)
{
    bLoop=Road.bLoop;
    for (int32 I=0; I<Road.Count; ++I)
    {
        const int32 K=bReverse ? Road.Count-1-I : I;
        const FVector P=Road.Points[K];
        const FVector Before=Road.Points[K>0 ? K-1 : Road.bLoop ? Road.Count-2 : 0];
        const FVector After=Road.Points[K<Road.Count-1 ? K+1 : Road.bLoop ? 1 : K];
        const FVector Side=FVector::CrossProduct(FVector::UpVector,(After-Before).GetSafeNormal2D());
        const FVector Point=P+Offset*Side+FVector(0,0,.20);
        if (!Points.IsEmpty()) Length+=FVector::Dist(Points.Last(),Point);
        Ends.Add(Length);
        Points.Add(Point);
    }
}

FVector ASailingMegaIsland::FPath::At(double Distance, FVector& Direction) const
{
    double D=FMath::Fmod(FMath::Max(0.,Distance),bLoop ? Length : 2.*Length);
    const bool bReturn=D>Length;
    if (bReturn) D=2.*Length-D;
    const int32 I=FMath::Clamp(Algo::UpperBound(Ends,D),1,Ends.Num()-1);
    const FVector A=Points[I-1], B=Points[I];
    Direction=(B-A).GetSafeNormal()*(bReturn ? -1. : 1.);
    return FMath::Lerp(A,B,(D-Ends[I-1])/FMath::Max(.001,Ends[I]-Ends[I-1]));
}

void ASailingMegaIsland::BuildLife()
{
    bLifeBuilt=true;
    StreamPerformances();
    const auto PedestrianPath=[&](const FRoad& Road, double Side) {
        return Road.bWalk ? Side*Road.Width*.24 : Side*(Road.Width*.5+1.16);
    };
    for (const auto& Road : Roads)
        for (double Side : {-1.,1.}) Paths.AddDefaulted_GetRef().Build(Road,PedestrianPath(Road,Side),Side<0);
    const FVector Market[]={{-201,-144,9.02},{-156,-144,9.02},{-155,-110,9.02},{-202,-110,9.02},{-201,-144,9.02}};
    const FVector Square[]={{185,44,12.02},{238,44,12.02},{239,81,12.02},{185,81,12.02},{185,44,12.02}};
    Paths.AddDefaulted_GetRef().Build({TEXT("Market lane"),Market,UE_ARRAY_COUNT(Market),2.,true,true},0.);
    Paths.AddDefaulted_GetRef().Build({TEXT("Square lane"),Square,UE_ARRAY_COUNT(Square),2.,true,true},0.);
    for (int32 I=0; I<UE_ARRAY_COUNT(BoulevardCrossings); ++I)
    {
        const FVector2D C=BoulevardCrossings[I];
        for (double Side : {-1.,1.})
        {
            const FVector2D XY[]={C+FVector2D(-10.,Side*23.),C+FVector2D(-9.2,Side*.65),
                C+FVector2D(9.2,Side*.65),C+FVector2D(10.,-Side*23.)};
            FVector PointsM[UE_ARRAY_COUNT(XY)];
            for (int32 J=0; J<UE_ARRAY_COUNT(XY); ++J) PointsM[J]=FVector(XY[J],SampleCoast(OriginM+XY[J]).GroundM+.14);
            auto& Path=Paths.AddDefaulted_GetRef();
            Path.Build({TEXT("Pedestrian crossing"),PointsM,UE_ARRAY_COUNT(PointsM),2.6,true,false},0.,Side<0.);
            Path.Crossing=I;
        }
    }
    const int32 WalkPathCount=Paths.Num();
    FRandomStream Schedule(23181);
    for (int32 I=0; I<345; ++I)
    {
        const int32 Path=I<250 ? I%WalkPathCount : I%3 ? WalkPathCount-6+I%6 : 2+I%2;
        Walkers.Add({Path,Schedule.FRandRange(0.,Paths[Path].Length),Schedule.FRandRange(.97,1.47)});
    }
    TArray<int32> Counts,Starts;
    Counts.Init(0,WalkPathCount);
    Starts.Init(0,WalkPathCount);
    for (const auto& W : Walkers) ++Counts[W.Path];
    for (auto& W : Walkers)
    {
        const auto& Path=Paths[W.Path];
        const double Span=Path.Length*(Path.bLoop ? 1. : 2.);
        W.Phase=Span*(Starts[W.Path]++ + Schedule.FRandRange(.13,.85))/Counts[W.Path];
        W.LaneOffset=Schedule.FRandRange(.16,.64);
        W.Position=Path.At(W.Phase,W.Direction);
    }
    for (const auto& Site : Buildings)
    {
        const FStringView Id(Site.Id);
        if (Site.SkylineMesh || Id==TEXT("town-hall") || Id==TEXT("hotel-sails")) continue;
        FWalker& Clerk=Walkers.AddDefaulted_GetRef();
        Clerk.Path=INDEX_NONE;
        Clerk.Position=FVector(Site.Center+FVector2D(0.,Site.Size.Y*.18+1.15),SampleCoast(OriginM+Site.Center).GroundM+.13);
        Clerk.Direction=FVector(0,-1,0);
        Clerk.Speed=0.;
        Clerk.Job=Id==TEXT("boat-yard") || Id==TEXT("island-garage") ? EPerformance::Workshop : EPerformance::Counter;
        // Leave the entrance, counter and lift path clear. Patrons face a companion.
        if (Id==TEXT("passage-gallery") || Id==TEXT("quay-lounge") || Id==TEXT("meridian-tower"))
        {
            const int32 Pairs=Id==TEXT("quay-lounge") ? 2 : 1;
            for (int32 Pair=0;Pair<Pairs;++Pair)
                for (int32 Side=0;Side<2;++Side)
                {
                    const FVector2D Spot=Site.Center+FVector2D((Pair ? -.24 : .23)*Site.Size.X,Site.Size.Y*-.18+(Side ? .95 : -.95));
                    FWalker& Guest=Walkers.AddDefaulted_GetRef();
                    Guest.Path=INDEX_NONE;
                    Guest.Position=FVector(Spot,FMath::Max(1.05,SampleCoast(OriginM+Site.Center).GroundM+.03)+.10);
                    Guest.Direction=FVector(0,Side ? -1 : 1,0);
                    Guest.Speed=0.;
                    Guest.Job=Id==TEXT("quay-lounge") && Pair==1 ? EPerformance::Dance : EPerformance::Converse;
                }
        }
    }
    for (int32 RoleIndex=0;RoleIndex<UE_ARRAY_COUNT(PeopleRoles);++RoleIndex)
    {
        const TCHAR* Role=PeopleRoles[RoleIndex];
        auto* Body=LoadObject<USkeletalMesh>(nullptr,*FString::Printf(TEXT("/Game/MegaIsland/People/SK_%s"),Role));
        auto* Walk=LoadObject<UAnimSequence>(nullptr,*FString::Printf(TEXT("/Game/MegaIsland/People/A_%s_walk"),Role));
        auto* Idle=LoadObject<UAnimSequence>(nullptr,*FString::Printf(TEXT("/Game/MegaIsland/People/A_%s_idle"),Role));
        if (!Body || !Walk || !Idle) continue;
        if (!Body->GetShadowPhysicsAsset()) Body->SetShadowPhysicsAsset(Body->GetPhysicsAsset());
        Animations.Add(Walk); Animations.Add(Idle);
        const bool bSingleMaterial=Body->GetMaterials().Num()<=2;
        for (int32 I=0; I<(bSingleMaterial ? 44 : 12); ++I)
        {
            auto* Person=NewObject<USkeletalMeshComponent>(this);
            Person->SetupAttachment(GetRootComponent());
            Person->SetSkeletalMeshAsset(Body);
            Person->SetCollisionProfileName(TEXT("NoCollision"));
            Person->SetCanEverAffectNavigation(false);
            Person->SetCastShadow(true);
            Person->bCastDynamicShadow=true;
            Person->SetCastContactShadow(true);
            Person->SetCapsuleIndirectShadowMinVisibility(.45f);
            Person->bEnableUpdateRateOptimizations=true;
            Person->VisibilityBasedAnimTickOption=EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;
            Person->SetVisibility(false);
            const double Scale=FMath::Min(1.15,172./FMath::Max(130.,Body->GetBounds().BoxExtent.Z*2.));
            Person->SetRelativeScale3D(FVector(Scale));
            Person->SetAnimInstanceClass(USailingCrowdMotion::StaticClass());
            Person->RegisterComponent();
            const double FootOffset=-Body->GetBounds().GetBox().Min.Z*Scale;
            auto* Capsule=NewObject<UCapsuleComponent>(this);
            Capsule->SetupAttachment(Person);
            Capsule->SetMobility(EComponentMobility::Movable);
            Capsule->SetAbsolute(false,false,true);
            Capsule->InitCapsuleSize(ResidentRadius,ResidentHalfHeight);
            Capsule->SetRelativeLocation(FVector(0,0,(ResidentHalfHeight-FootOffset)/Scale));
            Sailing::SetExplorerObstacle(*Capsule,false);
            Capsule->RegisterComponent();
            Residents.Add({Person,Walk,Idle,INDEX_NONE,RoleIndex,FootOffset,nullptr,Capsule});
        }
    }
    for (int32 I=Residents.Num()-1; I>0; --I) Residents.Swap(I,Schedule.RandRange(0,I));
    for (int32 I=0; I<12; ++I)
    {
        const int32 Road=I<8 ? 0 : I<10 ? 1 : 2;
        const bool bReverse=I%2==1;
        const int32 Path=Paths.Num();
        Paths.AddDefaulted_GetRef().Build(Roads[Road],bReverse ? -1.68 : 1.68,bReverse);
        const FName Name=I%5==0 ? TEXT("Bus") : I%3==0 ? TEXT("Van") : TEXT("Taxi");
        auto* Mesh=MovingMesh(Name,NAME_None,false);
        if (!Mesh) continue;
        Sailing::SetExplorerObstacle(*Mesh,false);
        Mesh->SetVisibility(false);
        Mesh->SetCastShadow(true);
        const FVector Size=I%5==0 ? FVector(10.6,2.6,3.25) : FVector(4.7,1.91,1.56);
        Cars.Add({Mesh,Path,Paths[Path].Length*(I+.25)/13.,0,Size});
    }
    // Deliveries circle the unpaved apron between the warehouses and the container stacks.
    if (auto* Delivery=MovingMesh(TEXT("Van"),NAME_None,false))
    {
        Sailing::SetExplorerObstacle(*Delivery,false);
        const FVector2D Loop[]={{-74.,-318.},{64.,-318.},{74.,-323.},{74.,-335.},
            {65.,-341.},{-69.,-341.},{-80.,-335.},{-80.,-324.},{-74.,-318.}};
        FVector Stops[UE_ARRAY_COUNT(Loop)];
        for (int32 J=0; J<UE_ARRAY_COUNT(Loop); ++J)
            Stops[J]=FVector(Loop[J],SampleCoast(OriginM+Loop[J]).GroundM-.16);
        const int32 Path=Paths.Num();
        Paths.AddDefaulted_GetRef().Build({TEXT("Freight apron"),Stops,UE_ARRAY_COUNT(Stops),3.2,false,true},0.);
        Delivery->SetCastShadow(true);
        Delivery->SetVisibility(false);
        Cars.Add({Delivery,Path,0.,0.,{4.85,1.96,2.22},true});
    }
}

void ASailingMegaIsland::AnimateResident(FResident& R,FWalker& Agent,bool bWalk)
{
    EPerformance Action=bWalk ? EPerformance::Walk : Agent.Job;
    if (Agent.GreetingUntil>CityTime) Action=EPerformance::Welcome;
    else if (Agent.TalkUntil>CityTime) Action=EPerformance::Converse;
    const bool bNewAction=Agent.Action!=Action;
    const bool bReselect=bNewAction || Agent.NextPhrase<=CityTime;
    if (bReselect)
    {
        Agent.Take=NextPerformance(R.Agent,Action,Agent.Repertoire[int32(Action)]++);
        Agent.Action=Action;
    }
    const int32 Index=PerformanceIndex(R.Role,Action,Agent.Take);
    UAnimSequence* Clip=Performances.IsValidIndex(Index) ? Performances[Index].Get() : nullptr;
    if (!Clip) Clip=bWalk ? R.Walk : R.Idle;
    if (!bReselect && R.Playing==Clip) return;
    auto* Animator=Cast<USailingCrowdMotion>(R.Mesh->GetAnimInstance());
    if (!Animator) return;
    const double Rate=bWalk ? Agent.Speed : 1.;
    const double Duration=Clip->GetPlayLength()/FMath::Max(.01,Rate*Clip->RateScale);
    float Phase=0.f;
    if (bReselect || R.Playing==R.Walk || R.Playing==R.Idle)
    {
        if (bWalk && !bNewAction && R.Playing)
        {
            const double LastDuration=R.Playing->GetPlayLength()/FMath::Max(.01,Rate*R.Playing->RateScale);
            Phase=FMath::Fmod(FMath::Max(0.,CityTime-Agent.Started)/LastDuration,1.);
        }
        else if (!R.Playing && (bWalk || Agent.Path==INDEX_NONE))
            Phase=FRandomStream(37231+R.Agent*139).FRand()*(bWalk ? 1.f : .55f);
        Agent.Started=CityTime-Phase*Duration;
        const int32 Strides=4+(GetTypeHash(R.Agent*71+Agent.Take*29)%5);
        Agent.NextPhrase=Agent.Started+Duration*(bWalk ? Strides : 1)-.30;
    }
    else Phase=FMath::Fmod(FMath::Max(0.,CityTime-Agent.Started)/Duration,1.);
    Animator->Perform(*Clip,bWalk,Rate,Phase,R.Playing ? (bWalk ? .24f : .36f) : 0.f);
    R.Playing=Clip;
}

void ASailingMegaIsland::AdvanceLife(const ASailingYachtPawn& Yacht, float Dt)
{
    const FVector Focus=Yacht.WorldFocus();
    if (LastWorldFocus.SizeSquared()>FMath::Square(900.))
    {
        for (auto& R : Residents) if (R.Agent!=INDEX_NONE)
        {
            R.Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            R.Mesh->SetVisibility(false); R.Agent=INDEX_NONE; R.Playing=nullptr;
        }
        for (auto& C : Cars) if (C.Mesh->IsQueryCollisionEnabled() || C.Mesh->IsVisible())
        {
            C.Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            C.Mesh->SetVisibility(false);
        }
        return;
    }
    const bool bPedestrian=Yacht.Explorer().Mode()==ESkipperMode::Shore;
    const FVector PlayerFeet=Yacht.Explorer().ShoreFooting();
    if (CityTime>=NextLifeUpdate)
    {
        const double Step=NextLifeUpdate>0 ? FMath::Clamp(CityTime-NextLifeUpdate+.13,0.,.4) : .13;
        NextLifeUpdate=CityTime+.13;
        TArray<TPair<double,int32>,TInlineAllocator<160>> Nearby;
        const double Radius=LastLightLevel>.55 ? 115. : 155.;
        for (int32 I=0; I<Walkers.Num(); ++I)
        {
            auto& Agent=Walkers[I];
            if (Agent.Path!=INDEX_NONE)
            {
                const auto& Path=Paths[Agent.Path];
                Agent.bWaiting=false;
                if (Path.Crossing!=INDEX_NONE && !PedestrianGreen(Path.Crossing,CityTime))
                {
                    const double ToKerb=BoulevardCrossings[Path.Crossing].X-Agent.Position.X;
                    Agent.bWaiting=FMath::Abs(ToKerb)>8. && FMath::Abs(ToKerb)<9.25 && ToKerb*Agent.Direction.X>.5;
                }
                const double NextPhase=Agent.Phase+(!Agent.bWaiting && Agent.TalkUntil<=CityTime ? Step*Agent.Speed : 0.);
                FVector Direction;
                const FVector PathPoint=Path.At(NextPhase,Direction);
                const FVector Goal=PathPoint+FVector::CrossProduct(FVector::UpVector,Direction).GetSafeNormal2D()*Agent.LaneOffset;
                if (bPedestrian && ReachesPedestrian(At(Agent.Position),At(Goal),PlayerFeet))
                    Agent.bWaiting=true;
                else
                {
                    Agent.Phase=NextPhase;
                    Agent.Position=Goal;
                    Agent.Direction=Direction;
                }
            }
            const double D=FVector::DistSquared(Focus,At(Agent.Position));
            if (D<FMath::Square(Radius*100.)) Nearby.Emplace(D,I);
        }
        Nearby.Sort([](const auto& A,const auto& B) { return A.Key<B.Key; });
        const int32 Quality=Weather.IsValid() ? Weather->QualityLevel() : 2;
        const int32 Limit=FMath::Min3(Residents.Num(),Nearby.Num(),Quality<=0 ? 22 : Quality==1 ? 48 : 112);
        Nearby.SetNum(Limit,EAllowShrinking::No);
        TBitArray<TInlineAllocator<16>> Selected(false,Walkers.Num());
        for (const auto& Pair : Nearby) Selected[Pair.Value]=true;
        for (auto& R : Residents)
        {
            if (R.Agent==INDEX_NONE) continue;
            if (!Selected[R.Agent])
            {
                R.Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
                R.Agent=INDEX_NONE; R.Playing=nullptr; R.Mesh->SetVisibility(false);
            }
            else Selected[R.Agent]=false;
        }
        int32 Next=0;
        for (auto& R : Residents)
        {
            if (R.Agent==INDEX_NONE)
            {
                while (Next<Nearby.Num())
                {
                    const int32 Candidate=Nearby[Next].Value;
                    const FVector Foot=At(Walkers[Candidate].Position);
                    if (Selected[Candidate] && !(bPedestrian && ReachesPedestrian(Foot,Foot,PlayerFeet))) break;
                    ++Next;
                }
                if (Next>=Nearby.Num()) continue;
                R.Agent=Nearby[Next++].Value;
                const auto& Agent=Walkers[R.Agent];
                R.Mesh->SetWorldLocation(At(Agent.Position)+FVector(0,0,R.FootOffset));
                R.Mesh->SetWorldRotation(FRotator(0,Agent.Direction.Rotation().Yaw-90.,0));
                R.Mesh->SetVisibility(true);
                R.Body->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
            }
            // Distant footfalls cover only a few pixels. Keep the near walk cycle at display rate.
            const double Range=FVector::DistSquared(Focus,R.Mesh->GetComponentLocation());
            const double AmbientShadowRange=R.Mesh->bCastCapsuleIndirectShadow ? 3300. : 2800.;
            R.Mesh->SetCastCapsuleIndirectShadow(Quality>0 && Range<FMath::Square(AmbientShadowRange) &&
                R.Mesh->GetSkeletalMeshAsset()->GetShadowPhysicsAsset());
            R.Mesh->SetComponentTickInterval(Range>FMath::Square(9000.) ? .115f : Range>FMath::Square(4300.) ? .064f : 0.f);
        }
    }
    for (auto& R : Residents)
    {
        if (R.Agent==INDEX_NONE) continue;
        auto& Agent=Walkers[R.Agent];
        const FVector Goal=At(Agent.Position)+FVector(0,0,R.FootOffset);
        const bool bWalk=Agent.Path!=INDEX_NONE && !Agent.bWaiting && Agent.TalkUntil<=CityTime;
        AnimateResident(R,Agent,bWalk);
        const FVector Facing=Agent.TalkUntil>CityTime ? Focus-Goal : Agent.Direction;
        const FRotator Turn(0,Facing.Rotation().Yaw-90.,0);
        const FVector Old=R.Mesh->GetComponentLocation(), Next=FMath::VInterpTo(Old,Goal,Dt,11.);
        const FVector FootOffset(0,0,R.FootOffset);
        const bool bHeld=bPedestrian && ReachesPedestrian(Old-FootOffset,Next-FootOffset,PlayerFeet);
        R.Mesh->SetWorldLocationAndRotation(bHeld ? Old : Next,
            FMath::RInterpTo(R.Mesh->GetComponentRotation(),Turn,Dt,10.));
    }
    for (auto& C : Cars)
    {
        FVector Direction;
        FVector P=Paths[C.Path].At(C.Distance,Direction);
        if (C.bLoose) P.Z=SampleCoast(OriginM+FVector2D(P)).GroundM+.059;
        const FVector Car=At(P);
        const double Range=FVector::DistSquared(Car,Focus);
        const FVector ToPlayer=(PlayerFeet-Car)*.01;
        const double Along=FVector::DotProduct(ToPlayer,Direction.GetSafeNormal2D());
        const double Side=FVector::CrossProduct(Direction.GetSafeNormal2D(),ToPlayer).Z;
        const bool bInLane=bPedestrian && ToPlayer.Z+1.74>0. && ToPlayer.Z<C.Size.Z &&
            FMath::Abs(Side)<C.Size.Y*.5+.32 && Along>-(C.Size.X*.5+.24);
        const double Clearance=bInLane ? FMath::Max(0.,Along-C.Size.X*.5-.32) : DBL_MAX;
        const bool bYield=Clearance<.7+C.Speed*.22+FMath::Square(C.Speed)/14.;
        bool bStop=false;
        for (int32 I=0; I<UE_ARRAY_COUNT(BoulevardCrossings); ++I)
        {
            const FVector To=FVector(BoulevardCrossings[I],P.Z)-P;
            if (PedestrianGreen(I,CityTime) && To.SizeSquared2D()<160. && FVector::DotProduct(To,Direction)>1.5) bStop=true;
        }
        const bool bAhead=Range<FMath::Square(17000.) && Residents.ContainsByPredicate([&](const FResident& R)
        {
            if (R.Agent==INDEX_NONE) return false;
            const FVector To=Walkers[R.Agent].Position-P;
            const double Along=FVector::DotProduct(To,Direction);
            return Along>0. && Along<3.5+C.Speed*.70 && FMath::Abs(To.Z)<1.8 && (To-Direction*Along).SizeSquared2D()<3.;
        });
        C.Speed=FMath::FInterpConstantTo(C.Speed,bYield || bStop || bAhead ? 0. : C.bLoose ? 5.2 : 8.3,Dt,bYield || bAhead ? 7. : 2.4);
        C.Distance+=FMath::Min(C.Speed*Dt,Clearance);
        if (Clearance<=C.Speed*Dt) C.Speed=0.;
        const bool bVisible=Range<FMath::Square(36000.);
        const bool bWasVisible=C.Mesh->IsVisible();
        if (!bVisible)
        {
            if (C.Mesh->IsQueryCollisionEnabled()) C.Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            if (bWasVisible) C.Mesh->SetVisibility(false);
            continue;
        }
        C.Mesh->SetWorldTransform(VehiclePose(*C.Mesh,Car,C.Size,Direction.Rotation()));
        if (!bWasVisible)
        {
            C.Mesh->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
            // Editor streaming can finish the render mesh before its Chaos body.
            // Publish both in the same frame, including after a district reload.
            if (!C.Mesh->IsPhysicsStateCreated()) C.Mesh->CreatePhysicsState();
            if (!C.Mesh->IsPhysicsStateCreated())
            {
                C.Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
                continue;
            }
            C.Mesh->SetVisibility(true);
        }
        if (HarbourFX) HarbourFX->WheelTrail(Car,Direction,C.Speed,C.bLoose,Dt);
    }
}

void ASailingMegaIsland::AdvanceCar(ASailingYachtPawn& Yacht, float Dt)
{
    const float Step=FMath::Min(.045f,Dt);
    const double Gas=CarInput.X;
    CarSpeed=FMath::FInterpConstantTo(CarSpeed,Gas>=0 ? Gas*CarMaxSpeed : Gas*4.,Step,Gas==0 ? 3.3 : 5.0);
    CarYaw=FRotator::NormalizeAxis(CarYaw+CarInput.Y*FMath::Clamp(CarSpeed*8.,-37.,68.)*Step);
    FVector Next=CarPosition+FRotator(0,CarYaw,0).Vector()*CarSpeed*100.*Step;
    FCollisionQueryParams Query(SCENE_QUERY_STAT(MeridianRoadCar),true,&Yacht);
    Query.AddIgnoredComponent(PlayerCar.Get());
    FHitResult Ground;
    const FQuat Q=FRotator(0,CarYaw,0).Quaternion();
    const bool bSupported=GetWorld()->LineTraceSingleByChannel(Ground,Next+FVector(0,0,100),Next-FVector(0,0,135),ECC_Visibility,Query)
        && Ground.ImpactNormal.Z>CarSlope && Ground.ImpactPoint.Z>130.;
    if (bSupported) Next.Z=Ground.ImpactPoint.Z;
    const FCollisionShape Shape=FCollisionShape::MakeBox(FVector(209.,90.,39.));
    const FVector Height(0,0,83.);
    const bool bTraffic=Cars.ContainsByPredicate([&](const FCar& C){
        return C.Mesh->IsVisible() && FVector::DistSquared(C.Mesh->Bounds.Origin,Next+Height)<FMath::Square(220.);
    });
    if (!bSupported || bTraffic || GetWorld()->SweepTestByChannel(CarPosition+Height,Next+Height,Q,ECC_Pawn,Shape,Query))
        CarSpeed=0.;
    else CarPosition=Next;
    PlayerCar->SetWorldTransform(VehiclePose(*PlayerCar,CarPosition,PlayerCarSize,FRotator(0,CarYaw,0)));
    if (HarbourFX && Ground.GetComponent())
    {
        const bool bLoose=Ground.GetComponent()->ComponentHasTag(TEXT("MeridianEarth"));
        const FVector Direction=Q.GetForwardVector()*FMath::Sign(CarSpeed);
        HarbourFX->WheelTrail(CarPosition,Direction,FMath::Abs(CarSpeed),bLoose,Step);
    }
    Yacht.Explorer().DriveView(CarPosition,CarYaw);
}

void ASailingMegaIsland::StopDriving()
{
    CarInput=FVector2D::ZeroVector;
    bDriving=false;
    CarSpeed=0;
}

FMeridianSoundLevels ASailingMegaIsland::SoundAt(FVector WorldCm) const
{
    FMeridianSoundLevels Sound;
    const FVector Eye(LocalXY(WorldCm),WorldCm.Z*.01);
    if (Eye.SizeSquared2D()>FMath::Square(810.) || Eye.Z<-.5) return Sound;
    const auto Near=[&](const FVector& Source,double Range) {
        return float(1.-FMath::SmoothStep(Range*.09,Range,FVector::Dist(Eye,Source)));
    };
    Sound.Enclosure=UnderRoof(WorldCm) ? 1.f : 0.f;
    const float Outdoor=1.f-.76f*Sound.Enclosure;
    Sound.Machinery=Outdoor*Near(FVector(0,-324,6),290.);
    Sound.Welding=HarbourFX ? Outdoor*Near(FVector(WeldingBench,6.7),32.)*HarbourFX->WeldingPower() : 0.f;
    for (const auto& P : Braziers)
        Sound.Fire=FMath::Max(Sound.Fire,Outdoor*Near(FVector(P,SampleCoast(OriginM+P).GroundM+1.),9.));
    for (const auto& Car : Cars)
        if (Car.Mesh->IsVisible() && Car.Speed>1.)
            Sound.Tyres=FMath::Max(Sound.Tyres,Outdoor*float(FMath::Min(Car.Speed/8.,1.))*Near((Car.Mesh->Bounds.Origin-GetActorLocation())*.01,34.));
    for (const auto& Person : Residents)
        if (Person.Agent>=0) Sound.Crowd+=Near(Walkers[Person.Agent].Position,16.)*.105f;
    Sound.Crowd=FMath::Min(1.f,Sound.Crowd);
    Sound.Rain=Weather.IsValid() ? Weather->Rainfall()*(.27f+.73f*Outdoor) : 0.f;
    return Sound;
}

void ASailingMegaIsland::AdvanceTradeBoat(const ASailingYachtPawn& Yacht,int32 Slot,double Cycle,bool bOnRoute)
{
    auto& TradeBoat=TradeBoats[Slot];
    const bool bVisible=LastWorldFocus.SizeSquared()<FMath::Square(800.) && (!bOnRoute || Cycle<.22 || Cycle>.78);
    if (!bVisible)
    {
        if (TradeBoat && TradeBoat->IsVisible())
        {
            TradeBoat->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            TradeBoat->SetVisibility(false);
        }
        return;
    }
    if (!TradeBoat)
    {
        TradeBoat=MovingMesh(TEXT("Workboat"),NAME_None,false);
        if (TradeBoat) Sailing::SetExplorerObstacle(*TradeBoat,false);
    }
    if (!TradeBoat) return;
    const FVector2D Lane[]={{-150.,-334.},{-164.,-372.},{-217.,-407.},{-253.,-483.},{-258.,-544.},{-270.,-706.}};
    const double Outward=bOnRoute ? FMath::Clamp(FMath::Min(Cycle,1.-Cycle)/.22,0.,1.) : 0.;
    const double Along=Outward*(UE_ARRAY_COUNT(Lane)-1);
    const int32 I=FMath::Min(int32(Along),int32(UE_ARRAY_COUNT(Lane)-2));
    const FVector2D XY=OriginM+FMath::Lerp(Lane[I],Lane[I+1],Along-I)+FVector2D(Slot*3.7,Slot*-7.);
    const FVector2D Bow=(Lane[I+1]-Lane[I]).GetSafeNormal()*(bOnRoute && Cycle>.5 ? -1. : 1.);
    const double H=Yacht.SurfaceHeightM(XY);
    const double Pitch=FMath::RadiansToDegrees(FMath::Atan2(Yacht.SurfaceHeightM(XY+Bow*2.)-Yacht.SurfaceHeightM(XY-Bow*2.),4.));
    TradeBoat->SetVisibility(true);
    TradeBoat->SetWorldTransform(VehiclePose(*TradeBoat,FVector(XY,H-.39)*100.,{6.1,2.12,1.44},FRotator(Pitch,FMath::RadiansToDegrees(FMath::Atan2(Bow.Y,Bow.X)),0.)));
    TradeBoat->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
}

void ASailingMegaIsland::Advance(ASailingYachtPawn& Yacht, float Dt)
{
    CityTime+=Dt;
    LastWorldFocus=LocalXY(Yacht.WorldFocus());
    StreamDistricts();
    if (CityTime>=NextLightUpdate)
    {
        NextLightUpdate=CityTime+.22;
        if (!Weather.IsValid())
            if (TActorIterator<ASailingWeather> It(GetWorld()); It) Weather=*It;
        const float Night=Weather.IsValid() ? Weather->NightWeight() : 0.f;
        if (Weather.IsValid() && (FMath::Abs(Weather->Wetness()-LastFilm)>.008f || FMath::Abs(Weather->Rainfall()-LastRain)>.008f))
        {
            LastFilm=Weather->Wetness();
            LastRain=Weather->Rainfall();
            for (const auto& Surface : WetSurfaces)
            {
                Surface->SetScalarParameterValue(TEXT("RainFilm"),LastFilm);
                Surface->SetScalarParameterValue(TEXT("RainAmount"),LastRain);
            }
        }
        const float StreetLight=Weather.IsValid() ? Weather->CityLightWeight() : Night;
        if (FMath::Abs(StreetLight-LastLightLevel)>.012f)
        {
            LastLightLevel=StreetLight;
            for (const auto& Shell : SkylineShells) Shell->SetCustomPrimitiveDataFloat(0,StreetLight);
            for (const auto& Surface : LightSurfaces) Surface->SetScalarParameterValue(TEXT("Intensity"),.08f+StreetLight*4.5f);
        }
        for (const auto& Lamp : QuayLights)
            Lamp->SetIntensity(Night>0.02 && FVector::DistSquared(Lamp->GetComponentLocation(),Yacht.WorldFocus())<FMath::Square(13500.)
                ? Night*520. : 0.);
        for (const auto& Lamp : RoomLights)
            Lamp->SetIntensity(FVector::DistSquared(Lamp->GetComponentLocation(),Yacht.WorldFocus())<FMath::Square(4500.)
                ? 2100.+Night*650. : 0.);
        for (int32 I=0; I<CrossingSignals.Num(); ++I)
            if (CrossingSignals[I]) CrossingSignals[I]->SetVisibility(PedestrianGreen(I/4,CityTime)==(I%2==1));
    }
    if (!bLifeBuilt && LastWorldFocus.SizeSquared()<FMath::Square(850.)) BuildLife();
    if (bLifeBuilt) AdvanceLife(Yacht,Dt);
    const FVector2D YachtLocal=LocalXY(Yacht.GetActorLocation());
    UpdateBayBoats(Yacht);
    const FVector2D Marina(-258.,QuayV);
    if (FMath::Min(FVector2D::DistSquared(YachtLocal,Marina),FVector2D::DistSquared(LastWorldFocus,Marina))<FMath::Square(385.))
        for (int32 I=0; I<Pontoons.Num(); ++I)
        {
            const FVector2D P(BerthU[I],QuayV-FloatSetbackM);
            const double Heave=Yacht.SurfaceHeightM(OriginM+P);
            if (auto* Float=Pontoons[I].Get()) Float->SetRelativeLocation(FVector(P,Heave+PontoonDeckM-.20)*100.);
            const FVector A(P.X+7.35,QuayV+1.6,2.29), B(P.X+7.35,P.Y,Heave+PontoonDeckM-.065);
            if (auto* Ramp=PontoonRamps[I].Get())
                Ramp->SetRelativeTransform(FTransform((B-A).Rotation(),(A+B)*50.,{FVector::Dist(A,B),1.38,.14}));
        }
    for (auto& Door : Doors)
    {
        if (Door.Open==(Door.bOpening ? 1.f : 0.f)) continue;
        UStaticMeshComponent* PanelMesh=Door.Mesh.Get();
        if (!PanelMesh || !PanelMesh->IsRegistered()) continue;
        const FVector Panel=Door.CenterCm+FVector(210.*Door.Open,0,0);
        if (!Door.bOpening && FVector::DistSquared(Yacht.WorldFocus(),GetActorLocation()+Panel)<FMath::Square(150.))
        { Door.bOpening=true; continue; }
        if (Door.bSoundOpening!=Door.bOpening)
        {
            Door.bSoundOpening=Door.bOpening;
            Audio->Event(*FString::Printf(TEXT("Door_%s_%s"),*Door.SoundType.ToString(),Door.bOpening ? TEXT("Open") : TEXT("Close")),PanelMesh->GetComponentLocation(),.36f);
        }
        Door.Open=FMath::FInterpConstantTo(Door.Open,Door.bOpening ? 1.f : 0.f,Dt,2.35f);
        PanelMesh->SetRelativeLocation(Door.CenterCm+FVector(FMath::SmoothStep(0.,1.,double(Door.Open))*210.,0,0));
    }
    if (bDriving) AdvanceCar(Yacht,Dt);
    if (Surveying()) AdvanceSurvey(Yacht,Dt);
    if (HarbourFX && Weather.IsValid()) HarbourFX->Advance(Yacht,*Weather,Dt);
    AdvanceEconomy(Yacht,Dt);
    Audio->Advance(*this,Yacht,Dt);
}
