#include "SailingTrial.h"
#include "SailingSandFlow.h"
#include "SailingVoyageState.h"
#include "SailingVoyageSession.h"
#include "SailingWallet.h"
#include "Engine/GameInstance.h"
#include "SailingSpray.h"
#include "SailingWake.h"
#include "SailingBodyCollision.h"
#include "SailingIslandCoast.h"
#include "SailingMegaIsland.h"
#include "SailingMeridianAudio.h"
#include "SailingArchipelago.h"
#include "SailingMarineTraffic.h"
#include "SailingCrabs.h"
#include "SailingFinds.h"
#include "SailingSeabed.h"
#include "SailingEncounter.h"
#include "SailingExplorer.h"
#include "SailingHandTools.h"
#include "SailingJetSki.h"
#include "SailingEntryBubbles.h"

#include "Camera/CameraComponent.h"
#include "Camera/CameraActor.h"
#include "Camera/PlayerCameraManager.h"
#include "SailingHullComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/OverlapResult.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "Kismet/GameplayStatics.h"
#include "KismetProceduralMeshLibrary.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/ScopeLock.h"
#include "PhysicsProxy/SingleParticlePhysicsProxy.h"
#include "Physics/Experimental/PhysScene_Chaos.h"
#include "PBDRigidsSolver.h"
#include "ProceduralMeshComponent.h"
#include "Engine/Texture2D.h"
#include "SailingPlayerController.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
constexpr double CmPerM = 100.0;
constexpr double MooringProbeInterval = .15;
constexpr double MooringStagingDistanceM = 4.2;

double NearerBow(double Course, double Heading)
{
    return FMath::Abs(FMath::UnwindRadians(Course - Heading)) <= UE_DOUBLE_HALF_PI ?
        FMath::UnwindRadians(Course) : FMath::UnwindRadians(Course + UE_DOUBLE_PI);
}
constexpr int32 SeaCells = 128;
constexpr double CellM = 0.36;
constexpr double SeaRadiusM = 20.16;
constexpr double FootCellM = .10;
// Resolve the waterline along the near hull without increasing the distance
// to the first offshore ring. The outer half gains spacing progressively
// with a continuous first derivative. The CPU contact sampler uses this
// same mapping and the same triangle diagonal as the displacement mesh.
double WaterCoordinate(int32 Index)
{
    constexpr int32 Half=SeaCells/2;
    constexpr double Growth=.0013;
    constexpr double Remaining=SeaRadiusM-Half*(FootCellM+Growth*Half);
    const double Offset=Index-Half;
    const double N=FMath::Abs(Offset);
    const double Outer=FMath::Max(0.,2.*N/Half-1.);
    return FMath::Sign(Offset)*(N*(FootCellM+Growth*N)+Remaining*Outer*Outer*(.5+.5*Outer));
}
// Keep only the centre patch under the eye. Four quadrants meeting at the
// camera leave all four eligible for the expensive displacement passes.
constexpr int32 NearTileCount = 3 * 3;
constexpr int32 SeaTileCount = NearTileCount + 8 * 2;
int32 SeaTileAt(const FVector& Center)
{
    const double X = Center.X, Y = Center.Y;
    const double Radius = FMath::Max(FMath::Abs(X), FMath::Abs(Y)) / CmPerM;
    if (Radius <= SeaRadiusM)
    {
        const auto Axis = [](double Cm) {
            constexpr double HalfWidth = 2.8 * CmPerM;
            return Cm < -HalfWidth ? 0 : Cm > HalfWidth ? 2 : 1;
        };
        return Axis(X) + 3 * Axis(Y);
    }
    const int32 Quadrant = (X < 0 ? 1 : 0) + (Y < 0 ? 2 : 0);
    const int32 Octant = 2 * Quadrant + (FMath::Abs(X) > FMath::Abs(Y) ? 1 : 0);
    return NearTileCount + Octant + (Radius > 65. ? 8 : 0);
}
constexpr double ChasePitch = -4.4;
constexpr double ChaseYawOffset = -46.0;
constexpr float CloseChaseCm = 3730;
constexpr float WideChaseCm = 5040;
constexpr float MaxLookPitch = 84.f;
constexpr float MaxArmPitch = -2.f;

UMaterialInterface* FindTrialMaterial(const TCHAR* Path)
{
    ConstructorHelpers::FObjectFinderOptional<UMaterialInterface> Material(Path, LOAD_Quiet | LOAD_NoWarn);
    return Material.Get();
}

void BuildHullMesh(UProceduralMeshComponent& Mesh)
{
    constexpr int32 Sides = 20;
    constexpr double X[] = { -545, -510, -430, -300, -100, 100, 290, 410, 500, 550 };
    constexpr double Width[] = { 0, 39, 55, 59, 62, 61, 54, 38, 18, 0 };
    constexpr double Height[] = { 0, 38, 57, 66, 68, 67, 60, 44, 29, 0 };
    constexpr double CenterZ[] = { 34, 16, 10, 8, 8, 8, 13, 23, 33, 51 };
    TArray<FVector> Vertices, Normals;
    TArray<int32> Indices;
    for (double HullY : { -190.0, 190.0 })
    {
        const int32 Base = Vertices.Num();
        for (int32 Row = 0; Row < UE_ARRAY_COUNT(X); ++Row)
        {
            for (int32 Side = 0; Side < Sides; ++Side)
            {
                const double Angle = 2.0 * UE_DOUBLE_PI * Side / Sides;
                const double Cos = FMath::Cos(Angle);
                const double Sin = FMath::Sin(Angle);
                Vertices.Emplace(X[Row], HullY + Width[Row] * Cos, CenterZ[Row] + Height[Row] * Sin);
                const double End = Row == 0 ? -1.0 : (Row == UE_ARRAY_COUNT(X) - 1 ? 1.0 : 0.0);
                Normals.Add(FVector(End, Cos, Sin).GetSafeNormal());
                if (Row + 1 < UE_ARRAY_COUNT(X))
                {
                    const int32 A = Base + Row * Sides + Side;
                    const int32 B = Base + Row * Sides + (Side + 1) % Sides;
                    Indices.Append({ A, A + Sides, B, B, A + Sides, B + Sides });
                }
            }
        }
    }
    Mesh.CreateMeshSection_LinearColor(0, Vertices, Indices, Normals, {}, {}, {}, false);
}

void BuildSailMesh(UProceduralMeshComponent& Mesh)
{
    constexpr int32 Rows = 14;
    TArray<FVector> Vertices;
    TArray<FVector2D> UVs;
    TArray<int32> Indices;
    for (int32 Row = 0; Row <= Rows; ++Row)
    {
        const int32 Segments = Rows - Row;
        const double V = static_cast<double>(Row) / Rows;
        const int32 Base = Vertices.Num();
        for (int32 Col = 0; Col <= Segments; ++Col)
        {
            const double U = Segments > 0 ? static_cast<double>(Col) / Segments : 0.0;
            const double Belly = 62.0 * FMath::Sin(UE_DOUBLE_PI * 0.5 * U) * (1.0 - V);
            Vertices.Emplace(-418.0 * U * (1.0 - V) - 27.0 * V, Belly, 845.0 * V);
            UVs.Emplace(U * (1.0 - V), V);
            if (Col < Segments)
            {
                const int32 A = Base + Col;
                const int32 B = A + Segments + 1;
                Indices.Append({ A, B, A + 1 });
                if (Col + 1 < Segments)
                {
                    Indices.Append({ A + 1, B, B + 1 });
                }
            }
        }
    }
    TArray<FVector> Normals;
    TArray<FProcMeshTangent> Tangents;
    UKismetProceduralMeshLibrary::CalculateTangentsForMesh(Vertices, Indices, UVs, Normals, Tangents);
    Mesh.CreateMeshSection_LinearColor(0, Vertices, Indices, Normals, UVs, {}, Tangents, false);
}
}

ASailingYachtPawn::ASailingYachtPawn()
{
    MarineTraffic=CreateDefaultSubobject<USailingMarineTraffic>(TEXT("Marine traffic"));
    CoastalFinds = CreateDefaultSubobject<USailingFinds>(TEXT("Beach and seabed finds"));
    Seabed = CreateDefaultSubobject<USailingSeabed>(TEXT("Seabed terrain"));
    ShoreCrabs=CreateDefaultSubobject<USailingCrabs>(TEXT("Littoral crabs"));
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.TickGroup = TG_PostPhysics;
    bAsyncPhysicsTickEnabled = true;

    Hull = CreateDefaultSubobject<USailingHullComponent>(TEXT("HullCollision"));
    SetRootComponent(Hull);

    static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
    static ConstructorHelpers::FObjectFinderOptional<UStaticMesh> DetailedYacht(TEXT("/Game/Coastal/Meshes/SM_Catamaran.SM_Catamaran"), LOAD_Quiet | LOAD_NoWarn);
    static ConstructorHelpers::FObjectFinderOptional<UStaticMesh> DetailedRig(TEXT("/Game/Coastal/Meshes/SM_CatamaranRig.SM_CatamaranRig"), LOAD_Quiet | LOAD_NoWarn);
    static ConstructorHelpers::FObjectFinderOptional<UStaticMesh> ForeSail(TEXT("/Game/Coastal/Meshes/SM_CatamaranJib.SM_CatamaranJib"), LOAD_Quiet | LOAD_NoWarn);
    static ConstructorHelpers::FObjectFinderOptional<UStaticMesh> Helmsman(TEXT("/Game/Coastal/Meshes/SM_Skipper.SM_Skipper"), LOAD_Quiet | LOAD_NoWarn);
    UMaterialInterface* Gelcoat = FindTrialMaterial(TEXT("/Game/Materials/M_TrialGelcoat.M_TrialGelcoat"));
    UMaterialInterface* Teak = FindTrialMaterial(TEXT("/Game/Materials/M_TrialTeak.M_TrialTeak"));
    UMaterialInterface* Fabric = FindTrialMaterial(TEXT("/Game/Materials/M_TrialFabric.M_TrialFabric"));
    const bool bDetailed = DetailedYacht.Get() && DetailedRig.Get();
    const auto Part = [this](FName Name, USceneComponent* Parent, UStaticMesh* Shape,
        UMaterialInterface* Material, FVector Center, FVector Scale)
    {
        UStaticMeshComponent* Mesh = CreateDefaultSubobject<UStaticMeshComponent>(Name);
        Mesh->SetupAttachment(Parent);
        Mesh->SetStaticMesh(Shape);
        Mesh->SetMaterial(0, Material);
        Mesh->SetRelativeLocation(Center);
        Mesh->SetRelativeScale3D(Scale);
        Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        return Mesh;
    };

    HullVisual = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("TwinHulls"));
    HullVisual->SetupAttachment(Hull);
    HullVisual->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    HullVisual->SetMaterial(0, Gelcoat);
    Part(TEXT("Deck"), Hull, Cube.Object, Teak, { -94, 0, 66 }, { 6.20, 4.22, 0.19 })->SetHiddenInGame(bDetailed);
    Part(TEXT("Cabin"), Hull, Cube.Object, Gelcoat, { -20, 0, 108 }, { 2.55, 2.58, 0.74 })->SetHiddenInGame(bDetailed);
    Part(TEXT("Mast"), Hull, Cylinder.Object, Gelcoat, { 58, 0, 552 }, { 0.12, 0.12, 9.88 })->SetHiddenInGame(bDetailed);
    Catamaran = Part(TEXT("Catamaran"), Hull, DetailedYacht.Get(), nullptr, FVector::ZeroVector, FVector::OneVector);
    SkipperModel = Part(TEXT("Skipper"), Hull, Helmsman.Get(), nullptr, FVector::ZeroVector, FVector::OneVector);
    SkipperView = CreateDefaultSubobject<USailingExplorer>(TEXT("SkipperView"));
    HandTools = CreateDefaultSubobject<USailingHandTools>(TEXT("HandTools"));
    SkipperView->SetupAttachment(Hull);
    Bubbles = CreateDefaultSubobject<USailingEntryBubbles>(TEXT("WaterEntryBubbles"));
    Bubbles->SetupAttachment(Hull);
    Jib = Part(TEXT("Jib"), Hull, ForeSail.Get(), nullptr, FVector::ZeroVector, FVector::OneVector);

    Boom = CreateDefaultSubobject<USceneComponent>(TEXT("Gooseneck"));
    Boom->SetupAttachment(Hull);
    Boom->SetRelativeLocation(bDetailed ? FVector(165.365, 0, 322.334) : FVector(58, 0, 153));
    Part(TEXT("Boom"), Boom, Cube.Object, Gelcoat, { -204, 0, 0 }, { 4.30, 0.12, 0.12 })->SetHiddenInGame(bDetailed);
    Rig = Part(TEXT("CatamaranRig"), Boom, DetailedRig.Get(), nullptr, FVector::ZeroVector, FVector::OneVector);
    MainSail = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Mainsail"));
    MainSail->SetupAttachment(Boom);
    MainSail->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    MainSail->SetMaterial(0, Fabric);

    ChaseArm = CreateDefaultSubobject<USpringArmComponent>(TEXT("ChaseArm"));
    ChaseArm->SetupAttachment(Hull);
    ChaseArm->SetUsingAbsoluteRotation(true);
    ChaseArm->SetRelativeRotation(FRotator(ChasePitch, ChaseYawOffset, 0));
    ChaseArm->TargetOffset = FVector(0, 0, 150);
    ChaseArm->TargetArmLength = CloseChaseCm;
    ChaseArm->ProbeSize = 28.f;
    ChaseArm->bEnableCameraLag = true;
    ChaseArm->CameraLagSpeed = 5.f;
    ChaseArm->CameraLagMaxDistance = 165.f;
    ChaseArm->bEnableCameraRotationLag = false;
    ChaseCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("ChaseCamera"));
    ChaseCamera->SetupAttachment(ChaseArm, USpringArmComponent::SocketName);
    ChaseCamera->SetFieldOfView(61.0f);

    HelmCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("HelmCamera"));
    HelmCamera->SetupAttachment(Hull);
    HelmCamera->SetRelativeLocation(bDetailed ? FVector(-442, 193, 323) : FVector(-273, 155, 226));
    HelmCamera->SetRelativeRotation(FRotator(-3.0, 0.0, 0.0));
    HelmCamera->SetAutoActivate(false);
    HelmCamera->SetFieldOfView(88.0f);

    const auto Lamp = [this](FName Name, FVector Position, FLinearColor Color, float Radius)
    {
        UPointLightComponent* Light = CreateDefaultSubobject<UPointLightComponent>(Name);
        Light->SetupAttachment(Hull);
        Light->SetRelativeLocation(Position);
        Light->SetIntensityUnits(ELightUnits::Lumens);
        Light->SetAttenuationRadius(Radius);
        Light->SetSourceRadius(5);
        Light->SetCastShadows(false);
        Light->SetLightColor(Color);
        Light->SetIntensity(0);
        return Light;
    };
    CockpitLamp = Lamp(TEXT("CockpitLamp"), {-340, 10, 255}, {1.0f, 0.56f, 0.27f}, 520);
    PortLamp = Lamp(TEXT("PortLamp"), {430, -203, 148}, {1.0f, 0.017f, 0.006f}, 260);
    StarboardLamp = Lamp(TEXT("StarboardLamp"), {430, 200, 148}, {0.01f, 0.67f, 0.22f}, 260);
}

void ASailingYachtPawn::BeginPlay()
{
    Super::BeginPlay();
    // A GameInstance outlives OpenLevel, including its wallet and hold.
    if (Sailing::UsesVoyageSlots(GetWorld()))
        if (auto* Wallet=GetGameInstance()->GetSubsystem<USailingWallet>()) Wallet->BeginVoyage();
    bCoralPass = GetWorld()->GetMapName().EndsWith(TEXT("CoralPass"));
    if (bCoralPass)
    {
        City=GetWorld()->SpawnActor<ASailingMegaIsland>(Sailing::Meridian::At(FVector2D::ZeroVector),FRotator::ZeroRotator);
        if (City) City->Build();
    }
    if (TActorIterator<ASailingSea> Sea{GetWorld()}; Sea)
    {
        SurfaceForSampling=*Sea;
        Sea->AddTickPrerequisiteActor(this);
    }
    for (TActorIterator<ASailingWake> Wake(GetWorld()); Wake; ++Wake)
        Wake->AddTickPrerequisiteActor(this);
    auto Coast=MakeShared<Sailing::FShoreMap,ESPMode::ThreadSafe>(*GetWorld());
    if (City) City->FinishVegetation(*Coast);
    {
        FScopeLock Lock(&HelmMutex);
        ShoreMap=MoveTemp(Coast);
    }
    Hull->SetSimulatePhysics(true);
    Hull->BodyInstance.SetMaxAngularVelocityInRadians(3.f,false);
    if (bCoralPass)
    {
        Hull->SetPhysicsLinearVelocity(GetActorForwardVector() * (345.0 * Sailing::CruisingSpeedScale));
    }
    ChaseArm->SetWorldRotation(FRotator(ChasePitch, GetActorRotation().Yaw + ChaseYawOffset, 0));
    ViewYaw = ChaseYawOffset;
    ViewPitch = ChasePitch;
    ViewDistanceCm = FParse::Param(FCommandLine::Get(), TEXT("SailingWide")) ? WideChaseCm : CloseChaseCm;
    ChaseArm->TargetArmLength = ViewDistanceCm;
    if (FParse::Param(FCommandLine::Get(), TEXT("SailingHelm")))
    {
        View = EYachtView::Helm;
        RecenterView();
    }
    ActivateView();
    if (!Catamaran->GetStaticMesh() || !Rig->GetStaticMesh())
    {
        BuildHullMesh(*HullVisual);
        BuildSailMesh(*MainSail);
    }
    if (bCoralPass)
    {
        ASailingJetSki::SpawnFleet(*this, JetSkiFleet);
        MarineTraffic->Launch(*this);
        if (City) City->RegisterMotoryachts(*this);
    }
    Seabed->Populate(bCoralPass);
    ShoreCrabs->Populate();
}

void ASailingYachtPawn::EndPlay(const EEndPlayReason::Type Reason)
{
    if (Reason == EEndPlayReason::Destroyed)
    {
        for (ASailingJetSki* Ski : JetSkiFleet)
            if (IsValid(Ski)) Ski->Destroy();
        if (IsValid(City)) City->Destroy();
    }
    JetSkiFleet.Reset();
    Super::EndPlay(Reason);
}

void ASailingYachtPawn::SetDeckLights(float Strength)
{
    CockpitLamp->SetIntensity(Strength * 125.0f);
    PortLamp->SetIntensity(Strength * 32.0f);
    StarboardLamp->SetIntensity(Strength * 30.0f);
}

void ASailingYachtPawn::SetSurfaceWetness(float Wetness)
{
    // The hull finish and both sailcloth meshes read slot zero in their materials.
    Catamaran->SetCustomPrimitiveDataFloat(0,Wetness);
    Rig->SetCustomPrimitiveDataFloat(0,Wetness);
    Jib->SetCustomPrimitiveDataFloat(0,Wetness);
}

void ASailingYachtPawn::SetRudder(double Value)
{
    Helm.Rudder = FMath::Clamp(Value, -1.0, 1.0);
    bKeyboardRudder = false;
}

void ASailingYachtPawn::SetThrottle(double Value)
{
    if (MooringInProgress()) return;
    if (Helm.Mooring.Active() && !Helm.Mooring.bReleasing && !FMath::IsNearlyZero(Value))
    {
        ReleaseMooring();
        if (!Helm.Mooring.bReleasing) return;
        // A direct lever command selects its own gear, including astern.
        Helm.bEngineOn = true;
    }
    Helm.Throttle = FMath::Clamp(Value, -1.0, 1.0);
}

void ASailingYachtPawn::SetEngineRunning(bool bRunning)
{
    if (bRunning && MooringInProgress()) return;
    if (bRunning && Helm.Mooring.Active())
    {
        ReleaseMooring();
        if (!Helm.Mooring.bReleasing) return;
    }
    if (bRunning && !Helm.bEngineOn && FMath::Abs(Helm.Throttle) <= 0.08)
    {
        SetThrottle(0.12);
    }
    Helm.bEngineOn = bRunning;
}

void ASailingYachtPawn::DriveHelm(float DeltaSeconds, int32 Steering, int32 Throttle, int32 Ease)
{
    if (MooringInProgress()) return;
    if (Helm.Mooring.Active() && !Helm.Mooring.bReleasing && !Throttle) return;
    constexpr double RudderRate = 6.5;
    constexpr double RudderCenteringRate = 8.0;
    if (Steering != 0)
    {
        Helm.Rudder = FMath::Clamp(Helm.Rudder + Steering * DeltaSeconds * RudderRate, -1.0, 1.0);
        bKeyboardRudder = true;
    }
    else if (bKeyboardRudder)
    {
        Helm.Rudder = FMath::FInterpConstantTo(Helm.Rudder, 0.0, DeltaSeconds, RudderCenteringRate);
        bKeyboardRudder = Helm.Rudder != 0;
    }
    SetThrottle(Helm.Throttle + Throttle * DeltaSeconds * 1.25);
    if (Ease != 0)
    {
        if (Helm.bAutoTrim)
        {
            Helm.SheetEase = (FMath::RadiansToDegrees(ReadSail().SheetAngleRad) - 7.0) / 80.0;
            Helm.bAutoTrim = false;
        }
        Helm.SheetEase = FMath::Clamp(Helm.SheetEase + Ease * DeltaSeconds * 0.35, 0.0, 1.0);
    }
}

const TCHAR* ASailingYachtPawn::ViewName() const
{
    switch (View)
    {
    case EYachtView::Helm: return TEXT("Helm");
    case EYachtView::Orbit: return TEXT("Orbit");
    case EYachtView::Drone: return TEXT("Drone");
    default: return TEXT("Chase");
    }
}

void ASailingYachtPawn::ActivateView()
{
    const bool bAtHelm = UsingHelmEye();
    SkipperModel->SetOwnerNoSee(bAtHelm);
    SkipperModel->SetCastHiddenShadow(bAtHelm && !SkipperView->Away());
    if (SkipperView->Away())
    {
        ChaseCamera->SetActive(false);
        HelmCamera->SetActive(false);
        return;
    }
    ChaseCamera->SetActive(!bAtHelm);
    HelmCamera->SetActive(bAtHelm);
}

TOptional<FVector> ASailingYachtPawn::FindTravelSpot(FVector2D PinM, bool* OutOnFoot) const
{
    const auto Mode = SkipperView->Mode();
    if (Mode==ESkipperMode::RoadCar || Mode==ESkipperMode::SurveyCraft || Mode==ESkipperMode::Gangway ||
        Mode==ESkipperMode::PierLadder || Mode==ESkipperMode::PierMantle) return {};
    if (OutOnFoot) *OutOnFoot=false;
    const bool bWalking = Mode == ESkipperMode::Deck || Mode == ESkipperMode::Shore;
    const bool bSwimming = Mode == ESkipperMode::Swim;
    const auto* Ski = SkipperView->MountedJetSki();
    const FVector2D Bow(GetActorForwardVector().GetSafeNormal2D());
    const FQuat Heading = FRotator(0.,GetActorRotation().Yaw,0.).Quaternion();
    FCollisionQueryParams Query(SCENE_QUERY_STAT(SailingArrival),true,this);
    const auto Try = [&](FVector2D P) -> TOptional<FVector>
    {
        const FVector Water(P*100., SurfaceHeightM(P)*100.);
        if (Mode != ESkipperMode::Helm)
        {
            const FVector Local = GetActorTransform().InverseTransformPosition(Water);
            if (FMath::Abs(Local.X)<720. && FMath::Abs(Local.Y)<360.) return {};
        }
        FHitResult Hit;
        const bool bGround = GetWorld()->LineTraceSingleByChannel(Hit, FVector(Water.X,Water.Y,100000.),
            FVector(Water.X,Water.Y,-15000.), ECC_Visibility,Query);
        // A top-down trace also hits roofs, railings and freight. Only a real
        // shore or the walking surface of a pier can support an arrival.
        if (bWalking || (bSwimming && bGround && Hit.ImpactPoint.Z>=Water.Z-15.))
        {
            if (!bGround || Hit.ImpactPoint.Z<Water.Z-15. || Hit.ImpactNormal.Z<.82) return {};
            const auto SafeFloor=[](const FHitResult& Floor)
            {
                FName Name;
                return Floor.GetComponent() && (Floor.GetComponent()->ComponentHasTag(TEXT("ClimbablePierDeck")) ||
                    (Sailing::Seabed::NaturalSurface(Floor,Name) && Name!=TEXT("SM_Volcano") &&
                     Name!=TEXT("SM_Boulder") && Name!=TEXT("SM_CoastRocks")));
            };
            if (!SafeFloor(Hit)) return {};
            const FVector Feet=Hit.ImpactPoint;
            const auto Body=FCollisionShape::MakeCapsule(33.,89.);
            for (auto Channel : {ECC_Pawn,ECC_Visibility})
                if (GetWorld()->OverlapBlockingTestByChannel(Feet+FVector(0,0,96),FQuat::Identity,
                    Channel,Body,Query)) return {};
            // Require room for the first step in every direction, even on a cliff.
            for (const FVector Offset : {FVector(65,0,0),FVector(-65,0,0),FVector(0,65,0),FVector(0,-65,0)})
            {
                FHitResult Side;
                const FVector At=Feet+Offset;
                if (!GetWorld()->LineTraceSingleByChannel(Side,At+FVector(0,0,42),At-FVector(0,0,42),
                    ECC_Visibility,Query) || !SafeFloor(Side) || Side.ImpactNormal.Z<.72) return {};
            }
            if (OutOnFoot) *OutOnFoot=true;
            return Feet;
        }
        if (bSwimming && GetWorld()->SweepTestByChannel(Water+FVector(0,0,300),Water-FVector(0,0,120),
            FQuat::Identity,ECC_Pawn,FCollisionShape::MakeSphere(44.),Query)) return {};
        const double Depth = Mode == ESkipperMode::Helm ? 170. : Ski ? 80. : 165.;
        if (bGround && Hit.ImpactPoint.Z > FMath::Min(0.,Water.Z)-Depth) return {};
        if (Ski && !Ski->CanArrive(*this,P)) return {};
        if (Mode == ESkipperMode::Helm)
        {
            if (ShoreMap && ShoreMap->AtHull(P,Bow).ClearanceM < 2.) return {};
            if (GetWorld()->OverlapBlockingTestByChannel(Water,Heading,Hull->GetCollisionObjectType(),
                FCollisionShape::MakeBox(FVector(595,300,100)),Query)) return {};
        }
        return Water;
    };
    if (auto Spot = Try(PinM)) return Spot;
    for (const double Radius : {2.,5.,10.,18.,32.,55.,90.,145.,230.,360.,540.,800.,1200.,1800.})
    {
        for (int32 I=0; I<24; ++I)
        {
            const double Angle = I*UE_TWO_PI/24.;
            if (auto Spot=Try(PinM+Radius*FVector2D(FMath::Cos(Angle),FMath::Sin(Angle)))) return Spot;
        }
    }
    return {};
}

bool ASailingYachtPawn::TravelTo(FVector ApprovedSpot)
{
    bool bOnFoot=false;
    const auto Spot = FindTravelSpot(FVector2D(ApprovedSpot)*.01,&bOnFoot);
    if (!Spot || FVector::DistSquared2D(*Spot,ApprovedSpot)>1.) return false;
    if (SkipperView->Away())
    {
        SkipperView->Arrive(*this,*Spot,bOnFoot);
    }
    else
    {
        const FRotator Heading(0,GetActorRotation().Yaw,0);
        if (!SetActorLocationAndRotation(*Spot+FVector(0,0,12),Heading,false,nullptr,ETeleportType::TeleportPhysics)) return false;
        Helm.Mooring={};
        SetRudder(0);
        SetThrottle(0);
        Hull->SetPhysicsLinearVelocity(FVector::ZeroVector);
        Hull->SetPhysicsAngularVelocityInRadians(FVector::ZeroVector);
        Hull->WakeRigidBody();
        Impacts = {};
        const uint32 NextRevision = WakeTrail.Revision+1;
        WakeTrail = {};
        WakeTrail.Revision = NextRevision;
        for (int32 Side=0; Side<2; ++Side) { BowWater[Side]={}; LastBowClearance[Side]=0.; }
        FScopeLock Lock(&HelmMutex);
        PhysicsTraffic = MarineTraffic->Field();
        PhysicsHelm = Helm;
        PhysicsImpacts = Impacts;
        bResetPhysicsTravel.store(true);
        bRefloatRequested.store(false);
    }
    ++TravelSerial;
    bVoyageEvent=true;
    return true;
}

void ASailingYachtPawn::PrepareToLeaveHelm()
{
    bCinematic = false;
    SetRudder(0);
    SetEngineRunning(false);
    SetThrottle(0);
    Helm.AnchorM = FVector2D(GetActorLocation()) * .01;
    Catamaran->SetCollisionResponseToAllChannels(ECR_Ignore);
    Catamaran->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
    Catamaran->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
    Catamaran->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
}

void ASailingYachtPawn::UpdateExplorerView()
{
    Helm.bHoveTo = SkipperView->Away();
    if (!Helm.bHoveTo) Catamaran->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    SkipperModel->SetVisibility(!Helm.bHoveTo);
    ActivateView();
}

void ASailingYachtPawn::ToggleExplorer()
{
    if (SkipperView->Incapacitated() || MooringInProgress()) return;
    if (MooringInterrupted())
    {
        Berthing = EBerthing::Idle;
        MooringDrive = {};
    }
    if (SkipperView->Away())
    {
        if (City) { City->RecallSurvey(*this); City->StopDriving(); }
        SkipperView->Return();
    }
    else
    {
        PrepareToLeaveHelm();
        if (Helm.Mooring.Active() && !Helm.Mooring.bReleasing) SkipperView->BoardAtHelm(*this);
        else SkipperView->Leave(*this,*HelmCamera);
    }
    UpdateExplorerView();
}

bool ASailingYachtPawn::MooringInProgress() const
{
    return Berthing != EBerthing::Idle && (Berthing != EBerthing::Stopped ||
        !Sailing::MooringAtRest(FVector2D(GetVelocity()) * .01, Hull->GetPhysicsAngularVelocityInRadians().Z));
}

bool ASailingYachtPawn::MooringInterrupted() const
{
    return Berthing == EBerthing::Stopping || Berthing == EBerthing::Stopped;
}

Sailing::FMooringPose ASailingYachtPawn::MooringPose() const
{
    return {FVector2D(GetActorLocation()) * .01, FMath::DegreesToRadians(GetActorRotation().Yaw)};
}

bool ASailingYachtPawn::MooringLegClear(Sailing::FMooringPose From, Sailing::FMooringPose To) const
{
    const double Turn = FMath::UnwindRadians(To.HeadingRad - From.HeadingRad);
    const double Distance = FVector2D::Distance(From.PositionM, To.PositionM);
    const int32 Segments = FMath::Max(1, FMath::CeilToInt(FMath::Max(Distance / 3., FMath::Abs(Turn) / FMath::DegreesToRadians(9.))));
    if (Segments > 40) return false;

    const auto DepthClear = [&](Sailing::FMooringPose Pose)
    {
        return Sailing::Meridian::SampleCoast(Pose.PositionM).GroundM <= -2. &&
            (!ShoreMap || ShoreMap->AtHull(Pose.PositionM, Pose.Bow()).ClearanceM >= .85);
    };
    if (!DepthClear(From)) return false;

    const FVector Body = Hull->EnvelopeCm();
    const FQuat Tilt = FQuat(FVector::UpVector, -FMath::DegreesToRadians(GetActorRotation().Yaw)) * GetActorQuat();
    const FVector Tilted = Tilt.GetAxisX().GetAbs() * Body.X + Tilt.GetAxisY().GetAbs() * Body.Y + Tilt.GetAxisZ().GetAbs() * Body.Z;
    const FVector Extent = Body.ComponentMax(Tilted);
    const double TiltRoom = 10., TurnRoom = FVector2D(Extent).Size() * FMath::Abs(Turn) / (2. * Segments);
    const double Z = GetActorLocation().Z;
    const double Low = FMath::Min(-110., Z - Extent.Z - 25.), High = FMath::Max(110., Z + Extent.Z + 25.);
    const FVector BoxExtent(Extent.X + TiltRoom + TurnRoom, Extent.Y + TiltRoom + TurnRoom, (High - Low) * .5);
    const FCollisionShape Shape = FCollisionShape::MakeBox(BoxExtent);
    const double CentreZ = (High + Low) * .5;
    FCollisionQueryParams Query(SCENE_QUERY_STAT(SailingMooringRoute), false, this);
    FVector Start(From.PositionM * CmPerM, CentreZ);
    // At rest the padded box can overlap timber even though the rounded
    // pontoons are outside it. Permit braking in place and a straight push
    // off that face. Keep the full sweep for piles, other boats and turns.
    if (ShoreMap && Distance<=5. && FMath::Abs(Turn)<FMath::DegreesToRadians(4.))
    {
        const auto Pier=ShoreMap->AtPier(From.PositionM,From.Bow());
        const double Away=FVector2D::DotProduct(To.PositionM-From.PositionM,Pier.Seaward);
        if (Pier.ClearanceM>=-.12 && Pier.ClearanceM<1.25 &&
            (Distance<.10 || Away>.9*Distance))
        {
            TArray<FOverlapResult> Touching;
            GetWorld()->OverlapMultiByChannel(Touching,Start,FQuat(FVector::UpVector,From.HeadingRad),
                ECC_PhysicsBody,Shape,Query);
            for (const auto& Hit : Touching)
                if (const auto* Part=Hit.GetComponent(); Part &&
                    (Part->ComponentHasTag(TEXT("PierFender")) || Part->ComponentHasTag(TEXT("ClimbablePierDeck"))))
                    Query.AddIgnoredComponent(Part);
        }
    }
    for (int32 I = 1; I <= Segments; ++I)
    {
        const double Fraction = double(I) / Segments;
        const Sailing::FMooringPose End{FMath::Lerp(From.PositionM, To.PositionM, Fraction), From.HeadingRad + Turn * Fraction};
        if (!DepthClear(End)) return false;
        const FVector Next(End.PositionM * CmPerM, CentreZ);
        // Padding covers the swept corners between orientation samples. The pawn
        // query also sees harbour craft whose hulls are intentionally query-only.
        const FQuat Heading(FVector::UpVector, End.HeadingRad - Turn / (2. * Segments));
        for (ECollisionChannel Channel : {ECC_PhysicsBody, ECC_Pawn})
        {
            if (GetWorld()->OverlapBlockingTestByChannel(Start, Heading, Channel, Shape, Query) ||
                (!Start.Equals(Next, .01) && GetWorld()->SweepTestByChannel(Start, Next, Heading, Channel, Shape, Query))) return false;
        }
        Start = Next;
    }
    return true;
}

bool ASailingYachtPawn::FindMooringRoute(Sailing::FMooringPose From, Sailing::FMooringPose To, FMooringRoute& Result) const
{
    if (FMath::Abs(To.PositionM.Y - From.PositionM.Y) <= MooringStagingDistanceM + .4)
    {
        const Sailing::FMooringPose Aligned{From.PositionM, To.HeadingRad};
        if (MooringLegClear(From, Aligned) && MooringLegClear(Aligned, To))
        {
            Result = {Aligned, To};
            return true;
        }
    }

    const FVector2D Outer = To.PositionM - FVector2D(0., MooringStagingDistanceM);
    if (ShoreMap)
    {
        const auto Pier=ShoreMap->AtPier(From.PositionM,From.Bow());
        if (Pier.ClearanceM<4. && Pier.ClearanceM>=-.12)
        {
            const Sailing::FMooringPose Clear{From.PositionM+Pier.Seaward*(4.6-Pier.ClearanceM),From.HeadingRad};
            const Sailing::FMooringPose Aligned{Clear.PositionM,To.HeadingRad}, Approach{Outer,To.HeadingRad};
            if (MooringLegClear(From,Clear) && MooringLegClear(Clear,Aligned) &&
                MooringLegClear(Aligned,Approach) && MooringLegClear(Approach,To))
            {
                Result={Clear,Aligned,Approach,To};
                return true;
            }
        }
    }
    const FVector2D Offset = Outer - From.PositionM;
    const double Course = Offset.SizeSquared() > FMath::Square(.25) ?
        NearerBow(FMath::Atan2(Offset.Y, Offset.X), From.HeadingRad) : From.HeadingRad;
    const Sailing::FMooringPose Turn{From.PositionM, Course}, Outbound{Outer, Course}, Alongside{Outer, To.HeadingRad};
    if (!MooringLegClear(From, Turn) || !MooringLegClear(Turn, Outbound) ||
        !MooringLegClear(Outbound, Alongside) || !MooringLegClear(Alongside, To)) return false;
    Result = {Turn, Outbound, Alongside, To};
    return true;
}

TOptional<FVector> ASailingYachtPawn::PlanMooring(int32 Berth, Sailing::FMooringPose& Target) const
{
    using namespace Sailing;
    const auto Cays = Islands::Cays();
    const FVector2D Centre = Meridian::BerthCenter(Berth);
    const FMooringPose Here = MooringPose();
    if (FVector2D::DistSquared(Here.PositionM, Centre) > FMath::Square(Meridian::MooringReachM)) return {};
    const FMooringPose Stop = MooringStoppingPose(Here, FVector2D(GetVelocity()) * .01, Hull->GetPhysicsAngularVelocityInRadians().Z);
    if (FVector2D::DistSquared(Stop.PositionM, Centre) > FMath::Square(Meridian::MooringReachM + 6.) ||
        !MooringLegClear(Here, Stop)) return {};

    const auto& Cay = Cays[Berth];
    const double Heading = NearerBow(0., Stop.HeadingRad);
    for (double Yaw : {Heading, FMath::UnwindRadians(Heading + UE_DOUBLE_PI)})
    {
        Target = {Centre, Yaw};
        FMooringRoute Route;
        if (!FindMooringRoute(Stop, Target, Route)) continue;
        // Place the skipper by the end of the ordinary aft-cockpit gangway.
        const FVector2D Foot = Cay.Pier() - FVector2D(4.28 * Target.Bow().X, Islands::PierHalfWidth - .64);
        for (double OffsetX : {0., -.65, .65})
            if (const auto Landing = SkipperView->ClearPierFooting(*this,
                Meridian::At(Foot + FVector2D(OffsetX, 0.), Meridian::VisitorDeckM))) return Landing;
    }
    return {};
}

bool ASailingYachtPawn::CanOfferMooring(int32 Berth) const
{
    using namespace Sailing;
    const auto Cays=Islands::Cays();
    if (Berthing!=EBerthing::Idle || SkipperView->Away() || SkipperView->Incapacitated() ||
        !Cays.IsValidIndex(Berth) || !Cays[Berth].HasPier()) return false;
    const FVector2D Here=FVector2D(GetActorLocation())*.01;
    return FVector2D::DistSquared(Here,Meridian::PierFootingM(Berth,Here))<=FMath::Square(Meridian::MooringReachM);
}

bool ASailingYachtPawn::BeginMooring(int32 Berth)
{
    if (!CanOfferMooring(Berth)) return false;
    Sailing::FMooringPose Target;
    const bool bSecured=Helm.Mooring.Active() && !Helm.Mooring.bReleasing;
    TOptional<FVector> Landing;
    if (!bSecured) Landing=PlanMooring(Berth,Target);
    const bool bCanDock=Landing.IsSet();
    // The skipper can land even if a piling or another boat blocks the route.
    // In that case the existing stopping controller brakes and holds the hull.
    if (!Landing)
    {
        const FVector2D From=bSecured ? Helm.Mooring.CenterM-4.28*Helm.Mooring.Bow : MooringPose().PositionM;
        Landing=SkipperView->PierLanding(*this,Berth,From);
    }
    if (!Landing) return false;

    PrepareToLeaveHelm();
    if (!bSecured)
    {
        Helm.Mooring={};
        Berthing=bCanDock ? EBerthing::Braking : EBerthing::Stopping;
        MooringDrive = {};
        MooringDrive.Weight = 1.;
        ApproachingBerth = Berth;
        BerthTarget = Target;
    }
    BerthLandingCm = *Landing;
    MooringCheckIn = 0.;
    bRefloatRequested.store(false);
    Hull->WakeRigidBody();

    SkipperView->StepOffAtPier(*this, *Landing);
    ReturnHintUntil = GetWorld()->GetTimeSeconds() + 10.;
    UpdateExplorerView();
    if (auto* Player = GetController<APlayerController>())
    {
        Player->FlushPressedKeys();
        if (Player->GetViewTarget() != this) Player->SetViewTarget(this);
    }
    return true;
}

void ASailingYachtPawn::AdvanceMooring(double Dt)
{
    using namespace Sailing;
    if (Berthing == EBerthing::Idle || Berthing == EBerthing::Stopped) return;
    const FMooringPose Here = MooringPose();
    const FVector2D Velocity = FVector2D(GetVelocity()) * .01;
    const double YawRate = Hull->GetPhysicsAngularVelocityInRadians().Z;
    const bool bAtRest = MooringAtRest(Velocity, YawRate);
    const auto StopSafely = [&]()
    {
        Berthing = EBerthing::Stopping;
        Helm.Mooring = {};
        MooringDrive = {};
        MooringDrive.Weight = 1.;
    };
    if (Berthing == EBerthing::Stopping)
    {
        if (bAtRest)
        {
            Helm.AnchorM = Here.PositionM;
            MooringDrive = {Here, .7, 1.};
            Berthing = EBerthing::Stopped;
        }
        return;
    }

    MooringCheckIn -= Dt;
    const bool bProbe = MooringCheckIn <= 0.;
    if (bProbe)
    {
        MooringCheckIn = MooringProbeInterval;
        if (!MooringLegClear(Here, MooringStoppingPose(Here, Velocity, YawRate)) ||
            !MooringLegClear(BerthTarget, BerthTarget) ||
            (Berthing != EBerthing::Braking && !MooringLegClear(Here, MooringDrive.Target)))
        {
            StopSafely();
            return;
        }
    }
    if (Berthing == EBerthing::Securing)
    {
        MooringDrive.Weight = 1. - Helm.Mooring.Strength;
        if (Helm.Mooring.Strength >= 1.)
        {
            Berthing = EBerthing::Idle;
            bVoyageEvent=true;
        }
        return;
    }
    if (Berthing == EBerthing::Braking)
    {
        if (!bAtRest) return;
        if (!FindMooringRoute(Here, BerthTarget, MooringRoute))
        {
            StopSafely();
            return;
        }
        Berthing = EBerthing::Following;
        MooringWaypoint = 0;
        MooringBestError = DBL_MAX;
        MooringStalledFor = 0.;
    }

    while (bAtRest && MooringReached(Here, MooringRoute[MooringWaypoint]))
    {
        if (++MooringWaypoint == MooringRoute.Num())
        {
            Helm.Mooring.Berth = ApproachingBerth;
            Helm.Mooring.CenterM = BerthTarget.PositionM;
            Helm.Mooring.Bow = FVector2D(BerthTarget.Bow().X > 0. ? 1. : -1., 0.);
            MooringDrive = {BerthTarget, .78, 1.};
            Berthing = EBerthing::Securing;
            if (City) City->IslandAudio()->Event(TEXT("Veh_MoorLine"), GetActorLocation(), .45f);
            return;
        }
        MooringBestError = DBL_MAX;
        MooringStalledFor = 0.;
        // Test the next leg from the boat's actual pose, including berth tolerances.
        if (!MooringLegClear(Here, MooringRoute[MooringWaypoint]))
        {
            StopSafely();
            return;
        }
    }

    const auto Goal = MooringRoute[MooringWaypoint];
    MooringDrive = {Goal, MooringWaypoint == MooringRoute.Num() - 1 ? .78 : 2.05, 1.};
    const double Error = FVector2D::Distance(Here.PositionM, Goal.PositionM) +
        3. * FMath::Abs(FMath::UnwindRadians(Here.HeadingRad - Goal.HeadingRad));
    if (Error < MooringBestError - .09)
    {
        MooringBestError = Error;
        MooringStalledFor = 0.;
    }
    else if ((MooringStalledFor += Dt) > 7.)
        StopSafely();
}

void ASailingYachtPawn::ReleaseMooring()
{
    if (MooringInProgress() || !Helm.Mooring.Active() || Helm.Mooring.bReleasing ||
        SkipperView->Away() || SkipperView->Incapacitated()) return;
    Helm.Mooring.bReleasing = true;
    if (City) City->IslandAudio()->Event(TEXT("Veh_CastOff"), GetActorLocation(), .4f);
}

FVector ASailingYachtPawn::WorldFocus() const
{
    return SkipperView->Away() ? SkipperView->GetComponentLocation() : GetActorLocation();
}

FVector ASailingYachtPawn::CoastalViewLocation() const
{
    const auto* Player = Cast<APlayerController>(GetController());
    if (Player && Player->PlayerCameraManager && (!SkipperView->Away() || Player->GetViewTarget() != this))
        return Player->PlayerCameraManager->GetCameraLocation();
    return WorldFocus();
}

bool ASailingYachtPawn::HasDetailedHull() const
{
    return Catamaran->GetStaticMesh()!=nullptr;
}

double ASailingYachtPawn::DeckFloor(FVector Feet, double Top) const
{
    FHitResult Hit;
    const FTransform Pose = GetActorTransform();
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(SailingDeck), true);
    if (Catamaran->LineTraceComponent(Hit, Pose.TransformPosition({Feet.X,Feet.Y,Top}),
        Pose.TransformPosition({Feet.X,Feet.Y,-80}), Query))
        return Pose.InverseTransformPosition(Hit.ImpactPoint).Z;
    // The rope lattice has gaps between its strands. The trial hull also has
    // no imported mesh; its cockpit and steps use the authored local dimensions.
    if (Feet.X > 260 && Feet.X < 444 && FMath::Abs(Feet.Y)<135 && Top >= 137) return 137;
    if (!Catamaran->GetStaticMesh() && Feet.X >= -545 && Feet.X < 420 && FMath::Abs(Feet.Y) < 220)
        return Feet.X < -480 ? 60 : 84;
    return -1000;
}

bool ASailingYachtPawn::DeckWall(FVector From, FVector To) const
{
    if (From.Equals(To, .01)) return false;
    const FTransform Pose = GetActorTransform();
    const FVector Chest(0,0,106.);
    FHitResult Hit;
    return Catamaran->SweepComponent(Hit,Pose.TransformPosition(From+Chest),Pose.TransformPosition(To+Chest),
        Pose.GetRotation(),FCollisionShape::MakeCapsule(23.,63.),true) &&
        FVector::DotProduct(Hit.ImpactNormal,Pose.GetUnitAxis(EAxis::Z))<.65 &&
        FVector::DotProduct(Hit.Normal,Pose.TransformVectorNoScale(To-From))<0.;
}

void ASailingYachtPawn::CycleView()
{
    SelectView(static_cast<EYachtView>((int32(View)+1)%4));
}

void ASailingYachtPawn::SelectView(EYachtView Next)
{
    bCinematic = false;
    View = Next;
    ViewDistanceCm = View == EYachtView::Drone ? 4200.f : View == EYachtView::Orbit ? 2400.f : CloseChaseCm;
    RecenterView();
    ActivateView();
}

void ASailingYachtPawn::RecenterView()
{
    if (bCinematic)
    {
        CinematicYaw = 0;
        CinematicPitch = -13.f;
        return;
    }
    ViewYaw = 0;
    switch (View)
    {
    case EYachtView::Helm: ViewPitch = -3; break;
    case EYachtView::Orbit: ViewPitch = -14; break;
    case EYachtView::Drone: ViewPitch = -33; break;
    default: ViewPitch = ChasePitch; break;
    }
}

void ASailingYachtPawn::OrbitView(FVector2D Pixels)
{
    const bool bAtHelm = UsingHelmEye();
    const bool bBorrowed = bAtHelm && View!=EYachtView::Helm;
    float& Yaw = bBorrowed ? ReadingYaw : bCinematic ? CinematicYaw : ViewYaw;
    float& Pitch = bBorrowed ? ReadingPitch : bCinematic ? CinematicPitch : ViewPitch;
    const float NewYaw = Yaw + Pixels.X * (bAtHelm ? USailingExplorer::LookDegreesPerCount : FMath::RadiansToDegrees(.0047));
    Yaw = bAtHelm ? FMath::Clamp(NewYaw, -125.f, 125.f) : FRotator::NormalizeAxis(NewYaw);
    const float Scale = bAtHelm ? USailingExplorer::LookDegreesPerCount : FMath::RadiansToDegrees(.0038f);
    Pitch = FMath::Clamp<float>(Pitch - Pixels.Y * Scale, bAtHelm ? -80.f : -62.f, MaxLookPitch);
    if (bAtHelm) UpdateView(0.f);
}

void ASailingYachtPawn::ZoomView(double WheelDelta)
{
    if (!bCinematic && View == EYachtView::Helm) return;
    const float Minimum = !bCinematic && View == EYachtView::Drone ? 3400.f : 700.f;
    float& Distance = bCinematic ? CinematicDistanceCm : ViewDistanceCm;
    Distance = FMath::Clamp<float>(Distance - WheelDelta * 160, Minimum, 6800.f);
}

void ASailingYachtPawn::SetCinematic(bool bEnabled)
{
    bCinematic = bEnabled;
    if (bEnabled)
    {
        CinematicYaw = ViewYaw;
        CinematicPitch = -13.f;
        CinematicDistanceCm = WideChaseCm;
    }
    ActivateView();
}

void ASailingYachtPawn::SetRearLook(bool bEnabled)
{
    bRearLook=bEnabled;
    SkipperView->SetRearLook(bEnabled);
    UpdateView(0.f);
}

void ASailingYachtPawn::UpdateView(float DeltaSeconds)
{
    if (UsingHelmEye())
    {
        // Borrow the helm eye while reading without losing orbit angles or zoom.
        const bool bBorrowed=View!=EYachtView::Helm;
        const float Pitch=bBorrowed ? ReadingPitch : ViewPitch;
        const float Yaw=bBorrowed ? ReadingYaw : bRearLook ? 180.f : ViewYaw;
        // Keep the eye fixed at the wheel. Stabilise the moving deck frame
        // before applying the player's look, so mouse input is never filtered.
        const FQuat Level = FRotator(0.,GetActorRotation().Yaw,0.).Quaternion();
        const double Balance = .76*(1.-FMath::SmoothStep(65.f,82.f,FMath::Abs(Pitch)));
        const FQuat Stabilise = FQuat::Slerp(FQuat::Identity,GetActorQuat().Inverse()*Level,Balance);
        HelmCamera->SetRelativeRotation(Stabilise*FRotator(Pitch,Yaw,0).Quaternion());
        return;
    }
    if (bCinematic) CinematicYaw = FRotator::NormalizeAxis(CinematicYaw + DeltaSeconds * 3.5f);
    const float Distance = bCinematic ? CinematicDistanceCm : ViewDistanceCm;
    const float Blend = 1.f-FMath::Exp(-5.f*DeltaSeconds);
    ChaseArm->TargetArmLength = FMath::Lerp(ChaseArm->TargetArmLength,Distance,Blend);
    const float Wide = FMath::Clamp((ChaseArm->TargetArmLength - CloseChaseCm) / (WideChaseCm - CloseChaseCm), 0.f, 1.f);
    const bool Follow = View==EYachtView::Chase && !bCinematic && !bRearLook;
    const FVector Heading = GetActorForwardVector().GetSafeNormal2D();
    const float Speed = FVector::DotProduct(GetVelocity(),Heading)*.01;
    ChaseSpeed = FMath::Lerp(ChaseSpeed,FMath::SmoothStep(2.f,11.f,Speed),Blend);
    const float Turn = FMath::Clamp(float(Hull->GetPhysicsAngularVelocityInRadians().Z),-.35f,.35f);
    ChaseTurn = FMath::Lerp(ChaseTurn,Turn,Blend);
    const float Lead = Follow ? ChaseSpeed*FMath::SmoothStep(700.f,2200.f,Distance) : 0.f;
    ChaseArm->TargetOffset = (Heading*175.+FVector(-Heading.Y,Heading.X,0.)*(310.*ChaseTurn))*Lead;
    ChaseArm->TargetOffset.Z = FMath::Lerp(150.f, -28.f, Wide);
    ChaseCamera->SetFieldOfView(FMath::Lerp(61.f, 68.f, Wide)+3.f*Lead);
    const float Pitch = bCinematic ? FMath::Min(CinematicPitch, MaxArmPitch)
                                  : FMath::Min(ViewPitch, MaxArmPitch) - 1.6f * Wide;
    const float Yaw=GetActorRotation().Yaw+(bRearLook ? 180.f : bCinematic ? CinematicYaw : ViewYaw);
    ChaseArm->SetWorldRotation(FRotator(Pitch, Yaw, 0));
}

void ASailingYachtPawn::CalcCamera(float DeltaSeconds, FMinimalViewInfo& OutView)
{
    const auto* PC = GetController<ASailingPlayerController>();
    const auto* Tools = PC && PC->CanEquip(*this) ? &PC->Tools() : nullptr;
    const auto Held = Tools && !Tools->bOpen ? Tools->Equipped : ESailingTool::None;
    // Keep the helm bearing when the player opens the wheel to swap tools.
    const bool bBorrowEye = Tools && Tools->Equipped != ESailingTool::None && !SkipperView->Away();
    if (bToolCamera != bBorrowEye)
    {
        bToolCamera = bBorrowEye;
        if (!bBorrowEye) { ReadingYaw=0.f; ReadingPitch=-3.f; }
        ActivateView();
        if (!SkipperView->Away()) UpdateView(0.f);
    }
    Super::CalcCamera(DeltaSeconds,OutView);
    if (Tools) HandTools->Pose(OutView, Held, Tools->Lift, Tools->Stroke, Tools->Scoop, Tools->ShovelDraw);
    else HandTools->Pose(OutView, Held, 0.f, 0.f);
    if (Held == ESailingTool::Binoculars && Tools->Lift > .75f)
    {
        const double HalfAngle = FMath::DegreesToRadians(OutView.FOV * .5);
        OutView.FOV = FMath::RadiansToDegrees(2. * FMath::Atan(FMath::Tan(HalfAngle) / Tools->Magnification()));
    }
    if (PC && PC->GetPanel()==ESailingPanel::Phone &&
        PC->Phone().App==Sailing::Phone::EApp::Camera)
    {
        const auto& Lens=PC->Phone();
        OutView.Rotation.Pitch=FMath::Clamp(OutView.Rotation.Pitch+Lens.Aim.Pitch,-89.,89.);
        OutView.Rotation.Yaw+=Lens.Aim.Yaw;
        OutView.FOV=FMath::RadiansToDegrees(2.*FMath::Atan(FMath::Tan(FMath::DegreesToRadians(OutView.FOV*.5))/Lens.Zoom));
        return;
    }
    if (HandsetLift>0.f)
    {
        // Follow the hand with the eyes, without changing look input or the
        // skipper's physical pose. Leave the saved camera untouched.
        const float Glance=FMath::Square(FMath::Sin(UE_PI*HandsetLift));
        OutView.Rotation.Pitch-=FMath::Min(6.f*Glance,FMath::Max(0.,OutView.Rotation.Pitch+85.));
        OutView.Rotation.Yaw+=2.6f*Glance;
    }
    if (SkipperView->Away() || !ChaseCamera->IsActive()) return;
    // The spring arm collides with solid scenery. The displaced sea has no collision mesh.
    const double FloorCm = 100.*SurfaceHeightM(FVector2D(OutView.Location)*.01) + 65.;
    if (OutView.Location.Z < FloorCm)
    {
        const FVector Aim = OutView.Location + OutView.Rotation.Vector()*ChaseArm->TargetArmLength;
        OutView.Location.Z = FloorCm;
        OutView.Rotation = (Aim-OutView.Location).Rotation();
    }
    // Above the orbit limit, tilt the lens in place to keep the boom above the water.
    const float LookPitch = bCinematic ? CinematicPitch : ViewPitch;
    OutView.Rotation.Pitch += FMath::Max(0.f, LookPitch - MaxArmPitch);
    if (bCinematic)
    {
        const FVector Subject = GetActorLocation() + FVector(0, 0, 350);
        auto& Settings = OutView.PostProcessSettings;
        Settings.bOverride_DepthOfFieldFocalDistance = true;
        Settings.DepthOfFieldFocalDistance = FMath::Max(100., FVector::DotProduct(Subject-OutView.Location, OutView.Rotation.Vector()));
        Settings.bOverride_DepthOfFieldSensorWidth = true;
        Settings.DepthOfFieldSensorWidth = 54.f;
        OutView.PostProcessBlendWeight = 1.f;
    }
}

void ASailingYachtPawn::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    // The visible rigid body was pulled at Chaos' interpolated results
    // time. Use that time once for the whole rendered frame. Publishing
    // from the asynchronous step instead repeats or skips wave phases
    // depending on which side of a render tick the solver finished on.
    FPhysScene* Scene=GetWorld()->GetPhysicsScene();
    if (const auto* Solver=Scene ? Scene->GetSolver() : nullptr)
    {
        const double Presented=Solver->GetPhysicsResultsTime_External();
        FScopeLock Lock(&HelmMutex);
        // A loaded voyage seeds WaterFrame before the first physics
        // callback establishes its clock offset. Hold the seed until then.
        if (!ResumeSeaTime)
        {
            const float Time=FMath::Max(SeaFrame().TimeS,float(Presented+SeaTimeOffset));
            WaterFrame.store({Time,SeaScale.load(std::memory_order_relaxed)},std::memory_order_relaxed);
        }
    }
    if (!Controller)
    {
        Helm = {};
        Berthing = EBerthing::Idle;
        MooringDrive = {};
    }
    Helm.Mooring.Advance(DeltaSeconds);
    if (bRefloatRequested.exchange(false) && Berthing == EBerthing::Idle) RefloatIfGrounded();
    MarineTraffic->Advance(*this,SeaFrame().TimeS);
    AdvanceMooring(DeltaSeconds);
    Seabed->Advance(CoastalViewLocation());
    ShoreCrabs->Advance(*this,DeltaSeconds);
    CoastalFinds->Update(*this);
    UpdateBowContact();
    {
        FScopeLock Lock(&HelmMutex);
        PhysicsTraffic = MarineTraffic->Field();
        PhysicsHelm = Helm;
        PhysicsMooringDrive = MooringDrive;
        PhysicsImpacts = Impacts;
        if (WakeTrail.Revision != PhysicsWakeTrail.Revision) WakeTrail = PhysicsWakeTrail;
    }

    const Sailing::FSail Sail = ReadSail();
    if (FMath::Abs(FMath::Sin(Sail.ApparentAngleRad)) > 0.12)
    {
        LeewardSide = FMath::Sign(Sail.ApparentAngleRad);
    }
    BoomAngle = FMath::FInterpTo(BoomAngle, FMath::RadiansToDegrees(Sail.SheetAngleRad) * LeewardSide, DeltaSeconds, 3.2);
    Boom->SetRelativeRotation(FRotator(0, BoomAngle, 0));
    // Ease the visual reef over several seconds. The cloth draws in towards
    // the gooseneck, leaving the boom and standing rigging at their full size.
    const float PreviousReef = float(1. - SailSpan);
    SailSpan = FMath::Lerp(SailSpan,FMath::Sqrt(Sail.WorkingAreaFraction),1.-FMath::Exp(-DeltaSeconds*.48));
    MainSail->SetRelativeScale3D(FVector(SailSpan,-LeewardSide*SailSpan,SailSpan));
    Rig->SetRelativeScale3D(FVector(1.0, -LeewardSide, 1.0));
    const float ReefFrames[] = {float(1. - SailSpan), PreviousReef};
    Rig->SetCustomPrimitiveDataFloatArray(1, MakeArrayView(ReefFrames));
    // Scale about the authored tack. The shorter working jib still follows the forestay.
    Jib->SetRelativeLocation(FVector(567,0,159)*(1.-SailSpan));
    Jib->SetRelativeScale3D(FVector(SailSpan,-LeewardSide*SailSpan,SailSpan));
    for (ASailingJetSki* Ski : JetSkiFleet)
        if (IsValid(Ski)) Ski->Advance(*this, DeltaSeconds);
    if (City) City->Advance(*this,DeltaSeconds);
    if (SkipperView->Incapacitated() || !City || (!City->Driving() && !City->Surveying()))
        SkipperView->Advance(*this,DeltaSeconds);
    const auto* Player=GetController<ASailingPlayerController>();
    const ESailingPanel Panel=Player ? Player->GetPanel() : ESailingPanel::None;
    const bool bWasHeld=HandsetLift>0.f;
    if (bWasHeld || Panel==ESailingPanel::Phone)
    {
        const bool bRaise=Panel==ESailingPanel::Phone;
        // One reversible path. Limit the first step after loading or a long frame.
        const float Step=FMath::Min(DeltaSeconds,.08f)/(bRaise ? .58f : .44f);
        HandsetLift=(bRaise || Panel==ESailingPanel::None) && !SkipperView->ShowAirGauge() && !bCinematic && !SkipperView->Climbing() && !SkipperView->Incapacitated()
            ? FMath::Clamp(HandsetLift+(bRaise ? Step : -Step),0.f,1.f) : 0.f;
        if (HandsetLift==0.f) { ReadingYaw=0.f; ReadingPitch=-3.f; }
        if (bWasHeld!=(HandsetLift>0.f) && !SkipperView->Away()) ActivateView();
    }
    if (!SkipperView->Away()) UpdateView(DeltaSeconds);
}

void ASailingYachtPawn::AsyncPhysicsTickActor(float DeltaSeconds, float SimTime)
{
    FBodyInstanceAsyncPhysicsTickHandle Body = Hull->BodyInstance.GetBodyInstanceAsyncPhysicsTickHandle();
    if (!Body)
    {
        return;
    }

    Sailing::FHelm Controls;
    Sailing::FMooringDrive DockingDrive;
    Sailing::FWaterImpacts ContactWaves;
    Sailing::FTrafficWater TrafficWaves;
    TSharedPtr<const Sailing::FShoreMap,ESPMode::ThreadSafe> Coast;
    const FVector OriginCm = Body->X();
    const FQuat Rotation = Body->R();
    const auto Wake = Sailing::FBoatWake::FromMotion(FVector2D(OriginCm)*.01,
        FVector2D(Rotation.GetForwardVector().GetSafeNormal2D()), FVector2D(Body->V())*.01, Body->W().Z);
    {
        FScopeLock Lock(&HelmMutex);
        Controls = PhysicsHelm;
        DockingDrive = PhysicsMooringDrive;
        ContactWaves = PhysicsImpacts;
        TrafficWaves = PhysicsTraffic;
        Coast = ShoreMap;
        if (bResetPhysicsTravel.exchange(false))
        {
            PhysicsShoreGuard = {};
            PhysicsWakeTrail = {};
        }
        if (ResumeSeaTime)
        {
            SeaTimeOffset=*ResumeSeaTime-SimTime;
            ResumeSeaTime.Reset();
        }
        SimTime+=SeaTimeOffset;
        PhysicsWakeTrail.Record(Wake, SimTime);
    }
    const FVector CenterOfMassCm = OriginCm + Rotation.RotateVector(Body->CenterOfMass());
    const Sailing::FRigidState State = {
        OriginCm / CmPerM, CenterOfMassCm / CmPerM, Rotation, Body->V() / CmPerM, Body->W()
    };
    const float Scale = SeaScale.load(std::memory_order_relaxed);
    Controls.bByPier = Coast && Coast->ByPier(FVector2D(State.OriginM));
    if (DockingDrive.Weight > 0.) Controls.AnchorM = FVector2D(State.OriginM);
    Sailing::FLoads Loads = Sailing::CalculateLoads(State, Controls, SimTime, Scale, bCoralPass, &ContactWaves, &PhysicsWakeTrail, &TrafficWaves);
    WetProps.store(Loads.PropImmersion,std::memory_order_relaxed);
    DockingDrive.Apply(State, Loads);
    if (Coast && PhysicsShoreGuard.Constrain(*Coast,State,Controls,DeltaSeconds,Loads) && DockingDrive.Weight <= 0.)
        bRefloatRequested.store(true);
    Body->AddForce(Loads.ForceN * CmPerM);
    Body->AddTorque(Loads.TorqueNm * FMath::Square(CmPerM));
}

void ASailingYachtPawn::RefloatIfGrounded()
{
    const FVector2D Center=FVector2D(GetActorLocation())/CmPerM;
    const FVector2D Bow(GetActorForwardVector().GetSafeNormal2D());
    const Sailing::FShoreContact Contact=ShoreMap->AtHull(Center,Bow);
    if (Contact.ClearanceM>1.15) return;
    const FVector2D Edge=Center-Contact.Seaward*Contact.ClearanceM;
    const FVector2D Along(-Contact.Seaward.Y,Contact.Seaward.X);
    const FQuat Attitude=FRotator(0,GetActorRotation().Yaw,0).Quaternion();
    const auto Frame=SeaFrame();
    // Start beside the grounding. Check both hulls and the actual blocking scene
    // before refloating, so a quay or moored ship cannot become the destination.
    for (const double Off : {3.,6.,12.,24.,48.,96.})
    for (const double Side : {0.,-1.,1.})
    {
        const FVector2D Spot=Edge+(Contact.Seaward+Along*Side)*Off;
        if (ShoreMap->AtHull(Spot,Bow).ClearanceM<2.) continue;
        const auto Sea=Sailing::SampleSea(Spot,Frame.TimeS,0,Frame.Scale,bCoralPass);
        const FVector Afloat=FVector(Spot,Sea.HeightM+.12)*CmPerM;
        if (GetWorld()->OverlapBlockingTestByChannel(Afloat,Attitude,Hull->GetCollisionObjectType(),
            FCollisionShape::MakeBox(FVector(565,278,80)),FCollisionQueryParams(SCENE_QUERY_STAT(SailingRefloat),false,this)))
            continue;
        SetActorLocationAndRotation(Afloat,Attitude,false,nullptr,ETeleportType::TeleportPhysics);
        Hull->SetPhysicsLinearVelocity(FVector(Contact.Seaward*1.2,Sea.VelocityMps.Z)*CmPerM);
        Hull->SetPhysicsAngularVelocityInRadians(FVector::ZeroVector);
        Hull->WakeRigidBody();
        if (Helm.bHoveTo) Helm.AnchorM=Spot;
        return;
    }
}

Sailing::FBoatWake ASailingYachtPawn::BoatWake() const
{
    return Sailing::FBoatWake::FromMotion(FVector2D(GetActorLocation())*.01,
        FVector2D(GetActorForwardVector().GetSafeNormal2D()), FVector2D(GetVelocity())*.01, Hull->GetPhysicsAngularVelocityInRadians().Z);
}

double ASailingYachtPawn::SurfaceHeightM(FVector2D XYm) const
{
    const auto Frame = SeaFrame();
    const double Ocean=Sailing::SeaHeight(XYm,Frame,bCoralPass,BoatWake().HeightAt(XYm)+Impacts.At(XYm,Frame.TimeS).HeightM
        +WakeTrail.At(XYm,Frame.TimeS).HeightM+MarineTraffic->Field().At(XYm,Frame.TimeS).HeightM);
    return SurfaceForSampling.IsValid() ? SurfaceForSampling->BeachHeight(XYm,Ocean) : Ocean;
}

double ASailingYachtPawn::RenderedSurfaceHeightM(FVector2D XYm,Sailing::FSeaFrame Frame) const
{
    const auto Wake=BoatWake();
    const auto Height=[&](FVector2D P) {
        const double Ocean=Sailing::SeaHeight(P,Frame,bCoralPass,Wake.HeightAt(P)+Impacts.At(P,Frame.TimeS).HeightM
            +WakeTrail.At(P,Frame.TimeS).HeightM+MarineTraffic->Field().At(P,Frame.TimeS).HeightM);
        return SurfaceForSampling.IsValid() ? SurfaceForSampling->BeachHeight(P,Ocean) : Ocean;
    };
    // Barycentric interpolation on the same cell and diagonal as BuildSurface.
    // The diver can sit within a centimetre of the water/air boundary.
    const FVector2D Center=SurfaceForSampling.IsValid() ? FVector2D(SurfaceForSampling->GetActorLocation())/CmPerM : FVector2D::ZeroVector;
    const FVector2D Local=XYm-Center;
    if (FMath::Max(FMath::Abs(Local.X),FMath::Abs(Local.Y))>=SeaRadiusM) return Height(XYm);
    const auto Interval=[](double Value)
    {
        int32 Low=0,High=SeaCells;
        while (High-Low>1)
        {
            const int32 Mid=(Low+High)/2;
            if (WaterCoordinate(Mid)<=Value) Low=Mid;
            else High=Mid;
        }
        return FVector2D(WaterCoordinate(Low),WaterCoordinate(High));
    };
    const FVector2D X=Interval(Local.X)+FVector2D(Center.X,Center.X);
    const FVector2D Y=Interval(Local.Y)+FVector2D(Center.Y,Center.Y);
    const FVector2D UV((XYm.X-X.X)/(X.Y-X.X),(XYm.Y-Y.X)/(Y.Y-Y.X));
    const double East=Height({X.Y,Y.X}),North=Height({X.X,Y.Y});
    if (UV.X+UV.Y<=1.) return Height({X.X,Y.X})*(1.-UV.X-UV.Y)+East*UV.X+North*UV.Y;
    return Height({X.Y,Y.Y})*(UV.X+UV.Y-1.)+East*(1.-UV.Y)+North*(1.-UV.X);
}

void ASailingYachtPawn::DisturbSurface(FVector PositionCm, float HeightM)
{
    Impacts.Emit(FVector2D(PositionCm)*.01, SeaFrame().TimeS, HeightM);
}

void ASailingYachtPawn::WhaleContact(FVector PositionCm, float Strength, bool bDistant)
{
    Impacts.WhalePrints[bDistant ? 1 : 0] = FLinearColor(PositionCm.X*.01, PositionCm.Y*.01, SeaFrame().TimeS, Strength);
}

void ASailingYachtPawn::UpdateBowContact()
{
    const auto Frame = SeaFrame();
    for (int32 Side = 0; Side < 2; ++Side)
    {
        constexpr double FlareHeightCm = 19.;
        const FVector Bow = GetActorTransform().TransformPositionNoScale({445., Side ? 193. : -193., FlareHeightCm});
        const auto Sea = Sailing::SampleBowSea(FVector2D(Bow)*.01, Frame, bCoralPass, MarineTraffic->Field());
        const double Clearance = Bow.Z*.01-Sea.HeightM;
        const FVector Velocity = Hull->GetPhysicsLinearVelocityAtPoint(Bow)*.01;
        // The stem meets the moving surface at dH/dt + grad(H) dot Vbow.
        const double Closing = Sea.SurfaceRiseMps+FVector2D::DotProduct(Sea.Gradient,FVector2D(Velocity))-Velocity.Z;
        const double Surge = FVector::DotProduct(Velocity-Sea.VelocityMps,GetActorForwardVector().GetSafeNormal2D());
        auto& Contact = BowWater[Side];
        Contact.WaterlineM = FVector(Bow.X*.01,Bow.Y*.01,Sea.HeightM);
        // The flare marks hard entries. The stem still cuts water below it
        // when heave or roll lifts that marker clear of the surface.
        const double StemClearance = Clearance - .01*FlareHeightCm*GetActorUpVector().Z;
        Contact.Sheet = Sailing::BowSheet(Surge,Closing,StemClearance);
        if (LastBowClearance[Side] > 0 && Clearance <= 0 && Frame.TimeS-Contact.LastStrikeS > 1.15)
        {
            if (Closing > .48)
            {
                DisturbSurface(Bow,FMath::Clamp(Closing*.115,.065,.31));
                Contact.StrikeM = Contact.WaterlineM;
                Contact.LastStrikeS = Frame.TimeS;
                Contact.StrikeMps = Closing;
                // Orbital displacement is also applied by the water material.
                // Only the wind-driven surface drift persists over the life of the foam.
                Contact.FoamDriftMps = .035*FVector2D(Sailing::TrueWind(Frame.TimeS, Frame.Scale));
            }
        }
        LastBowClearance[Side] = Clearance;
    }
}

Sailing::FSail ASailingYachtPawn::ReadSail() const
{
    const FVector CenterOfEffort = GetActorTransform().TransformPositionNoScale(FVector(25, 0, 440));
    const Sailing::FSeaFrame Frame = SeaFrame();
    const FVector RelativeAir = Sailing::TrueWind(Frame.TimeS, Frame.Scale) - Hull->GetPhysicsLinearVelocityAtPoint(CenterOfEffort) / CmPerM;
    return Sailing::SolveSail(GetActorForwardVector().GetSafeNormal2D(), RelativeAir, Helm);
}

static FName SeaTileName(int32 Index)
{
    // Keep the original subobject name for maps saved with the one-piece grid.
    return Index == 0 ? FName(TEXT("WaterSurface")) : FName(*FString::Printf(TEXT("SeaTile%d"), Index));
}

ASailingSea::ASailingSea()
{
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.TickGroup = TG_PostPhysics;
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("OceanOrigin")));
    for (int32 I = 0; I < SeaTileCount; ++I)
    {
        auto* Tile = CreateDefaultSubobject<UProceduralMeshComponent>(SeaTileName(I));
        Tile->SetupAttachment(RootComponent);
        Tile->bForceMipStreaming = true;
        Tile->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Tile->SetCastShadow(false);
        Tile->SetCastContactShadow(false);
        Tile->SetAffectDistanceFieldLighting(false);
        Tile->SetVisibleInRayTracing(false);
        SurfaceTiles.Add(Tile);
    }
    WaterMaterial = FindTrialMaterial(TEXT("/Game/Coastal/Materials/M_CoralWater.M_CoralWater"));
    if (!WaterMaterial)
    {
        WaterMaterial = FindTrialMaterial(TEXT("/Game/Materials/M_TrialWater.M_TrialWater"));
    }
}

void ASailingSea::OnConstruction(const FTransform& Transform)
{
    Super::OnConstruction(Transform);
    Water = UMaterialInstanceDynamic::Create(WaterMaterial, this);
    BuildSurface();
    BindSurfProfile();
    SetSurfaceFrame({});
}

void ASailingSea::SetPrecipitation(float Intensity, float Wetness)
{
    if (Water) Water->SetScalarParameterValue(TEXT("RainIntensity"),Intensity);
    if (Shore) Shore->SetScalarParameterValue(TEXT("RainWetness"),Wetness);
}

void ASailingSea::BeginPlay()
{
    Super::BeginPlay();
    // Placed actors can load from a cooked map without running construction.
    if (!Water)
    {
        Water = UMaterialInstanceDynamic::Create(WaterMaterial, this);
        BuildSurface();
    }
    BindSurfProfile();
    TMap<UMaterialInterface*,UMaterialInstanceDynamic*> StoneInstances;
    // Shared instances put exposed stone and sand on the same tide clock.
    for (TActorIterator<AStaticMeshActor> It(GetWorld()); It; ++It)
    {
        UStaticMeshComponent* Mesh = It->GetStaticMeshComponent();
        UMaterialInterface* Base = Mesh ? Mesh->GetMaterial(0) : nullptr;
        if (Mesh && Mesh->Mobility == EComponentMobility::Movable && It->ActorHasTag(TEXT("SailingChannelBuoy")))
        {
            ChannelBuoys.Add({*It, It->GetActorTransform()});
            const FVector Extent=Mesh->Bounds.BoxExtent;
            Sailing::AddBuoyCollision(*Mesh,FVector::ZeroVector,FMath::Clamp(FMath::Max(Extent.X,Extent.Y),40.,140.));
        }
        if (Base && Base->GetFName() == TEXT("M_CoastalGround"))
        {
            if (!Shore)
            {
                Shore = UMaterialInstanceDynamic::Create(Base, this);
                Shore->SetTextureParameterValue(TEXT("RockFlow"),RockFlow);
            }
            Mesh->SetMaterial(0, Shore);
        }
        else if (Base && (Base->GetFName()==TEXT("M_TidalRock") || Base->GetFName()==TEXT("M_Boulder")))
        {
            auto*& WetStone=StoneInstances.FindOrAdd(Base);
            if (!WetStone)
            {
                WetStone=UMaterialInstanceDynamic::Create(Base,this);
                WetStone->SetTextureParameterValue(TEXT("SurfProfile"),SurfProfile);
                WetStone->SetTextureParameterValue(TEXT("RockFlow"),RockFlow);
                WetStone->SetTextureParameterValue(TEXT("RockWash"),RockWash);
                TidalStone.Add(WetStone);
            }
            Mesh->SetMaterial(0,WetStone);
        }
    }
    SetSurfaceFrame({});
}

void ASailingSea::UpdateChannelBuoys(const ASailingYachtPawn& Yacht, float DeltaSeconds)
{
    const auto Frame = Yacht.SeaFrame();
    const double HeaveResponse = 1. - FMath::Exp(-4.5 * DeltaSeconds);
    const double TiltResponse = 1. - FMath::Exp(-3.2 * DeltaSeconds);
    for (const FChannelBuoy& Buoy : ChannelBuoys)
    {
        auto* Actor = Buoy.Actor.Get();
        if (!Actor) continue;
        FVector Position = Buoy.Mooring.GetLocation();
        const FVector2D XYm = FVector2D(Position) / CmPerM;
        const auto Sea = Sailing::SampleSea(XYm, Frame.TimeS, 0., Frame.Scale, Yacht.HasCoralCoast());
        Position.Z += FMath::Lerp(Actor->GetActorLocation().Z - Position.Z,
                                  Yacht.RenderedSurfaceHeightM(XYm) * CmPerM, HeaveResponse);
        const FVector2D Slope = (Sea.Gradient * .72).GetClampedToMaxSize(.32);
        const FVector Up = FVector(-Slope.X, -Slope.Y, 1.).GetSafeNormal();
        const FQuat Attitude = FQuat::FindBetweenNormals(FVector::UpVector, Up) * Buoy.Mooring.GetRotation();
        Actor->SetActorLocationAndRotation(Position, FQuat::Slerp(Actor->GetActorQuat(), Attitude, TiltResponse));
    }
}

void ASailingSea::BindSurfProfile()
{
    if (!Water) return;
    if (!CityCoastField && GetWorld() && GetWorld()->GetMapName().EndsWith(TEXT("CoralPass")))
    {
        const auto Field=Sailing::Meridian::CoastTexels();
        if (!Field.IsEmpty())
        {
            constexpr int32 Width=Sailing::Meridian::FieldWidth;
            const TConstArrayView64<uint8> Bytes(reinterpret_cast<const uint8*>(Field.GetData()),Field.Num()*sizeof(FFloat16Color));
            CityCoastField=UTexture2D::CreateTransient(Width,Width,PF_FloatRGBA,NAME_None,Bytes);
            CityCoastField->SRGB=false;
            CityCoastField->NeverStream=true;
            CityCoastField->Filter=TF_Bilinear;
            CityCoastField->UpdateResource();
        }
    }
    if (CityCoastField) Water->SetTextureParameterValue(TEXT("MeridianCoast"),CityCoastField);
    Water->SetScalarParameterValue(TEXT("MeridianEnabled"),CityCoastField ? 1.f : 0.f);
    if (!SurfProfile)
    {
        const auto Table=Sailing::SurfProfileTexels();
        const TConstArrayView64<uint8> Bytes(reinterpret_cast<const uint8*>(Table.GetData()),Table.Num()*sizeof(FLinearColor));
        SurfProfile=UTexture2D::CreateTransient(Sailing::SurfProfileWidth,Table.Num()/Sailing::SurfProfileWidth,
            PF_A32B32G32R32F,NAME_None,Bytes);
        SurfProfile->SRGB=false;
        SurfProfile->NeverStream=true;
        SurfProfile->Filter=TF_Nearest;
        SurfProfile->UpdateResource();
    }
    Water->SetTextureParameterValue(TEXT("SurfProfile"),SurfProfile);
    if (!RockFlow)
    {
        const auto Atlas=Sailing::RockSurfTexels();
        const TConstArrayView64<uint8> Bytes(reinterpret_cast<const uint8*>(Atlas.GetData()),Atlas.Num()*sizeof(FFloat16Color));
        RockFlow=UTexture2D::CreateTransient(Sailing::RockTileWidth,Atlas.Num()/Sailing::RockTileWidth,PF_FloatRGBA,NAME_None,Bytes);
        RockFlow->SRGB=false;
        RockFlow->NeverStream=true;
        RockFlow->Filter=TF_Bilinear;
        RockFlow->UpdateResource();
    }
    Water->SetTextureParameterValue(TEXT("RockFlow"),RockFlow);
    if (!RockWash)
    {
        const auto Bytes=Sailing::RockWashTexels();
        if (Bytes.IsEmpty()) return;
        RockWash=UTexture2D::CreateTransient(Sailing::RockTileWidth*Sailing::RockTileCount,
            Sailing::RockTileWidth*Sailing::RockWashFrames,PF_R8G8B8A8,NAME_None,TConstArrayView64<uint8>(Bytes.GetData(),Bytes.Num()));
        RockWash->SRGB=false;
        RockWash->NeverStream=true;
        RockWash->Filter=TF_Bilinear;
        RockWash->UpdateResource();
    }
    Water->SetTextureParameterValue(TEXT("RockWash"),RockWash);
}

void ASailingSea::BuildSurface()
{
    // A placed actor can load a shorter array from a previously saved map.
    // The constructor has already created the additional components.
    while (SurfaceTiles.Num() < SeaTileCount)
    {
        const FName Name = SeaTileName(SurfaceTiles.Num());
        SurfaceTiles.Add(CastChecked<UProceduralMeshComponent>(GetDefaultSubobjectByName(Name)));
    }
    constexpr int32 Stride = SeaCells + 1;
    constexpr int32 Perimeter = 4 * SeaCells;
    TArray<FVector> Vertices;
    TArray<FVector2D> UVs;
    TArray<int32> Indices;
    for (int32 Y = 0; Y <= SeaCells; ++Y)
    {
        for (int32 X = 0; X <= SeaCells; ++X)
        {
            const double Px=WaterCoordinate(X), Py=WaterCoordinate(Y);
            Vertices.Add(FVector(Px,Py,0)*CmPerM);
            const double Dx=.5*(WaterCoordinate(X+1)-WaterCoordinate(X-1));
            const double Dy=.5*(WaterCoordinate(Y+1)-WaterCoordinate(Y-1));
            UVs.Emplace(FMath::Max(Dx,Dy),0);
        }
    }
    // Two short rows of vertices fit a small post-transform cache. Walk narrow
    // strips so the displacement shader can reuse the previous row's results.
    constexpr int32 StripWidth = 8;
    static_assert(SeaCells % (2 * StripWidth) == 0);
    for (int32 Start = 0; Start < SeaCells; Start += StripWidth)
    {
        for (int32 Y = 0; Y < SeaCells; ++Y)
        {
            for (int32 X = Start; X < Start + StripWidth; ++X)
            {
                const int32 A = Y * Stride + X;
                Indices.Append({ A, A + Stride, A + 1, A + 1, A + Stride, A + Stride + 1 });
            }
        }
    }
    TArray<int32, TInlineAllocator<Perimeter>> Edge;
    for (int32 I = 0; I < SeaCells; ++I) Edge.Add(I);
    for (int32 I = 0; I < SeaCells; ++I) Edge.Add(I * Stride + SeaCells);
    for (int32 I = 0; I < SeaCells; ++I) Edge.Add(SeaCells * Stride + SeaCells - I);
    for (int32 I = 0; I < SeaCells; ++I) Edge.Add((SeaCells - I) * Stride);

    // Follow the same strips outwards even when the perimeter halves. Only
    // submission order changes, including at the stitched edges of each ring.
    constexpr int32 StripCount = Perimeter / StripWidth;
    TArray<int32> RadialStrips[StripCount];
    for (double Radius = SeaRadiusM, StepM = CellM; Radius < 38000.0;)
    {
        const double Outer = Radius + StepM;
        const int32 First = Vertices.Num();
        const int32 InnerCount = Edge.Num();
        // As radial spacing grows, adjacent vertices along the edge can be twice
        // as close as the supported wavelength requires. Stitch pairs to one edge.
        const int32 EdgeStep = InnerCount>64 && InnerCount % 8 == 0 && StepM >= 16. * Outer / InnerCount ? 2 : 1;
        const int32 OuterCount = InnerCount / EdgeStep;
        for (int32 I = 0; I < OuterCount; ++I)
        {
            const int32 Inner = I * EdgeStep;
            const int32 Next = (I + 1) % OuterCount;
            const FVector InnerPoint = Vertices[Edge[Inner]];
            Vertices.Add(InnerPoint * (Outer / Radius));
            const double RadialSpacing = StepM * InnerPoint.Size2D() / (Radius * CmPerM);
            UVs.Emplace(FMath::Max(RadialSpacing, 8. * Outer / OuterCount), 0);
            const int32 Mid = Edge[(Inner + 1) % InnerCount];
            TArray<int32>& Strip = RadialStrips[I * StripCount / OuterCount];
            Strip.Append({ Edge[Inner], Mid, First + I, Mid, First + Next, First + I });
            if (EdgeStep == 2) Strip.Append({ Mid, Edge[Next * EdgeStep], First + Next });
        }
        Edge.SetNum(OuterCount, EAllowShrinking::No);
        for (int32 I = 0; I < OuterCount; ++I) Edge[I] = First + I;
        Radius = Outer;
        // Keep several vertices on a wind-sea ridge well past the yacht. Once even the
        // longest swell has fallen below the grid cutoff, a final ring reaches the horizon.
        StepM = StepM >= 90.0 ? 38000.0 - Radius
            : CellM + .047 * (Radius - SeaRadiusM) + .080 * FMath::Max(0., Radius - 320.);
    }
    for (const auto& Strip : RadialStrips) Indices.Append(Strip);
    // A single horizon-sized bounding box submits even the water behind the camera
    // to the displacement, velocity and depth passes. Partition the existing faces
    // once, copying the very same positions and footprints at the shared edges.
    TArray<FProcMeshSection> Sections;
    Sections.SetNum(SeaTileCount);
    TArray<TMap<int32, uint32>> Remaps;
    Remaps.SetNum(SeaTileCount);
    for (int32 I = 0; I < Indices.Num(); I += 3)
    {
        const FVector Center = (Vertices[Indices[I]] + Vertices[Indices[I+1]] + Vertices[Indices[I+2]]) / 3.;
        const int32 Tile = SeaTileAt(Center);
        FProcMeshSection& Section = Sections[Tile];
        for (int32 Index : MakeArrayView(Indices).Slice(I, 3))
        {
            uint32* Local = Remaps[Tile].Find(Index);
            if (!Local)
            {
                Local = &Remaps[Tile].Add(Index, Section.ProcVertexBuffer.Num());
                FProcMeshVertex& Vertex = Section.ProcVertexBuffer.AddDefaulted_GetRef();
                Vertex.Position = Vertices[Index];
                Vertex.UV0 = UVs[Index];
                Section.SectionLocalBox += Vertex.Position;
            }
            Section.ProcIndexBuffer.Add(*Local);
        }
    }
    for (int32 I = 0; I < Sections.Num(); ++I)
    {
        // Bounds are built on the undisturbed plane. Include displacement in
        // both directions so swell remains visible from deck and below water.
        Sections[I].SectionLocalBox = Sections[I].SectionLocalBox.ExpandBy(FVector(0, 0, 18 * CmPerM));
        SurfaceTiles[I]->SetProcMeshSection(0, Sections[I]);
        SurfaceTiles[I]->SetMaterial(0, Water);
    }
}

UMaterialInstanceDynamic* ASailingSea::SurfaceMaterial() const
{
    return Water;
}

void ASailingSea::SetSurfaceFrame(Sailing::FSeaFrame Frame)
{
    if (!Water) return;
    const bool bNewMaterial=Water.Get()!=WaveOwner.Get();
    if (bNewMaterial)
    {
        WaveOwner=Water.Get();
        UploadedPreviousScale.Reset();
        SentWakeRevision=MAX_uint32;
    }
    const bool bNewScale=bNewMaterial || Frame.Scale!=PreviousSurfaceFrame.Scale;
    if (PreviousSurfaceFrame.TimeS > Frame.TimeS || Frame.TimeS-PreviousSurfaceFrame.TimeS > .25f)
        PreviousSurfaceFrame = Frame;
    Water->SetVectorParameterValue(TEXT("SeaHistory"),FLinearColor(PreviousSurfaceFrame.TimeS,PreviousSurfaceFrame.Scale,
        Frame.TimeS-PreviousSurfaceFrame.TimeS,1.f));
    static const FName Modes[] = { TEXT("Wave0"), TEXT("Wave1"), TEXT("Wave2"), TEXT("Wave3"),
        TEXT("Wave4"), TEXT("Wave5"), TEXT("Wave6"), TEXT("Wave7"),
        TEXT("Wave8"), TEXT("Wave9"), TEXT("Wave10"), TEXT("Wave11"), TEXT("Wave12"), TEXT("Wave13"),
        TEXT("Wave14"), TEXT("Wave15"), TEXT("Wave16"), TEXT("Wave17"),
        TEXT("Wave18"), TEXT("Wave19"), TEXT("Wave20"), TEXT("Wave21") };
    static const FName PreviousAmplitudes[] = { TEXT("PrevAmp0"), TEXT("PrevAmp1"), TEXT("PrevAmp2"), TEXT("PrevAmp3"),
        TEXT("PrevAmp4"), TEXT("PrevAmp5") };
    static_assert(UE_ARRAY_COUNT(Modes) == Sailing::SeaWaveCount);
    static_assert(UE_ARRAY_COUNT(PreviousAmplitudes) == (Sailing::SeaWaveCount+3)/4);
    static_assert(Sailing::SeaWaveCount<=32);
    // Update every phase that contributes. At a weather transition send
    // the zero amplitudes too, so the previous-frame WPO sees the last crest.
    for (int32 I = 0; I < Sailing::SeaWaveCount; ++I)
    {
        const uint32 Bit=1u<<I;
        if (!bNewScale && !(ActiveModes & Bit)) continue;
        const FLinearColor Mode = Sailing::SeaWaveParameter(I, Frame);
        if (Mode.B!=0.f) ActiveModes|=Bit;
        else ActiveModes&=~Bit;
        if (bNewMaterial || WaveIndices[I]==INDEX_NONE || !Water->SetVectorParameterByIndex(WaveIndices[I],Mode))
            Water->InitializeVectorParameterAndGetIndex(Modes[I],Mode,WaveIndices[I]);
    }
    if (!UploadedPreviousScale.IsSet() || UploadedPreviousScale.GetValue()!=PreviousSurfaceFrame.Scale)
    {
        FLinearColor Packed[UE_ARRAY_COUNT(PreviousAmplitudes)] = {};
        for (int32 I=0; I<Sailing::SeaWaveCount; ++I)
            Packed[I/4].Component(I%4)=Sailing::SeaWaveAmplitude(I,PreviousSurfaceFrame.Scale);
        for (int32 I=0; I<UE_ARRAY_COUNT(PreviousAmplitudes); ++I)
            Water->SetVectorParameterValue(PreviousAmplitudes[I],Packed[I]);
        UploadedPreviousScale=PreviousSurfaceFrame.Scale;
    }
    PreviousSurfaceFrame = Frame;
    Water->SetScalarParameterValue(TEXT("SeaTime"), Frame.TimeS);
    Water->SetScalarParameterValue(TEXT("SeaScale"), Frame.Scale);
    for (auto& Stone : TidalStone)
    {
        Stone->SetScalarParameterValue(TEXT("SeaTime"),Frame.TimeS);
        Stone->SetScalarParameterValue(TEXT("SeaScale"),Frame.Scale);
    }
    if (Shore)
    {
        Shore->SetScalarParameterValue(TEXT("SeaTime"), Frame.TimeS);
        Shore->SetScalarParameterValue(TEXT("SeaScale"), Frame.Scale);
    }
}

void ASailingSea::TrackBeach(UProceduralMeshComponent& Ground,const Sailing::Sand::FTransfer* Stroke,
                             FName Name,TConstArrayView<FIntVector> Saved)
{
    if (!BeachFlow) BeachFlow=MakeShared<Sailing::Sand::FBeachFlow>();
    BeachFlow->Track(Ground,Stroke,Name,Saved);
}

void ASailingSea::SaveBeachWater(USailingPortSave& Profile) const
{
    if (BeachFlow) BeachFlow->Save(Profile);
}

double ASailingSea::BeachHeight(FVector2D P,double Ocean) const
{
    return BeachFlow ? BeachFlow->Height(P,Ocean) : Ocean;
}

void ASailingSea::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    const ASailingYachtPawn* Yacht = Cast<ASailingYachtPawn>(UGameplayStatics::GetPlayerPawn(this, 0));
    if (!Yacht)
    {
        return;
    }
    const auto* PC=Cast<APlayerController>(Yacht->GetController());
    const ACameraActor* Camera=PC ? Cast<ACameraActor>(PC->GetViewTarget()) : nullptr;
    FVector Position = Camera ? Camera->GetActorLocation() : Yacht->WorldFocus();
    if (!Camera && PC && PC->PlayerCameraManager)
    {
        // Keep the foreground beneath the chase camera and both hulls on the fine lattice.
        const FVector FromFocus = PC->PlayerCameraManager->GetCameraLocation() - Position;
        Position += FromFocus.GetClampedToMaxSize2D(SeaRadiusM * 2 * CmPerM) * .5;
    }
    const FVector2D CenterM(FMath::GridSnap(Position.X / CmPerM, FootCellM), FMath::GridSnap(Position.Y / CmPerM, FootCellM));
    const FVector CenterCm(CenterM.X * CmPerM, CenterM.Y * CmPerM, 0.0);
    // Re-centring the grid changes which vertices draw the water. It does not move the sea horizontally.
    const FVector GridStep = CenterCm-GetActorLocation();
    if (Water) Water->SetVectorParameterValue(TEXT("GridStep"), FLinearColor(GridStep.X,GridStep.Y,0,0));
    SetActorLocation(CenterCm);
    SetSurfaceFrame(Yacht->SeaFrame());
    if (BeachFlow)
    {
        BeachFlow->Advance(DeltaSeconds,Yacht->SeaFrame(),CenterM);
        if (Water && FApp::CanEverRender()) BeachFlow->Publish(*Water,SandFlowTexture,CenterM);
    }
    UpdateChannelBuoys(*Yacht, DeltaSeconds);
    const auto& History = Yacht->ShedWake();
    if (Water)
    {
        Yacht->Traffic().Publish(*Water,Yacht->SeaFrame().TimeS);
        const auto Wake = Yacht->BoatWake();
        Water->SetVectorParameterValue(TEXT("WakePose"), FLinearColor(Wake.SternM.X, Wake.SternM.Y, Wake.Forward.X, Wake.Forward.Y));
        Water->SetScalarParameterValue(TEXT("WakeSpeed"), Wake.SpeedMps);
        Water->SetScalarParameterValue(TEXT("WakeBias"), Wake.HullBias);
        Water->SetScalarParameterValue(TEXT("CoralCoast"), Yacht->HasCoralCoast() ? 1.f : 0.f);
        static const FName Rings[] = {TEXT("Ring0"), TEXT("Ring1"), TEXT("Ring2"), TEXT("Ring3")};
        static_assert(UE_ARRAY_COUNT(Rings) == Sailing::FWaterImpacts::Count);
        for (int32 I = 0; I < UE_ARRAY_COUNT(Rings); ++I)
            Water->SetVectorParameterValue(Rings[I], Yacht->SurfaceImpacts().Rings[I]);
        Water->SetVectorParameterValue(TEXT("NearWhalePrint"),Yacht->SurfaceImpacts().WhalePrints[0]);
        Water->SetVectorParameterValue(TEXT("FarWhalePrint"),Yacht->SurfaceImpacts().WhalePrints[1]);
        if (SentWakeRevision != History.Revision)
        {
            static const FName Marks[] = {TEXT("Mark0"),TEXT("Mark1"),TEXT("Mark2"),TEXT("Mark3"),
                TEXT("Mark4"),TEXT("Mark5"),TEXT("Mark6"),TEXT("Mark7")};
            static const FName Axes[] = {TEXT("Axes0"),TEXT("Axes1"),TEXT("Axes2"),TEXT("Axes3")};
            static_assert(UE_ARRAY_COUNT(Marks) == Sailing::FWakeHistory::Count && UE_ARRAY_COUNT(Axes)*2 == UE_ARRAY_COUNT(Marks));
            for (int32 I = 0; I < UE_ARRAY_COUNT(Marks); ++I) Water->SetVectorParameterValue(Marks[I],History.Marks[I]);
            static const FName BiasNames[] = {TEXT("MarkBias0"),TEXT("MarkBias1")};
            static_assert(UE_ARRAY_COUNT(BiasNames)*4 == Sailing::FWakeHistory::Count);
            for (int32 I = 0; I < UE_ARRAY_COUNT(BiasNames); ++I)
            {
                const float* Bias = History.HullBias+4*I;
                Water->SetVectorParameterValue(BiasNames[I],FLinearColor(Bias[0],Bias[1],Bias[2],Bias[3]));
            }
            for (int32 I = 0; I < UE_ARRAY_COUNT(Axes); ++I)
            {
                const FVector2f A = History.Directions[2*I], B = History.Directions[2*I+1];
                Water->SetVectorParameterValue(Axes[I], FLinearColor(A.X,A.Y,B.X,B.Y));
            }
        }
    }
    SentWakeRevision = History.Revision;
}

ASailingGrove::ASailingGrove()
{
    Palms = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("CoconutPalms"));
    Palms->SetMobility(EComponentMobility::Static);
    Palms->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    SetRootComponent(Palms);
}

void ASailingGrove::Plant(UStaticMesh* Tree, const TArray<FTransform>& Transforms)
{
    Palms->ClearInstances();
    Palms->SetStaticMesh(Tree);
    Palms->SetWorldPositionOffsetDisableDistance(8000);
    Palms->AddInstances(Transforms, false);
}

ASailingDolphinPod::ASailingDolphinPod()
{
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.TickGroup = TG_PostPhysics;
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Pod")));
    for (int32 I = 0; I < PodSize; ++I)
    {
        UStaticMeshComponent* Dolphin = CreateDefaultSubobject<UStaticMeshComponent>(
            FName(*FString::Printf(TEXT("Dolphin%d"), I + 1)));
        Dolphin->SetupAttachment(GetRootComponent());
        Dolphin->SetVisibility(false);
        Dolphin->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Dolphin->SetCastShadow(false);
        Dolphins.Add(Dolphin);
    }
}

void ASailingDolphinPod::BeginPlay()
{
    Super::BeginPlay();
    for (int32 I = 0; I < Dolphins.Num(); ++I)
    {
        Dolphins[I]->SetStaticMesh(DolphinMesh);
        Dolphins[I]->SetCustomPrimitiveDataFloat(0, I * 2.09f);
    }
}

void ASailingDolphinPod::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    const ASailingYachtPawn* Yacht = Cast<ASailingYachtPawn>(UGameplayStatics::GetPlayerPawn(this, 0));
    if (!Yacht || !DolphinMesh) return;

    const Sailing::FSeaFrame Sea = Yacht->SeaFrame();
    const double Visit = Sailing::DolphinVisit(GetWorld()->GetTimeSeconds());
    SetActorHiddenInGame(Visit <= 0);
    if (Visit <= 0)
    {
        bSwimming = false;
        return;
    }
    const FVector Ahead = Yacht->GetActorForwardVector().GetSafeNormal2D();
    const FVector Beam = FVector::CrossProduct(FVector::UpVector, Ahead);
    static const FVector2D Positions[] = {{-1100, 1760}, {-1450, 1930}, {-1720, 2010}};
    for (int32 I = 0; I < Dolphins.Num(); ++I)
    {
        UStaticMeshComponent* Dolphin = Dolphins[I];
        const double Phase = Sea.TimeS * 0.72 + I * 1.92;
        const FVector Goal = Yacht->GetActorLocation() + Ahead * (Positions[I].X + 80 * FMath::Sin(Phase * .48))
            + Beam * (Positions[I].Y + 2300 * (1-Visit) + 175 * FMath::Sin(Phase * .86));
        FVector Position = bSwimming ? Dolphin->GetComponentLocation() : Goal;
        FVector Motion = Yacht->GetVelocity() + (Goal - Position) * .62;
        Motion.Z = 0;
        const float Speed = FMath::Min(1250.0, Motion.Size());
        const FRotator Heading = Speed > 25.0 ? Motion.Rotation() : Ahead.Rotation();
        const float Yaw = bSwimming ? FMath::FixedTurn(Dolphin->GetComponentRotation().Yaw, Heading.Yaw, 65.0f * DeltaSeconds) : Heading.Yaw;
        Position += FRotator(0, Yaw, 0).Vector() * Speed * DeltaSeconds;
        const double Water = Yacht->SurfaceHeightM(FVector2D(Position) / CmPerM);
        Position.Z = Water * CmPerM - 900*(1-Visit) - (41.0 + 32.0 * FMath::Sin(Phase));
        Dolphin->SetWorldLocationAndRotation(Position, FRotator(-6.8 * FMath::Cos(Phase), Yaw, 4 * FMath::Sin(Phase * 1.9)));
        // The material moves the flukes up to 36 cm beyond the rest mesh.
        Dolphin->SetVisibility(Sailing::Seabed::ClearSwimVolume(*Yacht,*Dolphin,{5.,5.,40.}));
    }
    bSwimming = true;
}

ASailingJetSki* ASailingYachtPawn::RegisterHarbourLaunch(UStaticMesh* Model,FVector2D BerthM)
{
    auto* Launch=ASailingJetSki::SpawnHarbourLaunch(*this,Model,BerthM);
    if (Launch) JetSkiFleet.Add(Launch);
    return Launch;
}

ASailingJetSki* ASailingYachtPawn::RegisterMotoryacht(UStaticMesh* Model,FVector2D BerthM,double Heading,FVector SizeM,double DraftM)
{
    auto* Craft=ASailingJetSki::SpawnMotoryacht(*this,Model,BerthM,Heading,SizeM,DraftM);
    if (Craft) JetSkiFleet.Add(Craft);
    return Craft;
}

ASailingJetSki* ASailingYachtPawn::RegisterExpedition(FVector2D Position,double Heading)
{
    auto* Ship=ASailingJetSki::SpawnExpedition(*this,Position,Heading);
    if (Ship) JetSkiFleet.Add(Ship);
    return Ship;
}

ASailingTrialMode::ASailingTrialMode()
{
    DefaultPawnClass = ASailingYachtPawn::StaticClass();
    HUDClass = ASailingTrialHUD::StaticClass();
    PlayerControllerClass = ASailingPlayerController::StaticClass();
}

void ASailingTrialMode::InitializeHUDForPlayer_Implementation(APlayerController* NewPlayer)
{
    if (!Sailing::IsTitleWorld(GetWorld())) Super::InitializeHUDForPlayer_Implementation(NewPlayer);
}

void ASailingTrialMode::RestartPlayer(AController* NewPlayer)
{
    if (Sailing::IsTitleWorld(GetWorld())) return;
    using namespace Sailing::Meridian;
    if (IsValid(NewPlayer) && GetWorld()->GetMapName().EndsWith(TEXT("CoralPass")))
    {
        const FVector2D Pier=Sailing::Islands::FirstStop(EMeridianService::Port).Pier();
        const FVector2D Start=Pier-FVector2D(53.,69.);
        RestartPlayerAtTransform(NewPlayer,FTransform(FVector(Pier-Start,0.).Rotation(),At(Start,.14)));
        return;
    }
    Super::RestartPlayer(NewPlayer);
}
