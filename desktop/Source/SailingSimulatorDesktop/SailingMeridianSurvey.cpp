#include "SailingMegaIsland.h"
#include "SailingMeridianAudio.h"

#include "Components/StaticMeshComponent.h"
#include "SailingExplorer.h"
#include "SailingHarbourFX.h"
#include "SailingJetSki.h"
#include "SailingPortState.h"
#include "SailingPortMissions.h"
#include "SailingLocalization.h"
#include "SailingTrial.h"

using namespace Sailing::Meridian;

FString Sailing::Missions::SurveyTitle(int32 Chapter)
{
    static constexpr const TCHAR* Titles[]={
        TEXT("Skipper Cay pier"),TEXT("Shipwright channel"),TEXT("Signal Cay spire"),TEXT("Long Cay reef")
    };
    return Chapter>=0 && Chapter<UE_ARRAY_COUNT(Titles) ? Sailing::Localization::String(Titles[Chapter]) : FString();
}

FString Sailing::Missions::SurveyDirections(int32 Chapter)
{
    // Facing the bow, the drone station is on the left and the sub on the right.
    static constexpr const TCHAR* Instructions[]={
        TEXT("E at left bow to fly the drone. At the mark fly 5–55 m high, press E."),
        TEXT("E at right bow to launch the sub. Dive to 6 m at the mark, press E."),
        TEXT("E at left bow to fly the drone. At the spire fly at 110 m, press E."),
        TEXT("E at right bow to launch the sub. Dive to 2 m at the reef, press E.")
    };
    return Chapter>=0 && Chapter<UE_ARRAY_COUNT(Instructions) ? Sailing::Localization::String(Instructions[Chapter]) : FString();
}

TOptional<FVector2D> ASailingMegaIsland::ResearchLocation() const
{
    if (!Economy || Economy->State.SurveyStage!=1) return {};
    switch (Economy->State.SurveyChapter)
    {
    case 0: return OriginM+Sailing::Islands::FirstStop(EMeridianService::Port).Pier();
    case 1: return OriginM+Sailing::Islands::ExpeditionBerth()-FVector2D(0.,25.);
    case 2: return OriginM+Sailing::Islands::FirstStop(EMeridianService::Tower).Rim(1.6,-16.);
    // The south reef drops to ten metres here, with launch clearance around the station.
    case 3: return Outposts[0].Position+FVector2D(8,-18);
    default: return {};
    }
}

bool ASailingMegaIsland::CanSurveyHere() const
{
    const auto Site=ResearchLocation();
    if (!SurveyCraft || !Site || bSubsea!=(Economy->State.SurveyChapter%2==1)) return false;
    const FVector Position=SurveyPosition*.01;
    if (FVector2D::DistSquared(FVector2D(Position),*Site)>FMath::Square(Sailing::Missions::SurveyRadiusM(bSubsea))) return false;
    if (bSubsea) return Position.Z<=(Economy->State.SurveyChapter==1 ? -6. : -2.);
    if (Economy->State.SurveyChapter==2)
    {
        const auto& Spire=Sailing::Islands::FirstStop(EMeridianService::Tower);
        const double Base=Spire.TowerHeights().Y;
        return Position.Z>=Base+Spire.TowerSize.Z*.35 && Position.Z<=Base+Spire.TowerSize.Z*.9;
    }
    const double Above=Position.Z-FMath::Max(0.,SampleCoast(*Site).GroundM);
    return Above>=5. && Above<=55.;
}

TOptional<bool> ASailingMegaIsland::DeckSurveyStation(const USailingExplorer& Explorer) const
{
    if (!Economy || Explorer.Mode()!=ESkipperMode::Deck) return {};
    const FVector2D Feet(Explorer.ShoreFooting());
    for (const bool Sub : {false,true})
        if ((Sub ? Economy->State.bSubmersible : Economy->State.bDrone) &&
            FVector2D::DistSquared(Feet,FVector2D(270.,Sub ? 191. : -191.))<FMath::Square(115.)) return Sub;
    return {};
}

void ASailingMegaIsland::FitSurveyStations(ASailingYachtPawn& Yacht)
{
    for (int32 I=0; I<2; ++I)
    {
        if (SurveyStations[I] || !(I==0 ? Economy->State.bDrone : Economy->State.bSubmersible)) continue;
        auto* Cabinet=MovingMesh(TEXT("Cube"),TEXT("Rail"),false);
        if (!Cabinet) continue;
        Cabinet->AttachToComponent(Yacht.GetRootComponent(),FAttachmentTransformRules::KeepRelativeTransform);
        const double Side=I==0 ? -1. : 1.;
        const FVector Feet(270.,Side*245.,0.);
        Cabinet->SetRelativeLocation(Feet+FVector(0,0,Yacht.DeckFloor(Feet,245.)+42.));
        Cabinet->SetRelativeScale3D({.48,.28,.84});
        SurveyStations[I]=Cabinet;
        if (auto* Screen=MovingMesh(TEXT("Cube"),I==0 ? TEXT("LightGreen") : TEXT("LightWarm"),false))
        {
            Screen->AttachToComponent(Cabinet,FAttachmentTransformRules::KeepRelativeTransform);
            Screen->SetRelativeTransform(FTransform(FRotator(0,0,Side*10.),FVector(0,-Side*51.,23.),FVector(.76,.055,.30)));
        }
    }
}

FString ASailingMegaIsland::LaunchSurvey(ASailingYachtPawn& Yacht,bool bSubmersible)
{
    const auto Operator=Yacht.Explorer().Mode();
    if (SurveyCraft || (Operator!=ESkipperMode::Deck && Operator!=ESkipperMode::Shore)) return {};
    const FVector2D Harbour=Sailing::Islands::NearestPier(LocalXY(Yacht.WorldFocus())).Pier()+FVector2D(16.,-16.);
    FVector Start=Operator==ESkipperMode::Deck ? Yacht.GetActorTransform().TransformPosition(FVector(270., bSubmersible ? 810. : -560.,310.)) :
        At(Harbour,4.);
    const bool FlightDeck=!bSubmersible && NearFlightDeck(Yacht.Explorer());
    if (FlightDeck) Start=Expedition->GetActorTransform().TransformPositionNoScale({1120.,0.,708.});
    const double Surface=Yacht.SurfaceHeightM(FVector2D(Start)*.01)*100.;
    if (bSubmersible) Start.Z=Surface-180.;
    FCollisionQueryParams Query(SCENE_QUERY_STAT(MeridianDeployment),true,&Yacht);
    const double Radius=bSubmersible ? 76. : 35.;
    if (GetWorld()->OverlapBlockingTestByChannel(Start,FQuat::Identity,ECC_Visibility,FCollisionShape::MakeSphere(Radius),Query))
        return TEXT("The deployment area is obstructed");
    if (bSubmersible)
    {
        FHitResult Floor;
        if (GetWorld()->LineTraceSingleByChannel(Floor,FVector(Start.X,Start.Y,Surface+400.),Start-FVector(0,0,Radius),ECC_Visibility,Query))
            return TEXT("Move into deeper water before deployment");
    }
    auto* Craft=MovingMesh(bSubmersible ? TEXT("Submersible") : TEXT("SurveyDrone"),NAME_None,false);
    if (!Craft || !Craft->GetStaticMesh()) return TEXT("Survey craft unavailable");
    SurveyCraft=Craft;
    bSubsea=bSubmersible;
    SurveyBase=Start;
    SurveyPosition=Start;
    if (bSubmersible) Audio->Event(TEXT("Veh_SubLaunch"),Start,.49f);
    SurveyVelocity=FVector::ZeroVector;
    SurveyHeading=FlightDeck ? Expedition->GetActorRotation().Yaw : Operator==ESkipperMode::Deck ? Yacht.GetActorRotation().Yaw : -35.;
    CarInput=FVector2D::ZeroVector;
    VerticalInput=0;
    AdvanceSurvey(Yacht,0);
    return TEXT("WASD   Pilot     Space / C   Elevation     E   Survey or recall");
}

void ASailingMegaIsland::AdvanceSurvey(ASailingYachtPawn& Yacht,float Seconds)
{
    const double Dt=FMath::Clamp(double(Seconds),0.,.10);
    SurveyHeading=FRotator::NormalizeAxis(SurveyHeading+CarInput.Y*(bSubsea ? 54. : 85.)*Dt);
    const FRotator Attitude(0,SurveyHeading,0);
    const FVector Forward=Attitude.Vector();
    const FVector Demand=Forward*CarInput.X*(bSubsea ? 650. : 2200.)+FVector::UpVector*VerticalInput*(bSubsea ? 280. : 690.);
    SurveyVelocity+=(Demand-SurveyVelocity)*(1.-FMath::Exp(-Dt*(bSubsea ? 1.6 : 3.5)));
    FVector Next=SurveyPosition+SurveyVelocity*Dt;
    const FVector2D FromBase=FVector2D(Next-SurveyBase).GetClampedToMaxSize(100.*Sailing::Missions::SurveyReachM);
    Next.X=SurveyBase.X+FromBase.X;
    Next.Y=SurveyBase.Y+FromBase.Y;
    const double Surface=Yacht.SurfaceHeightM(FVector2D(Next)*.01)*100.;
    Next.Z=bSubsea ? FMath::Clamp(Next.Z,-32000.,Surface-120.) : FMath::Clamp(Next.Z,Surface+110.,23500.);
    FCollisionQueryParams Trace(SCENE_QUERY_STAT(MeridianSurveyHull),true,&Yacht);
    Trace.AddIgnoredComponent(SurveyCraft.Get());
    FHitResult Hull;
    if (GetWorld()->SweepSingleByChannel(Hull,SurveyPosition,Next,FQuat::Identity,ECC_Visibility,
        FCollisionShape::MakeSphere(bSubsea ? 75. : 29.),Trace))
    {
        if (!Hull.bStartPenetrating) SurveyPosition=Hull.Location+Hull.Normal*2.;
        SurveyVelocity=FVector::VectorPlaneProject(SurveyVelocity,Hull.Normal);
    }
    else SurveyPosition=Next;
    if (!bSubsea && HarbourFX)
    {
        FVector Ground=FVector(SurveyPosition.X,SurveyPosition.Y,Surface);
        FHitResult Land;
        const bool bLand=GetWorld()->LineTraceSingleByChannel(Land,SurveyPosition,SurveyPosition-FVector(0,0,700.),ECC_Visibility,Trace) && Land.ImpactPoint.Z>Surface;
        if (bLand) Ground=Land.ImpactPoint;
        if (!bLand || Land.GetComponent()->ComponentHasTag(TEXT("IslandTerrain")))
            HarbourFX->RotorWash(Ground,(SurveyPosition.Z-Ground.Z)*.01,!bLand,Dt);
    }
    const FVector Size=bSubsea ? FVector(3.3,1.85,1.58) : FVector(1.26,1.12,.36);
    const FVector Bottom=SurveyPosition-FVector::UpVector*Size.Z*50.;
    SurveyCraft->SetWorldTransform(VehiclePose(*SurveyCraft,Bottom,Size,Attitude));
    const FVector Lens=SurveyPosition-Forward*(bSubsea ? 435. : 198.)+FVector::UpVector*(bSubsea ? 96. : 63.);
    FHitResult Camera;
    const bool bWall=GetWorld()->SweepSingleByChannel(Camera,SurveyPosition,Lens,FQuat::Identity,ECC_Camera,FCollisionShape::MakeSphere(12.),Trace);
    FVector Eye=bWall ? Camera.Location : Lens;
    if (bSubsea) Eye.Z=FMath::Min(Eye.Z,Surface-17.);
    Yacht.Explorer().SurveyView(Eye,SurveyHeading,float(FMath::Max(0.,(Surface-Eye.Z)*.01)));
}

void ASailingMegaIsland::RecallSurvey(ASailingYachtPawn& Yacht)
{
    if (!SurveyCraft) return;
    SurveyCraft->DestroyComponent();
    SurveyCraft=nullptr;
    VerticalInput=0;
    CarInput=FVector2D::ZeroVector;
    Yacht.Explorer().ReturnFromSurvey(Yacht);
}
