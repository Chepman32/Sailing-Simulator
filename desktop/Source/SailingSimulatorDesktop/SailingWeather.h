#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SailingSpray.h"
#include "SailingSpraySheet.h"
#include "SailingBreakers.h"
#include "SailingWeather.generated.h"

namespace Sailing { struct FSeaFrame; }
class ADirectionalLight;
class AExponentialHeightFog;
class APostProcessVolume;
class ASkyLight;
class ASailingYachtPawn;
class ASailingSea;
class ASailingWake;
class ASailingJetSki;
class AStaticMeshActor;
class AVolumetricCloud;
class UExponentialHeightFogComponent;
class USailingGroundCover;
class USailingWeatherQuads;
class UInstancedStaticMeshComponent;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class UMaterialParameterCollection;
class UPointLightComponent;
class UProceduralMeshComponent;
class UStaticMeshComponent;

UCLASS()
class ASailingWeather : public AActor
{
    GENERATED_BODY()

public:
    ASailingWeather();
    void BeginPlay() override;
    void Tick(float DeltaSeconds) override;
    const TCHAR* ConditionName() const;
    void SelectCondition(int32 Index);
    void SelectLighting(int32 Choice);
    void SelectWeather(int32 Choice);
    void SetGraphicsQuality(int32 Level, bool bTarget60, bool bHardwareTracing);
    float NightWeight() const { return Strengths[3]+.68f*Strengths[4]; }
    bool MorningLight() const { return Strengths[0]>.25f && Strengths[3]>.08f && Condition==0; }
    bool EveningLight() const { return Strengths[1]+Strengths[4]>.5f; }
    float CityLightWeight() const { return Strengths[3]+.16f*Strengths[1]+.84f*Strengths[4]; }
    FVector SunDirection() const { return TowardsSun; }
    float DirectSunlight() const { return DirectBeam; }
    float Rainfall() const { return RainRate; }
    float Wetness() const { return SurfaceWetness; }
    int32 QualityLevel() const { return GraphicsQuality; }
    int32 LightingChoice() const { return bAutoTime ? 3 : (Condition == 3 ? 2 : Condition); }
    static constexpr int32 AutoChoice = 7, CalmChoice = 8;
    int32 WeatherChoice() const { return bAutoWeather ? AutoChoice : (Climate == 7 ? CalmChoice : Climate); }
    const TCHAR* ClimateName() const;
    static const TCHAR* WeatherName(int32 Index);
    struct FAircraftSound
    {
        FVector PositionCm;
        float RangeM;
        float RecessionMps;
        float Envelope;
        bool bStunt;
    };
    const TOptional<FAircraftSound>& AircraftSound() const { return LowAircraft; }
    void WhaleSpray(FVector SourceM, FVector Course, Sailing::FSeaFrame Frame, bool bBlow, float Strength);
    void BreachSpray(const ASailingYachtPawn& Yacht, FVector SourceM, FVector Course, bool bLanding, float Force);
    void SkipperSplash(const ASailingYachtPawn& Yacht, FVector ContactCm, FVector VelocityCmS, float Force, bool bEntry);
    void RequestLightning() { bLightningRequested = true; }

private:
    friend class USailingVoyageState;
    friend class FSailingLocalFlights;
    friend class FSailingAircraftSoundTest;
    friend class FSailingVolcanoCadence;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> LavaBombs;
    TOptional<FVector> VolcanoVentCm;
    double VolcanoTimeOffset = 0.;
    void UpdateVolcano(double Time);
    UPROPERTY() TObjectPtr<UStaticMeshComponent> Floatplane;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> Airliner;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> CrossingAirliner;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> StuntPlane;
    UPROPERTY() TObjectPtr<UProceduralMeshComponent> TowBanner;
    UPROPERTY() TObjectPtr<UProceduralMeshComponent> DisplaySmoke;
    FVector FlightOrigin=FVector::ZeroVector, FlightAxis=FVector::RightVector, FlightAcross=FVector::ForwardVector;
    int32 FlightNumber=INDEX_NONE;
    double FlightHeights[33]={};
    UPROPERTY() TObjectPtr<UStaticMeshComponent> PortWingLight;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> StarboardWingLight;
    TOptional<FAircraftSound> LowAircraft;
    TArray<FVector> BannerVertices, BannerNormals, SmokeVertices;
    TArray<FVector2D> BannerUVs, SmokeUVs;
    TArray<FLinearColor> SmokeColors;
    void PrepareAircraft();
    void UpdateBanner(double Age);
    void UpdateSmoke(double Age, const FVector& Eye);
    FVector FlightPosition(double Age, bool Stunt) const;
    void UpdateAircraft(float Time, const FVector& Eye);
    void UpdateRain(float Strength, float DeltaSeconds, const FVector& Eye, const FVector& Right, const FVector& Wind);
    void UpdateAirborne(float Amount, float Dt, const FVector& Eye, FRotator View, FVector Wind);
    void UpdateSpindrift(const ASailingYachtPawn& Yacht, float Air, const FVector& Eye, const FVector& Forward, const FVector& Right);
    void EmitCraftSpray(const ASailingYachtPawn& Yacht,const ASailingJetSki& Ski,const FVector& Wind,float Now);
    void EmitShoreSpray(Sailing::FSeaFrame Frame, const FVector& EyeM, const FVector& Forward, const FVector& Right, const FVector& Wind);
    Sailing::FSprayPuff* AcquireBowPuff(int32 Side, float Now, bool bStrike);
    void ShedDrops(const Sailing::FSprayPuff& Fan, int32 Count);
    void StartStrike(float Time, const FVector& Eye, const FVector& Forward, const FVector& Right);
    void AddBolt(const TArray<FVector>& Path, const FVector& Eye, float WidthCm, float Strength);
    void UpdateSunShadows();

    UPROPERTY(EditAnywhere, Category = "Weather") TObjectPtr<ADirectionalLight> Sun;
    UPROPERTY(EditAnywhere, Category = "Weather") TObjectPtr<ADirectionalLight> Moon;
    UPROPERTY(EditAnywhere, Category = "Weather") TObjectPtr<ASkyLight> Sky;
    UPROPERTY(EditAnywhere, Category = "Weather") TObjectPtr<AStaticMeshActor> SkyDome;
    UPROPERTY(EditAnywhere, Category = "Weather") TObjectPtr<AVolumetricCloud> Clouds;
    UPROPERTY(EditAnywhere, Category = "Weather") TObjectPtr<UMaterialInterface> CloudMaterial;
    UPROPERTY(EditAnywhere, Category = "Weather") TObjectPtr<AExponentialHeightFog> Fog;
    UPROPERTY(EditAnywhere, Category = "Weather") TObjectPtr<APostProcessVolume> Optics;
    UPROPERTY(EditAnywhere, Category = "Weather") TObjectPtr<UMaterialInterface> RainMaterial;
    UPROPERTY(EditAnywhere, Category = "Weather") TObjectPtr<UMaterialInterface> LightningMaterial;
    UPROPERTY(EditAnywhere, Category = "Weather") TObjectPtr<UMaterialParameterCollection> CoastalWeather;
    UPROPERTY() TObjectPtr<UProceduralMeshComponent> Rain;
    UPROPERTY() TObjectPtr<USailingWeatherQuads> Aerosols;
    TArray<FVector4> AirSeeds;
    TArray<FVector> AirVertices;
    TArray<FLinearColor> AirColors;
    FVector AirTravel=FVector::ZeroVector;
    float AirDensity=0.f;
    UPROPERTY() TObjectPtr<USailingGroundCover> GroundCover;
    UPROPERTY() TObjectPtr<USailingWeatherQuads> SprayQuads;
    UPROPERTY() TObjectPtr<UProceduralMeshComponent> BreakerLips;
    Sailing::FBreakingSheets BreakingSheets;
    UPROPERTY() TObjectPtr<UProceduralMeshComponent> Bolt;
    UPROPERTY() TObjectPtr<UPointLightComponent> StrikeLight;
    UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> CloudInstance;
    UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> DistantSky;
    UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> BoltInstance;
    UPROPERTY() TObjectPtr<UMaterialInterface> UnderwaterMaterial;
    UPROPERTY() TObjectPtr<UMaterialInterface> SceneDenoise;
    UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> UnderwaterOptics;
    UPROPERTY(Transient) TObjectPtr<UExponentialHeightFogComponent> HeightFog;
    UPROPERTY(Transient) TObjectPtr<ASailingSea> SeaActor;
    TWeakObjectPtr<ASailingWake> Wake;
    FVector RainTravel = FVector::ZeroVector;
    float SurfaceWetness = 0.f;
    FLinearColor GrassContact = FLinearColor::Transparent;
    FVector TowardsSun=FVector::ZeroVector;
    float DirectBeam=0.f;
    float RainRate = 0.f;
    FBox LastRainShelter{ForceInit};
    float SeaScale = 1.f;
    FLinearColor AirFogColor = FLinearColor::Black;
    FLinearColor AirSkyScatter = FLinearColor::White;
    float PreviousImmersion = 0;
    bool bAirUsesVolume = false;
    bool bUnderwaterOpticsActive = false;
    int32 GraphicsQuality = 2;

    FRandomStream Random{73};
    UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> RainInstance;
    static constexpr int32 CrestPuffCount = 96, BowPuffsPerSide = 48, WhalePuffCount = 16, BreachPuffCount = 48, SkipperPuffCount = 36;
    static constexpr int32 FirstShorePuff = CrestPuffCount + 2*BowPuffsPerSide + WhalePuffCount + BreachPuffCount;
    static constexpr int32 ShorePuffCount = 48;
    Sailing::FSprayPuff SprayPuffs[FirstShorePuff + ShorePuffCount + SkipperPuffCount];
    Sailing::FSprayDrop SprayDrops[384];
    Sailing::FSpraySheet ChineSheets[2];
    TWeakObjectPtr<ASailingJetSki> SheetCraft;
    int32 NextDrop=0;
    FRandomStream DropRandom{2591};
    FRandomStream SprayRandom{4387};
    FRandomStream ShoreRandom{6831};
    float NextShoreSpray = 0.f;
    int32 OriginalCascades = INDEX_NONE;
    float OriginalCascadeDistance = 0.f, OriginalFieldDistance = 0.f;
    float OriginalDistribution = 0.f, OriginalTransition = 0.f;
    float OriginalShadowBias = 0.f, OriginalShadowSlopeBias = 0.f;
    bool bOriginalFieldShadows = false;
    bool bNearGround = false, bFastShadows = false;
    float NextGroundCheck = 0.f;
    int32 NextShorePuff = 0;
    int32 NextCrestPuff = 0, NextBowPuff[2] = {};
    int32 NextSkipperPuff = 0;
    float LastThrown[2] = {-10.f,-10.f};
    float NextSheet[2] = {};
    float NextCraftSpray = 0.f;
    float NextSprayTime = 0;
    TArray<FVector> SprayVertices;
    TArray<FVector2D> SprayUVs;
    TArray<FLinearColor> SprayColors;
    TArray<FVector> BoltVertices;
    TArray<FVector2D> BoltUVs;
    TArray<FLinearColor> BoltColors;
    TArray<int32> BoltIndices;
    float Strengths[5] = {1.f};
    int32 Condition = 0;
    int32 Climate = 0, AutoStep = 0;
    float ClimateMix[8] = {1};
    bool bAutoTime = false, bAutoWeather = false;
    float NextLighting = 0, NextWeather = 0;
    float StrikeTime = -100.0f;
    float NextStrike = 6.0f;
    float PreviousFlash = 0.0f;
    bool bAtmosphereDirty = true;
    bool bLightningRequested = false;

    FString CapturePath;
    int32 Frames = 0;
    int32 CaptureFrame = 0;
};
