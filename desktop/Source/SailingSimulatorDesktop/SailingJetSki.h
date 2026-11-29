#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SailingJetSkiMotion.h"
#include "SailingJetSki.generated.h"

class ASailingYachtPawn;
class UStaticMesh;
class UStaticMeshComponent;

UCLASS()
class ASailingJetSki : public AActor
{
    GENERATED_BODY()

public:
    ASailingJetSki();
    static void SpawnFleet(ASailingYachtPawn& Yacht, TArray<TObjectPtr<ASailingJetSki>>& Fleet);
    static ASailingJetSki* SpawnHarbourLaunch(ASailingYachtPawn& Yacht,UStaticMesh* Model,FVector2D BerthM);
    static ASailingJetSki* SpawnExpedition(ASailingYachtPawn& Yacht,FVector2D Position,double Heading);
    void BuildExpeditionDeck(int32 Tier);
    void AimDavit(FVector HookCm);
    bool IsExpedition() const { return ExpeditionTier>0; }
    const TCHAR* VesselName() const
    {
        return ExpeditionTier==2 ? TEXT("Meridian megayacht") : ExpeditionTier==1 ? TEXT("Expedition vessel") :
            bLaunch ? TEXT("Meridian launch") : TEXT("Jet ski");
    }
    void SetDeckLoad(bool bLoaded) { bDeckLoad=bLoaded; }
    bool IsHarbourLaunch() const { return bLaunch; }
    void Advance(const ASailingYachtPawn& Yacht, float Dt);
    void SetRidden(bool bValue);
    void SetInput(double Gas, double Turn) { Throttle = Gas; Steering = Turn; }
    bool CanDismount() const { return Motion.SpeedMps() < 2.3; }
    bool HasWaterClearance() const;
    const Sailing::FJetSkiMotion& Drive() const { return Motion; }
    FName BerthName() const { return Berth; }
    FVector Seat() const;
    bool CanArrive(const ASailingYachtPawn& Yacht, FVector2D At) const;
    void Arrive(const ASailingYachtPawn& Yacht, FVector2D At);

private:
    bool HasWaterClearance(FVector2D PositionM, FVector2D Bow) const;
    void StepPose(const ASailingYachtPawn& Yacht, double Dt);
    void ShowPose(double Alpha);
    FTransform PreviousPose = FTransform::Identity, CurrentPose = FTransform::Identity;
    FVector SuspensionVelocity = FVector::ZeroVector;

    UPROPERTY() TObjectPtr<UStaticMeshComponent> Body;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> Boom;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> Cable;
    UPROPERTY() TArray<TObjectPtr<UStaticMesh>> AvailableModels;
    Sailing::FJetSkiMotion Motion;
    FVector2D PositionM = FVector2D::ZeroVector;
    FName Berth;
    double Accumulator = 0;
    double Throttle = 0, Steering = 0;
    double SeatHeightCm = 58.;
    bool bRidden = false;
    bool bLaunch = false;
    bool bDeckLoad=false;
    int32 ExpeditionTier=0;
};
