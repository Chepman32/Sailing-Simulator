#include "SailingMegaIsland.h"
#include "SailingMeridianAudio.h"

#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "ProceduralMeshComponent.h"
#include "SailingExplorer.h"
#include "SailingLocalization.h"
#include "SailingPlayerController.h"
#include "SailingPortState.h"
#include "SailingTrial.h"
#include "SailingWallet.h"

using namespace Sailing::Meridian;

namespace
{
int32 ClosestBerth(const ASailingYachtPawn& Yacht)
{
    const FVector2D P=LocalXY(Yacht.GetActorLocation());
    if (P.Y<QuayV-21. || P.Y>QuayV+1. || P.X<BerthU[0]-14. || P.X>BerthU[UE_ARRAY_COUNT(BerthU)-1]+14.) return INDEX_NONE;
    int32 Berth=0;
    for (int32 I=1; I<UE_ARRAY_COUNT(BerthU); ++I)
        if (FMath::Abs(P.X-BerthU[I])<FMath::Abs(P.X-BerthU[Berth])) Berth=I;
    return Berth;
}

bool BerthReady(const ASailingYachtPawn& Yacht, int32 Berth)
{
    const FVector Bottom=Yacht.GetActorLocation();
    if (!CanMoor(FVector2D(Bottom)*.01,FVector2D(Yacht.GetActorForwardVector().GetSafeNormal2D()),
        FVector2D(Yacht.GetVelocity())*.01,Berth)) return false;
    const FVector2D Position=BerthCenter(Berth);
    if (SampleCoast(Position).GroundM>-3.) return false;
    FCollisionQueryParams Query(SCENE_QUERY_STAT(MeridianBerth),true,&Yacht);
    const FCollisionShape Hull=FCollisionShape::MakeBox(FVector(580.,270.,86.));
    return !Yacht.GetWorld()->OverlapBlockingTestByChannel(FVector(Position*100.,Bottom.Z),
        FQuat::Identity,ECC_PhysicsBody,Hull,Query);
}

bool GangwayEndpoints(const ASailingYachtPawn& Yacht, FVector& Deck, FVector& Pier)
{
    const auto& Lines=Yacht.ReadHelm().Mooring;
    if (!Lines.Active() || Lines.Strength<.8 || Lines.bReleasing) return false;
    Deck=FVector(-428.,Lines.Bow.X>0. ? -241. : 241.,118.);
    Deck.Z=Yacht.DeckFloor(Deck,136.);
    const FVector WorldDeck=Yacht.GetActorTransform().TransformPosition(Deck);
    const double X=FMath::Clamp(LocalXY(WorldDeck).X,BerthU[Lines.Berth]-8.7,BerthU[Lines.Berth]+8.7);
    const double Heave=Yacht.SurfaceHeightM(OriginM+FVector2D(BerthU[Lines.Berth],QuayV-FloatSetbackM));
    Pier=At({X,QuayV-PontoonBerthEdgeSetbackM-.27},PontoonDeckM+Heave);
    const auto& Explorer=Yacht.Explorer();
    if (Explorer.Mode()!=ESkipperMode::Deck && Explorer.Mode()!=ESkipperMode::Shore) return false;
    const FVector Feet=Explorer.Mode()==ESkipperMode::Deck ? Yacht.GetActorTransform().TransformPosition(Explorer.ShoreFooting()) : Explorer.ShoreFooting();
    return FVector::DistSquared(Feet,Explorer.Mode()==ESkipperMode::Deck ? WorldDeck : Pier)<FMath::Square(140.);
}

TOptional<FVector> WalkingTarget(const ASailingYachtPawn& Yacht, FVector Point)
{
    FCollisionQueryParams Query(SCENE_QUERY_STAT(MeridianWalkTarget),true,&Yacht);
    FHitResult Floor;
    const FVector Above(0,0,40.);
    if (!Yacht.GetWorld()->LineTraceSingleByChannel(Floor,Point+Above,Point-Above,ECC_Visibility,Query) ||
        Floor.ImpactNormal.Z<.72) return {};
    if (Yacht.GetWorld()->OverlapBlockingTestByChannel(Floor.ImpactPoint+FVector(0,0,95.),FQuat::Identity,
        ECC_Pawn,FCollisionShape::MakeCapsule(28.,84.),Query)) return {};
    return Floor.ImpactPoint;
}
}

FString ASailingMegaIsland::HelmPrompt(const ASailingYachtPawn& Yacht) const
{
    const auto& State=Yacht.ReadHelm().Mooring;
    if (State.Active())
    {
        if (State.bReleasing) return TEXT("Casting off…");
        if (State.Strength<.98) return TEXT("Securing the lines…");
        return TEXT("E   Cast off     T   Step onto deck");
    }
    const FVector2D Here=FVector2D(Yacht.GetActorLocation())*.01;
    if (const auto Target=ContractLocation(); Target && FVector2D::DistSquared(*Target,Here)<FMath::Square(30.))
        return TEXT("E   Log the delivery");
    if (const auto Target=EventLocation(); Target && Economy->State.EventIndex%3==0 && FVector2D::DistSquared(*Target,Here)<FMath::Square(20.))
        return TEXT("E   Recover floating cargo");
    const int32 Berth=ClosestBerth(Yacht);
    if (Berth==INDEX_NONE)
    {
        for (const auto& Ladder : PierLadders)
            if (FVector::DistSquared2D(Ladder->GetComponentLocation(),Yacht.GetActorLocation())<FMath::Square(2450.))
                return TEXT("T   Enter the water   ·   E at a pier ladder");
        return {};
    }
    if (BerthReady(Yacht,Berth)) return Sailing::Localization::Format(TEXT("E   Moor at {0}"),{FString::Printf(TEXT("M%02d"),Berth+1)});
    return TEXT("Moor parallel below 1.3 kn   ·   T to swim to a pier ladder");
}

bool ASailingMegaIsland::HelmAction(ASailingYachtPawn& Yacht, USailingWallet& Wallet, FString& Notice)
{
    const auto& State=Yacht.ReadHelm().Mooring;
    if (State.Active())
    {
        if (!State.bReleasing && State.Strength>=.98) { Yacht.ReleaseMooring();Audio->Event(TEXT("Veh_CastOff"),Yacht.GetActorLocation(),.4f); }
        return true;
    }
    const int32 Berth=ClosestBerth(Yacht);
    if (Berth!=INDEX_NONE)
    {
        if (BerthReady(Yacht,Berth))
        {
            Yacht.SecureMooring(Berth);
            Audio->Event(TEXT("Veh_MoorLine"),Yacht.GetActorLocation(),.45f);
            Notice=TEXT("Lines secured. T steps onto the deck.");
        }
        else Notice=TEXT("Ease alongside the marked berth at walking speed");
        return true;
    }
    const FVector2D P=FVector2D(Yacht.GetActorLocation())*.01;
    if (const auto Target=ContractLocation(); Target && FVector2D::DistSquared(*Target,P)<FMath::Square(30.))
    { Notice=ServiceAction(EMeridianService::Port,4,Yacht,Wallet); return true; }
    if (const auto Target=EventLocation(); Target && Economy->State.EventIndex%3==0 && FVector2D::DistSquared(*Target,P)<FMath::Square(20.))
    { Notice=ServiceAction(EMeridianService::Lounge,9,Yacht,Wallet); return true; }
    return false;
}

TOptional<int32> ASailingMegaIsland::NearbyPoint(const USailingExplorer& Explorer) const
{
    if (Explorer.Mode()!=ESkipperMode::Shore) return {};
    const FVector Eye=Explorer.GetComponentLocation();
    if (LocalXY(Eye).SizeSquared()>FMath::Square(830.)) return {};
    double Best=FMath::Square(220.);
    int32 Choice=INDEX_NONE;
    const FVector Forward=Explorer.GetForwardVector();
    FCollisionQueryParams Query(SCENE_QUERY_STAT(MeridianInteraction),true,Explorer.GetOwner());
    for (int32 I=0; I<Points.Num(); ++I)
    {
        const auto& Point=Points[I];
        FVector Target=Point.Location;
        // Aim at the usable face of a door, including near the sides of the opening.
        if (Point.Kind==EUse::Door)
        {
            Target.X=FMath::Clamp(Eye.X,Target.X-88.,Target.X+88.);
            Target.Z=FMath::Clamp(Eye.Z,Target.Z-110.,Target.Z+110.);
        }
        const FVector To=Target-Eye;
        const double D=To.SizeSquared();
        if (D>=Best || FVector::DotProduct(Forward,To.GetSafeNormal())<.55) continue;
        FHitResult Block;
        if (GetWorld()->LineTraceSingleByChannel(Block,Eye,Target,ECC_Visibility,Query) &&
            (Point.Kind!=EUse::Door || Block.GetComponent()!=Doors[Point.Door].Mesh.Get())) continue;
        Choice=I;
        Best=D;
    }
    return Choice==INDEX_NONE ? TOptional<int32>{} : TOptional<int32>{Choice};
}

int32 ASailingMegaIsland::NearbyResident(const USailingExplorer& Explorer) const
{
    if (Explorer.Mode()!=ESkipperMode::Shore) return INDEX_NONE;
    int32 Nearest=INDEX_NONE;
    double Best=FMath::Square(180.);
    const FVector Eye=Explorer.GetComponentLocation();
    for (const auto& R : Residents)
    {
        if (R.Agent==INDEX_NONE) continue;
        const FVector To=R.Mesh->GetComponentLocation()+FVector(0,0,115.)-Eye;
        if (To.SizeSquared()>=Best || FVector::DotProduct(To.GetSafeNormal(),Explorer.GetForwardVector())<.68) continue;
        if (GetWorld()->LineTraceTestByChannel(Eye,Eye+To,ECC_Visibility,FCollisionQueryParams(SCENE_QUERY_STAT(MeridianResident),true,Explorer.GetOwner()))) continue;
        Nearest=R.Agent;
        Best=To.SizeSquared();
    }
    return Nearest;
}

FString ASailingMegaIsland::ExplorerPrompt(const ASailingYachtPawn& Yacht) const
{
    if (NearbyPierLadder(Yacht.Explorer())) return TEXT("E   Climb the pier ladder");
    if (NearFlightDeck(Yacht.Explorer())) return TEXT("E   Launch survey drone");
    if (Surveying()) return CanSurveyHere() ? TEXT("E   Record survey") : TEXT("E   Recall survey craft");
    if (const auto Prompt=CranePrompt(Yacht); !Prompt.IsEmpty()) return Prompt;
    if (NearLandedCar(Yacht.Explorer())) return TEXT("E   Drive the 4×4");
    if (bDriving) return FMath::Abs(CarSpeed)<.9 ? TEXT("E   Leave car") : TEXT("Slow down to leave the car");
    const auto& Explorer=Yacht.Explorer();
    FVector Deck, Pier;
    if (GangwayEndpoints(Yacht,Deck,Pier)) return Explorer.Mode()==ESkipperMode::Deck ? TEXT("E   Step ashore") : TEXT("E   Step aboard");
    if (const auto Station=DeckSurveyStation(Explorer); Station.IsSet())
        return *Station ? TEXT("E   Deploy submersible") : TEXT("E   Launch survey drone");
    if (Explorer.Mode()==ESkipperMode::Swim)
        for (int32 I=0; I<UE_ARRAY_COUNT(Outposts); ++I)
            if (const auto Site=SurveyLocation(I); Site && FVector::DistSquared(Yacht.WorldFocus(),*Site)<FMath::Square(190.))
                return TEXT("E   Recover survey cache");
    if (const auto I=NearbyPoint(Explorer))
    {
        const auto& Point=Points[*I];
        switch (Point.Kind)
        {
        case EUse::Door: return Doors[Point.Door].bOpening ? TEXT("E   Close door") : TEXT("E   Open door");
        case EUse::Service: return Sailing::Localization::Format(TEXT("E   {0}"),{Sailing::Localization::String(ServiceName(Point.Service))});
        case EUse::Lift: return TEXT("E   Take the lift");
        }
    }
    return NearbyResident(Explorer)!=INDEX_NONE ? TEXT("E   Talk") : FString();
}

bool ASailingMegaIsland::ExplorerAction(ASailingYachtPawn& Yacht, USailingWallet& Wallet, FString& Notice)
{
    auto& Explorer=Yacht.Explorer();
    if (Explorer.Mode()==ESkipperMode::PierLadder) return true;
    if (auto* Ladder=NearbyPierLadder(Explorer))
    {
        if (!Explorer.StartPierClimb(Yacht,*Ladder)) Notice=TEXT("The landing is obstructed");
        return true;
    }
    if (NearFlightDeck(Explorer))
    {
        Notice=LaunchSurvey(Yacht,false);
        return true;
    }
    if (Surveying())
    {
        if (CanSurveyHere()) Notice=ServiceAction(EMeridianService::Tower,9,Yacht,Wallet);
        else RecallSurvey(Yacht);
        return true;
    }
    if (UseCrane(Yacht,Wallet,Notice)) return true;
    if (NearLandedCar(Explorer))
    {
        PlayerCar=OffroadCar;
        CarPosition=Economy->State.CarLandingCm;
        CarYaw=Economy->State.LandedYaw;
        PlayerCarSize={4.58,1.99,2.01};
        CarMaxSpeed=13.*.7; CarSlope=.55;
        CarSpeed=0; RoadCheckpoint=INDEX_NONE; bDriving=true;
        Explorer.DriveView(CarPosition,CarYaw);
        return true;
    }
    if (bDriving)
    {
        if (FMath::Abs(CarSpeed)>=.9) return true;
        const FVector Side=FRotator(0,CarYaw+90.,0).Vector()*220.;
        for (const FVector Other : {Side,-Side})
            if (const auto Target=WalkingTarget(Yacht,CarPosition+Other))
            { Explorer.Arrive(Yacht,*Target,true); StopDriving(); return true; }
        Notice=TEXT("No room to leave the car here");
        return true;
    }
    if (Explorer.Mode()==ESkipperMode::Gangway) return true;
    FVector Deck, Pier;
    if (GangwayEndpoints(Yacht,Deck,Pier))
    {
        if (!Explorer.StartGangway(Yacht,Deck,Pier,Explorer.Mode()==ESkipperMode::Deck)) Notice=TEXT("Wait for the gangway to settle");
        return true;
    }
    if (const auto Station=DeckSurveyStation(Explorer); Station.IsSet())
    { Notice=LaunchSurvey(Yacht,*Station); return true; }
    if (Explorer.Mode()==ESkipperMode::Swim)
        for (int32 I=0; I<UE_ARRAY_COUNT(Outposts); ++I)
            if (const auto Site=SurveyLocation(I); Site && FVector::DistSquared(Yacht.WorldFocus(),*Site)<FMath::Square(190.))
            { Notice=ServiceAction(EMeridianService::Yard,10+I,Yacht,Wallet); return true; }
    if (const auto I=NearbyPoint(Explorer))
    {
        const auto& Point=Points[*I];
        switch (Point.Kind)
        {
        case EUse::Door: Doors[Point.Door].bOpening=!Doors[Point.Door].bOpening; return true;
        case EUse::Lift:
            if (const auto Target=WalkingTarget(Yacht,Point.Destination))
            {
                Explorer.Arrive(Yacht,*Target,true);
                Audio->Event(TEXT("Int_LiftChime"),*Target+FVector(0,0,180),.42f);
            }
            else Notice=TEXT("The landing is obstructed");
            return true;
        case EUse::Service:
            LoadEconomy(Wallet);
            for (auto& Clerk : Walkers)
                if (Clerk.Path==INDEX_NONE && (Clerk.Job==EPerformance::Counter || Clerk.Job==EPerformance::Workshop) &&
                    FVector::DistSquared2D(At(Clerk.Position),Yacht.WorldFocus())<FMath::Square(900.))
                {
                    Clerk.GreetingUntil=CityTime+2.45;
                    Clerk.TalkUntil=CityTime+5.;
                    Audio->Event(TEXT("NPC_Greet"),At(Clerk.Position)+FVector(0,0,148),.37f);
                    break;
                }
            if (auto* Controller=Cast<ASailingPlayerController>(Yacht.GetController())) Controller->OpenMeridian(Point.Service);
            return true;
        }
    }
    if (const int32 I=NearbyResident(Explorer); I!=INDEX_NONE)
    {
        if (Walkers[I].TalkUntil<=CityTime) Walkers[I].GreetingUntil=CityTime+2.45;
        Audio->Event(Walkers[I].TalkUntil>CityTime ? TEXT("NPC_Acknowledge") : TEXT("NPC_Greet"),At(Walkers[I].Position)+FVector(0,0,152.),.43f);
        Walkers[I].TalkUntil=CityTime+4.;
        const TCHAR* Sayings[]={TEXT("The harbour office has work for visiting crews."),TEXT("The park trail climbs behind the boulevard."),
            TEXT("The Sails Hotel roof looks right over the bay."),TEXT("The boatyard can fit a sonar for the outer cays.")};
        Notice=Sayings[I%UE_ARRAY_COUNT(Sayings)];
        return true;
    }
    return false;
}

bool ASailingMegaIsland::AtService(FVector Position) const
{
    for (const auto& Point : Points)
        if (Point.Kind==EUse::Service && (Point.Service==EMeridianService::Port || Point.Service==EMeridianService::Yard) &&
            FVector::DistSquared(Point.Location,Position)<FMath::Square(190.)) return true;
    return false;
}
