#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/HUD.h"
#include "GameFramework/Pawn.h"
#include "SailingPhysics.h"
#include "SailingShoreGuard.h"

#include <atomic>

#include "SailingTrial.generated.h"

class USailingHullComponent;
class UCameraComponent;
class UInstancedStaticMeshComponent;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class UPointLightComponent;
class UProceduralMeshComponent;
class USpringArmComponent;
class UStaticMesh;
class UStaticMeshComponent;
class AStaticMeshActor;
class ASailingWeather;
class ASailingJetSki;
class ASailingPlayerController;
class USailingExplorer;
class USailingHandTools;
class USailingEntryBubbles;
class USailingMarineTraffic;
class USailingCrabs;
class USailingFinds;
class USailingSeabed;
class ASailingSea;
class ASailingMegaIsland;
namespace Sailing::Sand { class FBeachFlow; struct FTransfer; }

enum class EYachtView : uint8 { Chase, Helm, Orbit, Drone };

struct FBowContact
{
    FVector WaterlineM = FVector::ZeroVector, StrikeM = FVector::ZeroVector;
    FVector2D FoamDriftMps = FVector2D::ZeroVector;
    float LastStrikeS = -10.f, StrikeMps = 0.f, Sheet = 0.f;
};

UCLASS()
class ASailingYachtPawn : public APawn
{
    GENERATED_BODY()

public:
    ASailingYachtPawn();
    void BeginPlay() override;
    void EndPlay(const EEndPlayReason::Type Reason) override;
    void Tick(float DeltaSeconds) override;
    void CalcCamera(float DeltaSeconds, FMinimalViewInfo& OutView) override;
    void AsyncPhysicsTickActor(float DeltaSeconds, float SimTime) override;
    Sailing::FSeaFrame SeaFrame() const { return WaterFrame.load(std::memory_order_relaxed); }
    Sailing::FBoatWake BoatWake() const;
    USailingMarineTraffic& Traffic() const { return *MarineTraffic; }
    USailingCrabs& Crabs() const { return *ShoreCrabs; }
    USailingFinds& Finds() const { return *CoastalFinds; }
    bool HasCoralCoast() const { return bCoralPass; }
    ASailingMegaIsland* Meridian() const { return City.Get(); }
    bool CanOfferMooring(int32 Berth) const;
    bool BeginMooring(int32 Berth);
    bool MooringInProgress() const;
    bool MooringInterrupted() const;
    bool ShowReturnHint(double Now) const { return Now < ReturnHintUntil; }
    FVector MooringLanding() const { return BerthLandingCm; }
    void ReleaseMooring();
    const Sailing::FShoreMap* ShoreGeometry() const { return ShoreMap.Get(); }
    double SurfaceHeightM(FVector2D XYm) const;
    double RenderedSurfaceHeightM(FVector2D XYm) const { return RenderedSurfaceHeightM(XYm,SeaFrame()); }
    double RenderedSurfaceHeightM(FVector2D XYm, Sailing::FSeaFrame Frame) const;
    const Sailing::FWaterImpacts& SurfaceImpacts() const { return Impacts; }
    TConstArrayView<FBowContact> BowContacts() const { return BowWater; }
    const Sailing::FWakeHistory& ShedWake() const { return WakeTrail; }
    void DisturbSurface(FVector PositionCm, float HeightM);
    void WhaleContact(FVector PositionCm, float Strength, bool bDistant);
    void SetSeaScale(float Scale) { SeaScale.store(Scale, std::memory_order_relaxed); }
    void SetDeckLights(float Strength);
    void SetSurfaceWetness(float Wetness);
    const Sailing::FHelm& ReadHelm() const { return Helm; }
    FVector2f PropImmersion() const { return WetProps.load(std::memory_order_relaxed); }
    Sailing::FSail ReadSail() const;
    void DriveHelm(float DeltaSeconds, int32 Steering, int32 Throttle, int32 Ease);
    void SetRudder(double Value);
    void SetThrottle(double Value);
    void SetEngineRunning(bool bRunning);
    void ResumeAutoTrim() { Helm.bAutoTrim = true; }
    void CycleView();
    void SelectView(EYachtView Next);
    float PhoneLift() const { return HandsetLift; }
    EYachtView CurrentView() const { return View; }
    void RecenterView();
    void SetRearLook(bool bEnabled);
    void OrbitView(FVector2D Pixels);
    void ZoomView(double WheelDelta);
    void SetCinematic(bool bEnabled);
    bool IsCinematic() const { return bCinematic; }
    const TCHAR* ViewName() const;
    USailingExplorer& Explorer() const { return *SkipperView; }
    TConstArrayView<TObjectPtr<ASailingJetSki>> JetSkis() const { return JetSkiFleet; }
    ASailingJetSki* RegisterHarbourLaunch(UStaticMesh* Model,FVector2D BerthM);
    ASailingJetSki* RegisterMotoryacht(UStaticMesh* Model,FVector2D BerthM,double Heading,FVector SizeM,double DraftM);
    ASailingJetSki* RegisterExpedition(FVector2D Position,double Heading);
    USailingEntryBubbles& EntryBubbles() const { return *Bubbles; }
    void ToggleExplorer();
    TOptional<FVector> FindTravelSpot(FVector2D PinM, bool* OutOnFoot = nullptr) const;
    bool TravelTo(FVector ApprovedSpot);
    uint32 TravelSequence() const { return TravelSerial; }
    FVector WorldFocus() const;
    FVector CoastalViewLocation() const;
    double DeckFloor(FVector LocalFeet, double Top) const;
    bool HasDetailedHull() const;
    bool DeckWall(FVector From, FVector To) const;

private:
    friend class USailingVoyageState;
    UPROPERTY() TObjectPtr<USailingHullComponent> Hull;
    UPROPERTY() TObjectPtr<UProceduralMeshComponent> HullVisual;
    UPROPERTY() TObjectPtr<UProceduralMeshComponent> MainSail;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> Catamaran;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> SkipperModel;
    UPROPERTY() TObjectPtr<USailingExplorer> SkipperView;
    UPROPERTY() TObjectPtr<USailingHandTools> HandTools;
    UPROPERTY(Transient) TArray<TObjectPtr<ASailingJetSki>> JetSkiFleet;
    UPROPERTY() TObjectPtr<USailingEntryBubbles> Bubbles;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> Rig;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> Jib;
    UPROPERTY() TObjectPtr<USceneComponent> Boom;
    UPROPERTY() TObjectPtr<USpringArmComponent> ChaseArm;
    UPROPERTY() TObjectPtr<UCameraComponent> ChaseCamera;
    UPROPERTY() TObjectPtr<UCameraComponent> HelmCamera;
    UPROPERTY() TObjectPtr<UPointLightComponent> CockpitLamp;
    UPROPERTY() TObjectPtr<UPointLightComponent> PortLamp;
    UPROPERTY() TObjectPtr<UPointLightComponent> StarboardLamp;

    UPROPERTY() TObjectPtr<USailingMarineTraffic> MarineTraffic;
    UPROPERTY() TObjectPtr<USailingCrabs> ShoreCrabs;
    UPROPERTY() TObjectPtr<USailingFinds> CoastalFinds;
    UPROPERTY() TObjectPtr<USailingSeabed> Seabed;
    UPROPERTY() TObjectPtr<ASailingMegaIsland> City;
    Sailing::FTrafficWater PhysicsTraffic;
    Sailing::FHelm Helm;
    FCriticalSection HelmMutex;
    Sailing::FHelm PhysicsHelm;
    // Accessed under HelmMutex. Chaos restarts its clock on level travel.
    TOptional<float> ResumeSeaTime;
    float SeaTimeOffset=0.f;
    bool bVoyageEvent=false;
    Sailing::FMooringDrive MooringDrive, PhysicsMooringDrive;
    enum class EBerthing : uint8 { Idle, Braking, Following, Securing, Stopping, Stopped };
    using FMooringRoute = TArray<Sailing::FMooringPose, TInlineAllocator<4>>;
    EBerthing Berthing = EBerthing::Idle;
    int32 ApproachingBerth = INDEX_NONE, MooringWaypoint = 0;
    FVector BerthLandingCm = FVector::ZeroVector;
    Sailing::FMooringPose BerthTarget;
    FMooringRoute MooringRoute;
    double ReturnHintUntil = 0.;
    double MooringCheckIn = 0., MooringStalledFor = 0., MooringBestError = DBL_MAX;
    void PrepareToLeaveHelm();
    void UpdateExplorerView();
    Sailing::FMooringPose MooringPose() const;
    bool MooringLegClear(Sailing::FMooringPose From, Sailing::FMooringPose To) const;
    bool FindMooringRoute(Sailing::FMooringPose From, Sailing::FMooringPose To, FMooringRoute& Result) const;
    TOptional<FVector> PlanMooring(int32 Berth, Sailing::FMooringPose& Target) const;
    void AdvanceMooring(double Dt);
    TSharedPtr<const Sailing::FShoreMap, ESPMode::ThreadSafe> ShoreMap;
    Sailing::FShoreGuard PhysicsShoreGuard;
    std::atomic<bool> bRefloatRequested{false};
    void RefloatIfGrounded();
    Sailing::FWaterImpacts Impacts, PhysicsImpacts;
    Sailing::FWakeHistory WakeTrail, PhysicsWakeTrail;
    double LastBowClearance[2] = {};
    FBowContact BowWater[2];
    void UpdateBowContact();
    std::atomic<Sailing::FSeaFrame> WaterFrame{Sailing::FSeaFrame{}};
    std::atomic<float> SeaScale{1.0f};
    std::atomic<FVector2f> WetProps{FVector2f::ZeroVector};
    double BoomAngle = 0.0;
    double SailSpan = 1.0;
    double LeewardSide = -1.0;
    void ActivateView();
    void UpdateView(float DeltaSeconds);
    float HandsetLift = 0.f;
    bool bToolCamera = false;
    bool UsingHelmEye() const { return (View==EYachtView::Helm || HandsetLift>0.f || bToolCamera) && !bCinematic; }
    EYachtView View = EYachtView::Chase;
    float ViewPitch = 0;
    float ReadingYaw = 0, ReadingPitch = -3;
    float ViewYaw = 0;
    float ChaseSpeed = 0;
    float ChaseTurn = 0;
    bool bRearLook = false;
    float ViewDistanceCm = 0;
    float CinematicYaw = 0;
    float CinematicPitch = 0;
    float CinematicDistanceCm = 0;
    bool bCinematic = false;
    bool bCoralPass = false;
    TWeakObjectPtr<ASailingSea> SurfaceForSampling;
    bool bKeyboardRudder = false;
    uint32 TravelSerial = 0;
    std::atomic<bool> bResetPhysicsTravel{false};
};

UCLASS()
class ASailingSea : public AActor
{
    GENERATED_BODY()

public:
    ASailingSea();
    void OnConstruction(const FTransform& Transform) override;
    void BeginPlay() override;
    void Tick(float DeltaSeconds) override;

    UMaterialInstanceDynamic* SurfaceMaterial() const;
    void SetPrecipitation(float Intensity, float Wetness);
    void TrackBeach(UProceduralMeshComponent& Ground,const Sailing::Sand::FTransfer* Stroke,
                    FName Name,TConstArrayView<FIntVector> Saved);
    void SaveBeachWater(class USailingPortSave& Profile) const;
    double BeachHeight(FVector2D P,double Ocean) const;
private:
    TSharedPtr<Sailing::Sand::FBeachFlow> BeachFlow;
    UPROPERTY(Transient) TObjectPtr<UTexture2D> SandFlowTexture;
    void BuildSurface();
    void BindSurfProfile();
    void SetSurfaceFrame(Sailing::FSeaFrame Frame);
    void UpdateChannelBuoys(const ASailingYachtPawn& Yacht, float DeltaSeconds);

    struct FChannelBuoy
    {
        TWeakObjectPtr<AStaticMeshActor> Actor;
        FTransform Mooring;
    };
    TArray<FChannelBuoy> ChannelBuoys;

    UPROPERTY(EditAnywhere, Category = "Sea") TObjectPtr<UMaterialInterface> WaterMaterial;
    UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> Water;
    UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> Shore;
    UPROPERTY(Transient) TArray<TObjectPtr<UMaterialInstanceDynamic>> TidalStone;
    UPROPERTY(Transient) TObjectPtr<UTexture2D> SurfProfile;
    UPROPERTY(Transient) TObjectPtr<UTexture2D> CityCoastField;
    UPROPERTY(Transient) TObjectPtr<UTexture2D> RockFlow;
    UPROPERTY(Transient) TObjectPtr<UTexture2D> RockWash;
    uint32 SentWakeRevision = MAX_uint32;
    Sailing::FSeaFrame PreviousSurfaceFrame{};
    // Parameter indices are local to one dynamic material instance.
    TWeakObjectPtr<UMaterialInstanceDynamic> WaveOwner;
    int32 WaveIndices[Sailing::SeaWaveCount]{};
    TOptional<float> UploadedPreviousScale;
    uint32 ActiveModes = 0;
    UPROPERTY() TArray<TObjectPtr<UProceduralMeshComponent>> SurfaceTiles;
};

UCLASS()
class ASailingTrialHUD : public AHUD
{
    GENERATED_BODY()

public:
    void BeginPlay() override;
    ASailingTrialHUD();
    void DrawHUD() override;
    void Tick(float DeltaSeconds) override;
    double ThrottleAt(double ScreenY) const;
    FName NavigatePhone(FName From, FVector2D Direction) const;
    bool PhoneTarget(FName Name, FVector2D& UV) const;
    float InputScale() const { return UIScale; }

private:
    void DrawPhone(const ASailingPlayerController& Player, const ASailingYachtPawn& Yacht, FVector2D Size);
    UPROPERTY() TObjectPtr<UStaticMesh> PhoneModel;
    UPROPERTY() TObjectPtr<UTexture2D> PhoneAtlas;
    UPROPERTY() TObjectPtr<UTexture2D> PhoneWallpaper;
    UPROPERTY(Transient) TObjectPtr<class UTextureRenderTarget2D> PhoneDisplay;
    UPROPERTY() TObjectPtr<UMaterialInterface> PhoneFinish;
    UPROPERTY() TObjectPtr<UMaterialInterface> PhoneLayer;
    TSharedPtr<struct FPhoneProjection> PhoneProjection;
    bool DrawDeckPanel(const ASailingPlayerController& Player, const ASailingYachtPawn& Yacht, FVector2D Size);
    bool DrawTools(const ASailingPlayerController& Player, FVector2D Size);
    UPROPERTY() TObjectPtr<ASailingWeather> Weather;
    UPROPERTY() TObjectPtr<UTexture2D> HelmAtlas;
    UPROPERTY() TObjectPtr<UTexture2D> InventoryArt;
    UPROPERTY() TObjectPtr<UTexture2D> CargoArt;
    UPROPERTY() TObjectPtr<UFont> HelmFont;
    float ThrottleTop = 0;
    float ThrottleHeight = 1;
    float UIScale = 1;
    float DisplayedHealth = 1.f;
};

UCLASS()
class ASailingGrove : public AActor
{
    GENERATED_BODY()

public:
    ASailingGrove();

    UFUNCTION(BlueprintCallable, Category = "Sailing|Editor")
    void Plant(UStaticMesh* Tree, const TArray<FTransform>& Transforms);

private:
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Palms;
};

UCLASS()
class ASailingDolphinPod : public AActor
{
    GENERATED_BODY()

public:
    ASailingDolphinPod();
    void BeginPlay() override;
    void Tick(float DeltaSeconds) override;

private:
    static constexpr int32 PodSize = 3;
    UPROPERTY(EditAnywhere, Category = "Wildlife") TObjectPtr<UStaticMesh> DolphinMesh;
    UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Dolphins;
    bool bSwimming = false;
};

UCLASS()
class ASailingTrialMode : public AGameModeBase
{
    GENERATED_BODY()

public:
    ASailingTrialMode();
    void InitializeHUDForPlayer_Implementation(APlayerController* NewPlayer) override;
    virtual void RestartPlayer(AController* NewPlayer) override;
};
