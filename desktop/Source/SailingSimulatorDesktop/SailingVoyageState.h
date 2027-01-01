#pragma once

#include "SailingPortState.h"
#include "SailingVoyageState.generated.h"

class ASailingYachtPawn;
class ASailingWeather;
class ASailingPlayerController;
class USailingWallet;

namespace Sailing
{
    // Called on the game thread. The library owns the on-disk envelope, checksum and I/O.
    bool UsesVoyageSlots(UWorld* World);
    bool CanSaveVoyage(UWorld* World);
    bool CaptureVoyage(UWorld* World, TArray<uint8>& OutPayload, FString& OutLocation);
    bool CaptureLegacyVoyage(TArray<uint8>& OutPayload);
    bool ValidateVoyage(const TArray<uint8>& Payload);
    bool RestoreVoyage(UWorld* World, const TArray<uint8>& Payload);
    bool ConsumeVoyageEvent(UWorld* World);
}

USTRUCT()
struct FSailingSavedCraft
{
    GENERATED_BODY()

    // Fixed fleet index, or a negative ID for the two independently purchased vessels.
    UPROPERTY() int32 Index=0;
    UPROPERTY() FVector2D PositionM=FVector2D::ZeroVector;
    UPROPERTY() FVector2D VelocityMps=FVector2D::ZeroVector;
    UPROPERTY() double YawRad=0.;
    UPROPERTY() double YawRate=0.;
    UPROPERTY() double BankDegrees=0.;
    UPROPERTY() double Jet=0.;
    UPROPERTY() bool bLeftBerth=false;
    UPROPERTY() bool bRidden=false;
};

USTRUCT()
struct FSailingSavedMarker
{
    GENERATED_BODY()

    UPROPERTY() FVector Position=FVector::ZeroVector;
    UPROPERTY() FString Name;
};

// One consistent snapshot of shipping, exploration and the existing Meridian ledger.
// There are no live object references in this payload.
UCLASS()
class USailingVoyageState final : public USailingPortSave
{
    GENERATED_BODY()

public:
    bool Capture(ASailingYachtPawn& Yacht,const USailingPortSave* Legacy);
    void ImportLedger(const USailingPortSave& Legacy);
    bool Apply(ASailingYachtPawn& Yacht);
    bool Valid() const;
    static bool Consume(ASailingYachtPawn& Yacht);
    static bool Safe(const ASailingYachtPawn& Yacht);

private:
    void CaptureSky(const ASailingWeather& Weather);
    void ApplySky(ASailingWeather& Weather) const;
    void CaptureSkipper(const ASailingYachtPawn& Yacht);
    void ApplySkipper(ASailingYachtPawn& Yacht) const;
    void CaptureChart(const ASailingPlayerController& Player);
    void ApplyChart(ASailingPlayerController& Player,ASailingYachtPawn& Yacht) const;
    void ApplyCraft(ASailingYachtPawn& Yacht) const;

    UPROPERTY() int32 WorldVersion=0;
    UPROPERTY() bool bCoralPass=false;
    UPROPERTY() bool bLedgerOnly=false;
    UPROPERTY() TArray<int64> Turnover;
    UPROPERTY() TSet<FIntVector> Taken;
    UPROPERTY() TArray<FSailingSavedCraft> Fleet;
    UPROPERTY() TArray<FSailingSavedMarker> Markers;
    UPROPERTY() bool bWaypoint=false;
    UPROPERTY() FVector2D Waypoint=FVector2D::ZeroVector;
    UPROPERTY() FString TargetName;
    UPROPERTY() uint8 Mission=0;
    UPROPERTY() int32 MissionIndex=INDEX_NONE;
    UPROPERTY() uint8 Practice=0;
    UPROPERTY() bool bSubmerged=false;
    UPROPERTY() double PracticeMeters=0.;

    UPROPERTY() FVector Position=FVector::ZeroVector;
    UPROPERTY() FQuat Heading=FQuat::Identity;
    UPROPERTY() FVector LinearVelocity=FVector::ZeroVector;
    UPROPERTY() FVector AngularVelocity=FVector::ZeroVector;
    UPROPERTY() double Rudder=0.;
    UPROPERTY() double Throttle=0.;
    UPROPERTY() double SheetEase=.5;
    UPROPERTY() bool bEngineOn=false;
    UPROPERTY() bool bAutoTrim=true;
    UPROPERTY() double BoomAngle=0.;
    UPROPERTY() double SailSpan=1.;
    UPROPERTY() double LeewardSide=-1.;
    UPROPERTY() FVector2D AnchorM=FVector2D::ZeroVector;
    UPROPERTY() int32 Berth=INDEX_NONE;
    UPROPERTY() FVector2D MooringCenterM=FVector2D::ZeroVector;
    UPROPERTY() FVector2D MooringBow=FVector2D(1.,0.);
    UPROPERTY() double MooringStrength=0.;
    UPROPERTY() bool bReleasing=false;
    UPROPERTY() FVector BerthLandingCm=FVector::ZeroVector;
    UPROPERTY() int32 DockingAt=INDEX_NONE;
    UPROPERTY() FVector2D DockTarget=FVector2D::ZeroVector;
    UPROPERTY() double DockBearing=0.;
    UPROPERTY() uint8 View=0;
    UPROPERTY() float ViewYaw=0.f;
    UPROPERTY() float ViewPitch=0.f;
    UPROPERTY() float ViewDistance=0.f;

    // Wind and wave field are deterministic functions of the same two sea parameters.
    UPROPERTY() float SeaTime=0.f;
    UPROPERTY() float SeaScale=1.f;
    UPROPERTY() int32 Condition=0;
    UPROPERTY() int32 Climate=0;
    UPROPERTY() int32 AutoStep=0;
    UPROPERTY() bool bAutoTime=false;
    UPROPERTY() bool bAutoWeather=false;
    UPROPERTY() float LightingDelay=0.f;
    UPROPERTY() float WeatherDelay=0.f;
    UPROPERTY() float Wetness=0.f;
    UPROPERTY() float Rainfall=0.f;
    UPROPERTY() TArray<float> LightWeights;
    UPROPERTY() TArray<float> WeatherWeights;

    UPROPERTY() uint8 Mode=0;
    UPROPERTY() FVector Feet=FVector::ZeroVector;
    UPROPERTY() FVector Eye=FVector::ZeroVector;
    UPROPERTY() FRotator Look=FRotator::ZeroRotator;
    UPROPERTY() FVector Velocity=FVector::ZeroVector;
    UPROPERTY() float Yaw=0.f;
    UPROPERTY() float Pitch=0.f;
    UPROPERTY() float Fov=0.f;
    UPROPERTY() double EyeHeight=0.;
    UPROPERTY() float Depth=0.f;
    UPROPERTY() float Air=1.f;
    UPROPERTY() float Health=1.f;
    UPROPERTY() float SinceInjury=0.f;
    UPROPERTY() float RationTime=0.f;
    UPROPERTY() bool bTorch=false;
    UPROPERTY() bool bGrounded=false;
    UPROPERTY() bool bCrouched=false;
    UPROPERTY() bool bFloating=false;
    UPROPERTY() bool bSurfaceSwim=false;

    UPROPERTY() float LeapTime=0.f;
    UPROPERTY() FVector LeapEye=FVector::ZeroVector;
    UPROPERTY() FRotator LeapLook=FRotator::ZeroRotator;
    UPROPERTY() bool bFreeLook=false;
    UPROPERTY() FVector GangwayDeck=FVector::ZeroVector;
    UPROPERTY() FVector GangwayPier=FVector::ZeroVector;
    UPROPERTY() float GangwaySeconds=0.f;
    UPROPERTY() bool bAshore=false;
    UPROPERTY() int32 CarModel=INDEX_NONE;
    UPROPERTY() FVector CarPosition=FVector::ZeroVector;
    UPROPERTY() double CarYaw=0.;
    UPROPERTY() double CarSpeed=0.;
    UPROPERTY() double CarLimit=0.;
    UPROPERTY() int32 RoadCheckpoint=INDEX_NONE;
    UPROPERTY() double RoadStarted=0.;
    UPROPERTY() uint8 OperatorMode=0;
    UPROPERTY() FRotator OperatorView=FRotator::ZeroRotator;
    UPROPERTY() bool bSubsea=false;
    UPROPERTY() FVector SurveyBase=FVector::ZeroVector;
    UPROPERTY() FVector SurveyPosition=FVector::ZeroVector;
    UPROPERTY() FVector SurveyVelocity=FVector::ZeroVector;
    UPROPERTY() double SurveyHeading=0.;
};
