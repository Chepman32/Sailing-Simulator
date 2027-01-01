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
#include "Components/SpotLightComponent.h"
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
constexpr int32 ResidentsPerModel=3;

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
    for (int32 Role=0;Role<ResidentFrameCount;++Role)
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
        for (int32 I=0; I<Walkers.Num(); ++I) Walkers[I].Appearance=Roles[I%Roles.Num()];
    StreamPerformances();
}

void ASailingMegaIsland::AnimateResident(FResident& R,FWalker& Agent,double TravelSpeed)
{
    const bool bInStride=R.Playing && Agent.Action==EPerformance::Walk;
    const bool bWalk=TravelSpeed>(bInStride ? .21 : .33);
    const EPerformance Action=bWalk ? EPerformance::Walk :
        Agent.GreetingUntil>CityTime ? EPerformance::Welcome :
        Agent.TalkUntil>CityTime || Agent.SpeakingUntil>CityTime ? EPerformance::Converse :
        Agent.Job==EPerformance::Workshop || Agent.Job==EPerformance::Counter ? Agent.Job : EPerformance::Wait;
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
    if (!Clip) return;
    auto* Animator=Cast<USailingCrowdMotion>(R.Mesh->GetAnimInstance());
    if (!Animator) return;
    const float Rate=bWalk ? float(TravelSpeed) : 1.f;
    if (!bReselect && R.Playing==Clip)
    {
        if (bWalk) Animator->Montage_SetPlayRate(nullptr,Rate);
        return;
    }
    const double Duration=Clip->GetPlayLength()/FMath::Max(.01,(bWalk ? Agent.Speed : 1.)*Clip->RateScale);
    float Phase=0.f;
    if (bReselect || R.Playing)
    {
        if (bWalk && !bNewAction && R.Playing)
            Phase=Animator->WalkPhase(*R.Playing);
        else if (!R.Playing && (bWalk || Agent.Path==INDEX_NONE))
            Phase=FRandomStream(37231+R.Agent*139).FRand()*(bWalk ? 1.f : .55f);
        Agent.Started=CityTime-Phase*Duration;
        const int32 Strides=4+(GetTypeHash(R.Agent*71+Agent.Take*29)%5);
        Agent.NextPhrase=Agent.Started+Duration*(bWalk ? Strides : 1)-(bWalk ? .28 : .42);
    }
    else Phase=FMath::Fmod(FMath::Max(0.,CityTime-Agent.Started)/Duration,1.);
    // Strides switch at the same phase. Allow a longer weight transfer
    // from a stationary stance, and let expressive gestures settle.
    const float Blend=bWalk ? (bInStride ? .28f : .34f) : .42f;
    Animator->Perform(*Clip,bWalk,Rate,Phase,R.Playing ? Blend : 0.f);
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
    // Ease steering into detours without forcing an instantaneous 90 degree
    // change in the foot trajectory used for the next turn.
    const double BodyYaw=FMath::FixedTurn(Agent.Direction.Rotation().Yaw,Look.Rotation().Yaw,Dt*176.);
    Agent.Direction=FRotator(0.,BodyYaw,0.).Vector();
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
    auto& Explorer=Yacht.Explorer();
    const bool bPedestrian=Explorer.Mode()==ESkipperMode::Shore && !Explorer.Incapacitated();
    const FVector PlayerFeet=Explorer.ShoreFooting();
    const TOptional<FVector> WalkerObstacle=bPedestrian ? TOptional<FVector>(PlayerFeet) : TOptional<FVector>();
    const FCollisionQueryParams FloorQuery(SCENE_QUERY_STAT(MeridianPedestrianFloor),true,&Yacht);
    const auto FollowGround=[&](auto& Resident)
    {
        const FVector Feet=At(Walkers[Resident.Agent].Position);
        FHitResult Ground;
        if (GetWorld()->LineTraceSingleByChannel(Ground,Feet+FVector(0,0,48.),Feet-FVector(0,0,65.),
                ECC_Visibility,FloorQuery) && Ground.ImpactNormal.Z>.66)
            Resident.FloorOffset=Ground.ImpactPoint.Z-Feet.Z;
    };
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
                R.Mesh->ClearMorphTargets();
                R.Agent=INDEX_NONE; R.Playing=nullptr; R.Mesh->SetVisibility(false);
            }
            else Selected[R.Agent]=false;
        }
        int32 NextCandidate[StreetPersonCount]={};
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
            // The face occupies only part of the full-body sheet. Keep the
            // maps sharp at talking distance and release them as we walk away.
            if (Range<FMath::Square(850.) &&
                (!R.Mesh->IsVisible() || FMath::FloorToInt(CityTime)!=FMath::FloorToInt(CityTime-Step)))
                R.Mesh->PrestreamTextures(2.5f,false);
            R.FloorOffset=0.;
            if (Range<FMath::Square(5000.))
            {
                FollowGround(R);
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
        // Close figures can travel a full step between roster updates.
        // Track the sand under their current position on uneven beaches.
        if (Agent.Path!=INDEX_NONE && FVector::DistSquared(Focus,R.Mesh->GetComponentLocation())<FMath::Square(1800.))
            FollowGround(R);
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
                const bool bVoiced=Agent.SpeakingUntil>CityTime || Partner.SpeakingUntil>CityTime;
                const bool Speaking=bVoiced ? Agent.SpeakingUntil>CityTime :
                    (Exchange<3.5 && !Agent.bFollower) || (Exchange>4.2 && Exchange<7.2 && Agent.bFollower);
                const FVector To=Partner.Position-Agent.Position;
                if (To.SizeSquared2D()<FMath::Square(3.0) && (bVoiced || Exchange<8.))
                {
                    const double LookAt=FMath::FindDeltaAngleDegrees(Facing.Rotation().Yaw,To.Rotation().Yaw);
                    const double Engagement=bVoiced ? 1. : FMath::SmoothStep(.0,.45,Exchange)*(1.-FMath::SmoothStep(7.1,7.9,Exchange));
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
            // Suppress unrelated idle glances while addressing the visitor.
            if (Agent.TalkUntil>CityTime)
            {
                const double ToVisitor=FMath::FindDeltaAngleDegrees(R.Mesh->GetComponentRotation().Yaw+90.,Facing.Rotation().Yaw);
                Yaw=float(FMath::Clamp(ToVisitor*.64,-22.,22.));
            }
            Motion->Attend(bNear ? Yaw : 0.f,bNear ? Nod : 0.f,bNear ? Gesture : 0.f,Dt);
            const float FaceWeight=float(1.-FMath::SmoothStep(800.,1350.,FVector::Distance(Focus,Goal)));
            const float Attention=float(FMath::SmoothStep(0.,.65,Agent.TalkUntil-CityTime)*
                (1.-FMath::SmoothStep(2.07,2.45,Agent.GreetingUntil-CityTime)));
            const FRotator Head=Motion->HeadTurn();
            FRotator Forward(0.,R.Mesh->GetComponentRotation().Yaw+90.+Head.Yaw,0.);
            const bool ShortFrame=StreetPeople[R.Role].Frame!=0;
            FVector Eyes=Goal+FVector(0,0,ShortFrame ? 155. : 167.);
            if (Attention>0.f && FaceWeight>0.f)
            {
                // Use the last evaluated skull transform, including the head
                // keys in the active clip and the lean through the spine.
                const int32 Skull=R.Mesh->GetBoneIndex(TEXT("head"));
                const auto& InverseBind=R.Mesh->GetSkeletalMeshAsset()->GetRefBasesInvMatrix();
                if (InverseBind.IsValidIndex(Skull))
                {
                    const FMatrix HeadToWorld=FMatrix(InverseBind[Skull])*R.Mesh->GetBoneTransform(Skull).ToMatrixWithScale();
                    Forward=HeadToWorld.GetUnitAxis(EAxis::Y).Rotation();
                    Eyes=HeadToWorld.TransformPosition(ShortFrame ? FVector(0.,12.,155.5) : FVector(0.,14.,167.5));
                }
            }
            const float Sun=Weather.IsValid() ? Weather->DirectSunlight()*
                float(FMath::Max(0.,Forward.Vector().Dot(Weather->SunDirection()))) : 0.f;
            const FVector EyeToVisitor=Focus-Eyes;
            const FRotator LookAt=EyeToVisitor.Rotation();
            const float Error=float(FMath::FindDeltaAngleDegrees(Forward.Yaw,LookAt.Yaw));
            const float Track=Attention*(1.f-FMath::SmoothStep(24.f,55.f,FMath::Abs(Error)));
            AnimateFace(*R.Mesh,R.Agent,Elapsed,FaceWeight,Attention,Sun,float(EyeToVisitor.Size()),
                FMath::Lerp(float(Yaw-Head.Yaw)*.34f,Error,Track),float(FMath::FindDeltaAngleDegrees(Forward.Pitch,LookAt.Pitch))*Track,
                FaceWeight>0.f && Audio ? Audio->Articulation(R.Agent) : FArticulation{});
        }
        const FVector Old=R.Mesh->GetComponentLocation(), Next=FMath::Lerp(Old,Goal,1.-FMath::Exp(-20.*Dt));
        const FVector FootOffset(0,0,R.FootOffset);
        const bool bHeld=(bPedestrian && ReachesPedestrian(Old-FootOffset,Next-FootOffset,PlayerFeet)) ||
            Residents.ContainsByPredicate([&](const FResident& Other)
            {
                return Other.Agent!=INDEX_NONE && &Other!=&R && Other.Mesh->IsVisible() &&
                    FVector::DistSquared(Old,Other.Mesh->GetComponentLocation())<FMath::Square(200.) &&
                    ReachesPedestrian(Old-FootOffset,Next-FootOffset,Other.Mesh->GetComponentLocation()-FVector(0,0,Other.FootOffset));
            });
        // The clip advances in metres. Include lateral travel and braking, but
        // never turn a ground-height correction into an extra stride.
        const double TravelSpeed=Dt>0. && !bHeld ? FVector::Dist2D(Old,Next)/(100.*Dt) : 0.;
        AnimateResident(R,Agent,FMath::Min(TravelSpeed,Agent.Speed*1.4));
        const int32 Detail=FVector::DistSquared(Focus,Old)<FMath::Square(3200.) ? 1 : 0;
        if (R.Mesh->GetForcedLOD()!=Detail) R.Mesh->SetForcedLOD(Detail);
        const FRotator Current=R.Mesh->GetComponentRotation();
        const double Angle=FMath::FindDeltaAngleDegrees(Current.Yaw,Turn.Yaw);
        const double MaxTurn=Dt*(Agent.Pace>.21 ? 198. : 257.);
        const double Arc=FMath::Clamp(Angle*(1.-FMath::Exp(-9.8*Dt)),-MaxTurn,MaxTurn);
        R.Mesh->SetWorldLocationAndRotation(bHeld ? Old : Next,FRotator(0.,Current.Yaw+Arc,0.));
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
        // Car cruise speeds are in m/s, independent of the player's sprint.
        constexpr double StraightCruiseMps=45.5625;
        const double Cruise=FMath::Lerp(7.5,StraightCruiseMps,Straight);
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
    CarSpeed=FMath::FInterpConstantTo(CarSpeed,Gas>=0 ? Gas*CarMaxSpeed : Gas*2.8,Step,Gas==0 ? 3.3 : Gas>0 && Tuned(DrivenModel) ? 5.75 : 5.0);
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
    if (Eye.Z<-.5) return Sound;
    Sound.Enclosure=UnderRoof(WorldCm) ? 1.f : 0.f;
    const float Outdoor=1.f-.76f*Sound.Enclosure;
    Sound.Rain=Weather.IsValid() ? Weather->Rainfall()*(.27f+.73f*Outdoor) : 0.f;
    return Sound;
}

void ASailingMegaIsland::AdvanceTradeBoat(const ASailingYachtPawn& Yacht,int32 Slot,double Cycle,bool bOnRoute)
{
    auto& TradeBoat=TradeBoats[Slot];
    const FVector2D Yard=Sailing::Islands::FirstStop(EMeridianService::Yard).Pier();
    const bool bVisible=bOnRoute && FVector2D::DistSquared(LastWorldFocus,Yard)<FMath::Square(480.) && (Cycle<.22 || Cycle>.78);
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
    const FVector2D Start=Yard+FVector2D(-16.-Slot*9.,4.3);
    const FVector2D Lane[]={Start,Start+FVector2D(-51.,2.),Yard+FVector2D(-95.,-39.),Yard+FVector2D(-128.,-140.)};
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

bool ASailingMegaIsland::InsideGlassLift(const USailingExplorer& Explorer) const
{
    const auto* Cabin=GlassLift.Cabin.Get();
    if (!Cabin || Explorer.Mode()!=ESkipperMode::Shore) return false;
    const FVector Feet=Explorer.ShoreFooting()-Cabin->GetComponentLocation();
    return FMath::Abs(Feet.X)<FGlassLift::HalfLength*100. && FMath::Abs(Feet.Y)<FGlassLift::HalfWidth*100. &&
        Feet.Z>=-5. && Feet.Z<=110.;
}

bool ASailingMegaIsland::GlassLiftThresholdOccupied(const USailingExplorer& Explorer) const
{
    if (Explorer.Mode()!=ESkipperMode::Shore) return false;
    const FVector Feet=Explorer.ShoreFooting()-At(GlassLift.Stops[GlassLift.Stop]);
    constexpr double SensorMargin=32.;
    return Feet.X>FGlassLift::LandingDoorX*100.-SensorMargin && Feet.X<FGlassLift::CabinDoorX*100.+SensorMargin &&
        FMath::Abs(Feet.Y)<100. && Feet.Z> -1.25*100. && Feet.Z<FGlassLift::DoorHeight*100.;
}

void ASailingMegaIsland::PositionGlassLiftDoors()
{
    auto& Lift=GlassLift;
    const auto Position=[](const FGlassLift::FDoors& Doors,double CentreY,double Open)
    {
        const double Offset=(FGlassLift::ClosedLeafY+FGlassLift::Slide*Open)*100.;
        for (int32 Leaf=0; Leaf<2; ++Leaf)
            if (auto* Door=Doors[Leaf].Get())
            {
                FVector Location=Door->GetRelativeLocation();
                Location.Y=CentreY+(Leaf==0 ? -Offset : Offset);
                Door->SetRelativeLocation(Location);
            }
    };
    Position(Lift.CabinDoors,0.,Lift.DoorOpen);
    for (int32 Stop=0; Stop<2; ++Stop)
        Position(Lift.LandingDoors[Stop],Lift.Stops[Stop].Y*100.,Stop==Lift.Stop ? Lift.DoorOpen : 0.);
}

void ASailingMegaIsland::AdvanceGlassLift(USailingExplorer& Explorer,float DeltaSeconds)
{
    auto& Lift=GlassLift;
    auto* Cabin=Lift.Cabin.Get();
    if (!Cabin) return;
    using EPhase=FGlassLift::EPhase;
    const double Dt=FMath::Clamp(double(DeltaSeconds),0.,.10);
    if (Lift.Phase==EPhase::Open)
    {
        if (Lift.PendingCall==Lift.Stop) Lift.PendingCall=INDEX_NONE;
        if (Lift.PendingCall!=INDEX_NONE && !InsideGlassLift(Explorer) && !GlassLiftThresholdOccupied(Explorer))
        {
            Lift.Destination=Lift.PendingCall;
            Lift.PendingCall=INDEX_NONE;
            Lift.bPassengerTrip=false;
            Lift.Phase=EPhase::Closing;
        }
    }
    else if (Lift.Phase==EPhase::Opening || Lift.Phase==EPhase::Closing)
    {
        if (Lift.Phase==EPhase::Closing &&
            (GlassLiftThresholdOccupied(Explorer) || InsideGlassLift(Explorer)!=Lift.bPassengerTrip))
        {
            // Reopen without departing. An empty call can resume after the doorway clears.
            if (!Lift.bPassengerTrip && Lift.PendingCall==INDEX_NONE) Lift.PendingCall=Lift.Destination;
            Lift.Phase=EPhase::Opening;
        }
        const bool bOpening=Lift.Phase==EPhase::Opening;
        Lift.DoorOpen=FMath::Clamp(Lift.DoorOpen+(bOpening ? Dt : -Dt)/.95,0.,1.);
        PositionGlassLiftDoors();
        if (bOpening && Lift.DoorOpen>=1.) Lift.Phase=EPhase::Open;
        if (!bOpening && Lift.DoorOpen<=0.)
        {
            Lift.Speed=0.;
            Lift.Phase=EPhase::Travelling;
        }
    }
    else
    {
        constexpr double Acceleration=175., CruiseSpeed=450.; // Centimetres per second squared and per second.
        const FTransform Before=Cabin->GetComponentTransform();
        const bool bCarry=InsideGlassLift(Explorer);
        FVector Position=Cabin->GetRelativeLocation();
        const double Remaining=Lift.Stops[Lift.Destination].Z*100.-Position.Z;
        const double Distance=FMath::Abs(Remaining);
        const double TargetSpeed=FMath::Min(CruiseSpeed,FMath::Sqrt(2.*Acceleration*Distance));
        const double NextSpeed=FMath::FInterpConstantTo(Lift.Speed,TargetSpeed,Dt,Acceleration);
        const double Step=FMath::Min(Distance,(Lift.Speed+NextSpeed)*.5*Dt);
        Lift.Speed=NextSpeed;
        Position.Z+=FMath::Sign(Remaining)*Step;
        Cabin->SetRelativeLocation(Position);
        if (bCarry) Explorer.CarryOnStreet(Before,Cabin->GetComponentTransform());
        if (Step>=Distance)
        {
            Lift.Stop=Lift.Destination;
            Lift.Phase=EPhase::Opening;
        }
    }
}

void ASailingMegaIsland::Advance(ASailingYachtPawn& Yacht, float Dt)
{
    AdvanceGlassLift(Yacht.Explorer(),Dt);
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
        // A warm ceiling fixture. Fade the expensive shadowed source as the room
        // recedes, avoiding a visible switch when approaching from the water.
        const float InteriorCd=136.f+74.f*StreetLight;
        const FVector Eye=Yacht.CoastalViewLocation();
        for (const auto& Lamp : RoomLights)
        {
            const float RangeCm=FVector::Distance(Lamp->GetComponentLocation(),Eye);
            const float Cd=Lamp->IsA<USpotLightComponent>() ? 54.f*StreetLight : InteriorCd;
            Lamp->SetIntensity(Cd*(1.f-FMath::SmoothStep(3200.f,4500.f,RangeCm)));
        }
        for (int32 I=0; I<CrossingSignals.Num(); ++I)
            if (CrossingSignals[I]) CrossingSignals[I]->SetVisibility(PedestrianGreen(I/4,CityTime)==(I%2==1));
    }
    if (bLifeBuilt) AdvanceLife(Yacht,Dt);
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
