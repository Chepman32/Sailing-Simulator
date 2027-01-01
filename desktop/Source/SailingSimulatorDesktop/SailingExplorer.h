#pragma once

#include "CoreMinimal.h"
#include "Camera/CameraComponent.h"
#include "SailingCargo.h"
#include "SailingExplorer.generated.h"

class ASailingYachtPawn;
class ASailingJetSki;
class UMaterialInterface;
class USailingWallet;
class USpotLightComponent;
struct FCollisionQueryParams;

enum class ESkipperMode : uint8 { Helm, Leap, Swim, Deck, Shore, JetSki, Gangway, RoadCar, SurveyCraft, PierLadder, PierMantle, Incapacitated };
enum class ESailingCrab : uint8;

UCLASS()
class USailingExplorer : public UCameraComponent
{
    GENERATED_BODY()

public:
    static constexpr float LookDegreesPerCount = .13f;
    USailingExplorer();
    void BeginPlay() override;
    virtual void GetCameraView(float DeltaTime, FMinimalViewInfo& DesiredView) override;
    void Leave(ASailingYachtPawn& Yacht, const UCameraComponent& HelmCamera);
    void Return();
    void Advance(ASailingYachtPawn& Yacht, float Dt);
    void SetMovement(FVector2D Axes, bool bFast, bool bRise, bool bSink);
    void ClearInput();
    void Look(float YawDelta, float PitchDelta);
    void Jump();
    void CrouchOrDive(const ASailingYachtPawn& Yacht);
    void ToggleTorch();
    FString UseTraversalKit(const ASailingYachtPawn& Yacht,bool bGlider);
    FString Interact(ASailingYachtPawn& Yacht, USailingWallet& Wallet);
    TOptional<FString> CollectPickup(ASailingYachtPawn& Yacht,USailingWallet& Wallet);
    FString Prompt(const ASailingYachtPawn& Yacht) const;
    ASailingJetSki* MountedJetSki() const;
    ASailingJetSki* AimedVessel(const ASailingYachtPawn& Yacht, bool bAboardOnly=false) const;
    void RecenterJetSkiView();
    void SetRearLook(bool bEnabled) { bRearLook=bEnabled; }
    void Arrive(const ASailingYachtPawn& Yacht, FVector Point, bool bWalking);
    TOptional<FVector> ClearPierFooting(const ASailingYachtPawn& Yacht, FVector Point) const;
    TOptional<FVector> PierLanding(const ASailingYachtPawn& Yacht, int32 Berth, FVector2D FromM) const;
    int32 RiddenPier() const;
    void StepOffAtPier(const ASailingYachtPawn& Yacht, FVector Point);
    void BoardAtHelm(const ASailingYachtPawn& Yacht);
    bool StartGangway(const ASailingYachtPawn& Yacht, FVector DeckFeet, FVector PierFeet, bool bAshore);
    bool StartPierClimb(const ASailingYachtPawn& Yacht,USceneComponent& Ladder);
    void DriveView(FVector CarFloor, double CarHeading);
    void SurveyView(FVector Lens, double Heading, float WaterDepth);
    void ReturnFromSurvey(const ASailingYachtPawn& Yacht);
    void CarryOnDeck(const FTransform& From,const FTransform& To);
    ESkipperMode Mode() const { return State; }
    bool Climbing() const { return State==ESkipperMode::PierLadder || State==ESkipperMode::PierMantle; }
    bool Away() const { return State != ESkipperMode::Helm; }
    bool TorchOn() const;
    void SetFrozen(bool bValue) { bFrozen = bValue; ClearInput(); }
    float DepthM() const { return Depth; }
    bool ShowAirGauge() const { return State==ESkipperMode::Swim && Depth>.04f; }
    FVector ShoreFooting() const { return Feet; }
    float TankScale() const;
    float ReserveFraction() const;
    float AirFraction() const { return Air; }
    double SwimSpeedCmS() const { return State==ESkipperMode::Swim ? Velocity.Size() : 0.; }
    uint32 SwimStrokeSequence() const { return SwimStrokes; }
    uint32 SwimBreathSequence() const { return SwimBreaths; }
    bool FastStroke() const { return bFastStroke; }
    float SwimEffort() const { return StrokeEffort; }
    void HitByTraffic(float SpeedMps);
    float HealthFraction() const { return Health; }
    float DamageVignette() const;
    bool Incapacitated() const { return State==ESkipperMode::Incapacitated || Health<=0.f; }
    void Injure(float Fraction);
    float RecoveryFade() const;
    float AirSecondsAtDepth() const;
    float RationRemaining() const { return RationTime; }
    void EatRation();
    void UseReserveAir();
    enum class EFootSurface : uint8 { Deck, Wood, Sand, WetSand, Grass, Rock, Water, Asphalt, Tile, Metal, Count };
    static EFootSurface GroundFootSurface(const FHitResult& Hit, double WaterDepthCm);
    struct FFootfall
    {
        uint32 Sequence = 0;
        EFootSurface Surface = EFootSurface::Deck;
        FVector ContactCm = FVector::ZeroVector;
        FVector VelocityCmS = FVector::ZeroVector;
        float WaterDepthM = 0.f;
        float Strength = 1.f;
        bool bRunning = false;
    };
    const FFootfall& LastFootfall() const { return Footfall; }
    struct FWaterEntry
    {
        uint32 Sequence = 0;
        FVector ContactCm = FVector::ZeroVector;
        FVector VelocityCmS = FVector::ZeroVector;
        float ImpactCmS = 0;
    };
    const FWaterEntry& LastWaterEntry() const { return WaterEntry; }

private:
    friend class USailingVoyageState;
    friend class USailingViewportClient;

    static constexpr double EyeHeight=162., CrouchEyeHeight=103., BodyRadius=23., CrownAboveEyeCm=12.;

    void PrepareFooting();
    double GroundAt(const FVector& Point, double Top, FHitResult* Contact = nullptr) const;
    void StepLeap(const ASailingYachtPawn& Yacht, float Dt);
    void StepSwim(const ASailingYachtPawn& Yacht, float Dt);
    void StepWalk(const ASailingYachtPawn& Yacht, float Dt);
    void AdvanceRecovery(ASailingYachtPawn& Yacht,float Dt);
    void UpdateSkipperBody(const ASailingYachtPawn& Yacht);
    void StepGangway(const ASailingYachtPawn& Yacht, float Dt);
    void StepPierClimb(const ASailingYachtPawn& Yacht,float Dt);
    bool TryPierMantle(const ASailingYachtPawn& Yacht);
    bool TryMantle(const ASailingYachtPawn& Yacht,FVector Direction,double ReferenceZ,bool bFromShore);
    void StepMantle(const ASailingYachtPawn& Yacht,float Dt);
    void FallFromMantle(const ASailingYachtPawn& Yacht,double Progress);
    static double MantleBodyDepth(double StartHeight,double LocalStartZ,double Progress);
    bool MantleSegmentClear(const FCollisionQueryParams& Query,FVector From,FVector To,
        double Before,double After,TOptional<double> StartHeight,double LocalStartZ) const;
    void BeginPierMotion(USceneComponent& Support,const FTransform& Frame,double Duration,ESkipperMode Mode);
    void FoldClimbingArms();
    TWeakObjectPtr<USceneComponent> ClimbSupport;
    FTransform ClimbAnchor=FTransform::Identity;
    UPROPERTY() TObjectPtr<class UProceduralMeshComponent> ClimbingArms;
    UPROPERTY() TObjectPtr<UMaterialInterface> ClimbHandsMaterial;
    FVector ClimbStartEye=FVector::ZeroVector;
    FRotator ClimbStartView=FRotator::ZeroRotator;
    double ClimbTime=0., ClimbDuration=0.;
    TOptional<double> MantleStartEyeHeight;
    TOptional<double> ShoreJumpStartZ;
    bool bClimbReturning=false;
    void StandAt(FVector Footing, FVector WalkingVelocity);
    bool HasHeadroom(FVector Footing,double StanceEyeHeight) const;
    void EnterWater(const ASailingYachtPawn& Yacht, FVector Eye, FVector EntryVelocity, float Impact);
    void RecordWaterContact(const ASailingYachtPawn& Yacht, FVector Point, FVector ImpactVelocity, float Impact);
    void Splash(const ASailingYachtPawn& Yacht, FVector Eye);
    FVector MoveDirection() const;
    bool AtLadder(const ASailingYachtPawn& Yacht) const;
    bool AtHelm() const;
    struct FPickup
    {
        Sailing::Cargo::EItem Item = Sailing::Cargo::EItem::None;
        int32 Index = INDEX_NONE;
        TOptional<ESailingCrab> Crab;
    };
    FPickup FindPickup(const ASailingYachtPawn& Yacht) const;
    ASailingJetSki* VesselUnderfoot(const ASailingYachtPawn& Yacht) const;
    ASailingJetSki* NearbyVessel(const ASailingYachtPawn& Yacht) const;
    ASailingJetSki* NearbyJetSki(const ASailingYachtPawn& Yacht) const;
    void MountJetSki(ASailingJetSki& Ski);
    void DismountJetSki(const ASailingYachtPawn& Yacht, ASailingJetSki& Ski);
    void UpdateJetSkiView(const ASailingJetSki& Ski, float Dt = 0);
    double RideHeight = 0, RidePitch = 0, RideRoll = 0;
    double RoadHeading = 0.;
    bool bRearLook = false;

    UPROPERTY() TObjectPtr<USpotLightComponent> Torch;
    TWeakObjectPtr<ASailingJetSki> Ride;
    ESkipperMode State = ESkipperMode::Helm;
    ESkipperMode SurveyOperatorMode = ESkipperMode::Shore;
    FRotator SurveyOperatorView = FRotator::ZeroRotator;
    FVector2D Movement = FVector2D::ZeroVector;
    FVector Velocity = FVector::ZeroVector;
    FVector Feet = FVector::ZeroVector; // In yacht space on deck, world space ashore.
    enum class ETraversal : uint8 { Packed, Casting, Attached, Gliding };
    ETraversal Traversal=ETraversal::Packed;
    FVector LineEnd=FVector::ZeroVector,PullTarget=FVector::ZeroVector;
    double LineDelay=0.,CastDuration=0.;
    UPROPERTY() TObjectPtr<class UProceduralMeshComponent> TraversalMesh;
    void PackTraversal();
    void StepTraversal(const ASailingYachtPawn& Yacht,float Dt,FVector& Horizontal);
    void DrawTraversal();
    FVector FloorNormal = FVector::UpVector;
    float Yaw = 0, Pitch = 0, LeapTime = 0, Depth = 0, Air = 1;
    FVector LeapEyeLocal = FVector::ZeroVector;
    FRotator LeapLook = FRotator::ZeroRotator;
    bool bLeapFreeLook = false;
    bool bSprint = false, bUp = false, bDown = false, bGrounded = false;
    float JumpBuffer = 0.f, EdgeGrace = 0.f;
    bool bDivePressedLast = false;
    bool bLeapContactReported = false;
    bool bCrouched = false, bFloating = true, bSurfaceSwim = false, bPrepared = false;
    bool bFrozen = false;
    FVector GangwayDeck = FVector::ZeroVector, GangwayPier = FVector::ZeroVector;
    float GangwaySeconds=0.f;
    bool bGangwayAshore=false;
    double StepFraction = 0.;
    double EyeHeightCm = 0., StepOffsetCm = 0., LandingOffsetCm = 0., WalkSway = 0.;
    FFootfall Footfall;
    FWaterEntry WaterEntry;
    float BreathTime = 0, RationTime = 0;
    bool bFastStroke=false;
    float StrokePhase=0.f, StrokeEffort=0.f;
    uint32 SwimStrokes=0, SwimBreaths=0;
    bool bTrafficFall=false;
    bool bStandWhenClear=false;
    float Health=1.f, SinceInjury=0.f, RecoveryTime=0.f;
    float RecentDamage=0.f;
    FVector CollapseEye=FVector::ZeroVector, CollapsedEye=FVector::ZeroVector;
    FRotator CollapseView=FRotator::ZeroRotator;
    UPROPERTY(Transient) TObjectPtr<class USkeletalMesh> SkipperShadowMesh;
    UPROPERTY() TObjectPtr<class USkeletalMeshComponent> SkipperBody;
    UPROPERTY() TObjectPtr<class UAnimSequence> ShadowWalk;
    UPROPERTY() TObjectPtr<class UAnimSequence> ShadowIdle;
    UPROPERTY() TObjectPtr<class UAnimSequence> FallAnimation;
    UPROPERTY() TObjectPtr<class UAnimSequence> StandAnimation;
    TWeakObjectPtr<UPrimitiveComponent> GroundSupport;
    float PendingImpact = 0, EntryGlide = 0, DuckDiveTime = 0, WaterHopTime = 0;

public:
    bool StandingOn(const UPrimitiveComponent& Component) const { return State==ESkipperMode::Shore && GroundSupport.Get()==&Component; }
    void CarryOnStreet(const FTransform& From,const FTransform& To);
};
