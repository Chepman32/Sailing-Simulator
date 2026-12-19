#include "SailingJetSki.h"
#include "SailingBodyCollision.h"
#include "SailingCanvasText.h"
#include "SailingChart.h"
#include "SailingLocalization.h"
#include "SailingPlayerController.h"
#include "SailingWeather.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/Canvas.h"
#include "Engine/CanvasRenderTarget2D.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/World.h"
#include "SailingTrial.h"
#include "SailingExplorer.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
constexpr double StepSeconds = 1. / 60.;
constexpr double MinimumDepthCm = 40.;
constexpr double HalfHullCm = 132.;

struct FBerth
{
    const TCHAR* Name;
    FVector2D PositionM;
    double Yaw;
    const TCHAR* Model;
    double SeatHeightCm;
};

// The separate harbour quay and the beaches facing the pass in CoralPassLayout.
const FBerth Berths[] = {
    {TEXT("Long Cay"), {213.37, 103.21}, -154.2, TEXT("Futurealiti"), 55.},
    {TEXT("Cloud Head"), {421.12, -308.82}, 143.7, TEXT("Rwb"), 66.},
    {TEXT("East Cay"), {615.85, 187.49}, -163.1, TEXT("Cm21"), 64.},
    {TEXT("Outer Cay"), {980.50, -205.22}, 168.2, TEXT("Collection01"), 74.},
    {TEXT("South Cay"), {-173.46, 164.12}, -43.4, TEXT("Collection02"), 74.},
    {TEXT("Light Cay"), {231.83, -111.79}, 154.3, TEXT("Collection03"), 74.},
    {TEXT("Volcano"), {706.92, -1575.20}, 114.2, TEXT("Collection04"), 74.},
    {TEXT("Harbour quay"), {458.9, -131.}, -90., TEXT("Collection05"), 74.}
};
}

ASailingJetSki::ASailingJetSki()
{
    Body = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Watercraft"));
    SetRootComponent(Body);
    Body->SetMobility(EComponentMobility::Movable);
    Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    static ConstructorHelpers::FObjectFinderOptional<UMaterialInterface> Display(TEXT("/Game/Coastal/Materials/M_CraftChart.M_CraftChart"));
    ChartMaterial=Display.Get();

    if (HasAnyFlags(RF_ClassDefaultObject))
    {
        AvailableModels.Reserve(UE_ARRAY_COUNT(Berths));
        for (const FBerth& Site : Berths)
        {
            const FString Path = FString::Printf(TEXT("/Game/Coastal/Meshes/JetSkis/%s/SM_JetSki%s.SM_JetSki%s"),
                Site.Model, Site.Model, Site.Model);
            ConstructorHelpers::FObjectFinder<UStaticMesh> Model(*Path);
            AvailableModels.Add(Model.Object);
        }
    }
}

void ASailingJetSki::SpawnFleet(ASailingYachtPawn& Yacht, TArray<TObjectPtr<ASailingJetSki>>& Fleet)
{
    FActorSpawnParameters Spawn;
    Spawn.Owner = &Yacht;
    Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    const auto& Models = GetDefault<ASailingJetSki>()->AvailableModels;
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(Berths); ++Index)
    {
        const FBerth& Site = Berths[Index];
        if (!Models.IsValidIndex(Index) || !Models[Index]) continue;
        auto* Ski = Yacht.GetWorld()->SpawnActor<ASailingJetSki>(
            FVector(Site.PositionM * 100., 0.), FRotator(0., Site.Yaw, 0.), Spawn);
        if (!Ski) continue;
        Ski->Berth = FName(Site.Name);
        Ski->Body->SetStaticMesh(Models[Index]);
        Sailing::SetExplorerObstacle(*Ski->Body);
        Ski->SeatHeightCm = Site.SeatHeightCm;
        Ski->PositionM = Site.PositionM;
        Ski->Motion.YawRad = FMath::DegreesToRadians(Site.Yaw);
        for (int32 Offset = 0; Offset < 5 && !Ski->HasWaterClearance(); ++Offset)
            Ski->PositionM += Ski->Motion.Bow() * 2.;
        Ski->StepPose(Yacht, 0.);
        Ski->ShowPose(1.);
        Fleet.Add(Ski);
    }
}

FVector ASailingJetSki::Seat() const
{
    if (IsExpedition()) return GetActorTransform().TransformPositionNoScale({345.,0.,436.});
    if (IsTender()) return GetActorTransform().TransformPositionNoScale({-TenderSizeM.X*20.,0.,85.});
    if (bMotoryacht) return HelmHull->GetComponentTransform().TransformPosition({-18.,24.73,76.});
    return GetActorTransform().TransformPositionNoScale({-38., 0., SeatHeightCm});
}

ASailingJetSki* ASailingJetSki::SpawnHarbourLaunch(ASailingYachtPawn& Yacht,UStaticMesh* Model,FVector2D BerthM)
{
    if (!Model) return nullptr;
    FActorSpawnParameters Spawn;
    Spawn.Owner=&Yacht;
    auto* Boat=Yacht.GetWorld()->SpawnActor<ASailingJetSki>(FVector(BerthM*100.,0.),FRotator(0,90,0),Spawn);
    if (!Boat) return nullptr;
    Boat->bLaunch=true;
    Boat->Berth=TEXT("Shipwright Cay");
    Boat->SeatHeightCm=96.;
    Boat->PositionM=BerthM;
    Boat->Motion.YawRad=UE_HALF_PI;
    auto* Hull=NewObject<UStaticMeshComponent>(Boat);
    Hull->SetupAttachment(Boat->Body);
    Hull->SetStaticMesh(Model);
    Sailing::SetExplorerObstacle(*Hull);
    const FBox Bounds=Model->GetBoundingBox();
    const bool bAcross=Bounds.GetSize().Y>Bounds.GetSize().X;
    const FQuat Heading(FVector::UpVector,bAcross ? -UE_HALF_PI : 0.);
    const FVector Scale=(bAcross ? FVector(245.,680.,208.) : FVector(680.,245.,208.))/Bounds.GetSize().ComponentMax(FVector(1.));
    const FVector Waterline(Bounds.GetCenter().X,Bounds.GetCenter().Y,Bounds.Min.Z+.29*Bounds.GetSize().Z);
    Hull->SetRelativeTransform(FTransform(Heading,-Heading.RotateVector(Waterline*Scale),Scale));
    Hull->RegisterComponent();
    Boat->HelmHull=Hull;
    Boat->StepPose(Yacht,0.);
    Boat->ShowPose(1.);
    Boat->FitNavigation();
    return Boat;
}

ASailingJetSki* ASailingJetSki::SpawnMotoryacht(ASailingYachtPawn& Yacht,UStaticMesh* Model,
    FVector2D BerthM,double Heading,FVector SizeM,double DraftM)
{
    if (!Model) return nullptr;
    FActorSpawnParameters Spawn;
    Spawn.Owner=&Yacht;
    auto* Boat=Yacht.GetWorld()->SpawnActor<ASailingJetSki>(FVector(BerthM*100.,0.),FRotator(0,Heading,0),Spawn);
    if (!Boat) return nullptr;
    Boat->bMotoryacht=true;
    if (Model->GetFName()!=TEXT("SM_MarinaYacht")) Boat->TenderSizeM=SizeM;
    Boat->Berth=Boat->VesselName();
    Boat->PositionM=BerthM;
    Boat->Motion.YawRad=FMath::DegreesToRadians(Heading);
    auto* Hull=NewObject<UStaticMeshComponent>(Boat);
    Hull->SetupAttachment(Boat->Body);
    Hull->SetStaticMesh(Model);
    Sailing::SetExplorerObstacle(*Hull);
    const FBox Bounds=Model->GetBoundingBox();
    const FVector Scale=SizeM*100./Bounds.GetSize().ComponentMax(FVector(1.));
    const FVector Bottom(Bounds.GetCenter().X,Bounds.GetCenter().Y,Bounds.Min.Z);
    Hull->SetRelativeTransform(FTransform(FQuat::Identity,-Bottom*Scale-FVector(0,0,DraftM*100.),Scale));
    Hull->RegisterComponent();
    Boat->HelmHull=Hull;
    Boat->StepPose(Yacht,0.);
    Boat->ShowPose(1.);
    Boat->FitNavigation();
    return Boat;
}

void ASailingJetSki::FitNavigation()
{
    if (IsTender() || !ChartMaterial || !HelmHull) return;
    const FName Slot(bMotoryacht ? TEXT("MarinaYacht_14") : TEXT("Launch_4"));
    const int32 Index=HelmHull->GetMaterialIndex(Slot);
    if (Index==INDEX_NONE) return;
    NavigationChart=UCanvasRenderTarget2D::CreateCanvasRenderTarget2D(this,UCanvasRenderTarget2D::StaticClass(),256,128);
    if (!NavigationChart) return;
    NavigationChart->ClearColor=FLinearColor(.019f,.044f,.062f);
    NavigationChart->OnCanvasRenderTargetUpdate.AddDynamic(this,&ASailingJetSki::PaintNavigation);
    NavigationSurface=UMaterialInstanceDynamic::Create(ChartMaterial,this);
    // Map the actual screen rectangles in the imported mesh coordinates.
    const FLinearColor U=bMotoryacht ? FLinearColor(0,1.f/17.302f,0,-16.0773f/17.302f) :
        FLinearColor(-1.f/30.004f,0,0,-49.9801f/30.004f);
    const FLinearColor V=bMotoryacht ? FLinearColor(-1.f/8.1358f,0,0,32.1567f/8.1358f) :
        FLinearColor(0,-1.f/18.018f,0,40.0102f/18.018f);
    NavigationSurface->SetVectorParameterValue(TEXT("Horizontal"),U);
    NavigationSurface->SetVectorParameterValue(TEXT("Vertical"),V);
    NavigationSurface->SetTextureParameterValue(TEXT("NavigationChart"),NavigationChart);
    HelmHull->SetMaterial(Index,NavigationSurface);
}

void ASailingJetSki::PaintNavigation(UCanvas* Canvas,int32 Width,int32 Height)
{
    const auto* Yacht=Cast<ASailingYachtPawn>(GetOwner());
    const auto* Player=Yacht ? Yacht->GetController<ASailingPlayerController>() : nullptr;
    if (!Canvas || !Player) return;
    const auto& Chart=Player->ChartView();
    FSailingChart::DrawMeridianInset(*Canvas,{4.,4.},Height-8.,PositionM,Motion.Bow(),Chart.WaypointPosition());
    const int32 Bearing=FMath::RoundToInt(FMath::RadiansToDegrees(Motion.YawRad)+360.)%360;
    const auto Font=Sailing::Localization::Font(TEXT("Bold"),19);
    const double X=Height+8.;
    const FLinearColor Ink(.43,.89,.83);
    Sailing::DrawCanvasText(*Canvas,FString::Printf(TEXT("%03d°"),Bearing),{X,26.},Font,Ink,Width-X-4.);
    Sailing::DrawCanvasText(*Canvas,FString::Printf(TEXT("%.1f kn"),Motion.SpeedMps()*Sailing::KnotsPerMps),
        {X,67.},Font,Ink,Width-X-4.);
}

FVector ASailingJetSki::HelmControl() const
{
    if (IsTender()) return Seat()+GetActorForwardVector()*42.;
    // Wheel centres measured in the imported mesh frames.
    return HelmHull->GetComponentTransform().TransformPosition(bMotoryacht ? FVector(11.4,24.73,85.) : FVector(-65.,22.,106.));
}

bool ASailingJetSki::AimsAtHelm(FVector Eye,FVector Forward) const
{
    if (!HelmHull || !CanDismount()) return false;
    const FVector Control=HelmControl();
    const FVector To=Control-Eye;
    const double Distance=To.Size();
    if (Distance<1. || Distance>(bMotoryacht ? 225. : 475.) ||
        FVector::DotProduct(Forward,To/Distance)<.965) return false;
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(VesselHelmReach),true);
    FHitResult Hit;
    if (GetWorld()->LineTraceTestByChannel(Eye,Control,ECC_Visibility,Query)) return false;
    return !GetWorld()->LineTraceSingleByChannel(Hit,Eye,Control,ECC_Pawn,Query) ||
        (Hit.GetComponent()==HelmHull && Distance-Hit.Distance<=23.);
}

bool ASailingJetSki::MotoryachtDeckFooting(FHitResult& Floor) const
{
    if (!bMotoryacht) return false;
    const FTransform Hull=HelmHull->GetComponentTransform();
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(MotoryachtDeck),true);
    for (const FVector2D Spot : {FVector2D(-98.,4.),FVector2D(-65.,-8.),FVector2D(-43.,-17.)})
        if (HelmHull->LineTraceComponent(Floor,Hull.TransformPosition(FVector(Spot,67.)),
            Hull.TransformPosition(FVector(Spot,35.)),Query) && Floor.ImpactNormal.Z>.68)
            return true;
    return false;
}

bool ASailingJetSki::HasWaterClearance() const
{
    return HasWaterClearance(PositionM, Motion.Bow());
}

bool ASailingJetSki::HasWaterClearance(FVector2D AtM, FVector2D Bow) const
{
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(JetSkiDepth), true, this);
    const double HalfLength=IsExpedition() ? 1830. : IsTender() ? TenderSizeM.X*46. : bMotoryacht ? 536. : bLaunch ? 319. : HalfHullCm;
    for (double Along : {-HalfLength, 0., HalfLength})
    {
        const FVector2D At = AtM * 100. + Bow * Along;
        if (IsExpedition())
        {
            const FVector2D Beam(-Bow.Y,Bow.X);
            for (double Offset : {-365.,365.})
                if (GetWorld()->LineTraceTestByChannel(FVector(At+Beam*Offset,165.),FVector(At+Beam*Offset,-185.),ECC_Visibility,Query)) return false;
        }
        else if (GetWorld()->LineTraceTestByChannel(FVector(At,115.),FVector(At,IsTender() ? -55. : bMotoryacht ? -94. : bLaunch ? -75. : -MinimumDepthCm),ECC_Visibility,Query)) return false;
    }
    return true;
}

void ASailingJetSki::SetRidden(bool bValue)
{
    bRidden = bValue;
    if (bMotoryacht && bRidden) bLeftBerth=true;
    SetInput(0., 0.);
    if (!bRidden) Motion.Jet = 0.;
}

void ASailingJetSki::Advance(ASailingYachtPawn& Yacht, float Dt)
{
    const FTransform OldPose=GetActorTransform();
    if (bRidden || Motion.SpeedMps() > .045 || FMath::Abs(Motion.YawRate) > .01)
    {
        Accumulator += FMath::Min(double(Dt), .12);
        const FCollisionQueryParams Query(SCENE_QUERY_STAT(JetSkiHull), true, this);
        const FCollisionShape Hull = FCollisionShape::MakeBox(IsExpedition() ? FVector(1820.,395.,93.) : IsTender() ? FVector(TenderSizeM.X*46.,TenderSizeM.Y*44.,40.) : bMotoryacht ? FVector(535.,154.,57.) : bLaunch ? FVector(326.,113.,43.) : FVector(145.,60.,27.));
        while (Accumulator >= StepSeconds)
        {
            Accumulator -= StepSeconds;
            const double PreviousYaw=Motion.YawRad;
            if (IsExpedition())
            {
                Motion.Jet=FMath::FInterpConstantTo(Motion.Jet,Throttle,StepSeconds,.34);
                const double Demand=Motion.Jet*(Motion.Jet>=0. ? (bDeckLoad ? 9.3 : 10.4) : 2.9);
                const double Surge=FMath::FInterpConstantTo(Motion.SurgeMps(),Demand,StepSeconds,bDeckLoad ? .62 : .77);
                Motion.YawRate=FMath::FInterpTo(Motion.YawRate,Steering*(.018+.115*FMath::Clamp(FMath::Abs(Surge)/5.,0.,1.))*(Surge<-.12 ? -1. : 1.),StepSeconds,.65);
                Motion.YawRad=FMath::UnwindRadians(Motion.YawRad+Motion.YawRate*StepSeconds);
                Motion.VelocityMps=Motion.Bow()*Surge;
            }
            else if (bMotoryacht) Motion.Advance(Throttle*.74,Steering*.58,StepSeconds);
            else Motion.Advance(Throttle, Steering, StepSeconds);
            if (!bRidden) Motion.VelocityMps *= FMath::Exp(-3.8 * StepSeconds);
            FVector2D Next = PositionM + Motion.VelocityMps * StepSeconds;
            const bool bTurning=!FMath::IsNearlyEqual(Motion.YawRad,PreviousYaw,1.e-6);
            if (!bTurning && Next.Equals(PositionM, .0001))
            {
                StepPose(Yacht, StepSeconds);
                continue;
            }

            // Sweep the full beam through the waterline even in a trough.
            // The three keel soundings alone miss the corners while turning.
            const double WaterZ=GetActorLocation().Z+20.;
            const double Z=FMath::Clamp(WaterZ,45.,70.);
            FVector Extent=Hull.GetBox();
            Extent.Z+=FMath::Abs(WaterZ-Z);
            const FCollisionShape SweptHull=FCollisionShape::MakeBox(Extent);
            const FQuat OldHeading(FVector::UpVector,PreviousYaw);
            const FQuat Heading(FVector::UpVector, Motion.YawRad);
            const auto Blocked=[&](FVector2D To)
            {
                return !HasWaterClearance(To,Motion.Bow()) ||
                    (bTurning && GetWorld()->OverlapBlockingTestByChannel(FVector(To*100.,Z),Heading,ECC_Visibility,SweptHull,Query)) ||
                    GetWorld()->SweepTestByChannel(FVector(PositionM*100.,Z),FVector(To*100.,Z),
                        OldHeading,ECC_Visibility,SweptHull,Query);
            };
            bool bBlocked=Blocked(Next);
            if (bBlocked && bTurning)
            {
                // While casting off, a stern touching the dock can act as a
                // pivot. Validate both the slide and the new orientation.
                const FVector2D Turn=Motion.Bow()-FVector2D(OldHeading.GetAxisX());
                Next+=Turn*(Extent.X*.01*FMath::Sign(Motion.SurgeMps()));
                bBlocked=Blocked(Next);
            }
            if (bBlocked)
            {
                Motion.VelocityMps = FVector2D::ZeroVector;
                Motion.YawRad=PreviousYaw;
                Motion.YawRate=0.;
            }
            else PositionM = Next;
            StepPose(Yacht, StepSeconds);
        }
        ShowPose(Accumulator / StepSeconds);
    }
    else
    {
        StepPose(Yacht, Dt);
        ShowPose(1.);
    }
    if (bMotoryacht && Yacht.Explorer().StandingOn(*HelmHull))
        Yacht.Explorer().CarryOnStreet(OldPose,GetActorTransform());
    const double Time=GetWorld()->GetTimeSeconds();
    if (NavigationChart && Time>=NextChartUpdate && FVector::DistSquared(Yacht.WorldFocus(),GetActorLocation())<FMath::Square(1800.))
    {
        NextChartUpdate=Time+.2;
        if (const auto* Player=Yacht.GetController<ASailingPlayerController>())
            if (const auto* Weather=Player->WorldWeather())
                NavigationSurface->SetScalarParameterValue(TEXT("DisplayLuminance"),FMath::Lerp(1.1f,.58f,Weather->NightWeight()));
        NavigationChart->FastUpdateResource();
    }
}

FVector2D ASailingJetSki::WaterlineSizeM() const
{
    if (IsExpedition()) return {34.,8.};
    if (IsTender()) return FVector2D(TenderSizeM);
    if (bMotoryacht) return {10.3,3.2};
    if (bLaunch) return {5.84,2.0};
    return {2.4,1.};
}

void ASailingJetSki::StepPose(const ASailingYachtPawn& Yacht, double Dt)
{
    const FVector2D Bow = Motion.Bow();
    const FVector2D Beam(-Bow.Y, Bow.X);
    auto Frame=Yacht.SeaFrame();
    // Each fixed step samples the surface at its own time, including frames
    // in which the renderer advances by two or three simulation steps.
    if (Dt==StepSeconds) Frame.TimeS-=Accumulator;
    const auto Height = [&](FVector2D At) { return Yacht.RenderedSurfaceHeightM(At,Frame); };
    const FVector2D Waterline=WaterlineSizeM();
    const double Length=Waterline.X, Width=Waterline.Y;
    const double Fore = Height(PositionM + Bow * (Length*.5)), Aft = Height(PositionM - Bow * (Length*.5));
    const double Left = Height(PositionM - Beam * (Width*.5)), Right = Height(PositionM + Beam * (Width*.5));
    const double Plane = IsExpedition() ? 0. : Motion.Planing();
    const double Pitch = FMath::RadiansToDegrees(FMath::Atan2(Fore - Aft, Length));
    const double Roll = FMath::RadiansToDegrees(FMath::Atan2(Left - Right, Width));
    const double Trim = IsExpedition() ? (bDeckLoad ? .51 : .16)+.36*Motion.Jet : FMath::Max(0., Motion.Jet) * FMath::Lerp(7., 2.6, Plane);
    const double Rise = 100. * ((Fore + Aft + Left + Right) * .25 + .15 * Plane);
    PreviousPose = CurrentPose;
    FVector Target(Rise, FMath::Clamp(Pitch + Trim, -18., 18.), FMath::Clamp(Roll + Motion.BankDegrees, -32., 32.));
    FVector State(CurrentPose.GetLocation().Z, CurrentPose.Rotator().Pitch, CurrentPose.Rotator().Roll);
    if (Dt > 0.)
    {
        // Exact critically damped response to the four contact points. The
        // planing hull bridges short crests while retaining sustained turn bank.
        const double Rates[] = {8.5, 6.5, 5.8};
        for (int32 Axis = 0; Axis < 3; ++Axis)
        {
            const double Rate = Rates[Axis], Attenuation = FMath::Exp(-Rate * Dt);
            const double Offset = State[Axis]-Target[Axis];
            const double Slope = SuspensionVelocity[Axis]+Rate*Offset;
            State[Axis] = Target[Axis]+(Offset+Slope*Dt)*Attenuation;
            SuspensionVelocity[Axis] = (SuspensionVelocity[Axis]-Rate*Slope*Dt)*Attenuation;
        }
    }
    else State = Target;
    const FRotator Pose(State.Y, FMath::RadiansToDegrees(Motion.YawRad), State.Z);
    CurrentPose = FTransform(Pose, FVector(PositionM*100., State.X));
    if (Dt <= 0.) PreviousPose = CurrentPose;
}

void ASailingJetSki::ShowPose(double Alpha)
{
    FTransform Display;
    Display.Blend(PreviousPose, CurrentPose, FMath::Clamp(Alpha, 0., 1.));
    SetActorLocationAndRotation(Display.GetLocation(), Display.GetRotation());
}

bool ASailingJetSki::CanArrive(const ASailingYachtPawn& Yacht, FVector2D At) const
{
    if (!HasWaterClearance(At, Motion.Bow())) return false;
    const FVector Waterline(At*100., Yacht.SurfaceHeightM(At)*100.+20.);
    return !GetWorld()->OverlapBlockingTestByChannel(Waterline, FQuat(FVector::UpVector,Motion.YawRad),
        ECC_Visibility, FCollisionShape::MakeBox(IsExpedition() ? FVector(1850.,420.,120.) : IsTender() ? FVector(TenderSizeM.X*48.,TenderSizeM.Y*47.,45.) : bMotoryacht ? FVector(541.,162.,62.) : bLaunch ? FVector(333.,121.,67.) : FVector(153.,66.,55.)),
        FCollisionQueryParams(SCENE_QUERY_STAT(JetSkiArrival),false,this));
}

void ASailingJetSki::Arrive(const ASailingYachtPawn& Yacht, FVector2D At)
{
    PositionM = At;
    const double Heading = Motion.YawRad;
    Motion = {};
    Motion.YawRad = Heading;
    SetInput(0.,0.);
    Accumulator = 0.;
    SuspensionVelocity = FVector::ZeroVector;
    StepPose(Yacht,0.);
    ShowPose(1.);
}
