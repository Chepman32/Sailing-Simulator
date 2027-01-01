#pragma once

#include "Engine/GameViewportClient.h"
#include "RenderCommandFence.h"
#include "SailingDisplay.h"
#include "SailingViewportClient.generated.h"

class ACameraActor;
class ASailingWeather;
class UMaterialInterface;
class SWidget;
class ISceneViewExtension;
UCLASS()
class USailingViewportClient : public UGameViewportClient
{
    GENERATED_BODY()

public:
    void Init(FWorldContext& WorldContext, UGameInstance* Instance, bool bCreateAudioDevice) override;
    void DetachViewportClient() override;
    void FinalizeViews(FSceneViewFamily* Family, const TMap<ULocalPlayer*, FSceneView*>& PlayerViews) override;
    float FramesPerSecond() const { return DisplayFPS; }
    void EnterTitle();
    void BeginTravel();
    bool IsStartupLoading() const { return StartupOverlay.IsValid(); }
    FIntPoint RenderResolution() const { return RequestedResolution; }
    void SetRenderResolution(FIntPoint Size);
    bool OffersShadingBudget() const;
    Sailing::EShadingMode GetShadingMode() const { return ShadingMode; }
    void SetShadingMode(Sailing::EShadingMode Mode);
    void SetUltra(bool bEnabled);
#if PLATFORM_MAC
    bool ShouldUpscaleDisplay(const FSceneViewFamily& Family) const;
#endif

private:
    void InitializeDisplay();
    void ApplyRenderResolution();
    FIntPoint RequestedResolution = FIntPoint::ZeroValue;
    Sailing::FShadingBudget ShadingBudget;
    FIntPoint BudgetOutput = FIntPoint::ZeroValue;
    float FixedShadingFraction = 1.f;
    bool bUltra = false;
    Sailing::EShadingMode ShadingMode = PLATFORM_MAC ? Sailing::EShadingMode::Target30 : Sailing::EShadingMode::Native;
    void ShowStartupOverlay();
    void RemoveStartupOverlay();
    TSharedPtr<SWidget> StartupOverlay;
    double FirstStartupView=-1., SceneryReadySince=-1.;
    double MipRequestChangedAt=0.;
    int32 PreviousMipRequests=INDEX_NONE;
    int32 StartupViews=0;
    int32 FirstLitView=0;
    FRenderCommandFence StartupFence;
    bool bStartupFencePending=false;

    void RecordBenchmark(FIntPoint Size, double Now);
    bool bFirstPersonRun=false;
    struct FFirstPersonRun;
    TSharedPtr<FFirstPersonRun> FirstPersonRun;
    void MeasureFirstPerson(FSceneViewFamily& Family, double Now);
    bool PrepareDiveBenchmark();
    bool PrepareAlongsideBenchmark();
    void UpdateWaterView();
    FString WaterView, WaterFrames, CaptureTimes;
    TWeakObjectPtr<ACameraActor> WaterCamera;
    float WaterViewStart = -1, EntryTime = -1;
    bool bPierReplayStarted=false;
    int32 CapturedFrames = 0, WaterFrameCount = 150;
    bool bCaptureJpeg = false;
    bool bReplayFlareFired = false;
    bool bStartAlongside = false;

    // Optional Shipping replay on the regular player camera, physics and controls.
    void UpdateHarbourRoute(FIntPoint Size, double Now);
    enum class EHarbourLeg : uint8 { Approach, Harbour, Landing, Leap, Swim, Ladder, Pier, Street };
    struct FHarbourFrame
    {
        float Seconds, WallMs, GameMs, RenderMs, RHIMs, GPUMs;
        float X, Y, Speed, Depth, Primary, Reconstructed;
        int32 WantedMips, PendingDistricts, Image;
        uint32 PSOs;
        EHarbourLeg Leg;
    };
    FString HarbourRoutePath;
    TArray<FHarbourFrame> HarbourFrames;
    TWeakObjectPtr<ASailingWeather> HarbourWeather;
    EHarbourLeg HarbourLeg=EHarbourLeg::Approach;
    double HarbourStart=-1., HarbourPreviousFrame=0., HarbourLegStart=0., HarbourNextSample=0., HarbourNextImage=0.;
    int32 HarbourWaypoint=0, HarbourImages=0, HarbourPendingDistricts=0, HarbourWantedMips=0;
    bool bHarbourRoutePrepared=false, bHarbourRouteCapture=false;
#if PLATFORM_MAC
    TSharedPtr<ISceneViewExtension,ESPMode::ThreadSafe> DisplayExtension;
    void RegisterDisplayUpscaler();
    void FinishWindowHandoff();
    FDelegateHandle WindowHandoff;
    bool bArmBackgroundIdle = false;
    bool bArrivalStreamingBoost = false;
    bool bArrivalHitsQueued = false;
    struct FMetalWarmup;
    TSharedPtr<FMetalWarmup,ESPMode::ThreadSafe> MetalWarmup;
    TArray<TWeakObjectPtr<UMaterialInterface>> PendingHitMaterials;
    bool MetalLightingReady(const FSceneViewFamily& Family);
#endif
    FIntPoint PreviousSize = FIntPoint::ZeroValue;
    float ReconstructionScale = 1;
    double GpuTotalMs = 0;
    int32 GpuSamples = 0;
    double DisplaySampleStart = 0;
    uint64 FirstDisplayFrame = 0;
    float DisplayFPS = 0;

    FString BenchmarkPath;
    TArray<double> FrameTimesMs;
    TArray<FVector4f> ThreadTimesMs;
    double ShadingFractionSum=0, OutputFractionSum=0;
    double BenchmarkStart = 0;
    double PreviousFrame = 0;
    int32 BenchmarkFrames = 0, MeasuredFrameCount = 600;
    enum class EDiveReplay : uint8 { None, Leave, Submerge, Settle };
    EDiveReplay DiveReplay = EDiveReplay::None;
    double DiveInputStart = 0;
};
