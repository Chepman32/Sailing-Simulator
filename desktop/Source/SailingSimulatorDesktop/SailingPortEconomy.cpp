#include "SailingMegaIsland.h"
#include "SailingCollection.h"
#include "SailingBodyCollision.h"
#include "SailingMeridianAudio.h"

#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/GameInstance.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "SailingExplorer.h"
#include "SailingJetSki.h"
#include "SailingLocalization.h"
#include "SailingPlayerController.h"
#include "SailingPortState.h"
#include "SailingVoyageState.h"
#include "SailingPortBalance.h"
#include "SailingPortMissions.h"
#include "SailingSand.h"
#include "SailingHandset.h"
#include "SailingSeabed.h"
#include "SailingCastaway.h"
#include "Engine/StaticMeshActor.h"
#include "EngineUtils.h"
#include "SailingTrial.h"
#include "SailingWallet.h"
#include "SailingWeather.h"

using namespace Sailing::Meridian;
using namespace Sailing::Balance;
namespace Loc=Sailing::Localization;

namespace
{
constexpr int32 RouteCount=UE_ARRAY_COUNT(Outposts);
constexpr int32 RouteMask=(1<<RouteCount)-1;
static_assert(RouteCount==UE_ARRAY_COUNT(DeliveryRewards) && RouteCount==UE_ARRAY_COUNT(DeliveryParSeconds) &&
    RouteCount==UE_ARRAY_COUNT(CacheRewards) && RouteCount==UE_ARRAY_COUNT(RouteIncome) &&
    RouteCount==UE_ARRAY_COUNT(LicencePrices) && RouteCount==UE_ARRAY_COUNT(CrewPrices)+1);
constexpr const TCHAR* CargoNames[]={TEXT("Medical supplies"),TEXT("Reef instruments"),TEXT("Survey samples"),TEXT("Machine parts")};
constexpr const TCHAR* Finds[]={TEXT("Hull blueprint"),TEXT("Reef relic"),TEXT("Survey crystal"),TEXT("Dockyard certificate")};
constexpr const TCHAR* Expeditions[]={TEXT("Photograph the harbour entrance"),TEXT("Inspect the submerged cargo channel"),
    TEXT("Survey the Signal Cay spire"),TEXT("Map the Long Cay reef")};
static_assert(UE_ARRAY_COUNT(ExpeditionRewards)==UE_ARRAY_COUNT(Expeditions));
constexpr int32 AuctionPeriod=600, AuctionLogSize=5;
constexpr Sailing::Cargo::EItem AuctionPrizes[]={Sailing::Cargo::EItem::FullFlask,Sailing::Cargo::EItem::Token,Sailing::Cargo::EItem::Pearl};
// The vehicle sampler requires 1.30 m of dry elevation. The old 14 m
// inset stranded the loaner and sports car on the beach at 1.24–1.28 m.
// Start and finish in the clear strip behind the Mango Cay landing.
constexpr double GarageInset=18.;
constexpr double RaceBearings[]={-1.05,-.20,.70,1.60,2.50,3.40,-1.63};
FVector2D RaceGate(int32 Index)
{
    return Sailing::Islands::FirstStop(EMeridianService::Garage).Rim(RaceBearings[Index],-GarageInset);
}

TOptional<FVector> SurveyFloor(const ASailingYachtPawn& Yacht,FVector2D Outpost)
{
    // Trace from above the island. A trace starting at sea level can hit buried seabed.
    const auto ExposedBed=[&](FVector2D Offset) -> TOptional<FVector>
    {
        FVector Ground,Normal;
        if (SailingCoastalGround(Yacht,(Outpost+Offset)*100.,Ground,Normal,30000.) &&
            Ground.Z<=-240. && Ground.Z>=-1390.) return Ground;
        return {};
    };
    // Keep established contacts wherever their old position is still accessible.
    for (const double North : {22.,32.,43.,59.,71.,81.})
        if (auto Bed=ExposedBed({8.,North})) return Bed;
    for (const double Radius : {12.,24.,36.,48.,60.,80.,100.})
        for (int32 Bearing=0; Bearing<12; ++Bearing)
        {
            const double A=UE_TWO_PI*Bearing/12.;
            if (auto Bed=ExposedBed(Radius*FVector2D(FMath::Cos(A),FMath::Sin(A)))) return Bed;
        }
    return {};
}

FString Slot(int32 N)
{
    if (!FParse::Param(FCommandLine::Get(),TEXT("SailingMeridianVolatile")))
        return FString::Printf(TEXT("Meridian-%d"),N);
#if WITH_DEV_AUTOMATION_TESTS
    // Two independent test processes can exercise the real save/load path.
    // Volatile runs must never fall back to a player's Meridian slots.
    FString Session;
    FGuid Id;
    if (FParse::Value(FCommandLine::Get(),TEXT("SailingSandTestProfile="),Session) &&
        FGuid::Parse(Session,Id) && Id.IsValid())
        return FString::Printf(TEXT("SandTest-%s-%d"),*Id.ToString(),N);
#endif
    return {};
}
FString Money(int64 Amount) { return Loc::Format(TEXT("{0} coins"),{Amount}); }
int32 AuctionLot(double Clock)
{
    return 1+FMath::FloorToInt(FMath::Min(Clock/AuctionPeriod,double(MAX_int32-1)));
}
FString IncomeQuote(const FString& Label,int32 Earnings)
{
    return Loc::Format(TEXT("{0} · +{1} / 6 min"),{Label,Earnings});
}

FString LockedQuote(const FString& Label,int32 Required,int32 Current)
{
    if (Current>=Required) return Label;
    return Loc::Format(TEXT("{0} · Influence {1}"),{Label,Required});
}

}

bool Sailing::Missions::AtHarbour(const ASailingYachtPawn& Yacht)
{
    return Sailing::Islands::NearPort(LocalXY(Yacht.GetActorLocation()),HarbourRadiusM);
}

FVector2D Sailing::Missions::NearestHarbourM(const ASailingYachtPawn& Yacht)
{
    const FVector2D Here=LocalXY(Yacht.GetActorLocation());
    FVector2D Best=Sailing::Islands::FirstStop(EMeridianService::Port).Pier();
    for (const auto& Cay : Sailing::Islands::Cays())
    {
        if (Cay.Service!=EMeridianService::Port) continue;
        const FVector2D Pier=Cay.Pier();
        if (FVector2D::DistSquared(Here,Pier)<FVector2D::DistSquared(Here,Best)) Best=Pier;
    }
    // Point at the water on the seaward side, never into the timber pier.
    return OriginM+Best-FVector2D(0.,18.);
}

bool FSailingPortProgress::Valid() const
{
    const int32 Owned=int32(bCar) | (bBuggy<<1) | (bOffroad<<2) | (bWorkboat<<3);
    if (Savings<0 || (EngineKits & ~Owned) || ContactTransfers.Num()>Sailing::Phone::ContactCount ||
        ContactTransfers.ContainsByPredicate([](int64 V){ return V<0; })) return false;
    if (LastAuctionLot<0 || AuctionCollection<0 || AuctionCollection>7 || AuctionStamps<0 ||
        AuctionHistory.Num()>AuctionLogSize || (LastAuctionLot==0)!=(AuctionCollection==0) ||
        (LastAuctionLot==0)!=AuctionHistory.IsEmpty() || AuctionStamps>LastAuctionLot) return false;
    for (uint8 Prize : AuctionHistory)
        if (Prize>=UE_ARRAY_COUNT(AuctionPrizes) || !(AuctionCollection&(1<<Prize))) return false;
    if (ExtraCrews<0 || ExtraCrews>=RouteCount || AdditionalLines.Num()>ExtraCrews || (!AdditionalLines.IsEmpty() && Route==INDEX_NONE) ||
        CompanyShares<0 || CompanyShares>4 || ExpeditionTier<0 || ExpeditionTier>2 ||
        (bCarAboard && (!ExpeditionTier || !bOffroad || bCarLanded)) || (bCarLanded && !bOffroad) ||
        ShipAtM.ContainsNaN() || !FMath::IsFinite(ShipHeading) ||
        CarLandingCm.ContainsNaN() || !FMath::IsFinite(LandedYaw)) return false;
    int32 Used=0;
    for (const auto& Line : AdditionalLines)
    {
        if (Line.Destination<0 || Line.Destination>=RouteCount || Line.Destination==Route ||
            (Used&(1<<Line.Destination)) || !(LicensedRoutes&(1<<Line.Destination)) ||
            !FMath::IsFinite(Line.Due) || Line.Due<=0 || Line.Settled<0 || !bCaptain || !bWorkboat) return false;
        Used|=1<<Line.Destination;
    }
    const bool bHasContract=Trip>=EPortTrip::Accepted && Trip<=EPortTrip::Returned;
    return !(FieldJournal&~Sailing::Collection::AllowedMask()) && !(SampleBatch&~FieldJournal) &&
        FPlatformMath::CountBits(SampleBatch)<3 && FMath::IsFinite(NextInvestmentPayout) && NextInvestmentPayout>=0. &&
        PaidSurveyPairs>=0 && PaidSurveyPairs<=Sailing::Collection::SurveyPairs(FieldJournal) &&
        (!PaidSurveyPairs || bSurveyPhone) && PhoneOrders>=0 && PhoneOrders<=7 && LocalAwards<=7 && SprintGate>=0 && SprintGate<6 &&
        SurveyChapter>=0 && SurveyChapter<=UE_ARRAY_COUNT(Expeditions) && SurveyStage>=0 && SurveyStage<=2 &&
        (SurveyChapter<UE_ARRAY_COUNT(Expeditions) || SurveyStage==0) &&
        Trip<=EPortTrip::Claimed && (bHasContract ? Active>=0 && Active<RouteCount : Active==INDEX_NONE) &&
        Offer>=0 && Offer<RouteCount && Influence>=0 && Runs>=0 && GallerySets>=0 && ProjectStage>=0 && ProjectStage<=3 &&
        Visited>=0 && Visited<=RouteMask && RareFinds>=0 && RareFinds<=RouteMask && Recovered>=0 && Recovered<=RouteMask &&
        ManualRoutes>=0 && ManualRoutes<=RouteMask &&
        LicensedRoutes>=0 && (LicensedRoutes&ManualRoutes)==LicensedRoutes &&
        (Route==INDEX_NONE || (Route>=0 && Route<RouteCount && (LicensedRoutes&(1<<Route)) && bCaptain && bWorkboat)) &&
        RouteCycles>=0 && EventIndex>=0 && FMath::IsFinite(Clock) && Clock>=0 && FMath::IsFinite(NextEvent) && NextEvent>=0 &&
        FMath::IsFinite(DepartedAt) && DepartedAt>=0 && FMath::IsFinite(NextRoutePayout) && NextRoutePayout>=0 &&
        FMath::IsFinite(RoadBest) && RoadBest>=0;
}

bool FSailingPortProgress::LineRunning(int32 Destination) const
{
    return Route==Destination || AdditionalLines.ContainsByPredicate([Destination](const auto& Line){ return Line.Destination==Destination; });
}

bool FSailingPortProgress::Accept()
{
    if (Active!=INDEX_NONE || Offer<0 || Offer>=RouteCount) return false;
    Active=Offer;
    Trip=EPortTrip::Accepted;
    bDepartingFromMarina=false;
    return true;
}

bool FSailingPortProgress::Deliver()
{
    if (Trip!=EPortTrip::Departed || Active<0 || Active>=RouteCount) return false;
    // The return leg is still outstanding. Do not unlock a line by cancelling at sea.
    Trip=EPortTrip::ObjectiveMet;
    return true;
}

bool FSailingPortProgress::CanClaim() const { return Trip==EPortTrip::Returned && Active>=0 && Active<RouteCount; }

bool USailingPortSave::RestoreWallet(USailingWallet& Wallet)
{
    if ((Schema!=1 && Schema!=2) || Revision<=0 || !State.Valid() || Balance<0) return false;
    // Keep an unrepresentable surplus in the legacy field until a later load has room.
    const int64 Sweep=FMath::Min(State.Savings,MAX_int64-Balance);
    if (!Wallet.RestoreSnapshot(Balance+Sweep,Cargo)) return false;
    State.Savings-=Sweep;
    Balance+=Sweep;
    return true;
}

void ASailingMegaIsland::LoadEconomy(USailingWallet& Wallet)
{
    if (bEconomyLoaded) return;
    bEconomyLoaded=true;
    if (TActorIterator<ASailingCastaway> It(GetWorld()); It) Castaway=*It;
    bVoyageSlots=Sailing::UsesVoyageSlots(GetWorld());
    if (!bVoyageSlots && !Economy && !Slot(0).IsEmpty())
    {
        auto* A=Cast<USailingPortSave>(UGameplayStatics::LoadGameFromSlot(Slot(0),0));
        auto* B=Cast<USailingPortSave>(UGameplayStatics::LoadGameFromSlot(Slot(1),0));
        if (A && B && B->Revision>A->Revision) Swap(A,B);
        for (auto* Saved : {A,B})
            if (Saved && Saved->RestoreWallet(Wallet))
            { Economy=Saved; break; }
    }
    if (!Economy) Economy=NewObject<USailingPortSave>(this);
    auto& State=Economy->State;
    if (Economy->Schema==1 && State.ExpeditionTier && (State.ShipAtM.Equals(FVector2D(349.,860.6),2.) || SampleCoast(State.ShipAtM).GroundM>-1.))
    {
        State.ShipAtM=OriginM+Sailing::Islands::ExpeditionBerth();
        State.ShipHeading=0.;
    }
    const FVector2D OldParking=LocalXY(State.CarLandingCm);
    if (Economy->Schema==1 && State.bCarLanded && FMath::Abs(OldParking.X)<870. && FMath::Abs(OldParking.Y)<640. &&
        SampleCoast(FVector2D(State.CarLandingCm)*.01).GroundM<0.)
    {
        const auto& Yard=Sailing::Islands::FirstStop(EMeridianService::Yard);
        const FVector2D Pad=Yard.Rim(-1.,-14.);
        State.CarLandingCm=At(Pad,SampleCoast(OriginM+Pad).GroundM+.34);
    }
    Economy->Schema=2;
    UpdateProjects();
    Sailing::Sand::Restore(*this,*Economy);
}

bool ASailingMegaIsland::DigSand(const FVector& Eye,const FVector& Aim,USailingSandSpray** Motion)
{
    auto* Wallet=GetGameInstance()->GetSubsystem<USailingWallet>();
    if (!Wallet) return false;
    LoadEconomy(*Wallet);
    if (!Sailing::Sand::Dig(*GetWorld(),Eye,Aim,Economy,Motion)) return false;
    // Keep the new surface even if the device is temporarily unwritable.
    // The regular autosave and EndPlay will retry with the same offsets.
    if (!SaveEconomy(*Wallet))
        UE_LOG(LogTemp,Warning,TEXT("Could not save the changed beach. Will retry at the next port autosave."));
    return true;
}

void ASailingMegaIsland::EndPlay(EEndPlayReason::Type Reason)
{
    if (Economy && !bVoyageSlots)
        if (auto* Instance=GetGameInstance())
            if (auto* Wallet=Instance->GetSubsystem<USailingWallet>()) SaveEconomy(*Wallet);
    Super::EndPlay(Reason);
}

bool ASailingMegaIsland::SaveEconomy(const USailingWallet& Wallet)
{
    if (!Economy || !Economy->State.Valid() || Economy->Revision==MAX_int64) return false;
    Economy->Balance=Wallet.Balance();
    Wallet.ReadSnapshot(Economy->Cargo);
    ++Economy->Revision;
    // Slot games checkpoint the entire world after a transaction, never the wallet alone.
    if (bVoyageSlots)
    {
        bVoyageEvent=true;
        return true;
    }
    if (!Economy->Beaches.IsEmpty())
        if (TActorIterator<ASailingSea> Sea(GetWorld()); Sea) Sea->SaveBeachWater(*Economy);
    const FString Target=Slot(int32(Economy->Revision%2));
    if (Target.IsEmpty() || UGameplayStatics::SaveGameToSlot(Economy,Target,0)) return true;
    --Economy->Revision;
    return false;
}

bool ASailingMegaIsland::SaveFieldInventory(USailingWallet& Wallet)
{
    LoadEconomy(Wallet);
    return SaveEconomy(Wallet);
}

bool ASailingMegaIsland::IsArtifactSiteTaken(const FIntVector& Site) const
{
    return Economy && Economy->State.CollectedArtifactSites.Contains(Site);
}

bool ASailingMegaIsland::CollectFieldFind(USailingWallet& Wallet,Sailing::Cargo::EItem Item,const FIntVector* Site,int32& Credits)
{
    Credits=0;
    const auto* Instance=GetGameInstance();
    if (!Instance || Instance->GetSubsystem<USailingWallet>()!=&Wallet) return Wallet.Add(Item);
    LoadEconomy(Wallet);
    const bool bArchive=Site && (Item==Sailing::Cargo::EItem::Driftwood || Sailing::Collection::IsArtifact(Item));
    if (bArchive && IsArtifactSiteTaken(*Site)) return false;
    auto& P=Economy->State;
    uint32 Journal=P.FieldJournal, Batch=P.SampleBatch;
    int32 Gain=0;
    const int32 Discovery=Sailing::Collection::Discover(Item,Journal,&Gain);
    const int32 Sample=Sailing::Collection::RecordSample(Item,Journal,Batch);
    const int32 Reward=Discovery+Sample;
    if (!bArchive && !Reward && Batch==P.SampleBatch) return Wallet.Add(Item);
    const auto Before=Wallet.Checkpoint();
    TArray<int32> Cargo;
    Wallet.ReadSnapshot(Cargo);
    if (!Wallet.Add(Item)) return false;
    if (Reward>0 && !Wallet.Credit(Reward,ESailingFlow::Finds)) { Wallet.RestoreSnapshot(Before,Cargo); return false; }
    const int32 Influence=P.Influence;
    if (Sample) ++Gain;
    P.Influence+=FMath::Min(Gain,MAX_int32-P.Influence);
    Swap(P.FieldJournal,Journal);
    Swap(P.SampleBatch,Batch);
    if (bArchive) P.CollectedArtifactSites.Add(*Site);
    if (!SaveEconomy(Wallet))
    {
        if (bArchive) P.CollectedArtifactSites.Pop();
        P.FieldJournal=Journal;
        P.SampleBatch=Batch;
        P.Influence=Influence;
        Wallet.RestoreSnapshot(Before,Cargo);
        return false;
    }
    Credits=Reward;
    return true;
}

void ASailingMegaIsland::UpdateProjects()
{
    const int32 Stage=Economy ? Economy->State.ProjectStage : 0;
    ExtendWaterfront(Stage);
    BuildInvestments();
    if (ProjectSign) ProjectSign->SetVisibility(Stage>0);
    if (ProjectText)
    {
        ProjectText->SetVisibility(Stage>0);
        if (Stage) ProjectText->SetText(FText::FromString(
            Stage==1 ? TEXT("COPPER CAY RESEARCH") : Stage==2 ? TEXT("RIDGE MARINE INSTITUTE") : TEXT("ISLAND MARINE MUSEUM")));
    }
}

void ASailingMegaIsland::AdvanceEconomy(ASailingYachtPawn& Yacht, float Dt)
{
    auto* Wallet=GetGameInstance() ? GetGameInstance()->GetSubsystem<USailingWallet>() : nullptr;
    if (!Wallet || !Yacht.GetController()) return;
    LoadEconomy(*Wallet);
    auto& P=Economy->State;
    // A profile created before independent dividends starts with a full period.
    const int32 Dividends=InvestmentIncome(P);
    if (Dividends && P.NextInvestmentPayout==0.) P.NextInvestmentPayout=P.Clock+PayoutSeconds;
    P.Clock+=Dt;
    // Freeze the delivery stopwatch at the pier. The portfolio clock keeps
    // running while the player reads messages or collects the payment later.
    if (P.CanClaim()) P.DepartedAt+=Dt;
    if (!P.bWreckDiscovered && Castaway.IsValid() && P.Clock>=NextWreckLook)
    {
        NextWreckLook=P.Clock+.5;
        if (Castaway->CanSpotWreck(Yacht))
        {
            P.bWreckDiscovered=true;
            if (!SaveEconomy(*Wallet)) P.bWreckDiscovered=false;
        }
    }
    if (P.bSprintColours && !RacingPennant)
    {
        RacingPennant=MovingMesh(TEXT("Cube"),TEXT("Blue"),false);
        if (RacingPennant)
        {
            RacingPennant->AttachToComponent(Yacht.GetRootComponent(),FAttachmentTransformRules::KeepRelativeTransform);
            RacingPennant->SetRelativeTransform(FTransform(FRotator::ZeroRotator,{-467.,-206.,315.},{.96,.024,.36}));
            for (int32 Mark=0; Mark<3; ++Mark)
                if (auto* Stripe=MovingMesh(TEXT("Cube"),TEXT("Yellow"),false))
                {
                    Stripe->AttachToComponent(RacingPennant,FAttachmentTransformRules::KeepRelativeTransform);
                    Stripe->SetRelativeTransform(FTransform(FRotator(0,0,0.),{-26.+Mark*22.,0.,0.},{.075,1.18,.91}));
                }
        }
    }
    if (RacingPennant) RacingPennant->SetRelativeRotation(FRotator(0.,8.+12.*FMath::Sin(CityTime*3.4),5.*FMath::Cos(CityTime*4.8)));
    if ((P.bDrone && !SurveyStations[0]) || (P.bSubmersible && !SurveyStations[1])) FitSurveyStations(Yacht);
    if (P.bWorkboat && !HarbourLaunch)
        HarbourLaunch=Yacht.RegisterHarbourLaunch(Asset(TEXT("Launch")),OriginM+Sailing::Islands::FirstStop(EMeridianService::Yard).Pier()+FVector2D(-3.5,9.));
    AdvanceTradeBoat(Yacht,0,FMath::Clamp(1.-(P.NextRoutePayout-P.Clock)/PayoutSeconds,0.,1.),P.Route!=INDEX_NONE);
    for (int32 I=0; I<P.AdditionalLines.Num(); ++I)
        AdvanceTradeBoat(Yacht,I+1,FMath::Clamp(1.-(P.AdditionalLines[I].Due-P.Clock)/PayoutSeconds,0.,1.),true);
    AdvanceFleet(Yacht,Dt);
    SaveElapsed+=Dt;
    const FVector2D Pos=LocalXY(Yacht.GetActorLocation());
    const bool bInsideMarina=Sailing::Missions::AtHarbour(Yacht);
    if (!P.bPortDiscovered && bInsideMarina)
    {
        P.bPortDiscovered=true;
        if (!SaveEconomy(*Wallet)) P.bPortDiscovered=false;
    }
    if (P.Trip==EPortTrip::Accepted && !Yacht.Explorer().Away())
    {
        if (bInsideMarina) P.bDepartingFromMarina=true;
        else if (P.bDepartingFromMarina && !Sailing::Islands::NearPort(Pos,88.) &&
                 Yacht.GetVelocity().SizeSquared2D()>FMath::Square(130.))
        {
            P.DepartedAt=P.Clock;
            P.Trip=EPortTrip::Departed;
            bVoyageEvent=true;
        }
    }
    if (P.Trip==EPortTrip::ObjectiveMet && bInsideMarina)
    {
        P.Trip=EPortTrip::Returned;
        bVoyageEvent=true;
        if (auto* Owner=Cast<ASailingPlayerController>(Yacht.GetController()))
            Owner->Notice(Loc::String(TEXT("Back in port · I → Tasks to collect payment")));
    }
    // Settle all deadlines reached on the same tick in a single wallet/save transaction.
    if (PassiveIncome(P)>0 && NextPaymentIn(P)<=0.)
    {
        const auto Checkpoint=Wallet->Checkpoint();
        const auto Previous=P;
        int32 Earned=0;
        const auto Settle=[&](int32 Route,double& Due,int64& Cycles)
        {
            if (Route==INDEX_NONE || P.Clock<Due || Cycles==MAX_int64) return;
            Earned+=RouteIncome[Route];
            ++Cycles;
            Due+=PayoutSeconds;
        };
        Settle(P.Route,P.NextRoutePayout,P.RouteCycles);
        for (auto& Line : P.AdditionalLines) Settle(Line.Destination,Line.Due,Line.Settled);
        if (Dividends && P.Clock>=P.NextInvestmentPayout)
        {
            Earned+=Dividends;
            P.NextInvestmentPayout+=PayoutSeconds;
        }
        if (!Wallet->Credit(Earned,ESailingFlow::Passive) || !SaveEconomy(*Wallet))
        {
            P=Previous;
            Wallet->RestoreBalance(Checkpoint);
        }
        else if (auto* Owner=Cast<ASailingPlayerController>(Yacht.GetController()))
        {
            Audio->Event(TEXT("UI_PassiveIncome"),{},.18f);
            Owner->Notice(Loc::Format(TEXT("Passive income · +{0}"),{Money(Earned)}));
        }
    }
    if (P.bSonar && SurveyPoints.IsEmpty())
    {
        SurveyPoints.SetNum(RouteCount);
        SurveyCaches.SetNum(RouteCount);
        for (int32 I=0; I<RouteCount; ++I)
        {
            if (P.Recovered&(1<<I)) continue;
            const auto Bed=SurveyFloor(Yacht,Outposts[I].Position);
            if (!Bed) continue;
            if (auto* Crate=MovingMesh(TEXT("Cube"),TEXT("Yellow"),false))
            {
                const FVector Centre=*Bed+FVector(0,0,23.);
                Crate->SetRelativeScale3D({.63,.44,.48});
                Crate->SetWorldLocation(Centre);
                SurveyCaches[I]=Crate;
                SurveyPoints[I]=Centre;
            }
        }
    }
    if (bDriving && RoadCheckpoint!=INDEX_NONE && FVector2D::DistSquared(LocalXY(CarPosition),RaceGate(RoadCheckpoint))<FMath::Square(12.))
    {
        if (++RoadCheckpoint==UE_ARRAY_COUNT(RaceBearings))
        {
            const double Time=P.Clock-RoadStarted;
            // All seven gates count. Faster laps must never forfeit the finish fee.
            const double Previous=P.RoadBest;
            const bool Record=Previous<=0. || Time<Previous;
            const int32 Reward=Previous<=0. ? RaceFirst : Record ? RaceRecord : RaceFinish;
            const auto Checkpoint=Wallet->Checkpoint();
            if (Wallet->Credit(Reward,ESailingFlow::Port))
            {
                if (Record) P.RoadBest=Time;
                if (!SaveEconomy(*Wallet)) { P.RoadBest=Previous; Wallet->RestoreBalance(Checkpoint); }
                else if (auto* Owner=Cast<ASailingPlayerController>(Yacht.GetController()))
                    Owner->Notice(Loc::Format(Record ? TEXT("New best · {0} s · +{1}") : TEXT("Finish · {0} s · +{1}"),
                        {FMath::RoundToInt(Time),Money(Reward)}));
            }
            RoadCheckpoint=INDEX_NONE;
        }
    }
    if (!bVoyageSlots && SaveElapsed>=15.)
    {
        SaveEconomy(*Wallet);
        SaveElapsed=0;
    }
}

bool ASailingMegaIsland::FreeArrival(FVector Position) const
{
    if (!Economy || !Economy->State.bPortDiscovered) return false;
    const FVector2D P=FVector2D(Position)*.01;
    const FVector2D Local=P-OriginM;
    if (Sailing::Islands::NearPort(Local,68.)) return true;
    for (int32 I=0; I<RouteCount; ++I)
        if ((Economy->State.Visited&(1<<I)) && FVector2D::DistSquared(P,Outposts[I].Position)<FMath::Square(57.)) return true;
    return false;
}

void ASailingMegaIsland::OnTravel(USailingWallet& Wallet)
{
    if (!Economy) return;
    auto& Progress=Economy->State;
    Progress.bDepartingFromMarina=false;
    Progress.SprintGate=0;
    if (Progress.Trip==EPortTrip::Departed || Progress.Trip==EPortTrip::ObjectiveMet)
        Progress.Trip=EPortTrip::Accepted;
    SaveEconomy(Wallet);
}

bool ASailingMegaIsland::HasSonar() const { return Economy && Economy->State.bSonar; }
bool ASailingMegaIsland::HasTraversalKit() const { return Economy && Economy->State.bTraversalKit; }

TOptional<FVector2D> ASailingMegaIsland::ChartedWreckM() const
{
    if (!Economy || !Economy->State.bWreckDiscovered || !Castaway.IsValid() || !Castaway->Wreck) return {};
    return FVector2D(Castaway->Wreck->GetActorLocation())*.01;
}

TOptional<FVector2D> ASailingMegaIsland::ContractLocation() const
{
    if (!Economy) return {};
    const auto& P=Economy->State;
    if ((P.Trip!=EPortTrip::Accepted && P.Trip!=EPortTrip::Departed) ||
        P.Active<0 || P.Active>=RouteCount) return {};
    return Outposts[P.Active].Position;
}

TOptional<FVector2D> ASailingMegaIsland::EventLocation() const
{
    return {};
}

const TCHAR* ASailingMegaIsland::EventName() const
{
    const int32 I=Economy ? Economy->State.EventIndex%3 : 0;
    return I==0 ? TEXT("Floating cargo") : I==1 ? TEXT("Triple cargo demand") : TEXT("Night buoy sprint");
}

TOptional<FVector2D> ASailingMegaIsland::RaceLocation() const
{
    return bDriving && RoadCheckpoint!=INDEX_NONE ? TOptional<FVector2D>{OriginM+RaceGate(RoadCheckpoint)} : TOptional<FVector2D>{};
}

TOptional<FVector> ASailingMegaIsland::SurveyLocation(int32 Index) const
{
    if (!Economy || !SurveyPoints.IsValidIndex(Index) || (Economy->State.Recovered&(1<<Index))) return {};
    return SurveyPoints[Index];
}

FString ASailingMegaIsland::PortStatus() const
{
    if (!Economy) return {};
    const auto& P=Economy->State;
    const TCHAR* Era=P.Influence>=80 ? TEXT("Magnate") : P.Influence>=35 ? TEXT("Investor") : P.Influence>=12 ? TEXT("Captain") : TEXT("Adventurer");
    const int32 Income=PassiveIncome(P);
    if (Income>0)
        return Loc::Format(TEXT("Influence {0} · +{1} / 6 min · Next in {2} s"),
            {P.Influence,Income,FMath::CeilToInt(NextPaymentIn(P))});
    return Loc::Format(TEXT("{0} · Influence {1}"),{Loc::String(Era),P.Influence});
}

FString ASailingMegaIsland::ServiceName(EMeridianService Service) const
{
    return Sailing::Islands::ServiceTitle(Service);
}

TArray<FString> ASailingMegaIsland::ServiceActions(EMeridianService Service, const USailingWallet& Wallet) const
{
    if (!Economy) return {};
    const auto& P=Economy->State;
    switch (Service)
    {
    case EMeridianService::None:
    case EMeridianService::Market: return {};
    case EMeridianService::Port:
    {
        const int32 I=P.Active==INDEX_NONE ? P.Offer : P.Active;
        const auto Route=Loc::String(Outposts[I].Name);
        const bool bFirst=!(P.RareFinds&(1<<I));
        const int32 Base=DeliveryRewards[I]+(bFirst ? FirstDeliveryBonus : 0);
        const FString Contract=P.CanClaim() ?
            Loc::Format(TEXT("Claim delivery · {0} · {1}"),{Route,Money(DeliveryPay(I,bFirst,P.Clock-P.DepartedAt))}) :
            P.Active==INDEX_NONE ? Loc::Format(TEXT("{0} to {1} · {2}–{3}"),{Loc::String(CargoNames[I]),Route,Base,DeliveryPay(I,bFirst,0.)}) :
            Loc::Format(TEXT("{0} delivery · {1}"),{Route,Loc::String(P.Trip==EPortTrip::ObjectiveMet ? TEXT("return to a harbour office") : TEXT("under way"))});
        const FString Line=P.LineRunning(I) ? Loc::Format(TEXT("Line operating · {0}"),{Route}) :
            Loc::Format(TEXT("Trade licence · {0} · {1}"),{Route,Money(LicencePrices[I])});
        return {Contract, P.Active==INDEX_NONE ? Loc::String(TEXT("Browse the next route")) : Loc::String(TEXT("Cancel contract")),
            IncomeQuote(Line,RouteIncome[I]),
            Loc::String(TEXT("Refill a reserve cylinder · Free"))};
    }
    case EMeridianService::Yard:
        return {P.bSonar ? Loc::String(TEXT("Sonar fitted · Survey sites charted")) : Loc::Format(TEXT("Fit sonar · {0}"),{Money(SonarPrice)}),
            P.bWorkboat ? Loc::String(TEXT("Workboat registered")) : Loc::Format(TEXT("Register a workboat for trade · {0}"),{Money(LaunchPrice)}),
            Loc::String(TEXT("Refill a reserve cylinder · Free")),
            P.bDrone ? Loc::String(TEXT("Launch survey drone")) : LockedQuote(Loc::Format(TEXT("Fit survey drone · {0}"),{Money(DronePrice)}),DroneInfluence,P.Influence),
            P.bSubmersible ? Loc::String(TEXT("Deploy submersible")) : LockedQuote(Loc::Format(TEXT("Fit research submersible · {0}"),{Money(SubPrice)}),SubInfluence,P.Influence),
            P.ExpeditionTier<2 ? LockedQuote(Loc::Format(P.ExpeditionTier ? TEXT("Megayacht refit · {0}") :
                TEXT("Commission expedition vessel · {0}"),{Money(P.ExpeditionTier ? RefitQuote(P) : ShipPrices[0])}),ShipInfluence[P.ExpeditionTier],P.Influence) :
                Loc::String(TEXT("Megayacht commissioned")),
            Loc::String(TEXT("Board expedition vessel at the cargo quay"))};
    case EMeridianService::Gallery:
        return {Loc::Format(TEXT("Rare finds on record · {0}/4"),{int32(FPlatformMath::CountBits(uint32(P.RareFinds)))}),
            P.GallerySets ? Loc::String(TEXT("The archipelago collection is already on display")) :
                Loc::Format(TEXT("Exhibit the collection · +{0}"),{Money(GalleryReward)}),
            P.bTraversalKit ? Loc::String(TEXT("Climbing kit equipped · K grapple · G glide")) :
                Loc::Format(TEXT("Buy a climbing line and glider · {0}"),{Money(TraversalPrice)})};
    case EMeridianService::Lounge:
    {
        const int32 Lot=AuctionLot(P.Clock);
        const FString Auction=P.LastAuctionLot==Lot ? Loc::Format(TEXT("Lot {0} opened · New lot in {1} min"),
            {Lot,FMath::Max(1,FMath::CeilToInt((AuctionPeriod-FMath::Fmod(P.Clock,double(AuctionPeriod)))/60.))}) :
            Loc::Format(TEXT("Open lot {0} · {1} · Air 60% / Silver token 30% / Black pearl 10%"),{Lot,Money(AuctionPrice)});
        return {P.bCaptain ? Loc::String(TEXT("Captain available for trade routes")) : Loc::Format(TEXT("Hire a captain · {0}"),{Money(CaptainPrice)}),
            Loc::String(TEXT("How to start another trade route")),
            P.ExtraCrews<3 ? Loc::Format(TEXT("Hire another captain and workboat · {0}"),{Money(CrewPrices[P.ExtraCrews])}) :
            Loc::String(TEXT("All four crews are available")),Auction,Loc::String(TEXT("View the last five auction finds")),
            Loc::Format(TEXT("Exchange 3 duplicate stamps for a pendant · Stamps {0}"),{P.AuctionStamps})};
    }
    case EMeridianService::Garage:
        return {Loc::String(TEXT("Drive a courtesy car")),P.bCar ? Loc::String(TEXT("Drive your sports car")) :
            Loc::Format(TEXT("Buy and drive a sports car · {0}"),{Money(CarPrice)}),
            P.RoadBest>0 ? Loc::Format(TEXT("Harbour Ring · Best {0} s · +{1}–{2}"),{FMath::RoundToInt(P.RoadBest),RaceFinish,RaceRecord}) :
                Loc::Format(TEXT("Harbour Ring · First finish +{0}"),{Money(RaceFirst)}),
            P.bBuggy ? Loc::String(TEXT("Drive your dune buggy")) : Loc::Format(TEXT("Buy a dune buggy · {0}"),{Money(BuggyPrice)}),
            P.bOffroad ? Loc::String(TEXT("Drive your 4×4")) : Loc::Format(TEXT("Buy a 4×4 · {0}"),{Money(OffroadPrice)}),
            Loc::String(TEXT("Send your 4×4 to the cargo quay"))};
    case EMeridianService::Tower:
    {
        const int32 Stage=P.ProjectStage, Share=P.CompanyShares;
        const FString Order=P.SurveyChapter>=UE_ARRAY_COUNT(Expeditions) ? Loc::String(TEXT("Archipelago survey complete")) :
            P.SurveyStage==2 ? Loc::Format(TEXT("Submit field report · {0}"),{Money(ExpeditionRewards[P.SurveyChapter])}) :
            Loc::Format(TEXT("{0} · +{1}"),{Loc::String(Expeditions[P.SurveyChapter]),Money(ExpeditionRewards[P.SurveyChapter])});
        const auto Investment=[&](const TCHAR* Name,int32 Price,int32 Income,int32 Influence)
        {
            return LockedQuote(IncomeQuote(Loc::Format(Name,{Price}),Income),Influence,P.Influence);
        };
        return {Loc::String(TEXT("How to earn influence")),Stage<3 ?
            Investment(TEXT("Research · {0}"),ProjectPrices[Stage],ProjectIncome[Stage],ProjectInfluence[Stage]) :
            Loc::String(TEXT("Marine museum completed")),Order,
            Share<4 ? Investment(TEXT("25% stake · {0}"),StakePrices[Share],StakeIncome[Share],StakeInfluence) :
                Loc::String(TEXT("Shipping company fully owned")),
            P.bResort ? Loc::String(TEXT("East beach resort is open")) :
                Investment(TEXT("East Beach Resort · {0}"),ResortPrice,ResortIncome,ResortInfluence),
            P.bPenthouse ? Loc::String(TEXT("Visit your penthouse")) :
                LockedQuote(Loc::Format(TEXT("Acquire the Signal Cay penthouse · {0}"),{Money(HomeQuote(P))}),PenthouseInfluence,P.Influence)};
    }
    }
    return {};
}

const FSailingPortProgress& ASailingMegaIsland::PhoneAccount() const
{
    static const FSailingPortProgress Empty;
    return Economy ? Economy->State : Empty;
}

bool ASailingMegaIsland::Tuned(int32 Vehicle) const
{
    return Vehicle>=0 && Vehicle<4 && (PhoneAccount().EngineKits & (1<<Vehicle));
}

Sailing::Phone::FOffer ASailingMegaIsland::PhoneOffer(Sailing::Phone::EDeal Deal) const
{
    using namespace Sailing::Phone;
    const auto& P=PhoneAccount();
    switch (Deal)
    {
    case EDeal::Stake: return {TEXT("Shipping company · 25%"),StakePrices[FMath::Min(P.CompanyShares,3)],P.CompanyShares>=4,false,StakeInfluence};
    case EDeal::Resort: return {TEXT("East Beach Resort"),ResortPrice,P.bResort,false,ResortInfluence};
    case EDeal::Penthouse: return {TEXT("Signal Cay penthouse"),HomeQuote(P),P.bPenthouse,false,PenthouseInfluence};
    case EDeal::Tank: return {TEXT("Extended dive tank"),TankPrice,P.bExtendedTank};
    case EDeal::Car: case EDeal::Buggy: case EDeal::Offroad: case EDeal::Launch:
    {
        const int32 I=int32(Deal)-int32(EDeal::Car);
        const TCHAR* Names[]={TEXT("Sports car"),TEXT("Dune buggy"),TEXT("4×4"),TEXT("Meridian launch")};
        const int32 Prices[]={CarPrice,BuggyPrice,OffroadPrice,LaunchPrice};
        const bool Owned[]={P.bCar,P.bBuggy,P.bOffroad,P.bWorkboat};
        return {Names[I],Owned[I] ? Prices[I]/5 : Prices[I],Tuned(I),Owned[I]};
    }
    default: return {TEXT(""),0,true};
    }
}

FString ASailingMegaIsland::ServiceAction(EMeridianService Service, int32 Index, ASailingYachtPawn& Yacht, USailingWallet& Wallet)
{
    LoadEconomy(Wallet);
    auto& P=Economy->State;
    const auto Previous=P;
    const auto Checkpoint=Wallet.Checkpoint();
    TArray<int32> Cargo;
    Wallet.ReadSnapshot(Cargo);
    const auto Commit=[&](FString Success) {
        if (!P.NextInvestmentPayout && InvestmentIncome(P)>0)
            P.NextInvestmentPayout=P.Clock+PayoutSeconds;
        if (SaveEconomy(Wallet))
        {
            if (P.LastAuctionLot!=Previous.LastAuctionLot) Audio->Event(TEXT("UI_AuctionOpen"));
            if (P.RareFinds!=Previous.RareFinds || (P.AuctionCollection!=Previous.AuctionCollection && (P.AuctionCollection&4)))
                Audio->Event(TEXT("UI_BlueprintRare"),{},.64f);
            else if (P.ExpeditionTier!=Previous.ExpeditionTier || P.bWorkboat!=Previous.bWorkboat) Audio->Event(TEXT("UI_BuyVessel"));
            else if (P.CompanyShares!=Previous.CompanyShares || P.bResort!=Previous.bResort || P.bPenthouse!=Previous.bPenthouse) Audio->Event(TEXT("UI_BuyStake"));
            else if (P.Route!=Previous.Route || P.AdditionalLines.Num()!=Previous.AdditionalLines.Num()) Audio->Event(TEXT("UI_RouteStart"));
            else if (Wallet.Balance()>Checkpoint.Coins) Audio->Event(TEXT("UI_BigIncome"),{},.65f);
            if (Service==EMeridianService::Yard && Index>=10) Audio->Event(TEXT("Gadget_CacheReturn"),Yacht.WorldFocus(),.3f);
            if (Service==EMeridianService::Tower && P.SurveyStage!=Previous.SurveyStage && P.SurveyStage==2)
                Audio->Event(bSubsea ? TEXT("Gadget_SonarPing") : TEXT("Gadget_CameraShutter"),Yacht.WorldFocus(),.38f);
            return Success;
        }
        P=Previous;
        Wallet.RestoreSnapshot(Checkpoint,Cargo);
        return FString(TEXT("The transaction could not be saved"));
    };
    const auto Insufficient=[&]() -> FString { Audio->Event(TEXT("UI_Insufficient"),{},.58f);return TEXT("Not enough coins"); };
    const auto Refill=[&]() -> FString {
        using namespace Sailing::Cargo;
        const int32 I=Wallet.Find(EItem::EmptyFlask);
        if (I==INDEX_NONE) return TEXT("No empty reserve cylinder to refill");
        Wallet.Take(I);
        if (Wallet.Add(EItem::FullFlask)) return Commit(TEXT("Reserve cylinder refilled"));
        Wallet.RestoreSnapshot(Checkpoint,Cargo);
        return TEXT("Inventory full");
    };
    if (Service==EMeridianService::Port)
    {
        using namespace Sailing::Missions;
        if (Index==PhoneClaim)
        {
            if (!P.CanClaim()) return TEXT("No delivery payment is ready");
            if (!AtHarbour(Yacht)) return TEXT("Bring the yacht within 58 m of a harbour pier");
            Index=0;
        }
        else if (Index==PhoneAccept || Index==PhoneNext)
        {
            if (P.Active!=INDEX_NONE) return TEXT("A delivery is already active");
            Index=Index==PhoneNext ? 1 : 0;
        }
        if (Index==4)
        {
            const auto Destination=ContractLocation();
            if (!Destination || FVector2D::DistSquared(*Destination,FVector2D(Yacht.GetActorLocation())*.01)>=FMath::Square(30.))
                return TEXT("Sail to the delivery point from a harbour office first");
            if (Yacht.GetVelocity().SizeSquared2D()>FMath::Square(220.)) return TEXT("Slow down to transfer the cargo");
            if (!P.Deliver()) return TEXT("Sail to the delivery point from a harbour office first");
            return Commit(TEXT("Cargo delivered · Sail back to any harbour, then I → Tasks"));
        }
        if (Index==3) return Refill();
        if (Index==1)
        {
            if (P.Active==INDEX_NONE) P.Offer=(P.Offer+1)%RouteCount;
            else { P.Active=INDEX_NONE; P.Trip=EPortTrip::Offered; }
            return Commit(P.Active==INDEX_NONE && Previous.Active!=INDEX_NONE ? TEXT("Contract cancelled") : TEXT("Contract list updated"));
        }
        if (Index==2)
        {
            const int32 Bit=1<<P.Offer;
            if (!(P.ManualRoutes&Bit)) return TEXT("Complete this delivery by hand first");
            if (!P.bCaptain || !P.bWorkboat) return TEXT("Register a workboat at the yard and hire a captain at the lounge");
            if (P.LineRunning(P.Offer)) return TEXT("This trade route is already running");
            if (P.Route!=INDEX_NONE && P.AdditionalLines.Num()>=P.ExtraCrews) return TEXT("Hire another captain and workboat at Quay Lounge");
            if (!(P.LicensedRoutes&Bit) && !Wallet.Spend(LicencePrices[P.Offer],ESailingFlow::Business)) return Insufficient();
            P.LicensedRoutes|=Bit;
            if (P.Route==INDEX_NONE) { P.Route=P.Offer; P.NextRoutePayout=P.Clock+PayoutSeconds; }
            else
            {
                auto& NewLine=P.AdditionalLines.AddDefaulted_GetRef();
                NewLine.Destination=P.Offer;
                NewLine.Due=P.Clock+PayoutSeconds;
            }
            return Commit(TEXT("Trade route running. First payout in six minutes."));
        }
        if (Index==0 && P.CanClaim())
        {
            const int32 Route=P.Active, Bit=1<<Route;
            const bool bFirst=(P.RareFinds&Bit)==0;
            const int32 Reward=DeliveryPay(Route,bFirst,P.Clock-P.DepartedAt);
            if (!Wallet.Credit(Reward,ESailingFlow::Port)) return TEXT("Wallet limit reached");
            P.Visited|=Bit;
            P.ManualRoutes|=Bit;
            P.Influence=FMath::Min(MAX_int32-4,P.Influence)+(bFirst ? 4 : 2);
            P.RareFinds|=Bit;
            P.Runs=FMath::Min(MAX_int32-1,P.Runs)+1;
            P.Active=INDEX_NONE; P.Trip=EPortTrip::Claimed;
            return Commit(Loc::Format(TEXT("{0} · {1} · +{2} influence"),{Money(Reward),Loc::String(bFirst ? Finds[Route] : TEXT("Collection seal")),bFirst ? 4 : 2}));
        }
        if (Index==0 && P.Accept())
        {
            // Accepting offshore never counts as departure. The yacht must
            // visit the port and cross its outer boundary under way.
            if (!AtHarbour(Yacht))
                return Commit(TEXT("First sail within 58 m of a harbour pier, then head out"));
            P.bDepartingFromMarina=!Yacht.Explorer().Away();
            return Commit(Loc::Format(TEXT("Route marked · +20% for a round trip within {0} s"),{DeliveryParSeconds[P.Active]}));
        }
        return TEXT("Complete the delivery and return to the marina");
    }
    if (Service==EMeridianService::Yard)
    {
        if (Index==5 || Index==6)
        {
            if (Index==6) return EmbarkExpedition(Yacht);
            if (P.ExpeditionTier>=2) return TEXT("Megayacht commissioned");
            if (P.Influence<ShipInfluence[P.ExpeditionTier] || !P.bWorkboat) return TEXT("Build influence and register a workboat first");
            if (P.ExpeditionTier && (!ExpeditionAtQuay() || P.bCarAboard)) return TEXT("Return the vessel to the cargo quay with its deck clear");
            if (!Wallet.Spend(P.ExpeditionTier ? RefitQuote(P) : ShipPrices[0],ESailingFlow::Assets)) return Insufficient();
            if (!P.ExpeditionTier) { P.ShipAtM=OriginM+Sailing::Islands::ExpeditionBerth(); P.ShipHeading=0.; }
            ++P.ExpeditionTier;
            const FString Result=Commit(TEXT("Vessel ready at the cargo quay"));
            AdvanceFleet(Yacht,0.);
            return Result;
        }
        if (Index==3 || Index==4)
        {
            const bool Sub=Index==4;
            bool& Owned=Sub ? P.bSubmersible : P.bDrone;
            if (Owned) return LaunchSurvey(Yacht,Sub);
            const int32 Need=Sub ? SubInfluence : DroneInfluence;
            if (P.Influence<Need) return Loc::Format(TEXT("This equipment requires {0} influence"),{Need});
            if (!Wallet.Spend(Sub ? SubPrice : DronePrice,ESailingFlow::Assets)) return Insufficient();
            Owned=true;
            return Commit(TEXT("Equipment fitted. Launch here or from the yacht's foredeck."));
        }
        if (Index>=10 && Index<10+RouteCount)
        {
            const int32 Cache=Index-10;
            const auto Location=SurveyLocation(Cache);
            if (!Location || FVector::DistSquared(*Location,Yacht.WorldFocus())>FMath::Square(190.)) return {};
            const int32 Reward=CacheRewards[Cache];
            if (!Wallet.Credit(Reward,ESailingFlow::Port)) return TEXT("Wallet limit reached");
            P.Recovered|=1<<Cache;
            P.Influence=FMath::Min(MAX_int32-3,P.Influence)+3;
            FString Result=Commit(Loc::Format(TEXT("Survey cache recovered · +{0} credits · +3 influence"),{Reward}));
            if ((P.Recovered&(1<<Cache)) && SurveyCaches[Cache]) SurveyCaches[Cache]->SetVisibility(false);
            return Result;
        }
        if (Index==2) return Refill();
        if (Index==0)
        {
            if (P.bSonar) return TEXT("Survey sites are visible on the chart");
            if (!Wallet.Spend(SonarPrice,ESailingFlow::Assets)) return Insufficient();
            P.bSonar=true; return Commit(TEXT("Sonar fitted. Survey sites are visible on the chart."));
        }
        if (Index!=1) return {};
        if (P.bWorkboat) return TEXT("Workboat is already registered");
        if (!Wallet.Spend(LaunchPrice,ESailingFlow::Assets)) return Insufficient();
        P.bWorkboat=true; return Commit(TEXT("Workboat registered. Your launch is at Shipwright Cay."));
    }
    if (Service==EMeridianService::Lounge)
    {
        if (Index==3)
        {
            const int32 Lot=AuctionLot(P.Clock);
            if (Lot<=P.LastAuctionLot) return TEXT("This auction lot has been opened");
            FRandomStream Manifest(uint32(Lot)^0x517549u);
            const int32 Roll=Manifest.RandRange(0,99);
            const uint8 Prize=Roll<60 ? 0 : Roll<90 ? 1 : 2;
            const auto Item=AuctionPrizes[Prize];
            if (Wallet.RoomFor(Item)==INDEX_NONE) return TEXT("Inventory full");
            if (!Wallet.Spend(AuctionPrice,ESailingFlow::Supplies)) return Insufficient();
            if (!Wallet.Add(Item)) { Wallet.RestoreSnapshot(Checkpoint,Cargo); return TEXT("Inventory full"); }
            const bool Duplicate=(P.AuctionCollection&(1<<Prize))!=0;
            if (Duplicate) ++P.AuctionStamps;
            P.AuctionCollection|=1<<Prize;
            P.LastAuctionLot=Lot;
            if (P.AuctionHistory.Num()==AuctionLogSize) P.AuctionHistory.RemoveAt(0);
            P.AuctionHistory.Add(Prize);
            return Commit(Loc::Format(Duplicate ? TEXT("Lot opened · {0} and a duplicate stamp") : TEXT("Lot opened · {0}"),
                {Loc::String(Sailing::Cargo::Get(Item).Name)}));
        }
        if (Index==4)
        {
            if (P.AuctionHistory.IsEmpty()) return TEXT("No auction lots opened yet");
            TArray<FString> Recent;
            for (int32 I=P.AuctionHistory.Num()-1; I>=0; --I)
                Recent.Add(Loc::String(Sailing::Cargo::Get(AuctionPrizes[P.AuctionHistory[I]]).Name));
            return FString::Join(Recent,TEXT(" · "));
        }
        if (Index==5)
        {
            if (P.AuctionStamps<3) return TEXT("Collect three duplicate stamps first");
            if (!Wallet.Add(Sailing::Cargo::EItem::Pendant)) return TEXT("Inventory full");
            P.AuctionStamps-=3;
            return Commit(TEXT("Three stamps exchanged for a shell pendant"));
        }
        if (Index==2)
        {
            if (P.ExtraCrews==3) return TEXT("All four crews are available");
            if (!P.bWorkboat || !P.bCaptain) return TEXT("Register a workboat and hire a captain first");
            if (!Wallet.Spend(CrewPrices[P.ExtraCrews],ESailingFlow::Business)) return Insufficient();
            ++P.ExtraCrews; return Commit(TEXT("New crew ready for a trade route"));
        }
        if (Index==1)
        {
            if (P.Route!=INDEX_NONE && P.AdditionalLines.Num()==RouteCount-1) return TEXT("All four lines are running");
            if (!P.bWorkboat || !P.bCaptain) return TEXT("Register a workboat at the yard and hire a captain at the lounge");
            if (P.Route!=INDEX_NONE && P.AdditionalLines.Num()>=P.ExtraCrews) return TEXT("Hire another captain and workboat at Quay Lounge");
            if (!(P.ManualRoutes & ~P.LicensedRoutes)) return TEXT("Make a round trip on a new route from a harbour office");
            return TEXT("Choose a completed route at the harbour office and buy its licence");
        }
        if (Index!=0) return {};
        if (P.bCaptain) return TEXT("Your captain is ready for a trade route");
        if (!Wallet.Spend(CaptainPrice,ESailingFlow::Business)) return Insufficient();
        P.bCaptain=true; return Commit(TEXT("Captain hired"));
    }
    if (Service==EMeridianService::Gallery)
    {
        if (Index==2)
        {
            if (P.bTraversalKit) return TEXT("Climbing kit equipped · K grapple · G glide");
            if (!Wallet.Spend(TraversalPrice,ESailingFlow::Assets)) return Insufficient();
            P.bTraversalKit=true;
            return Commit(TEXT("Climbing kit equipped · K grapple · G glide"));
        }
        if (Index==0)
        {
            TArray<FString> Collected;
            for (int32 I=0; I<RouteCount; ++I) if (P.RareFinds&(1<<I)) Collected.Add(Loc::String(Finds[I]));
            return Collected.IsEmpty() ? TEXT("Complete a harbour contract to find your first exhibit") : FString::Join(Collected,TEXT(" · "));
        }
        if (Index!=1) return {};
        if (P.GallerySets>0) return TEXT("The archipelago collection is already on display");
        if (P.RareFinds!=RouteMask) return TEXT("Collect a unique find from each of the four routes");
        if (!Wallet.Credit(GalleryReward,ESailingFlow::Port)) return TEXT("Wallet limit reached");
        ++P.GallerySets; P.Influence=FMath::Min(MAX_int32-6,P.Influence)+6;
        return Commit(Loc::Format(TEXT("Collection exhibited · +{0} · +6 influence"),{Money(GalleryReward)}));
    }
    if (Service==EMeridianService::Tower)
    {
        using namespace Sailing::Missions;
        if (Index==PhoneClaim)
        {
            if (P.SurveyStage!=2) return TEXT("No survey report is ready");
            Index=2;
        }
        else if (Index==PhoneAccept)
        {
            if (P.SurveyStage==2) return TEXT("Submit the recorded report first");
            Index=2;
        }
        if (Index>=3 && Index<=5)
        {
            if (Index==5 && P.bPenthouse) return EnterPenthouse(Yacht);
            if (Index==3 && P.CompanyShares>=4) return TEXT("Shipping company fully owned");
            if (Index==4 && P.bResort) return TEXT("East beach resort is open");
            const auto Offer=PhoneOffer(Sailing::Phone::EDeal(int32(Sailing::Phone::EDeal::Stake)+Index-3));
            const int32 Need=Offer.Influence;
            if (P.Influence<Need) return Loc::Format(TEXT("This project requires {0} influence"),{Need});
            if (!Wallet.Spend(Offer.Price,ESailingFlow::Business)) return Insufficient();
            if (Index==3) ++P.CompanyShares;
            else if (Index==4) P.bResort=true;
            else P.bPenthouse=true;
            const FString Notice=Commit(Index==5 ? Loc::String(TEXT("Visit your penthouse")) :
                IncomeQuote(Loc::String(TEXT("Portfolio income")),InvestmentIncome(P)));
            UpdateProjects();
            return Notice;
        }
        if (Index==9)
        {
            if (!CanSurveyHere()) return {};
            P.SurveyStage=2;
            return Commit(TEXT("Survey recorded · E to recall, then I → Tasks to send"));
        }
        if (Index==2)
        {
            if (P.SurveyChapter>=UE_ARRAY_COUNT(Expeditions)) return TEXT("Archipelago survey complete");
            if (P.SurveyStage==2)
            {
                const int32 Reward=ExpeditionRewards[P.SurveyChapter];
                if (!Wallet.Credit(Reward,ESailingFlow::Port)) return TEXT("Wallet limit reached");
                ++P.SurveyChapter;
                P.SurveyStage=0;
                P.Influence=FMath::Min(MAX_int32-8,P.Influence)+8;
                return Commit(Loc::Format(TEXT("Field report accepted · {0} · +8 influence"),{Money(Reward)}));
            }
            const bool Sub=P.SurveyChapter%2==1;
            if (Sub ? !P.bSubmersible : !P.bDrone)
                return Sub ? TEXT("Fit the submersible at the boatyard first") : TEXT("Fit the survey drone at the boatyard first");
            const FString Directions=SurveyDirections(P.SurveyChapter);
            if (P.SurveyStage==1) return Directions;
            P.SurveyStage=1;
            return Commit(Directions);
        }
        if (Index==0) return TEXT("Earn influence from new finds, deliveries and fieldwork");
        if (Index!=1) return {};
        if (P.ProjectStage>=3) return TEXT("The island research projects are complete");
        if (P.Influence<ProjectInfluence[P.ProjectStage]) return Loc::Format(TEXT("This project requires {0} influence"),{ProjectInfluence[P.ProjectStage]});
        if (!Wallet.Spend(ProjectPrices[P.ProjectStage],ESailingFlow::Business)) return Insufficient();
        ++P.ProjectStage;
        FString Result=Commit(TEXT("Project funded. Visit the research terrace on Copper Cay."));
        UpdateProjects();
        return Result;
    }
    if (Service==EMeridianService::Garage)
    {
        if ((Index==4 || Index==5) && (P.bCarAboard || bLiftingCar)) return TEXT("Your 4×4 is on the expedition vessel");
        if (Index==5)
        {
            if (!P.bOffroad) return TEXT("Register a 4×4 at the garage first");
            P.bCarLanded=true; P.CarLandingCm=At(Sailing::Islands::ExpeditionBerth()+FVector2D(-9.,10.),VisitorDeckM+.03); P.LandedYaw=0.;
            const FString Message=Commit(TEXT("Your 4×4 is at the cargo quay beside the davit"));
            bCarRestored=false; AdvanceFleet(Yacht,0);
            return Message;
        }
        const FName ModelName=Index==3 ? TEXT("Buggy") : Index==4 ? TEXT("Offroad") : Index==0 || (Index==2 && !P.bCar) ? TEXT("Taxi") : TEXT("Car");
        auto* Mesh=Asset(ModelName);
        if (!Mesh) return TEXT("The garage vehicle is unavailable");
        bool& Owned=Index==3 ? P.bBuggy : Index==4 ? P.bOffroad : P.bCar;
        const bool bBuying=(Index==1 || Index==3 || Index==4) && !Owned;
        const int32 Price=Index==3 ? BuggyPrice : Index==4 ? OffroadPrice : CarPrice;
        if (bBuying && Wallet.Balance()<Price) return Insufficient();
        auto& Vehicle=Index==4 ? OffroadCar : GarageCar;
        if (!IsValid(Vehicle)) Vehicle=MovingMesh(ModelName,NAME_None,false);
        PlayerCar=Vehicle;
        if (!PlayerCar) return TEXT("The garage vehicle is unavailable");
        if (bBuying)
        {
            if (!Wallet.Spend(Price,ESailingFlow::Assets)) return Insufficient();
            Owned=true;
        }
        const FVector2D Position=Index==2 ? RaceGate(UE_ARRAY_COUNT(RaceBearings)-1) :
            Sailing::Islands::FirstStop(EMeridianService::Garage).Rim(Index==4 ? -1.25 : -1.51,-GarageInset);
        if (Index==4)
        {
            P.bCarLanded=true;
            P.CarLandingCm=At(Position,SampleCoast(OriginM+Position).GroundM+.34);
            P.LandedYaw=44.;
        }
        if ((bBuying || Index==4) && !SaveEconomy(Wallet)) { P=Previous; Wallet.RestoreSnapshot(Checkpoint,Cargo); return TEXT("The transaction could not be saved"); }
        if (bBuying) Audio->Event(TEXT("UI_BuyCar"));
        PlayerCar->SetStaticMesh(Mesh);
        Sailing::SetExplorerObstacle(*PlayerCar);
        PlayerCarSize=Index==3 ? FVector(3.25,1.96,1.66) : Index==4 ? FVector(4.58,1.99,2.01) : FVector(4.47,1.94,1.33);
        DrivenModel=Index==3 ? 1 : Index==4 ? 2 : ModelName==TEXT("Car") ? 0 : INDEX_NONE;
        CarMaxSpeed=Index==3 ? 18. : Index==4 ? 13. : ModelName==TEXT("Car") ? 23. : 14.5;
        CarSlope=Index==3 ? .62 : Index==4 ? .55 : .76;
        CarPosition=At(Position,SampleCoast(OriginM+Position).GroundM+.34);
        CarYaw=44.;
        CarSpeed=0;
        RoadCheckpoint=Index==2 ? 0 : INDEX_NONE;
        RoadStarted=P.Clock;
        Audio->Event(*FString::Printf(TEXT("Engine_%s_Start"),Index==4 ? TEXT("Offroad") : Index==3 ? TEXT("Buggy") : TEXT("Sport")),CarPosition,.34f);
        bDriving=true;
        Yacht.Explorer().DriveView(CarPosition,CarYaw);
        return Index==2 ? TEXT("Race started. Follow the gates around Mango Cay.") : TEXT("WASD   Drive     E   Leave car");
    }
    return {};
}
