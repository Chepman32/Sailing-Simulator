#include "SailingMegaIsland.h"
#include "SailingBodyCollision.h"
#include "SailingMeridianAudio.h"

#include "Components/StaticMeshComponent.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "SailingExplorer.h"
#include "SailingJetSki.h"
#include "SailingPortState.h"
#include "SailingTrial.h"
#include "SailingWallet.h"

using namespace Sailing::Meridian;

namespace
{
const FVector CargoSlot(-1120.,0.,219.);
const FVector Davit(-825.,265.,230.);
const FVector Gangway(-1560.,365.,219.);
FVector PenthouseBase()
{
    const auto& Site=Sailing::Islands::FirstStop(EMeridianService::Tower);
    return FVector(Site.Centre,Site.TowerHeights().Y+Site.TowerSize.Z+.45);
}
constexpr double LiftDuration=5.8;
const FVector OffroadSize(4.58,1.99,2.01);

// Check support under all four tyres and the full cabin envelope before releasing the sling.
TOptional<FVector> QuayLanding(const ASailingJetSki& Ship,const ASailingYachtPawn& Yacht,double AftCm,bool ForCar)
{
    FCollisionQueryParams Trace(SCENE_QUERY_STAT(MeridianCargoLanding),true,&Ship);
    Trace.AddIgnoredActor(&Yacht);
    const auto Pose=Ship.GetActorTransform();
    const FVector Bow=Ship.GetActorForwardVector().GetSafeNormal2D(), Beam=Ship.GetActorRightVector().GetSafeNormal2D();
    for (double Side : {1.,-1.})
        for (double Reach : {810.,920.,1060.})
        {
            const FVector P=Pose.TransformPositionNoScale({AftCm,Side*Reach,260.});
            FHitResult Bed;
            if (!Ship.GetWorld()->LineTraceSingleByChannel(Bed,P+FVector(0,0,265),P-FVector(0,0,270),ECC_Visibility,Trace) ||
                Bed.ImpactNormal.Z<.88 || Bed.ImpactPoint.Z<Yacht.SurfaceHeightM(FVector2D(P)*.01)*100.+58.) continue;
            const FVector Feet=Bed.ImpactPoint+FVector(0,0,3);
            bool Supported=true;
            if (ForCar)
                for (double X : {-170.,170.})
                    for (double Y : {-78.,78.})
                    {
                        const FVector Wheel=Feet+Bow*X+Beam*Y;
                        FHitResult Hit;
                        if (!Ship.GetWorld()->LineTraceSingleByChannel(Hit,Wheel+FVector(0,0,48.),Wheel-FVector(0,0,47.),ECC_Visibility,Trace) ||
                            Hit.ImpactNormal.Z<.88) Supported=false;
                    }
            const FCollisionShape Clearance=ForCar ? FCollisionShape::MakeBox(FVector(232.,102.,90.)) : FCollisionShape::MakeCapsule(32.,82.);
            const FVector Centre=Feet+FVector(0,0,ForCar ? 109. : 92.);
            if (Supported && !Ship.GetWorld()->OverlapBlockingTestByChannel(Centre,FRotator(0,Pose.Rotator().Yaw,0).Quaternion(),ECC_Visibility,Clearance,Trace))
                return Feet;
        }
    return {};
}
}

bool ASailingMegaIsland::ExpeditionAtQuay() const
{
    return Expedition && Expedition->CanDismount() && FVector2D::Distance(LocalXY(Expedition->GetActorLocation()),Sailing::Islands::ExpeditionBerth())<35.;
}

bool ASailingMegaIsland::NearFlightDeck(const USailingExplorer& Explorer) const
{
    if (!Expedition || !Economy || Economy->State.ExpeditionTier<2 || !Economy->State.bDrone || Explorer.Mode()!=ESkipperMode::Shore) return false;
    const FVector Local=Expedition->GetActorTransform().InverseTransformPositionNoScale(Explorer.ShoreFooting());
    return FVector2D::DistSquared(FVector2D(Local),{1090.,0.})<FMath::Square(340.) && Local.Z>438. && Local.Z<580.;
}

FString ASailingMegaIsland::EmbarkExpedition(ASailingYachtPawn& Yacht)
{
    if (!ExpeditionAtQuay() || Yacht.Explorer().Mode()!=ESkipperMode::Shore) return TEXT("Meet your vessel at the cargo quay");
    Yacht.Explorer().Arrive(Yacht,Expedition->GetActorTransform().TransformPositionNoScale(Gangway),true);
    return TEXT("On the expedition deck. The helm is above the central companionway.");
}

bool ASailingMegaIsland::NearLandedCar(const USailingExplorer& Explorer) const
{
    if (!Economy || !Economy->State.bCarLanded || !OffroadCar || bDriving || bLiftingCar || Explorer.Mode()!=ESkipperMode::Shore) return false;
    return FVector::DistSquared(Explorer.GetComponentLocation(),Economy->State.CarLandingCm+FVector(0,0,122.))<FMath::Square(315.);
}

FString ASailingMegaIsland::CranePrompt(const ASailingYachtPawn& Yacht) const
{
    if (!Expedition || !Economy || !Expedition->CanDismount()) return {};
    const auto& E=Yacht.Explorer();
    if (!bDriving && E.Mode()!=ESkipperMode::Shore) return {};
    const FTransform Pose=Expedition->GetActorTransform();
    const FVector Feet=bDriving ? CarPosition : E.ShoreFooting();
    const FVector Local=Pose.InverseTransformPositionNoScale(Feet);
    if (bLiftingCar) return FVector2D::DistSquared(FVector2D(Local),FVector2D(Davit))<FMath::Square(1400.) ? TEXT("Davit moving") : FString();
    const auto& P=Economy->State;
    if (bDriving && PlayerCar==OffroadCar && P.bCarLanded && FMath::Abs(CarSpeed)<.85 && FVector::DistSquared(Feet,Pose.TransformPositionNoScale(Davit))<FMath::Square(1130.))
        return TEXT("E   Sling the 4×4 aboard");
    if (!bDriving && FVector::DistSquared(Local,Davit)<FMath::Square(245.))
    {
        if (P.bCarAboard) return TEXT("E   Lower the 4×4 onto the quay");
        if (P.bCarLanded && FVector::DistSquared(P.CarLandingCm,Pose.TransformPositionNoScale(Davit))<FMath::Square(1130.))
            return TEXT("E   Sling the 4×4 aboard");
    }
    if (!bDriving && FMath::Abs(Local.X-Gangway.X)<210. && Local.Y>215. && Local.Y<1160. && FMath::Abs(Local.Z-Gangway.Z)<190.)
        if (QuayLanding(*Expedition,Yacht,Gangway.X,false)) return Local.Y<490. ? TEXT("E   Step onto the quay") : TEXT("E   Step onto the expedition deck");
    return {};
}

bool ASailingMegaIsland::UseCrane(ASailingYachtPawn& Yacht,USailingWallet& Wallet,FString& Notice)
{
    const FString Action=CranePrompt(Yacht);
    if (Action.IsEmpty()) return false;
    if (bLiftingCar) return true;
    const FTransform Pose=Expedition->GetActorTransform();
    if (Action==TEXT("E   Step onto the expedition deck") || Action==TEXT("E   Step onto the quay"))
    {
        const auto Target=QuayLanding(*Expedition,Yacht,Gangway.X,false);
        if (Target) Yacht.Explorer().Arrive(Yacht,Action==TEXT("E   Step onto the quay") ? *Target : Pose.TransformPositionNoScale(Gangway),true);
        return true;
    }
    auto& P=Economy->State;
    const bool Loading=!P.bCarAboard;
    const auto Landing=QuayLanding(*Expedition,Yacht,CargoSlot.X,true);
    if (!Loading && !Landing) { Notice=TEXT("Bring the davit alongside a clear, level quay"); return true; }
    const auto Previous=P;
    LiftStart=Loading ? (bDriving ? CarPosition : P.CarLandingCm) : Pose.TransformPositionNoScale(CargoSlot);
    LiftEnd=Loading ? Pose.TransformPositionNoScale(CargoSlot) : *Landing;
    P.bCarAboard=Loading;
    P.bCarLanded=!Loading;
    if (!Loading) { P.CarLandingCm=LiftEnd; P.LandedYaw=Pose.Rotator().Yaw; }
    if (!SaveEconomy(Wallet)) { P=Previous; Notice=TEXT("The transaction could not be saved"); return true; }
    if (bDriving)
    {
        StopDriving();
        Yacht.Explorer().Arrive(Yacht,Pose.TransformPositionNoScale(Davit+FVector(0,-120,0)),true);
    }
    bLiftToShip=Loading;
    bLiftingCar=true;
    Audio->Event(TEXT("Veh_DavitLatch"),OffroadCar->GetComponentLocation(),.4f);
    LiftSeconds=0;
    CarYaw=Pose.Rotator().Yaw;
    Notice=TEXT("Davit moving");
    return true;
}

void ASailingMegaIsland::AdvanceFleet(ASailingYachtPawn& Yacht,float Seconds)
{
    auto& P=Economy->State;
    if (P.ExpeditionTier && !Expedition)
    {
        Expedition=Yacht.RegisterExpedition(P.ShipAtM,P.ShipHeading);
        if (Expedition) PreviousShipPose=Expedition->GetActorTransform();
    }
    if ((P.bCarAboard || P.bCarLanded) && !bCarRestored)
    {
        if (!OffroadCar) OffroadCar=MovingMesh(TEXT("Offroad"),NAME_None,false);
        if (OffroadCar)
        {
            OffroadCar->SetWorldTransform(VehiclePose(*OffroadCar,P.CarLandingCm,OffroadSize,FRotator(0,P.LandedYaw,0)));
            Sailing::SetExplorerObstacle(*OffroadCar);
            bCarRestored=true;
        }
    }
    if (P.bCarLanded && bDriving && PlayerCar==OffroadCar && !bLiftingCar)
    { P.CarLandingCm=CarPosition; P.LandedYaw=CarYaw; }
    if (!Expedition) return;
    Expedition->BuildExpeditionDeck(P.ExpeditionTier);
    const auto Pose=Expedition->GetActorTransform();
    P.ShipAtM=FVector2D(Pose.GetLocation())*.01;
    P.ShipHeading=Pose.Rotator().Yaw;
    const auto& E=Yacht.Explorer();
    if (E.Mode()==ESkipperMode::Shore && !PreviousShipPose.Equals(Pose,.01))
    {
        const FVector Feet=E.ShoreFooting(), Local=PreviousShipPose.InverseTransformPositionNoScale(Feet);
        if (FMath::Abs(Local.X)<2070. && FMath::Abs(Local.Y)<450. && Local.Z>181. && Local.Z<800.)
            Yacht.Explorer().CarryOnDeck(PreviousShipPose,Pose);
    }
    PreviousShipPose=Pose;
    Expedition->SetDeckLoad(P.bCarAboard);
    if (bLiftingCar && OffroadCar)
    {
        LiftSeconds+=Seconds;
        const double Phase=FMath::Clamp(LiftSeconds/LiftDuration,0.,1.);
        const FVector Slot=Pose.TransformPositionNoScale(CargoSlot);
        FVector A=bLiftToShip ? LiftStart : Slot,B=bLiftToShip ? Slot : LiftEnd;
        const double High=FMath::Max(A.Z,B.Z)+350.;
        FVector Hanging=FMath::Lerp(A,B,FMath::SmoothStep(.23,.77,Phase));
        Hanging.Z=FMath::Lerp(FMath::Lerp(A.Z,High,FMath::SmoothStep(0.,.27,Phase)),B.Z,FMath::SmoothStep(.73,1.,Phase));
        OffroadCar->SetWorldTransform(VehiclePose(*OffroadCar,Hanging,OffroadSize,FRotator(0,Pose.Rotator().Yaw,0)));
        Expedition->AimDavit(Hanging+FVector(0,0,191.));
        if (Phase>=1.) bLiftingCar=false;
    }
    else if (P.bCarAboard && OffroadCar)
    {
        const FVector Stowed=Pose.TransformPositionNoScale(CargoSlot);
        OffroadCar->SetWorldTransform(VehiclePose(*OffroadCar,Stowed,OffroadSize,Pose.Rotator()));
        Expedition->AimDavit(Pose.TransformPositionNoScale(CargoSlot+FVector(0,0,229.)));
    }
}

FString ASailingMegaIsland::EnterPenthouse(ASailingYachtPawn& Yacht)
{
    if (!bPenthouseBuilt || Yacht.Explorer().Mode()!=ESkipperMode::Shore) return {};
    Yacht.Explorer().Arrive(Yacht,At(PenthouseBase()+FVector(0,2.,.05)),true);
    return TEXT("Signal Cay penthouse");
}

void ASailingMegaIsland::BuildInvestments()
{
    if (!Economy) return;
    const auto& P=Economy->State;
    if (P.CompanyShares==BuiltShares && bResortBuilt==P.bResort && bPenthouseBuilt==P.bPenthouse) return;
    const FVector2D Office=Sailing::Islands::FirstStop(EMeridianService::Port).Rim(-1.15,-7.);
    for (int32 I=BuiltShares; I<P.CompanyShares; ++I)
    {
        const FVector2D Place=Office+FVector2D(I*1.4,0.);
        const FVector Here(Place,SampleCoast(OriginM+Place).GroundM+.75);
        Box(TEXT("Timber"),Here,{1.25,.15,1.5},true);
        Sign(FString::Printf(TEXT("ML / %02d"),I+1),Here+FVector(0,-.10,.1),.19);
    }
    BuiltShares=P.CompanyShares;
    if (P.bResort && !bResortBuilt)
    {
        const FVector2D Centre=Sailing::Islands::FirstStop(EMeridianService::Lounge).Rim(.3,-16.);
        const double Z=SampleCoast(OriginM+Centre).GroundM+.27;
        Box(TEXT("Timber"),FVector(Centre,Z-.12),{22.,11.,.24},true);
        Bar(TEXT("Timber"),FVector(Centre+FVector2D(0.,5.5),Z),FVector(Centre+FVector2D(-3.,8.),SampleCoast(OriginM+Centre+FVector2D(-3.,8.)).GroundM+.15),3.4,.16,true);
        for (int32 I=0; I<4; ++I)
        {
            const FVector Place(Centre+FVector2D(-8.6+I*5.7,.0),Z+.03);
            Model(TEXT("Umbrella"),Place,{3.9,3.9,2.85},I*14,false,36000);
            Model(TEXT("CafeTable"),Place+FVector(0,-1.7,0),{2.31,1.82,1.12},I*7,false,24000);
            Box(TEXT("Timber"),Place+FVector(0,0,1.20),{.11,.11,2.4},true);
        }
        Sign(TEXT("EAST BEACH CLUB"),FVector(Centre+FVector2D(0.,-5.35),Z+.73),.61);
        const FVector2D Pad=Centre+FVector2D(9.,14.);
        const double DeckZ=SampleCoast(OriginM+Pad).GroundM+.38;
        Box(TEXT("Concrete"),FVector(Pad,DeckZ-.17),{13.,12.,.34},true);
        for (double Side : {-1.,1.})
            Box(TEXT("White"),FVector(Pad+FVector2D(0,Side*1.25),DeckZ+.016),{3.4,.24,.03});
        Box(TEXT("White"),FVector(Pad,DeckZ+.016),{.24,2.6,.03});
        Bar(TEXT("Timber"),FVector(Pad+FVector2D(-6.,-4.),DeckZ),FVector(Centre+FVector2D(4.,5.3),Z+.03),2.5,.15,true);
        bResortBuilt=true;
    }
    if (P.bPenthouse && !bPenthouseBuilt)
    {
        const FVector Base=PenthouseBase();
        Box(TEXT("Marble"),Base-FVector(0,0,.13),{14.,11.,.28},true);
        Box(TEXT("White"),Base+FVector(0,-.7,3.46),{14.4,9.7,.32},true);
        for (double X : {-3.5,3.5})
            MountCeilingLamp(Base+FVector(X,-.7,3.30),1050.);
        for (double Side : {-1.,1.})
            Box(TEXT("Window"),Base+FVector(Side*6.86,-.65,1.65),{.16,9.3,3.3},true);
        Box(TEXT("Rail"),Base+FVector(0,-5.4,.54),{14.,.17,1.13},true);
        Model(TEXT("CafeTable"),Base+FVector(3.,-2.8,.02),{2.64,2.2,1.27},24.,false,21000);
        Model(TEXT("Shelves"),Base+FVector(-5.4,-1.1,.03),{.85,2.95,1.82},90.,false,18000);
        for (int32 I=0; I<4; ++I)
            Model(TEXT("Coastal_Boulder"),Base+FVector(-5.37,-2.+I*.59,1.84),{.34,.31,.38+I*.05},I*21.,false,12000);
        InteriorVolumes.Emplace(Base+FVector(-6.8,-5.3,0.),Base+FVector(6.8,4.1,3.3));
        const FVector Return=Base+FVector(0,3.,1.28);
        Box(TEXT("LightWarm"),Return+FVector(0,.16,-.56),{.47,.22,.44});
        const FVector2D Landing=Sailing::Islands::FirstStop(EMeridianService::Tower).Rim(-1.62,-10.);
        Points.Add({At(Return),At(Landing,SampleCoast(OriginM+Landing).GroundM+.04),EUse::Lift});
        bPenthouseBuilt=true;
    }
    for (const auto& Entry : Batches) Entry.Value->BuildTreeIfOutdated(false,true);
}
