#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SailingJetSkiMotion.h"
#include "SailingPhysics.h"
#include "SailingJetSki.generated.h"

class ASailingYachtPawn;
class UStaticMesh;
class UStaticMeshComponent;
class UCanvas;
class UCanvasRenderTarget2D;
class UMaterialInterface;
class UMaterialInstanceDynamic;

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
            IsTender() ? TEXT("Motorboat") : bLaunch ? TEXT("Meridian launch") : bMotoryacht ? TEXT("Motoryacht 35") : TEXT("Jet ski");
    }
    void SetDeckLoad(bool bLoaded) { bDeckLoad=bLoaded; }
    bool IsHarbourLaunch() const { return bLaunch; }
    static ASailingJetSki* SpawnMotoryacht(ASailingYachtPawn& Yacht,UStaticMesh* Model,
        FVector2D BerthM,double Heading,FVector SizeM,double DraftM);
    bool IsTender() const { return TenderSizeM.X>0.; }
    bool IsMotoryacht() const { return bMotoryacht; }
    bool HasLeftBerth() const { return bLeftBerth; }
    FVector HelmControl() const;
    bool AimsAtHelm(FVector Eye,FVector Forward) const;
    bool MotoryachtDeckFooting(FHitResult& Floor) const;
    bool HasNavigationDisplay() const { return NavigationChart!=nullptr; }
    void Advance(ASailingYachtPawn& Yacht, float Dt);
    void SetRidden(bool bValue);
    void SetInput(double Gas, double Turn) { Throttle = Gas; Steering = Turn; }
    bool CanDismount() const { return Motion.SpeedMps() < 2.3; }
    bool HasWaterClearance() const;
    double EngineLoad() const
    {
        const double Limit=bMotoryacht && !IsExpedition() ? MotoryachtThrust : 1.;
        return FMath::Min(1.,FMath::Abs(Motion.Jet)/Limit);
    }
    const Sailing::FJetSkiMotion& Drive() const { return Motion; }
    FVector2D WaterlineSizeM() const; // Length, beam in metres; visual and flotation share the hull dimensions.
    FName BerthName() const { return Berth; }
    FVector Seat() const;
    bool CanArrive(const ASailingYachtPawn& Yacht, FVector2D At) const;
    void Arrive(const ASailingYachtPawn& Yacht, FVector2D At);

private:
    friend class USailingVoyageState;
    bool HasWaterClearance(FVector2D PositionM, FVector2D Bow) const;
    void StepPose(const ASailingYachtPawn& Yacht, double Dt);
    void FitNavigation();
    UFUNCTION() void PaintNavigation(UCanvas* Canvas,int32 Width,int32 Height);
    UPROPERTY() TObjectPtr<UMaterialInterface> ChartMaterial;
    UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> NavigationSurface;
    UPROPERTY(Transient) TObjectPtr<UCanvasRenderTarget2D> NavigationChart;
    double NextChartUpdate=0.;
#if WITH_DEV_AUTOMATION_TESTS
    friend class FMotoryachtHelmTest;
    FString PaintedSpeedLabel;
#endif
    void ShowPose(double Alpha);
    FTransform PreviousPose = FTransform::Identity, CurrentPose = FTransform::Identity;
    Sailing::FWaterplaneMotion Ride;
    double KeelDepthM=.34;

    UPROPERTY() TObjectPtr<UStaticMeshComponent> Body;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> HelmHull;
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
    static constexpr double MotoryachtThrust=.74;
    bool bMotoryacht = false;
    FVector TenderSizeM=FVector::ZeroVector;
    bool bLeftBerth = false;
    bool bDeckLoad=false;
    int32 ExpeditionTier=0;
};
