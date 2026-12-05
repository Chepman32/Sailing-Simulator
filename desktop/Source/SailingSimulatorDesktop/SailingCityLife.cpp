#include "SailingMegaIsland.h"
#include "GeometryCache.h"
#include "GeometryCacheComponent.h"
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
constexpr double ResidentRadius=29., ResidentHalfHeight=84.;
constexpr double PedestrianClearance=ResidentRadius+24.;
constexpr int32 ResidentsPerModel=16;

bool ReachesPedestrian(FVector From,FVector To,FVector Feet)
{
    if (Feet.Z+174.<FMath::Min(From.Z,To.Z) || Feet.Z>FMath::Max(From.Z,To.Z)+2.*ResidentHalfHeight) return false;
    From.Z=To.Z=Feet.Z;
    const double RadiusSq=FMath::Square(PedestrianClearance);
    if (FVector::DistSquared(Feet,From)<RadiusSq)
        return FVector::DistSquared(Feet,To)<=FVector::DistSquared(Feet,From);
    return FVector::DistSquared(Feet,FMath::ClosestPointOnSegment(Feet,From,To))<RadiusSq;
}
}

void ASailingMegaIsland::StreamPerformances()
{
    TArray<FSoftObjectPath> ClipPaths;
    for (int32 Role=0;Role<FullPerformanceCast;++Role)
        for (int32 Action=0;Action<PerformanceCount;++Action)
        {
            const auto Family=EPerformance(Action);
            for (int32 Take=0;Take<TakesFor(Family);++Take)
                ClipPaths.Emplace(ResidentClipPath(Role,Family,Take));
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
    const double D=DistanceAlong(Distance)+StartDistance;
    const bool bReturn=FMath::Fmod(FMath::Max(0.,Distance),CycleLength())>Length;
    const int32 I=FMath::Clamp(Algo::UpperBound(Ends,D),1,Ends.Num()-1);
    const FVector A=Points[I-1], B=Points[I];
    Direction=(B-A).GetSafeNormal()*(bReturn ? -1. : 1.);
    return FMath::Lerp(A,B,(D-Ends[I-1])/FMath::Max(.001,Ends[I]-Ends[I-1]));
}

double ASailingMegaIsland::FPath::DistanceAlong(double Phase) const
{
    const double D=FMath::Fmod(FMath::Max(0.,Phase),CycleLength());
    return D>Length ? 2.*Length-D : D;
}

void ASailingMegaIsland::ConnectFootpaths(int32 Count)
{
    for (int32 A=0; A<Count; ++A)
        for (int32 B=A+1; B<Count; ++B)
        {
            auto& L=Paths[A];
            auto& R=Paths[B];
            if (L.Crossing!=INDEX_NONE && R.Crossing!=INDEX_NONE) continue;
            for (int32 I=1; I<L.Points.Num(); ++I)
            {
                const FVector P=L.Points[I-1], Q=L.Points[I];
                const FBox2D Bounds(FVector2D(P.ComponentMin(Q)),FVector2D(P.ComponentMax(Q)));
                for (int32 J=1; J<R.Points.Num(); ++J)
                {
                    const FVector U=R.Points[J-1], V=R.Points[J];
                    if (!Bounds.Intersect(FBox2D(FVector2D(U.ComponentMin(V)),FVector2D(U.ComponentMax(V))))) continue;
                    FVector Point;
                    if (!FMath::SegmentIntersection2D(P,Q,U,V,Point)) continue;
                    const double LT=FVector::Dist2D(P,Point)/FMath::Max(.001,FVector::Dist2D(P,Q));
                    const double RT=FVector::Dist2D(U,Point)/FMath::Max(.001,FVector::Dist2D(U,V));
                    if (FMath::Abs(FMath::Lerp(P.Z,Q.Z,LT)-FMath::Lerp(U.Z,V.Z,RT))>.43) continue;
                    const double From=FMath::Lerp(L.Ends[I-1],L.Ends[I],LT)-L.StartDistance;
                    const double To=FMath::Lerp(R.Ends[J-1],R.Ends[J],RT)-R.StartDistance;
                    if (From<0 || From>L.Length || To<0 || To>R.Length) continue;
                    const int32 Crossing=L.Crossing!=INDEX_NONE ? L.Crossing : R.Crossing;
                    if (Crossing!=INDEX_NONE)
                    {
                        const auto Gate=StreetCrossing(Crossing);
                        if (FMath::Abs(FVector2D::DotProduct(FVector2D(Point)-Gate.Centre,Gate.Across))<8.65) continue;
                    }
                    L.Junctions.Add({From,To,B});
                    R.Junctions.Add({To,From,A});
                }
            }
        }
}

void ASailingMegaIsland::BuildLife()
{
    bLifeBuilt=true;
    const auto PedestrianPath=[&](const FRoad& Road, double Side) {
        return Road.bWalk ? Side*Road.Width*.19 : Side*(Road.Width*.5+1.20);
    };
    for (const auto& Road : Roads)
        for (double Side : {-1.,1.})
        {
            auto& Path=Paths.AddDefaulted_GetRef();
            Path.Build(Road,PedestrianPath(Road,Side),Side<0);
            Path.HalfWidth=Road.bWalk ? FMath::Clamp(Road.Width*.28,.50,1.34) : 1.18;
            if (Road.bWalk && !Path.bLoop)
            {
                const auto EndsAtDoor=[&](const FVector& End) {
                    return Doors.ContainsByPredicate([&](const auto& Door) {
                        return FVector::DistSquared2D(End,Door.CenterCm*.01)<FMath::Square(1.35);
                    });
                };
                // Turn the crowd back on the walkway and keep the entrance clear.
                const double Setback=FMath::Min(3.2,Path.Length*.2);
                Path.StartDistance=EndsAtDoor(Path.Points[0]) ? Setback : 0.;
                Path.Length-=Path.StartDistance+(EndsAtDoor(Path.Points.Last()) ? Setback : 0.);
            }
        }
    const FVector Market[]={{-201,-144,9.02},{-156,-144,9.02},{-155,-110,9.02},{-202,-110,9.02},{-201,-144,9.02}};
    const FVector Square[]={{185,44,12.02},{238,44,12.02},{239,81,12.02},{185,81,12.02},{185,44,12.02}};
    Paths.AddDefaulted_GetRef().Build({TEXT("Market lane"),Market,UE_ARRAY_COUNT(Market),2.,true,true},0.);
    Paths.AddDefaulted_GetRef().Build({TEXT("Square lane"),Square,UE_ARRAY_COUNT(Square),2.,true,true},0.);
    for (int32 I=0; I<UE_ARRAY_COUNT(BoulevardCrossings); ++I)
    {
        const auto Gate=StreetCrossing(I);
        const FVector2D Along(-Gate.Across.Y,Gate.Across.X);
        for (double Side : {-1.,1.})
        {
            const FVector2D C=Gate.Centre+Side*.60*Along;
            const FVector2D XY[]={C-8.75*Gate.Across+Side*23.*Along,C-8.75*Gate.Across,
                C+8.75*Gate.Across,C+8.75*Gate.Across-Side*23.*Along};
            FVector PointsM[UE_ARRAY_COUNT(XY)];
            for (int32 J=0; J<UE_ARRAY_COUNT(XY); ++J) PointsM[J]=FVector(XY[J],SampleCoast(OriginM+XY[J]).GroundM+.02);
            auto& Path=Paths.AddDefaulted_GetRef();
            Path.Build({TEXT("Pedestrian crossing"),PointsM,UE_ARRAY_COUNT(PointsM),2.6,true,false},0.,Side<0.);
            Path.Crossing=I;
            Path.HalfWidth=.71;
        }
    }
    const int32 WalkPathCount=Paths.Num();
    ConnectFootpaths(WalkPathCount);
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
        W.Offset=W.LaneOffset=Schedule.FRandRange(-.28,.34);
        W.Position=Path.At(W.Phase,W.Direction);
        W.Position+=FVector::CrossProduct(FVector::UpVector,W.Direction).GetSafeNormal2D()*W.Offset;
        W.Pace=W.Speed;
        W.ChangeRouteAfter=Schedule.FRandRange(3.,24.);
    }
    // A short stagger and different stride rates let pairs share a pavement.
    for (int32 I=0; I<96; ++I)
    {
        auto& Lead=Walkers[I];
        const auto& Path=Paths[Lead.Path];
        if (Path.Crossing!=INDEX_NONE || Path.HalfWidth<.92 || Lead.Partner!=INDEX_NONE || I%3!=0) continue;
        const FWalker Partner=Lead;
        auto& Companion=Walkers.Add_GetRef(Partner);
        Companion.Partner=I;
        Companion.bFollower=true;
        Companion.Phase=FMath::Max(0.,Companion.Phase-.76);
        Companion.LaneOffset=Companion.Offset=-.42;
        Companion.Position=Path.At(Companion.Phase,Companion.Direction)+
            FVector::CrossProduct(FVector::UpVector,Companion.Direction).GetSafeNormal2D()*Companion.Offset;
        Walkers[I].Partner=Walkers.Num()-1;
        Walkers[I].LaneOffset=.43;
    }
    // Meetings stay in open pockets beside the flow of foot traffic.
    const struct { FVector2D Centre; int32 Count; } MeetingPlaces[]={
        {{127.,-171.},3},{{100.,-146.},2},{{133.,-102.},2},{{99.,47.},3},
        {{-197.,-145.},2},{{-164.,-119.},3},{{194.,66.},3},{{231.,75.},2},
        {{-276.,-245.},2},{{-310.,-283.},3},{{358.,-308.},3},{{465.,-257.},2}};
    for (const auto& Stop : MeetingPlaces)
    {
        const int32 Group=Gatherings.Num();
        Gatherings.Add({Walkers.Num(),Stop.Count,Schedule.FRandRange(0.,27.)});
        const double Angle=Schedule.FRandRange(0.,360.);
        for (int32 Seat=0; Seat<Stop.Count; ++Seat)
        {
            FWalker& Guest=Walkers.AddDefaulted_GetRef();
            const FVector2D Out=FVector2D(1.,0.).GetRotated(Angle+Seat*(360./Stop.Count));
            const FVector2D P=Stop.Centre+Out*(Stop.Count==2 ? .69 : .83);
            const double Z=SampleCoast(OriginM+P).GroundM;
            FHitResult Ground;
            const FCollisionQueryParams Query(SCENE_QUERY_STAT(MeridianMeeting),true);
            const bool bGround=GetWorld()->LineTraceSingleByChannel(Ground,At(P,Z+1.8),At(P,Z-1.),ECC_Visibility,Query)
                && Ground.ImpactNormal.Z>.72;
            Guest.Path=INDEX_NONE;
            Guest.Gathering=Group;
            Guest.Position=FVector(P,bGround ? Ground.ImpactPoint.Z*.01 : Z);
            Guest.Direction=FVector(-Out,0.);
            Guest.Speed=0.;
        }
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
    FRandomStream Appearances(74041);
    TArray<int32> Roles;
    for (int32 RoleIndex=0;RoleIndex<StreetPersonCount;++RoleIndex)
    {
        auto* Body=LoadObject<USkeletalMesh>(nullptr,*ResidentMeshPath(RoleIndex));
        auto* Walk=LoadObject<UAnimSequence>(nullptr,*ResidentClipPath(RoleIndex,EPerformance::Walk,0));
        auto* Idle=LoadObject<UAnimSequence>(nullptr,*ResidentClipPath(RoleIndex,EPerformance::Wait,0));
        if (!Body || !Walk || !Idle) continue;
        Roles.Add(RoleIndex);
        if (!Body->GetShadowPhysicsAsset()) Body->SetShadowPhysicsAsset(Body->GetPhysicsAsset());
        Animations.Add(Walk); Animations.Add(Idle);
        for (int32 I=0; I<ResidentsPerModel; ++I)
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
            Person->VisibilityBasedAnimTickOption=EVisibilityBasedAnimTickOption::AlwaysTickPose;
            Person->SetVisibility(false);
            Person->SetAnimInstanceClass(USailingCrowdMotion::StaticClass());
            Person->RegisterComponent();
            Person->SetComponentTickEnabled(false);
            const double FootOffset=-Body->GetBounds().GetBox().Min.Z;
            auto* Capsule=NewObject<UCapsuleComponent>(this);
            Capsule->SetupAttachment(Person);
            Capsule->SetMobility(EComponentMobility::Movable);
            Capsule->SetAbsolute(false,false,true);
            Capsule->InitCapsuleSize(ResidentRadius,ResidentHalfHeight);
            Capsule->SetRelativeLocation(FVector(0,0,ResidentHalfHeight-FootOffset));
            Sailing::SetExplorerObstacle(*Capsule,false);
            Capsule->RegisterComponent();
            Residents.Add({Person,Walk,Idle,INDEX_NONE,RoleIndex,FootOffset,nullptr,Capsule});
        }
    }
    if (!Roles.IsEmpty())
        for (auto& Agent : Walkers) Agent.Appearance=Roles[Appearances.RandRange(0,Roles.Num()-1)];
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
        const FVector Size=Name==TEXT("Bus") ? FVector(10.8,2.55,3.28) :
            Name==TEXT("Van") ? FVector(5.05,1.98,2.19) : FVector(4.73,1.84,1.49);
        const double Pace=Name==TEXT("Bus") ? .70 : Name==TEXT("Van") ? .86 : 1.;
        Cars.Add({Mesh,Path,Paths[Path].Length*(I+.25)/13.,0,Size,false,Pace});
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
        Cars.Add({Delivery,Path,0.,0.,{4.85,1.96,2.22},true,.86});
    }
    StreamPerformances();
    BuildFauna();
}

void ASailingMegaIsland::AnimateResident(FResident& R,FWalker& Agent,bool bWalk)
{
    const EPerformance Action=bWalk ? EPerformance::Walk :
        Agent.GreetingUntil>CityTime ? EPerformance::Welcome :
        Agent.Job==EPerformance::Workshop || Agent.Job==EPerformance::Counter ? Agent.Job : EPerformance::Wait;
    const bool bNewAction=Agent.Action!=Action;
    const bool bReselect=bNewAction || (R.Role<FullPerformanceCast && Action==EPerformance::Walk && Agent.NextPhrase<=CityTime);
    if (bReselect)
    {
        Agent.Take=Action==EPerformance::Wait ? 0 : NextPerformance(R.Agent,Action,Agent.Repertoire[int32(Action)]++);
        Agent.Action=Action;
    }
    const int32 Index=PerformanceIndex(R.Role,Action,Agent.Take);
    UAnimSequence* Clip=Performances.IsValidIndex(Index) ? Performances[Index].Get() : nullptr;
    if (!Clip) Clip=bWalk ? R.Walk : R.Idle;
    if (!Clip) return;
    auto* Animator=Cast<USailingCrowdMotion>(R.Mesh->GetAnimInstance());
    if (!Animator) return;
    const float Rate=bWalk ? FMath::Max(.28,Agent.Pace) : 1.;
    if (!bReselect && R.Playing==Clip)
    {
        if (bWalk) Animator->Montage_SetPlayRate(nullptr,Rate);
        return;
    }
    const double Duration=Clip->GetPlayLength()/FMath::Max(.01,(bWalk ? Agent.Speed : 1.)*Clip->RateScale);
    float Phase=0.f;
    if (bReselect || R.Playing==R.Walk || R.Playing==R.Idle)
    {
        if (bWalk && !bNewAction && R.Playing)
            Phase=Animator->WalkPhase(*R.Playing);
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

void ASailingMegaIsland::MovePedestrian(int32 Index,double Dt,const TOptional<FVector>& PlayerFeet,bool bNear)
{
    auto& Agent=Walkers[Index];
    if (Agent.Path==INDEX_NONE) return;
    const auto& Path=Paths[Agent.Path];
    FVector Forward;
    const FVector Route=Path.At(Agent.Phase,Forward);
    Forward=Forward.GetSafeNormal2D();
    const FVector Side=FVector::CrossProduct(FVector::UpVector,Forward);
    const double LaneLimit=FMath::Max(.32,Path.HalfWidth-.19);
    Agent.bWaiting=false;
    if (Path.Crossing!=INDEX_NONE && !PedestrianGreen(Path.Crossing,CityTime))
    {
        const auto Gate=StreetCrossing(Path.Crossing);
        const FVector2D Local=FVector2D(Agent.Position)-Gate.Centre;
        const double Across=FVector2D::DotProduct(Local,Gate.Across);
        Agent.bWaiting=FMath::Abs(Across)>7.89 && FMath::Abs(Across)<9.4 &&
            Across*FVector2D::DotProduct(FVector2D(Forward),Gate.Across)<-.51;
    }

    TOptional<FVector> Blocker;
    double Nearest=DBL_MAX;
    const auto Notice=[&](FVector Foot,double Ahead)
    {
        const FVector To=Foot-Agent.Position;
        const double Long=FVector::DotProduct(To,Forward), Lateral=FVector::DotProduct(To,Side);
        if (FMath::Abs(To.Z)>1.2 || Long<-.26 || Long>Ahead || FMath::Abs(Lateral)>.69 || Long>=Nearest) return;
        Blocker=Foot;
        Nearest=Long;
    };
    if (PlayerFeet) Notice(*PlayerFeet*.01-FVector(OriginM,0.),2.55);
    if (bNear) for (const auto& R : Residents)
        if (R.Agent!=INDEX_NONE && R.Agent!=Index) Notice(Walkers[R.Agent].Position,1.52);

    if (Blocker)
    {
        const double TheirLane=FVector::DotProduct(*Blocker-Route,Side);
        const double FirstSide=Agent.PassUntil>CityTime ? FMath::Sign(Agent.PassOffset-TheirLane) : (TheirLane>.09 ? -1. : 1.);
        bool bCanPass=false;
        const FCollisionQueryParams Query(SCENE_QUERY_STAT(PedestrianDetour),true);
        for (double Sign : {FirstSide,-FirstSide})
        {
            const double Lane=FMath::Clamp(TheirLane+Sign*.87,-LaneLimit,LaneLimit);
            if (FMath::Abs(Lane-TheirLane)<.57) continue;
            const FVector LaneEntry=Route+Side*Lane;
            const FVector Past=LaneEntry+Forward*FMath::Max(.68,Nearest+.55);
            if (bNear && GetWorld()->SweepTestByObjectType(At(LaneEntry)+FVector(0,0,84.),At(Past)+FVector(0,0,84.),
                FQuat::Identity,FCollisionObjectQueryParams(ECC_WorldStatic),FCollisionShape::MakeCapsule(24.,66.),Query)) continue;
            Agent.PassOffset=Lane;
            Agent.PassUntil=CityTime+1.55;
            bCanPass=true;
            break;
        }
        Agent.bWaiting|=!bCanPass && Nearest<.82;
    }

    const bool bMustStop=Agent.bWaiting || Agent.TalkUntil>CityTime;
    double Speed=Agent.Speed;
    if (Agent.bFollower)
    {
        const auto& Lead=Walkers[Agent.Partner];
        const double Span=Path.CycleLength();
        const double Difference=FMath::Fmod(Lead.Phase-Agent.Phase+.5*Span+3.*Span,Span)-.5*Span-.76;
        Speed=FMath::Clamp(Lead.Pace+Difference*.75,0.,Agent.Speed*1.24);
    }
    Agent.Pace=FMath::FInterpConstantTo(Agent.Pace,bMustStop ? 0. : Speed,Dt,bMustStop ? 4.9 : 3.5);
    double Phase=FMath::Fmod(Agent.Phase+Agent.Pace*Dt,Path.CycleLength());
    const bool bPassing=Agent.PassUntil>CityTime;
    const double Lane=bPassing ? Agent.PassOffset : Agent.LaneOffset;
    const double Offset=FMath::FInterpConstantTo(Agent.Offset,Lane,Dt,bPassing ? 1.10 : .63);
    FVector Direction;
    const FVector Centre=Path.At(Phase,Direction);
    const FVector Out=FVector::CrossProduct(FVector::UpVector,Direction).GetSafeNormal2D();
    FVector Goal=Centre+Out*Offset;
    const auto Blocked=[&](FVector Target)
    {
        const FVector From=At(Agent.Position), To=At(Target);
        if (PlayerFeet && ReachesPedestrian(From,To,*PlayerFeet)) return true;
        if (bNear)
            for (const FResident& R : Residents)
                if (R.Agent!=INDEX_NONE && R.Agent!=Index &&
                    FVector::DistSquared(Agent.Position,Walkers[R.Agent].Position)<FMath::Square(2.5) &&
                    ReachesPedestrian(From,To,At(Walkers[R.Agent].Position))) return true;
        return false;
    };
    if (Blocked(Goal))
    {
        // Let the sidestep lead before advancing if the player arrives inside braking room.
        Phase=Agent.Phase;
        Goal=Route+Side*Offset;
        Agent.Pace=FMath::FInterpConstantTo(Agent.Pace,0.,Dt,3.8);
        if (Blocked(Goal)) { Goal=Agent.Position; Agent.Pace=0.; }
    }

    const FVector Travel=(Goal-Agent.Position).GetClampedToMaxSize(Dt*FMath::Max(1.15,Agent.Speed*1.4));
    const FVector Look=Travel.SizeSquared2D()>.00001 ? Travel.GetSafeNormal2D() : Agent.Direction;
    Agent.Direction=Look;
    Agent.Position+=Travel;
    Agent.Offset=FVector::DotProduct(Agent.Position-Centre,Out);
    if (!bPassing && !bMustStop && Agent.Partner==INDEX_NONE && Phase!=Agent.Phase && CityTime>=Agent.ChangeRouteAfter)
    {
        const double Before=Path.DistanceAlong(Agent.Phase),After=Path.DistanceAlong(Phase);
        if (FMath::Abs(Before-After)<.85)
            for (const auto& Link : Path.Junctions)
            {
                if (!FMath::IsWithinInclusive(Link.Along,FMath::Min(Before,After),FMath::Max(Before,After))) continue;
                FRandomStream Choice(HashCombineFast(GetTypeHash(Index+77),GetTypeHash(Link.Other+int32(CityTime))));
                Agent.ChangeRouteAfter=CityTime+Choice.FRandRange(8.,25.);
                if (Choice.FRand()>.65) break;
                const auto& Destination=Paths[Link.Other];
                FVector Heading;
                const FVector Junction=Destination.At(Link.Arrival,Heading);
                const bool bReturn=!Destination.bLoop &&
                    ((Link.Arrival>Destination.Length-1.) || (Link.Arrival>1. && FVector::DotProduct(Heading,Look)<-.25));
                Agent.Path=Link.Other;
                Phase=bReturn ? 2.*Destination.Length-Link.Arrival : Link.Arrival;
                const FVector Verge=FVector::CrossProduct(FVector::UpVector,Heading.GetSafeNormal2D()*(bReturn ? -1. : 1.));
                Agent.Offset=FMath::Clamp(FVector::DotProduct(Agent.Position-Junction,Verge),
                    -Destination.HalfWidth+.20,Destination.HalfWidth-.20);
                break;
            }
    }
    Agent.Phase=Phase;
}

void ASailingMegaIsland::AdvanceLife(ASailingYachtPawn& Yacht, float Dt)
{
    const FVector Focus=Yacht.WorldFocus();
    if (LastWorldFocus.SizeSquared()>FMath::Square(900.))
    {
        for (auto& R : Residents) if (R.Agent!=INDEX_NONE)
        {
            R.Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            R.Mesh->SetComponentTickEnabled(false);
            R.Mesh->SetVisibility(false); R.Agent=INDEX_NONE; R.Playing=nullptr;
        }
        for (auto& C : Cars) if (C.Mesh->IsQueryCollisionEnabled() || C.Mesh->IsVisible())
        {
            C.Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            C.Mesh->SetVisibility(false);
        }
        return;
    }
    auto& Explorer=Yacht.Explorer();
    const bool bPedestrian=Explorer.Mode()==ESkipperMode::Shore && !Explorer.Incapacitated();
    const FVector PlayerFeet=Explorer.ShoreFooting();
    const TOptional<FVector> WalkerObstacle=bPedestrian ? TOptional<FVector>(PlayerFeet) : TOptional<FVector>();
    if (CityTime>=NextLifeUpdate)
    {
        const double Step=NextLifeUpdate>0 ? FMath::Clamp(CityTime-NextLifeUpdate+.13,0.,.4) : .13;
        NextLifeUpdate=CityTime+.13;
        TArray<TPair<double,int32>,TInlineAllocator<160>> Nearby;
        TBitArray<TInlineAllocator<16>> Active(false,Walkers.Num());
        for (const auto& R : Residents)
            if (R.Agent!=INDEX_NONE) Active[R.Agent]=true;
        const double Radius=LastLightLevel>.55 ? 115. : 155.;
        for (int32 I=0; I<Walkers.Num(); ++I)
        {
            auto& Agent=Walkers[I];
            if (!Active[I]) MovePedestrian(I,Step,WalkerObstacle,false);
            const double D=FVector::DistSquared(Focus,At(Agent.Position));
            if (D<FMath::Square(Radius*100.)) Nearby.Emplace(D,I);
        }
        Nearby.Sort([](const auto& A,const auto& B) { return A.Key<B.Key; });
        const int32 Quality=Weather.IsValid() ? Weather->QualityLevel() : 2;
        const int32 Limit=FMath::Min3(Residents.Num(),Nearby.Num(),Quality<=0 ? 22 : Quality==1 ? 48 : 112);
        int32 Available[StreetPersonCount]={};
        for (const auto& R : Residents) ++Available[R.Role];
        TBitArray<TInlineAllocator<16>> Selected(false,Walkers.Num());
        TArray<FVector,TInlineAllocator<112>> AssignedFeet;
        int32 Remaining=Limit;
        for (const auto& Pair : Nearby)
        {
            if (!Remaining) break;
            const auto& Agent=Walkers[Pair.Value];
            if (!Available[Agent.Appearance]) continue;
            const FVector Foot=At(Agent.Position);
            if (!Active[Pair.Value] && bPedestrian && ReachesPedestrian(Foot,Foot,PlayerFeet)) continue;
            if (!Active[Pair.Value] && AssignedFeet.ContainsByPredicate([&](FVector Other)
                { return ReachesPedestrian(Foot,Foot,Other); })) continue;
            Selected[Pair.Value]=true;
            AssignedFeet.Add(Foot);
            --Available[Agent.Appearance];
            --Remaining;
        }
        for (auto& R : Residents)
        {
            if (R.Agent==INDEX_NONE) continue;
            if (!Selected[R.Agent])
            {
                R.Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
                R.Mesh->SetComponentTickEnabled(false);
                R.Agent=INDEX_NONE; R.Playing=nullptr; R.Mesh->SetVisibility(false);
            }
            else Selected[R.Agent]=false;
        }
        int32 NextCandidate[StreetPersonCount]={};
        const FCollisionQueryParams FloorQuery(SCENE_QUERY_STAT(MeridianPedestrianFloor),true,&Yacht);
        for (auto& R : Residents)
        {
            if (R.Agent==INDEX_NONE)
            {
                int32& Next=NextCandidate[R.Role];
                while (Next<Nearby.Num())
                {
                    const int32 Candidate=Nearby[Next].Value;
                    if (Selected[Candidate] && Walkers[Candidate].Appearance==R.Role) break;
                    ++Next;
                }
                if (Next>=Nearby.Num()) continue;
                R.Agent=Nearby[Next++].Value;
                const auto& Agent=Walkers[R.Agent];
                R.Mesh->SetWorldLocation(At(Agent.Position)+FVector(0,0,R.FootOffset));
                R.Mesh->SetWorldRotation(FRotator(0,Agent.Direction.Rotation().Yaw-90.,0));
                R.Mesh->SetComponentTickEnabled(true);
                R.Body->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
            }
            const double Range=FVector::DistSquared(Focus,R.Mesh->GetComponentLocation());
            R.FloorOffset=0.;
            if (Range<FMath::Square(5000.))
            {
                const FVector Feet=At(Walkers[R.Agent].Position);
                FHitResult Ground;
                // Route heights clear curbs. Use the actual street surface
                // under close figures so their soles sit on the paving.
                if (GetWorld()->LineTraceSingleByChannel(Ground,Feet+FVector(0,0,48.),Feet-FVector(0,0,65.),
                        ECC_Visibility,FloorQuery) && Ground.ImpactNormal.Z>.66)
                    R.FloorOffset=Ground.ImpactPoint.Z-Feet.Z;
                if (!R.Mesh->IsVisible()) R.Mesh->AddWorldOffset(FVector(0,0,R.FloorOffset));
            }
            const double AmbientShadowRange=R.Mesh->bCastCapsuleIndirectShadow ? 3300. : 2800.;
            R.Mesh->SetCastCapsuleIndirectShadow(Quality>0 && Range<FMath::Square(AmbientShadowRange) &&
                R.Mesh->GetSkeletalMeshAsset()->GetShadowPhysicsAsset());
            R.Mesh->bEnableUpdateRateOptimizations=Range>FMath::Square(3200.);
        }
    }
    for (auto& R : Residents)
    {
        if (R.Agent==INDEX_NONE) continue;
        auto& Agent=Walkers[R.Agent];
        const bool bNear=FVector::DistSquared(Focus,R.Mesh->GetComponentLocation())<FMath::Square(3900.);
        MovePedestrian(R.Agent,Dt,WalkerObstacle,true);
        const FVector Goal=At(Agent.Position)+FVector(0,0,R.FootOffset+R.FloorOffset);
        const FVector Facing=Agent.TalkUntil>CityTime ? Focus-Goal : Agent.Direction;
        const FRotator Turn(0,Facing.Rotation().Yaw-90.,0);
        if (auto* Motion=Cast<USailingCrowdMotion>(R.Mesh->GetAnimInstance()))
        {
            const double Elapsed=CityTime+FMath::Fmod(R.Agent*6.413,17.);
            const double Look=FMath::Fmod(Elapsed,10.8+(R.Agent%13)*.34);
            const double Glance=(FMath::SmoothStep(.7,1.43,Look)-FMath::SmoothStep(2.40,3.25,Look))*
                (FMath::Fmod(Elapsed,24.)>12. ? 1. : -1.);
            float Yaw=float(Glance*(19.+R.Agent%16)),Nod=float(Glance*4.),Gesture=0.f;
            if (Agent.Partner!=INDEX_NONE && Agent.Pace>.27 && Agent.TalkUntil<=CityTime)
            {
                const auto& Partner=Walkers[Agent.Partner];
                const int32 Lead=FMath::Min(R.Agent,Agent.Partner);
                const double Exchange=FMath::Fmod(CityTime+Lead*.773,9.7);
                const bool Speaking=(Exchange<3.5 && !Agent.bFollower) || (Exchange>4.2 && Exchange<7.2 && Agent.bFollower);
                const FVector To=Partner.Position-Agent.Position;
                if (To.SizeSquared2D()<FMath::Square(3.0) && Exchange<8.)
                {
                    const double LookAt=FMath::FindDeltaAngleDegrees(Facing.Rotation().Yaw,To.Rotation().Yaw);
                    const double Engagement=FMath::SmoothStep(.0,.45,Exchange)*(1.-FMath::SmoothStep(7.1,7.9,Exchange));
                    Yaw=float(FMath::Lerp(double(Yaw),FMath::Clamp(LookAt,-46.,46.),Engagement*.79));
                    const double Beat=FMath::Max(0.,FMath::Sin(Exchange*3.4));
                    Nod=float((Speaking ? 2.9 : 5.4)*Beat*Engagement);
                    Gesture=Speaking ? float(20.*Beat*Beat*Engagement) : 0.f;
                }
            }
            else if (Gatherings.IsValidIndex(Agent.Gathering) && Agent.TalkUntil<=CityTime)
            {
                const auto& Group=Gatherings[Agent.Gathering];
                const int32 Speaker=Group.First+int32(FMath::FloorToDouble((CityTime+Group.Timing)/4.25))%Group.Count;
                if (Speaker!=R.Agent)
                {
                    const FVector To=Walkers[Speaker].Position-Agent.Position;
                    Yaw=float(FMath::Clamp(FMath::FindDeltaAngleDegrees(Facing.Rotation().Yaw,To.Rotation().Yaw),-23.,23.));
                    Nod=float(3.8*FMath::Max(0.,FMath::Sin(Elapsed*2.1)));
                }
                else Yaw*=.4f;
            }
            Motion->Attend(bNear ? Yaw : 0.f,bNear ? Nod : 0.f,bNear ? Gesture : 0.f,Dt);
        }
        const FVector Old=R.Mesh->GetComponentLocation(), Next=FMath::VInterpTo(Old,Goal,Dt,20.);
        const FVector FootOffset(0,0,R.FootOffset);
        const bool bHeld=(bPedestrian && ReachesPedestrian(Old-FootOffset,Next-FootOffset,PlayerFeet)) ||
            Residents.ContainsByPredicate([&](const FResident& Other)
            {
                return Other.Agent!=INDEX_NONE && &Other!=&R && Other.Mesh->IsVisible() &&
                    FVector::DistSquared(Old,Other.Mesh->GetComponentLocation())<FMath::Square(200.) &&
                    ReachesPedestrian(Old-FootOffset,Next-FootOffset,Other.Mesh->GetComponentLocation()-FVector(0,0,Other.FootOffset));
            });
        AnimateResident(R,Agent,!bHeld && Agent.Pace>.28);
        const int32 Detail=FVector::DistSquared(Focus,Old)<FMath::Square(2200.) ? 1 : 0;
        if (R.Mesh->GetForcedLOD()!=Detail) R.Mesh->SetForcedLOD(Detail);
        R.Mesh->SetWorldLocationAndRotation(bHeld ? Old : Next,
            FMath::RInterpTo(R.Mesh->GetComponentRotation(),Turn,Dt,10.));
        if (!R.Mesh->IsVisible() && R.Playing)
        {
            // A newly assigned body enters the frame in its actual recorded pose.
            R.Mesh->TickAnimation(.0001f,false);
            R.Mesh->RefreshBoneTransforms();
            R.Mesh->SetVisibility(true);
        }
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
        const bool bRiding=bPedestrian && Explorer.StandingOn(*C.Mesh);
        const bool bInLane=bPedestrian && !bRiding && ToPlayer.Z+1.74>0. && ToPlayer.Z<C.Size.Z-.14 &&
            FMath::Abs(Side)<C.Size.Y*.5+.32 && Along>=0.;
        const double Clearance=bInLane ? FMath::Max(0.,Along-C.Size.X*.5-.32) : DBL_MAX;
        constexpr double Brake=8.8;
        const double StoppingRoom=.7+C.Speed*.24+FMath::Square(C.Speed)/(2.*Brake);
        const bool bEncounter=Clearance<=20.;
        constexpr double PlayerBuffer=1.;
        const double Room=FMath::Max(0.,Clearance-PlayerBuffer);
        if (bEncounter && !C.bPlayerEncounter)
        {
            C.bYieldToPlayer=Clearance>10.+UE_KINDA_SMALL_NUMBER || C.Speed<.8;
            C.PlayerBrake=FMath::Square(C.Speed)/(2.*FMath::Max(1.,Room));
        }
        C.bPlayerEncounter=bEncounter;
        const bool bYield=bEncounter && C.bYieldToPlayer;
        bool bStop=false;
        for (int32 I=0; I<UE_ARRAY_COUNT(BoulevardCrossings); ++I)
        {
            const FVector To=FVector(BoulevardCrossings[I],P.Z)-P;
            const double AlongRoad=FVector::DotProduct(To,Direction);
            if (PedestrianGreen(I,CityTime) && AlongRoad>1.5 && AlongRoad<StoppingRoom+4. &&
                (To-Direction*AlongRoad).SizeSquared2D()<180.) bStop=true;
        }
        const bool bAhead=Range<FMath::Square(24000.) && Residents.ContainsByPredicate([&](const FResident& R)
        {
            if (R.Agent==INDEX_NONE) return false;
            const FVector To=Walkers[R.Agent].Position-P;
            const double Along=FVector::DotProduct(To,Direction);
            return Along>0. && Along<3.5+StoppingRoom && FMath::Abs(To.Z)<1.8 && (To-Direction*Along).SizeSquared2D()<3.;
        });
        const auto& Road=Paths[C.Path];
        FVector Bend;
        Road.At(C.Distance+FMath::Max(9.,C.Speed*.8),Bend);
        const double Straight=FMath::SmoothStep(.43,.99,FVector::DotProduct(Direction,Bend));
        const double Urban=1.-FMath::SmoothStep(0.,100.,FMath::Max(FMath::Abs(P.X)-440.,FMath::Abs(P.Y+55.)-195.));
        const double Cruise=FMath::Lerp(7.5,USailingExplorer::SprintSpeedCmS*.03,Straight);
        double TrafficPace=.7*C.TypePace*(C.bLoose ? FMath::Min(Cruise,8.6) : Cruise*FMath::Lerp(1.,.80,Urban));
        for (const FCar& Other : Cars)
        {
            if (&Other==&C || !Other.Mesh->IsVisible()) continue;
            const FVector To=(Other.Mesh->Bounds.Origin-Car)*.01;
            const double Ahead=FVector::DotProduct(To,Direction);
            if (Ahead<=0. || Ahead>StoppingRoom+12. || (To-Direction*Ahead).SizeSquared2D()>3.8) continue;
            const double Buffer=.5*(C.Size.X+Other.Size.X)+2.0;
            TrafficPace=FMath::Min(TrafficPace,FMath::Sqrt(FMath::Square(Other.Speed)+2.*Brake*FMath::Max(0.,Ahead-Buffer)));
        }
        if (bYield)
            TrafficPace=FMath::Min3(TrafficPace,C.Speed,FMath::Sqrt(2.*C.PlayerBrake*Room));
        const double Target=bStop || bAhead ? 0. : TrafficPace;
        const double Deceleration=bYield ? FMath::Max(Brake,C.PlayerBrake) : Brake;
        C.Speed=FMath::FInterpConstantTo(C.Speed,Target,Dt,C.Speed>Target ? Deceleration : 4.6);
        const double Travel=C.Speed*Dt;
        if (bEncounter && !bYield && C.Speed>=.8 && Clearance<=Travel)
        {
            Explorer.HitByTraffic(float(C.Speed));
            C.bYieldToPlayer=true;
        }
        C.Distance+=bYield ? FMath::Min(Travel,Room) : Travel;
        if (bYield && Room<=Travel) C.Speed=0.;
        FVector Next=Road.At(C.Distance,Direction);
        if (C.bLoose) Next.Z=SampleCoast(OriginM+FVector2D(Next)).GroundM+.059;
        const FVector Destination=At(Next);
        const bool bVisible=bRiding || Range<FMath::Square(36000.);
        const bool bWasVisible=C.Mesh->IsVisible();
        if (!bVisible)
        {
            if (C.Mesh->IsQueryCollisionEnabled()) C.Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            if (bWasVisible) C.Mesh->SetVisibility(false);
            continue;
        }
        const FTransform Before=C.Mesh->GetComponentTransform();
        C.Mesh->SetWorldTransform(VehiclePose(*C.Mesh,Destination,C.Size,Direction.Rotation()));
        if (bRiding) Explorer.CarryOnStreet(Before,C.Mesh->GetComponentTransform());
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
        if (HarbourFX)
        {
            HarbourFX->WheelTrail(Destination,Direction,C.Speed,C.bLoose,Dt);
            const FVector Across=FVector::CrossProduct(FVector::UpVector,Direction);
            const FVector Tailpipe=Destination-Direction*(C.Size.X*50.)+Across*(C.Size.Y*29.)+FVector(0,0,C.Size.Z>2.5 ? 79. : 28.);
            HarbourFX->Exhaust(*C.Mesh,Tailpipe,Direction,C.Speed,Dt);
        }
    }
}

void ASailingMegaIsland::AdvanceCar(ASailingYachtPawn& Yacht, float Dt)
{
    const float Step=FMath::Min(.045f,Dt);
    const double Gas=CarInput.X;
    CarSpeed=FMath::FInterpConstantTo(CarSpeed,Gas>=0 ? Gas*CarMaxSpeed : Gas*2.8,Step,Gas==0 ? 3.3 : 5.0);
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
        HarbourFX->Exhaust(*PlayerCar,CarPosition-Q.GetForwardVector()*(PlayerCarSize.X*50.)+Q.GetRightVector()*(PlayerCarSize.Y*29.)+
            FVector(0.,0.,32.),Q.GetForwardVector(),FMath::Abs(CarSpeed),Step);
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
    // The service fleet ties between the east-side ladders and turns beyond the pier tip.
    constexpr double DockY[]={-316.5,-324.,-338.5,-346.};
    const double DockX=EastVisitorPierX+VisitorPierWidthM*.5+2.4;
    const FVector2D SeaLaneOffset(Slot*3.7,Slot*-7.);
    const FVector2D Lane[]={{DockX,DockY[Slot]},{DockX,-368.-Slot*4.},
        FVector2D(-164.,-379.)+SeaLaneOffset,FVector2D(-217.,-407.)+SeaLaneOffset,
        FVector2D(-253.,-483.)+SeaLaneOffset,FVector2D(-258.,-544.)+SeaLaneOffset,FVector2D(-270.,-706.)+SeaLaneOffset};
    const double Outward=bOnRoute ? FMath::Clamp(FMath::Min(Cycle,1.-Cycle)/.22,0.,1.) : 0.;
    const double Along=Outward*(UE_ARRAY_COUNT(Lane)-1);
    const int32 I=FMath::Min(int32(Along),int32(UE_ARRAY_COUNT(Lane)-2));
    const FVector2D XY=OriginM+FMath::Lerp(Lane[I],Lane[I+1],Along-I);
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
    if (!LawnExclusions.IsEmpty() && LastWorldFocus.SizeSquared()<FMath::Square(855.)) BuildLawns();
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
    if (bLifeBuilt) AdvanceFauna(Yacht,Dt);
    if (!LoungeStageCm.IsNearlyZero())
    {
        const bool bNear=FVector::DistSquared(Yacht.WorldFocus(),LoungeStageCm)<FMath::Square(2200.);
        if (bNear && !LoungePerformer)
            if (auto* Performance=LoadObject<UGeometryCache>(nullptr,TEXT("/Game/MegaIsland/People/Performers/Bruce")))
            {
                LoungePerformer=NewObject<UGeometryCacheComponent>(this);
                LoungePerformer->SetGeometryCache(Performance);
                LoungePerformer->SetWorldLocationAndRotation(LoungeStageCm,FRotator(0,32.,0));
                LoungePerformer->SetCollisionEnabled(ECollisionEnabled::NoCollision);
                LoungePerformer->SetLooping(true);
                LoungePerformer->SetVisibility(false);
                LoungePerformer->RegisterComponent();
            }
        if (LoungePerformer && bNear!=LoungePerformer->IsVisible())
        {
            LoungePerformer->SetVisibility(bNear);
            LoungePerformer->SetComponentTickEnabled(bNear);
            if (bNear) LoungePerformer->Play();
            else LoungePerformer->Pause();
        }
    }
    const FVector2D YachtLocal=LocalXY(Yacht.GetActorLocation());
    UpdateBayBoats(Yacht);
    const FVector2D Marina(-258.,QuayV);
    if (FMath::Min(FVector2D::DistSquared(YachtLocal,Marina),FVector2D::DistSquared(LastWorldFocus,Marina))<FMath::Square(385.))
        for (int32 I=0; I<Pontoons.Num(); ++I)
        {
            const FVector2D P(BerthU[I],QuayV-FloatSetbackM);
            const double Heave=Yacht.SurfaceHeightM(OriginM+P);
            if (auto* Float=Pontoons[I].Get()) Float->SetRelativeLocation(FVector(P,Heave+PontoonDeckM-.20)*100.);
            const double RampX=P.X+PontoonRampOffsetM;
            const FVector A(RampX,QuayV+1.6,2.29), B(RampX,P.Y,Heave+PontoonDeckM-.065);
            if (auto* Ramp=PontoonRamps[I].Get())
                Ramp->SetRelativeTransform(FTransform((B-A).Rotation(),(A+B)*50.,{FVector::Dist(A,B),PontoonRampWidthM,.14}));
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
