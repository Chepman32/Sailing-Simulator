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
    const FVector2D Here = FVector2D(Yacht.GetActorLocation()) * .01;
    const auto Cays = Sailing::Islands::Cays();
    int32 Closest = INDEX_NONE;
    double Best = FMath::Square(MooringReachM);
    for (int32 I = 0; I < Cays.Num(); ++I)
    {
        if (!Cays[I].HasPier()) continue;
        const double Distance = FVector2D::DistSquared(Here, BerthCenter(I));
        if (Distance < Best)
        {
            Closest = I;
            Best = Distance;
        }
    }
    return Closest;
}

bool GangwayEndpoints(const ASailingYachtPawn& Yacht, FVector& Deck, FVector& Pier)
{
    const auto& Lines=Yacht.ReadHelm().Mooring;
    if (Yacht.MooringInProgress() || !Lines.Active() || Lines.Strength<.8 || Lines.bReleasing) return false;
    Deck=FVector(-428.,Lines.Bow.X>0. ? 241. : -241.,118.);
    Deck.Z=Yacht.DeckFloor(Deck,136.);
    const FVector WorldDeck=Yacht.GetActorTransform().TransformPosition(Deck);
    const FVector2D Head=Sailing::Islands::Cays()[Lines.Berth].Pier();
    const double X=FMath::Clamp(LocalXY(WorldDeck).X,Head.X-9.,Head.X+9.);
    Pier=At({X,Head.Y-Sailing::Islands::PierHalfWidth+.23},VisitorDeckM);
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
    if (Yacht.MooringInProgress()) return TEXT("Securing the lines…");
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
    const int32 Berth = ClosestBerth(Yacht);
    if (Berth != INDEX_NONE && Yacht.CanOfferMooring(Berth))
    {
        namespace Loc = Sailing::Localization;
        FString Moor = Loc::Format(TEXT("E   Moor at {0}"), {Loc::String(Sailing::Islands::Cays()[Berth].Name)});
        Moor.RemoveFromStart(TEXT("E   "));
        return Loc::String(TEXT("E   Step ashore")) + TEXT(" · ") + Moor;
    }
    for (const auto& Ladder : PierLadders)
        if (FVector::DistSquared2D(Ladder->GetComponentLocation(), Yacht.GetActorLocation()) < FMath::Square(2450.))
            return TEXT("T   Enter the water   ·   E at a pier ladder");
    return {};
}

bool ASailingMegaIsland::HelmAction(ASailingYachtPawn& Yacht, USailingWallet& Wallet, FString& Notice)
{
    if (Yacht.MooringInProgress()) return true;
    const auto& State = Yacht.ReadHelm().Mooring;
    if (State.Active())
    {
        if (!State.bReleasing && State.Strength >= .98)
        {
            Yacht.ReleaseMooring();
            Audio->Event(TEXT("Veh_CastOff"), Yacht.GetActorLocation(), .4f);
        }
        return true;
    }
    const FVector2D P = FVector2D(Yacht.GetActorLocation()) * .01;
    if (const auto Target = ContractLocation(); Target && FVector2D::DistSquared(*Target, P) < FMath::Square(30.))
    {
        Notice = ServiceAction(EMeridianService::Port, 4, Yacht, Wallet);
        return true;
    }
    if (const auto Target = EventLocation(); Target && Economy->State.EventIndex % 3 == 0 &&
        FVector2D::DistSquared(*Target, P) < FMath::Square(20.))
    {
        Notice = ServiceAction(EMeridianService::Lounge, 9, Yacht, Wallet);
        return true;
    }
    const int32 Berth = ClosestBerth(Yacht);
    if (Berth == INDEX_NONE) return false;
    if (!Yacht.BeginMooring(Berth)) Notice = TEXT("No safe arrival nearby");
    return true;
}

TOptional<int32> ASailingMegaIsland::NearbyPoint(const USailingExplorer& Explorer) const
{
    if (Explorer.Mode()!=ESkipperMode::Shore) return {};
    const FVector Eye=Explorer.GetComponentLocation();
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
            const auto& Door=Doors[Point.Door];
            if (Door.HingeYaw.IsSet())
            {
                const FVector Across=GetActorTransform().TransformVectorNoScale(FRotator(0.,*Door.HingeYaw,0.).Vector());
                Target+=Across*FMath::Clamp(FVector::DotProduct(Eye-Target,Across),-39.,39.);
            }
            else Target.X=FMath::Clamp(Eye.X,Target.X-88.,Target.X+88.);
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

TOptional<ASailingMegaIsland::EGlassLiftPanel> ASailingMegaIsland::AimedGlassLiftPanel(const USailingExplorer& Explorer) const
{
    const auto* Cabin=GlassLift.Cabin.Get();
    if (!Cabin || Explorer.Mode()!=ESkipperMode::Shore) return {};
    const FVector Eye=Explorer.GetComponentLocation();
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(GlassLiftPanel),true,Explorer.GetOwner());
    const auto AimsAt=[&](FVector Point)
    {
        const FVector To=Point-Eye;
        return To.SizeSquared()<FMath::Square(220.) && FVector::DotProduct(Explorer.GetForwardVector(),To.GetSafeNormal())>.55 &&
            !GetWorld()->LineTraceTestByChannel(Eye,Point,ECC_Visibility,Query);
    };
    if (InsideGlassLift(Explorer))
        return AimsAt(Cabin->GetComponentTransform().TransformPositionNoScale(GlassLift.CabinButton))
            ? TOptional<EGlassLiftPanel>(EGlassLiftPanel::Cabin) : TOptional<EGlassLiftPanel>{};
    for (int32 Stop=0; Stop<2; ++Stop)
        if (AimsAt(GlassLift.CallButtons[Stop])) return EGlassLiftPanel(Stop);
    return {};
}

FString ASailingMegaIsland::GlassLiftPrompt(EGlassLiftPanel Panel) const
{
    using EPhase=FGlassLift::EPhase;
    const auto& Lift=GlassLift;
    if (Panel==EGlassLiftPanel::Cabin)
    {
        if (Lift.Phase!=EPhase::Open) return TEXT("Lift in service");
        return Lift.Stop==0 ? TEXT("E   Lift to roof") : TEXT("E   Lift to plinth");
    }
    const int32 Stop=int32(Panel);
    if (Stop==Lift.Stop && Lift.Phase==EPhase::Open) return TEXT("Lift here · Step inside");
    if (Stop==Lift.PendingCall || (Stop==Lift.Destination && Lift.Phase!=EPhase::Open))
        return TEXT("Lift called");
    return TEXT("E   Call service lift");
}

void ASailingMegaIsland::UseGlassLift(EGlassLiftPanel Panel,const USailingExplorer& Explorer,FString& Notice)
{
    using EPhase=FGlassLift::EPhase;
    auto& Lift=GlassLift;
    if (Panel==EGlassLiftPanel::Cabin)
    {
        if (Lift.Phase!=EPhase::Open) return;
        const auto* Floor=Lift.Floor.Get();
        if (!Floor || !Explorer.StandingOn(*Floor) || GlassLiftThresholdOccupied(Explorer))
        {
            Notice=TEXT("Step fully inside the lift");
            return;
        }
        Lift.Destination=1-Lift.Stop;
        if (Lift.PendingCall==Lift.Destination) Lift.PendingCall=INDEX_NONE;
        Lift.bPassengerTrip=true;
        Lift.Phase=EPhase::Closing;
        return;
    }
    const int32 Stop=int32(Panel);
    if (Stop==Lift.Stop && Lift.Phase!=EPhase::Travelling)
    {
        if (Lift.Phase==EPhase::Closing)
        {
            if (!Lift.bPassengerTrip && Lift.PendingCall==INDEX_NONE) Lift.PendingCall=Lift.Destination;
            Lift.Phase=EPhase::Opening;
        }
        return;
    }
    if (Stop!=Lift.Destination || Lift.Phase==EPhase::Open) Lift.PendingCall=Stop;
    Notice=TEXT("Lift called");
}

FString ASailingMegaIsland::ExplorerPrompt(const ASailingYachtPawn& Yacht) const
{
    if (NearbyPierLadder(Yacht.Explorer())) return TEXT("E   Climb the pier ladder");
    if (const auto Panel=AimedGlassLiftPanel(Yacht.Explorer())) return GlassLiftPrompt(*Panel);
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
    if (NearbyResident(Explorer)!=INDEX_NONE) return TEXT("E   Talk");
    if (Explorer.Mode()==ESkipperMode::Shore &&
        FVector::DistSquared(Explorer.ShoreFooting(), Yacht.MooringLanding()) < FMath::Square(800.))
    {
        if (Yacht.MooringInterrupted())
        {
            if (Yacht.MooringInProgress()) return TEXT("No safe arrival nearby");
            FString Helm = Sailing::Localization::String(TEXT("E   Take the helm"));
            Helm.RemoveFromStart(TEXT("E   "));
            return TEXT("T   ") + Helm;
        }
        if (Yacht.MooringInProgress()) return TEXT("Securing the lines…");
    }
    return {};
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
    if (const auto Panel=AimedGlassLiftPanel(Explorer))
    {
        UseGlassLift(*Panel,Explorer,Notice);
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
        case EUse::Door:
        {
            auto& Door=Doors[Point.Door];
            if (auto* Leaf=Door.Mesh.Get(); Leaf && Door.HingeYaw.IsSet())
            {
                // Wait until the skipper is clear of the hinge sweep before moving a solid leaf.
                if (FVector::DistSquared2D(Explorer.ShoreFooting(),Leaf->GetComponentLocation())<FMath::Square(112.))
                {
                    Notice=TEXT("Step back from the door");
                    return true;
                }
                Door.bOpening=!Door.bOpening;
                Door.bSoundOpening=Door.bOpening;
                Door.Open=Door.bOpening ? 1.f : 0.f;
                Leaf->SetRelativeRotation(FRotator(0.,*Door.HingeYaw+(Door.bOpening ? 90. : 0.),0.));
                Audio->Event(Door.bOpening ? TEXT("Door_Wood_Open") : TEXT("Door_Wood_Close"),Leaf->GetComponentLocation(),.36f);
                return true;
            }
            Door.bOpening=!Door.bOpening;
            return true;
        }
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
        const TCHAR* Sayings[]={TEXT("The harbour office has work for visiting crews."),TEXT("Look for a wooden landing to trade ashore."),
            TEXT("You can see Signal Cay by its tall spire."),TEXT("The boatyard can fit a sonar for the outer cays.")};
        Notice=Sayings[I%UE_ARRAY_COUNT(Sayings)];
        return true;
    }
    return false;
}

bool ASailingMegaIsland::AtService(FVector Position) const
{
    for (const auto& Point : Points)
        if (Point.Kind==EUse::Service && (Point.Service==EMeridianService::Port || Point.Service==EMeridianService::Yard || Point.Service==EMeridianService::Market) &&
            FVector::DistSquared(Point.Location,Position)<FMath::Square(280.)) return true;
    return false;
}
