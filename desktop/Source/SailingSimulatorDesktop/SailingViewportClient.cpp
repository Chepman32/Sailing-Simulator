#include "SailingViewportClient.h"
#include "SailingIslandCoast.h"
#include "Algo/Find.h"

#include "DynamicRHI.h"
#include "RenderUtils.h"
#include "RenderResource.h"
#include "DynamicResolutionState.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Engine/GameEngine.h"
#include "Engine/StaticMeshActor.h"
#include "EngineUtils.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/GameUserSettings.h"
#include "LegacyScreenPercentageDriver.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "SceneView.h"
#include "ContentStreaming.h"
#include "PipelineStateCache.h"
#include "ShaderPipelineCache.h"
#include "SailingMegaIsland.h"
#include "SailingMeridianAudio.h"
#include "SailingVoyageSound.h"
#include "SailingVoyageSession.h"
#include "GameMapsSettings.h"
#include "AudioDevice.h"
#include "Sound/SoundWave.h"
#include "InputKeyEventArgs.h"
#include "HAL/IConsoleManager.h"
#include "SailingExplorer.h"
#include "SailingJetSki.h"
#include "SailingCastaway.h"
#include "SailingEntryBubbles.h"
#include "SailingLoadingScreen.h"
#include "SailingPlayerController.h"
#include "SailingSharks.h"
#include "SailingCrabs.h"
#include "SailingMarineTraffic.h"
#include "SailingSeabed.h"
#include "SailingWhales.h"
#include "SailingWeather.h"
#include "Kismet/GameplayStatics.h"
#include "SailingTrial.h"
#include "UnrealClient.h"
#include "RenderTimer.h"
#if PLATFORM_MAC
#include "Mac/MacPlatformApplicationMisc.h"
#include "Widgets/SWindow.h"
#endif

#if PLATFORM_MAC && RHI_RAYTRACING
#include "SailingFinds.h"
#include "Materials/MaterialInterface.h"
#include "MaterialShared.h"
#include "MaterialShaderType.h"
#include "LocalVertexFactory.h"

namespace
{
// Local static-mesh hit shaders are added to Metal's ray pipeline on first
// use. A moving boat crosses several find cells without seeing those meshes
// in the primary view. Ask for the exact shaders of the resident models
// during loading, then register the available ones before Lumen starts.
const FShader* CoastalHitShader(FMaterialResource& Resource)
{
    static const FShaderType* const Opaque=FShaderType::GetShaderTypeByName(TEXT("TMaterialCHSFNoLightMapPolicy"));
    static const FShaderType* const Masked=FShaderType::GetShaderTypeByName(TEXT("TMaterialCHSFNoLightMapPolicyFAnyHitShader"));
    if (!Opaque || !Masked) return nullptr;
    FMaterialShaderTypes Types;
    Types.AddShaderType(Resource.GetBlendMode()==BLEND_Opaque ? Opaque : Masked);
    FMaterialShaders Shaders;
    return Resource.TryGetShaders(Types,&FLocalVertexFactory::StaticType,Shaders) ? Shaders.Shaders[SF_RayHitGroup] : nullptr;
}

void QueueCoastalHits(const ASailingYachtPawn& Yacht,TArray<TWeakObjectPtr<UMaterialInterface>>& Pending)
{
    TSet<UMaterialInterface*> Materials;
    for (int32 I=0; I<Sailing::Cargo::ItemCount; ++I)
    {
        if (const UStaticMesh* Mesh=Yacht.Finds().ModelFor(Sailing::Cargo::EItem(I)))
            for (const FStaticMaterial& Slot : Mesh->GetStaticMaterials())
                if (Slot.MaterialInterface) Materials.Add(Slot.MaterialInterface.Get());
    }
    for (TActorIterator<ASailingDolphinPod> Pod(Yacht.GetWorld()); Pod; ++Pod)
    {
        TInlineComponentArray<UStaticMeshComponent*> Dolphins(*Pod);
        for (auto* Mesh : Dolphins)
            if (Mesh->bVisibleInRayTracing)
                for (int32 I=0; I<Mesh->GetNumMaterials(); ++I)
                    if (auto* Material=Mesh->GetMaterial(I)) Materials.Add(Material);
    }
    // These switch passes with camera distance (lamps, water entry and
    // shore pedestrians). Never load an extra package to warm a shader.
    for (const TCHAR* Path : {
        TEXT("/Game/Coastal/Materials/M_StationLens.M_StationLens"),
        TEXT("/Game/Coastal/Materials/M_LanternGlass.M_LanternGlass"),
        TEXT("/Game/Coastal/Materials/M_EntryBubble.M_EntryBubble"),
        // Both species are pooled out of sight until near the beach.
        TEXT("/Game/Coastal/Materials/M_CrabRed.M_CrabRed"),
        TEXT("/Game/Coastal/Materials/M_CrabBlue.M_CrabBlue"),
        // These translucent surfaces can exchange their partial shader
        // maps on the first front-layer pass. Prepare them before linking
        // so the new map does not immediately retire the old any-hit slot.
        TEXT("/Game/Coastal/Materials/M_CoastalPane.M_CoastalPane"),
        TEXT("/Game/MegaIsland/Materials/M_marinamotorboat_2.M_marinamotorboat_2"),
        TEXT("/Game/MegaIsland/Materials/M_marinayacht_4.M_marinayacht_4"),
        TEXT("/Game/MegaIsland/Materials/M_marinacruiser_2.M_marinacruiser_2"),
        TEXT("/Game/MegaIsland/IslandHouses/PilotHouse/Materials/M_PilotHouse_material16.M_PilotHouse_material16"),
        TEXT("/Game/MegaIsland/IslandHouses/Modern15/Materials/Tinted_glass.Tinted_glass"),
        TEXT("/Game/MegaIsland/People/Street/Materials/M_Base.M_Base")})
    {
        if (auto* Material=FindObject<UMaterialInterface>(nullptr,Path))
            Materials.Add(Material);
    }
    // Merge the second request with the first. Streamed glass can become
    // available between initial world creation and completion of travel.
    for (auto* Material : Materials)
    {
        Pending.AddUnique(Material);
#if WITH_EDITOR
        if (auto* Resource=Material->GetMaterialResource(GMaxRHIShaderPlatform))
        {
            // Queue the specific local-factory permutation before the
            // remaining raster work. Replacing a partial map retires its
            // hit slot and can relink the entire ray pipeline.
            CoastalHitShader(*Resource);
            if (!Resource->IsGameThreadShaderMapComplete())
                Resource->SubmitCompileJobs_GameThread(EShaderCompileJobPriority::Normal);
        }
#endif
    }
}

bool CoastalHitsPending(const TArray<TWeakObjectPtr<UMaterialInterface>>& Pending)
{
#if WITH_EDITOR
    for (const auto& Weak : Pending)
    {
        if (auto* Material=Weak.Get())
        {
            auto* Resource=Material->GetMaterialResource(GMaxRHIShaderPlatform);
            if (Resource && !Resource->IsGameThreadShaderMapComplete() && !Resource->IsCompilationFinished()) return true;
        }
    }
#endif
    return false;
}

void RegisterCoastalHits(const TArray<TWeakObjectPtr<UMaterialInterface>>& Pending)
{
    struct FHit
    {
        TRefCountPtr<FShaderMapResource> Resource;
        int32 Index;
    };
    TArray<FHit> Hits;
    int32 Ready=0;
    TArray<UMaterialInterface*> Ordered;
    Ordered.Reserve(Pending.Num());
    for (const auto& Weak : Pending)
        if (auto* Material=Weak.Get()) Ordered.Add(Material);
    Ordered.Sort([](const UMaterialInterface& A, const UMaterialInterface& B)
    {
        return A.GetFName().LexicalLess(B.GetFName());
    });
    for (UMaterialInterface* Material : Ordered)
    {
        auto* Resource=Material->GetMaterialResource(GMaxRHIShaderPlatform);
        if (!Resource) continue;
        const FMaterialShaderMap* Map=Resource->GetGameThreadShaderMap();
        if (!Map || !Map->GetResource() || !Map->GetResource()->IsResolved()) continue;
        const FShader* Shader=CoastalHitShader(*Resource);
        if (!Shader) continue;
        ++Ready;
        const int32 Index=Shader->GetResourceIndex();
        if (!Map->GetResource()->HasShader(Index))
            Hits.Add({Map->GetResource(),Index});
    }
    UE_LOG(LogTemp,Display,TEXT("Coastal hit shaders ready %d/%d, registering %d"),Ready,Ordered.Num(),Hits.Num());
    if (!Hits.IsEmpty())
    {
        ENQUEUE_RENDER_COMMAND(PrepareCoastalHits)(
            [Hits=MoveTemp(Hits)](FRHICommandListImmediate&)
            {
                for (const auto& Hit : Hits) Hit.Resource->GetShader(Hit.Index,false);
            });
    }
}
}
#endif

namespace
{
FIntPoint ScaledSize(FIntPoint Size, float Fraction)
{
    return {FMath::RoundToInt(Size.X * Fraction), FMath::RoundToInt(Size.Y * Fraction)};
}

AStaticMeshActor* NearestTaggedMesh(UWorld* World, FName Tag)
{
    AStaticMeshActor* Nearest = nullptr;
    for (TActorIterator<AStaticMeshActor> It(World); It; ++It)
    {
        if (It->ActorHasTag(Tag) &&
            (!Nearest || It->GetActorLocation().SizeSquared2D() < Nearest->GetActorLocation().SizeSquared2D()))
            Nearest = *It;
    }
    return Nearest;
}
}

void USailingViewportClient::Init(FWorldContext& WorldContext, UGameInstance* Instance, bool bCreateAudioDevice)
{
    Super::Init(WorldContext, Instance, bCreateAudioDevice);
    FParse::Value(FCommandLine::Get(), TEXT("SailingWaterFrames="), WaterFrames);
    if (WorldContext.WorldType == EWorldType::Game)
    {
        // Preserve the direct-to-water entry points for replays, automation and benchmarks.
        if (!Sailing::WantsVoyageMenu()) UGameMapsSettings::SetGameDefaultMap(TEXT("/Game/Maps/CoralPass"));
        InitializeDisplay();
#if PLATFORM_MAC
        RegisterDisplayUpscaler();
        bArmBackgroundIdle=FSlateApplication::IsInitialized() &&
            !FSlateApplication::Get().IsRenderingOffScreen() && !FApp::IsUnattended();
#endif
    }
    if (WorldContext.WorldType==EWorldType::Game && FApp::CanEverRender() && FSlateApplication::IsInitialized())
        OnViewportCreated().AddUObject(this, &USailingViewportClient::ShowStartupOverlay);
    FParse::Value(FCommandLine::Get(), TEXT("SailingBenchmark="), BenchmarkPath);
    bFirstPersonRun=!BenchmarkPath.IsEmpty() && FParse::Param(FCommandLine::Get(),TEXT("SailingFirstPerson"));
    if (FParse::Value(FCommandLine::Get(),TEXT("SailingHarbourRoute="),HarbourRoutePath))
    {
        HarbourFrames.Reserve(10000);
        bHarbourRouteCapture=FParse::Param(FCommandLine::Get(),TEXT("SailingHarbourRouteCapture"));
    }
    if (!BenchmarkPath.IsEmpty())
    {
        FParse::Value(FCommandLine::Get(), TEXT("SailingBenchmarkFrames="), MeasuredFrameCount);
        MeasuredFrameCount = FMath::Clamp(MeasuredFrameCount, 120, 18000);
        FrameTimesMs.Reserve(MeasuredFrameCount);
        if (FParse::Param(FCommandLine::Get(),TEXT("SailingFrameTrace"))) ThreadTimesMs.Reserve(MeasuredFrameCount);
    }
    FParse::Value(FCommandLine::Get(), TEXT("SailingWaterView="), WaterView);
    if (!WaterFrames.IsEmpty())
    {
        bCaptureJpeg=FParse::Param(FCommandLine::Get(),TEXT("SailingWaterJpeg"));
        if (WaterView.IsEmpty()) WaterView=TEXT("chase");
        CaptureTimes=TEXT("frame,world_s,sea_s\n");
        if (FParse::Param(FCommandLine::Get(),TEXT("UseFixedTimeStep")))
        {
            // Shipping does not parse the engine's -FPS argument. Record on the
            // requested simulation clock even when reading a GPU image takes longer.
            float Rate=30;
            FParse::Value(FCommandLine::Get(),TEXT("FPS="),Rate);
            GEngine->FixedFrameRate=FMath::Clamp(Rate,12.f,120.f);
            GEngine->bUseFixedFrameRate=true;
            FApp::SetFixedDeltaTime(1./GEngine->FixedFrameRate);
        }
    }
    FParse::Value(FCommandLine::Get(), TEXT("SailingWaterFrameCount="), WaterFrameCount);
    WaterFrameCount=FMath::Clamp(WaterFrameCount,1,1200);
    bStartAlongside = !BenchmarkPath.IsEmpty() && FParse::Param(FCommandLine::Get(), TEXT("SailingBenchmarkAlongside"));
    if (!BenchmarkPath.IsEmpty() && FParse::Param(FCommandLine::Get(), TEXT("SailingBenchmarkDive")))
        DiveReplay = EDiveReplay::Leave;
}

namespace
{
void ImportMenuPreferences()
{
    const FString File = FPaths::ProjectSavedDir()/TEXT("SailingMenu.ini");
    if (!FPaths::FileExists(File) || FParse::Param(FCommandLine::Get(), TEXT("SailingMeridianVolatile"))) return;
    FConfigFile Preferences;
    Preferences.Read(File);
    const auto Copy = [&](const TCHAR* Section, const TCHAR* Key, float Min, float Max)
    {
        float Value;
        if (Preferences.GetFloat(Section,Key,Value) && FMath::IsFinite(Value))
            GConfig->SetFloat(Section,Key,FMath::Clamp(Value,Min,Max),GGameUserSettingsIni);
    };
    Copy(TEXT("Sailing.World"),TEXT("Graphics"),0,4);
    Copy(TEXT("Sailing.World"),TEXT("FrameLimit"),0,60);
    Copy(TEXT("Sailing.Controls"),TEXT("MouseSensitivity"),ASailingPlayerController::MinMouseSensitivity,
        ASailingPlayerController::MaxMouseSensitivity);
    for (const TCHAR* Key : {TEXT("Master"),TEXT("Music"),TEXT("World"),TEXT("Engine")})
        Copy(TEXT("Sailing.Sound"),Key,0,1);
    bool bEnabled;
    if (Preferences.GetBool(TEXT("Sailing.Sound"),TEXT("Enabled"),bEnabled))
        GConfig->SetBool(TEXT("Sailing.Sound"),TEXT("Enabled"),bEnabled,GGameUserSettingsIni);
    GConfig->Flush(false,GGameUserSettingsIni);
    IFileManager::Get().Delete(*File);
}
}

void USailingViewportClient::InitializeDisplay()
{
    ImportMenuPreferences();
    auto* Settings = GEngine->GetGameUserSettings();
    const auto PreviousMode = Settings->GetFullscreenMode();
    int32 SavedMode;
    bool OldNative;
    if (GConfig->GetInt(TEXT("Sailing.World"),TEXT("ShadingMode"),SavedMode,GGameUserSettingsIni) &&
        SavedMode>=0 && SavedMode<=int32(Sailing::EShadingMode::Target60))
        ShadingMode=static_cast<Sailing::EShadingMode>(SavedMode);
    else if (GConfig->GetBool(TEXT("Sailing.World"),TEXT("NativeShading"),OldNative,GGameUserSettingsIni))
        ShadingMode=OldNative ? Sailing::EShadingMode::Native : Sailing::EShadingMode::Target30;
    FString Saved;
    if (GConfig->GetString(TEXT("Sailing.World"), TEXT("RenderResolution"), Saved, GGameUserSettingsIni))
    {
        FIntPoint Size;
        if (Size.InitFromString(Saved) && Size.GetMin() > 0) RequestedResolution = Size;
    }
    else if (PreviousMode != EWindowMode::WindowedFullscreen)
    {
        // Old releases kept the chosen render size in the window's video mode.
        const FIntPoint Legacy = Settings->GetLastConfirmedScreenResolution();
        if (Legacy.GetMin() >= 720) RequestedResolution = Legacy;
    }
    // A replay can compare profiles without changing the player's saved choice.
    int32 ReplayMode;
    if (FParse::Value(FCommandLine::Get(),TEXT("SailingShading="),ReplayMode) &&
        ReplayMode>=0 && ReplayMode<=int32(Sailing::EShadingMode::Target60))
        ShadingMode=static_cast<Sailing::EShadingMode>(ReplayMode);
    // Single screenshots and benchmark runs need the same primary grid as replay sequences.
    if (FParse::Param(FCommandLine::Get(),TEXT("SailingCaptureNative")))
    {
        FIntPoint CaptureSize;
        if (FParse::Value(FCommandLine::Get(),TEXT("ResX="),CaptureSize.X) &&
            FParse::Value(FCommandLine::Get(),TEXT("ResY="),CaptureSize.Y) && CaptureSize.GetMin()>0)
        {
            RequestedResolution=CaptureSize;
            ShadingMode=Sailing::EShadingMode::Native;
        }
    }
    ApplyRenderResolution();

    // The game engine creates the actual window after viewport client initialization.
    // Offscreen captures retain their command-line output dimensions.
    if (!FSlateApplication::IsInitialized() || FSlateApplication::Get().IsRenderingOffScreen() || GUsingNullRHI) return;
    const FIntPoint Desktop = Settings->GetDesktopResolution();
    UGameEngine::EnableGameWindowSettingsOverride(false);
    UGameUserSettings::RequestResolutionChange(Desktop.X, Desktop.Y, EWindowMode::WindowedFullscreen,
        false, Settings->GetClosestMonitorIndex());
    IConsoleManager::Get().CallAllConsoleVariableSinks();
    if (PreviousMode != EWindowMode::WindowedFullscreen)
    {
        Settings->SetFullscreenMode(EWindowMode::WindowedFullscreen);
        Settings->SetScreenResolution(Desktop);
        Settings->ConfirmVideoMode();
        GConfig->SetString(TEXT("Sailing.World"), TEXT("RenderResolution"), *RequestedResolution.ToString(), GGameUserSettingsIni);
        Settings->SaveSettings();
    }
}

void USailingViewportClient::SetRenderResolution(FIntPoint Size)
{
    if (Size == RequestedResolution) return;
    RequestedResolution = Size;
    ApplyRenderResolution();
    GConfig->SetString(TEXT("Sailing.World"), TEXT("RenderResolution"), *Size.ToString(), GGameUserSettingsIni);
    GEngine->GetGameUserSettings()->SaveSettings();
}

void USailingViewportClient::ApplyRenderResolution()
{
    auto* DynamicResolution = IConsoleManager::Get().FindConsoleVariable(TEXT("r.DynamicRes.OperationMode"));
    if (DynamicResolution) DynamicResolution->Set(RequestedResolution.GetMin() > 0 || (bUltra && ShadingMode!=Sailing::EShadingMode::Target30) ? 0 : 2, ECVF_SetByGameOverride);
    ReconstructionScale = 1;
    BudgetOutput = FIntPoint::ZeroValue;
    FixedShadingFraction = 1.f;
    PreviousSize = FIntPoint::ZeroValue;
    GpuTotalMs = 0;
    GpuSamples = 0;
}

bool USailingViewportClient::OffersShadingBudget() const
{
    return PLATFORM_MAC && bUltra && Viewport;
}

void USailingViewportClient::SetUltra(bool bEnabled)
{
    if (bUltra == bEnabled) return;
    bUltra = bEnabled;
    ApplyRenderResolution();
}

void USailingViewportClient::SetShadingMode(Sailing::EShadingMode Mode)
{
    if (ShadingMode == Mode) return;
    ShadingMode = Mode;
    ApplyRenderResolution();
    GConfig->SetInt(TEXT("Sailing.World"), TEXT("ShadingMode"), int32(Mode), GGameUserSettingsIni);
    GEngine->GetGameUserSettings()->SaveSettings();
}

void USailingViewportClient::ShowStartupOverlay()
{
    OnViewportCreated().RemoveAll(this);
    BeginTravel();
#if PLATFORM_MAC
    if (FApp::IsUnattended() || FSlateApplication::Get().IsRenderingOffScreen()) return;
#if WITH_EDITOR
    if (!FParse::Param(FCommandLine::Get(), TEXT("SailingInteractivePreview"))) return;
#else
    if (Sailing::FirstMenuAction().IsEmpty()) return;
#endif
    // MoviePlayer may have created a window before the viewport applied the
    // display settings. Keep AppKit covering the screen until the first draw.
    if (const auto Window = GetWindow(); Window && Window->GetWindowMode() == EWindowMode::Windowed)
        Window->SetWindowMode(EWindowMode::WindowedFullscreen);
    WindowHandoff = OnEndDraw().AddUObject(this, &USailingViewportClient::FinishWindowHandoff);
#endif
}

#if PLATFORM_MAC
void USailingViewportClient::FinishWindowHandoff()
{
    const auto Window = GetWindow();
    if (!Window || !Window->IsVisible() || !GetGameViewportWidget().IsValid()) return;
    OnEndDraw().Remove(WindowHandoff);
    WindowHandoff.Reset();
#if WITH_EDITOR
    FMacPlatformApplicationMisc::ActivateApplication();
#endif
    Window->BringToFront(true);
    if (auto* Player = Cast<ASailingPlayerController>(GetWorld()->GetFirstPlayerController()))
        Player->UpdatePointerMode();
#if WITH_EDITOR
    puts("Sailing preview window ready");
    fflush(stdout);
#else
    Sailing::DismissFirstMenu();
#endif
}
#endif

void USailingViewportClient::EnterTitle()
{
    bDisableWorldRendering = true;
    SetUseSoftwareCursorWidgets(false);
    RemoveStartupOverlay();
}

void USailingViewportClient::BeginTravel()
{
#if PLATFORM_MAC
    bArrivalHitsQueued=false;
    MetalWarmup.Reset();
    PendingHitMaterials.Reset();
#endif
    bDisableWorldRendering = false;
    FirstStartupView = SceneryReadySince = -1.;
    StartupViews = 0;
    FirstLitView = 0;
    PreviousMipRequests = INDEX_NONE;
    bStartupFencePending = false;
    if (StartupOverlay) return;
    StartupOverlay = Sailing::MakeLoadingScreen();
    AddViewportWidgetContent(StartupOverlay.ToSharedRef(), MAX_int32);
}

void USailingViewportClient::RemoveStartupOverlay()
{
    if (!StartupOverlay) return;
#if PLATFORM_MAC
    MetalWarmup.Reset();
    PendingHitMaterials.Reset();
    if (bArrivalStreamingBoost)
    {
        if (auto* Budget=IConsoleManager::Get().FindConsoleVariable(TEXT("s.AsyncLoadingTimeLimit")))
            Budget->Unset(ECVF_SetByGameOverride,TEXT("SailingArrival"));
        bArrivalStreamingBoost=false;
    }
#endif
    RemoveViewportWidgetContent(StartupOverlay.ToSharedRef());
    StartupOverlay.Reset();
#if PLATFORM_MAC
    Sailing::HideLoadingMark();
#endif
}

void USailingViewportClient::DetachViewportClient()
{
#if PLATFORM_MAC
    OnEndDraw().Remove(WindowHandoff);
    WindowHandoff.Reset();
    DisplayExtension.Reset();
#endif
    OnViewportCreated().RemoveAll(this);
    RemoveStartupOverlay();
    Super::DetachViewportClient();
}

void USailingViewportClient::FinalizeViews(FSceneViewFamily* Family, const TMap<ULocalPlayer*, FSceneView*>& PlayerViews)
{
    Super::FinalizeViews(Family, PlayerViews);
    if (PlayerViews.IsEmpty() || !Family->RenderTarget) return;
    if (StartupOverlay && !bDisableWorldRendering && GetWorld() && GetWorld()->HasBegunPlay())
    {
        const double Time=FPlatformTime::Seconds();
        const auto* Player=GetWorld()->GetFirstPlayerController();
        const auto* Yacht=Player ? Cast<ASailingYachtPawn>(Player->GetPawn()) : nullptr;
        if (Player && Player->GetPawn())
        {
            if (FirstStartupView<0.) FirstStartupView=Time;
            ++StartupViews;
            const double Age=Time-FirstStartupView;
            const auto* City=Yacht ? Yacht->Meridian() : nullptr;
            const bool SceneReady=(!City || City->ArrivalSceneryReady()) && !GetWorld()->IsVisibilityRequestPending();
            // A texture pool may keep requesting finer mips than will fit.
            // Wait unconditionally for visible district meshes and level visibility.
            auto& Streaming=IStreamingManager::Get();
            const bool bTextureStreaming=Streaming.IsRenderAssetStreamingEnabled(EStreamableRenderAssetType::Texture);
            const int32 Wanted=bTextureStreaming ? Streaming.GetRenderAssetStreamingManager().GetNumWantingResources() : 0;
            if (PreviousMipRequests!=Wanted) { PreviousMipRequests=Wanted;MipRequestChangedAt=Time; }
            const bool bPoolLimited=Wanted>0 && Age>=2. && Time-MipRequestChangedAt>=.5 &&
                Streaming.GetRenderAssetStreamingManager().GetMemoryOverBudget()>0;
            // Includes both component requests and pending file-cache jobs
            // in a cooked build. An editor preview has no file-cache jobs.
            const uint32 PSOs=FShaderPipelineCache::NumPrecompilesRemaining();
            // The port audio bank and distant animations stream independently.
            // Keep the arrival geometry mandatory. Give high mips and PSOs a
            // bounded head start so background activity cannot lock the screen.
            const bool bCapture = (!BenchmarkPath.IsEmpty() && !bFirstPersonRun) || !WaterFrames.IsEmpty() || !HarbourRoutePath.IsEmpty();
            const bool bRefining = PSOs || (Wanted>0 && !bPoolLimited);
            bool bWait = bCapture ? IsAsyncLoading() || bRefining : bRefining && Age<4.;
#if PLATFORM_MAC
            // Each new group of streamed hit materials can force Metal to link a
            // new RT pipeline. Keep streaming under the opaque travel screen,
            // then prime the complete lighting history before revealing the view.
            // These flags belong to this frame's view family, never the viewport.
            if (!bCapture && bUltra && ShadingMode==Sailing::EShadingMode::Native && IsRayTracingEnabled())
            {
                // At 4K the loading screen can present only a few frames per
                // second. A 5 ms package budget then leaves streamed shaders
                // arriving well after the first RT pipeline has linked. Give
                // the loader the high-priority time slice under the overlay.
                if (StartupViews==1 && !bArrivalStreamingBoost)
                {
                    auto* Budget=IConsoleManager::Get().FindConsoleVariable(TEXT("s.AsyncLoadingTimeLimit"));
                    auto* Extra=IConsoleManager::Get().FindConsoleVariable(TEXT("s.PriorityAsyncLoadingExtraTime"));
                    if (Budget && Extra && Budget->GetFloat()>0.f && Extra->GetFloat()>0.f &&
                        (Budget->GetFlags() & ECVF_SetByMask)<ECVF_SetByGameOverride)
                    {
                        Budget->Set(Budget->GetFloat()+Extra->GetFloat(),ECVF_SetByGameOverride,TEXT("SailingArrival"));
                        bArrivalStreamingBoost=true;
                    }
                }
                bool bStreaming=IsAsyncLoading();
#if RHI_RAYTRACING
                // Add arrivals once streaming settles. Reserve the last
                // third of the existing 90-frame window for shader jobs
                // when background audio is still loading.
                const bool bFinalizeHits=!bArrivalHitsQueued && StartupViews>=8 &&
                    ((SceneReady && !bStreaming) || StartupViews>=60);
                if (Yacht && !FirstLitView && (StartupViews==2 || bFinalizeHits))
                {
                    QueueCoastalHits(*Yacht,PendingHitMaterials);
                    bArrivalHitsQueued=bFinalizeHits;
                }
                if (!FirstLitView && !bStreaming) bStreaming=CoastalHitsPending(PendingHitMaterials);
#endif
                if (!FirstLitView && (!SceneReady || StartupViews<8 || (bStreaming && StartupViews<90)))
                {
                    Family->EngineShowFlags.SetLumenGlobalIllumination(false);
                    Family->EngineShowFlags.SetLumenReflections(false);
                    bWait=true;
                }
                else
                {
                    if (!FirstLitView)
                    {
#if RHI_RAYTRACING
                        RegisterCoastalHits(PendingHitMaterials);
#endif
                        FirstLitView=StartupViews;
                    }
                    const int32 LitFrames=StartupViews-FirstLitView;
                    const bool bStable=MetalLightingReady(*Family);
                    // Keep the history warmup. Bound the extra wait if an
                    // unsupported view never binds a material pipeline.
                    bWait|=LitFrames<20 || (!bStable && LitFrames<30);
                    if (LitFrames==30 && !bStable)
                        UE_LOG(LogTemp,Warning,TEXT("Metal ray pipeline still changing after %d lit views"),LitFrames);
                }
            }
#endif
            if (!SceneReady || bWait)
                SceneryReadySince=-1.;
            else if (SceneryReadySince<0.) SceneryReadySince=Time;
            const bool bPresented = bCapture ? Age>=4. && StartupViews>=12 : StartupViews>=6;
            if (bPresented && SceneryReadySince>=0. && Time-SceneryReadySince>=(bCapture ? .55 : .20))
            {
                if (!bStartupFencePending)
                {
                    StartupFence.BeginFence();
                    bStartupFencePending=true;
                }
                else if (StartupFence.IsFenceComplete())
                {
                    UE_LOG(LogTemp,Display,TEXT("Sailing first playable view: %.2f s, %d rendered views, %d streaming requests, %u PSOs"),Age,StartupViews,Wanted,PSOs);
                    if (!WaterFrames.IsEmpty())
                        FFileHelper::SaveStringToFile(FString::Printf(TEXT("warmup_s,views,wanted_mips,active_psos,pool_limited\n%.3f,%d,%d,%u,%d\n"),
                            Age,StartupViews,Wanted,PSOs,bPoolLimited),*FPaths::Combine(WaterFrames,TEXT("first-view.csv")));
                    RemoveStartupOverlay();
                }
            }
        }
    }
#if PLATFORM_MAC
    if (bArmBackgroundIdle && !IsStartupLoading() && GetWindow().IsValid() && GetWindow()->IsVisible())
    {
        // Unreal's idle mode skips world and viewport ticks. Keep both running until the loading overlay is gone.
        if (auto* Idle=IConsoleManager::Get().FindConsoleVariable(TEXT("t.IdleWhenNotForeground")))
            Idle->Set(1,ECVF_SetByGameSetting);
        bArmBackgroundIdle=false;
    }
#endif
    const FIntPoint Size = Family->RenderTarget->GetSizeXY();
    const double Now = FPlatformTime::Seconds();
    if (Now - DisplaySampleStart >= .5)
    {
        if (DisplaySampleStart > 0) DisplayFPS = (GFrameCounter - FirstDisplayFrame) / (Now - DisplaySampleStart);
        DisplaySampleStart = Now;
        FirstDisplayFrame = GFrameCounter;
    }
    if (bDisableWorldRendering) return;
    if (!WaterView.IsEmpty()) UpdateWaterView();
    if (!BenchmarkPath.IsEmpty() && !bFirstPersonRun) RecordBenchmark(Size, Now);
    if (!HarbourRoutePath.IsEmpty()) UpdateHarbourRoute(Size,Now);
    if (GIsHighResScreenshot || !Family->SupportsScreenPercentage()) return;
    if (bFirstPersonRun || RequestedResolution.GetMin() > 0 || (bUltra && ShadingMode!=Sailing::EShadingMode::Target30))
    {
        // Retina output stays at the selected pixel dimensions for native Ultra.
        const float Fraction = Sailing::RenderResolutionFraction(RequestedResolution, Size);
        Family->SecondaryViewFraction = Fraction;
        if (!Family->GetScreenPercentageInterface())
        {
            Family->EngineShowFlags.ScreenPercentage = true;
            FixedShadingFraction = 1.f;
            float UpperBound = 1.f;
            const FIntPoint Output = ScaledSize(Size, Fraction);
            if (PLATFORM_MAC && bUltra && (ShadingMode==Sailing::EShadingMode::Target60 ||
                (ShadingMode==Sailing::EShadingMode::Target30 && Sailing::FShadingBudget::AppliesTo(Output))))
            {
                if (Output != BudgetOutput)
                {
                    BudgetOutput = Output;
                    ShadingBudget.Reset(Output,ShadingMode);
                }
                const float Primary = ShadingBudget.Update(FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles()));
                const float Temporal = ShadingBudget.TemporalFraction();
                Family->SecondaryViewFraction = Fraction * Temporal;
                FixedShadingFraction = FMath::Min(1.f,Primary/Temporal);
                UpperBound = FMath::Min(1.f,ShadingBudget.AllocationFraction()/Temporal);
            }
            Family->SetScreenPercentageInterface(new FLegacyScreenPercentageDriver(*Family, FixedShadingFraction, UpperBound));
            if (CapturedFrames==1 && !WaterFrames.IsEmpty())
            {
                const FIntPoint Resolve=ScaledSize(Size,Family->SecondaryViewFraction);
                UE_LOG(LogTemp,Display,TEXT("Replay output %s, reconstruction %s, shading %s"),
                    *Size.ToString(),*Resolve.ToString(),*ScaledSize(Resolve,FixedShadingFraction).ToString());
            }
        }
        if (bFirstPersonRun) MeasureFirstPerson(*Family,Now);
        return;
    }
    if (Size != PreviousSize)
    {
        PreviousSize = Size;
        ReconstructionScale = FMath::Min(1., FMath::Sqrt(1920. * 1080. / FMath::Max(1., double(Size.X) * Size.Y)));
        GpuTotalMs = 0;
        GpuSamples = 0;
    }
    // Bound the reconstruction output separately from the primary shading size.
    static const auto* Budget=IConsoleManager::Get().FindTConsoleVariableDataFloat(TEXT("r.DynamicRes.FrameTimeBudget"));
    const double TargetMs=Budget ? FMath::Max(8.f,Budget->GetValueOnGameThread()) : 33.33;
    const double ReferencePixels=bUltra ? 1920.*1080. : TargetMs<15. ? 1088.*680. : 1280.*800.;
    const double Pixels = double(Size.X) * Size.Y;
    if (Pixels <= ReferencePixels) return;

    // Primary dynamic resolution scales shading. On a Retina display TSR and the
    // following passes can exceed the frame budget even at the primary floor. Scale their
    // output only after sustained GPU pressure; the HUD is drawn at display size.
    const double GpuMs = FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles());
    if (GpuMs > 0)
    {
        GpuTotalMs += FMath::Min(GpuMs, 100.0);
        if (++GpuSamples == 12)
        {
            const double MeanMs = GpuTotalMs / GpuSamples;
            const float Floor = FMath::Sqrt(ReferencePixels / Pixels);
            if (MeanMs > TargetMs * 1.06)
            {
                ReconstructionScale = FMath::Max<float>(Floor, ReconstructionScale * FMath::Sqrt(TargetMs / MeanMs));
            }
            else if (MeanMs < TargetMs * .82)
            {
                ReconstructionScale = FMath::Min(1.f, ReconstructionScale + .009f);
            }
            GpuTotalMs = 0;
            GpuSamples = 0;
        }
    }
    Family->SecondaryViewFraction = FMath::Min(Family->SecondaryViewFraction, ReconstructionScale);
}

// Repeatable viewpoints for water captures and real-time frame measurements.
// The powered, turning and sailing runs use the regular helm and Chaos body.
void USailingViewportClient::UpdateWaterView()
{
    auto* Player=GetWorld() ? Cast<ASailingPlayerController>(GetWorld()->GetFirstPlayerController()) : nullptr;
    auto* Yacht=Player ? Player->GetPawn<ASailingYachtPawn>() : nullptr;
    if (!Yacht) return;
    const bool Beach=WaterView==TEXT("beach"), WorldMenu=WaterView==TEXT("world");
    const bool Flare=WaterView==TEXT("flare");
    const bool Strand=WaterView==TEXT("strand");
    const bool RockWash=WaterView==TEXT("rockwash");
    const bool SeabedCrab=WaterView==TEXT("seabed-crabs");
    const bool CrabView=SeabedCrab || WaterView==TEXT("shore-crabs");
    const bool ReefSlope=WaterView==TEXT("reef-slope"), TrenchSlope=WaterView==TEXT("trench-slope");
    const bool MerchantWake=WaterView==TEXT("merchant-wake");
    const bool WideContrail=WaterView==TEXT("contrail-wide");
    const bool Contrail=WideContrail || WaterView==TEXT("contrail");
    const bool AircraftView=WaterView==TEXT("aircraft") || WaterView==TEXT("banner")
        || WaterView==TEXT("stunt") || Contrail;
    const bool Meadow=WaterView==TEXT("meadow"), Understory=WaterView==TEXT("understory");
    const bool Grove=WaterView==TEXT("grove");
    const bool Canopy=WaterView==TEXT("canopy") || Meadow || Understory || Grove;
    const bool SwashWalk=WaterView==TEXT("swash-walk");
    const bool ShoreWalk=WaterView==TEXT("shore-walk") || SwashWalk;
    const bool WakeReview=WaterView==TEXT("wake-review");
    const bool JetWake=WaterView==TEXT("jet-wake");
    const bool PierClimb=WaterView==TEXT("meridian-ladder");
    const bool PierMantle=WaterView==TEXT("meridian-mantle");
    const bool PlazaDive=WaterView==TEXT("plaza-dive");
    const bool PierSwim=PlazaDive || WaterView==TEXT("meridian-underpier");
    const bool FirstPlayable=WaterView==TEXT("first-playable");
    const bool Overview=WaterView==TEXT("island-overview") || WaterView==TEXT("meridian-horizon");
    const bool Landmark=WaterView==TEXT("island-landmark") || WaterView==TEXT("meridian-facade");
    const bool YachtShadow=WaterView==TEXT("yacht-shadow");
    const bool Houses=WaterView==TEXT("island-houses") || WaterView==TEXT("juniper-house") || WaterView==TEXT("mangrove-house");
    const bool PierWaterline=WaterView==TEXT("pier-waterline");
    const bool IslandView=YachtShadow || Overview || Landmark || Houses || PierWaterline || WaterView==TEXT("island-pier") || WaterView==TEXT("meridian-marina");
    const auto& Port=Sailing::Islands::FirstStop(EMeridianService::Port);
    const auto& Market=Sailing::Islands::FirstStop(EMeridianService::Market);
    const auto& Tower=Sailing::Islands::FirstStop(EMeridianService::Gallery);
    struct FStreetView { const TCHAR* Name; FVector2D Local; float Yaw, Pitch; };
    static const FStreetView Streets[]={
        {TEXT("island-beach"),Port.Rim(-.35,-4.5),-165.f,-8.f},
        {TEXT("island-market"),FVector2D(Market.Counter())+FVector2D(-2.9,-5.5),63.f,-2.f},
        {TEXT("island-office"),FVector2D(Port.Counter())+FVector2D(-3.,-6.),63.f,0.f}
    };
    struct FBedView { const TCHAR* Name; FVector2D Eye, Look; double Standoff; bool bMeridian; };
    static const FBedView BedViews[]={
        {TEXT("meridian-basin-bed"),{-253.4,-302.},{-235.,-299.6},1.38,true},
        {TEXT("meridian-fairway-bed"),{-254.,-572.},{-242.,-552.},1.95,true},
        {TEXT("ocean-bed-life"),{-154.7,530.5},{-138.,542.},1.82,false}
    };
    const auto* BedView=Algo::FindByPredicate(BedViews,[&](const FBedView& V){return WaterView==V.Name;});
    const bool SandRock=WaterView==TEXT("sand-rock");
    const bool Sand=SandRock || WaterView==TEXT("sand") || WaterView==TEXT("sand-horizon");
    const bool Reef=WaterView==TEXT("reef");
    const bool Underwater=WaterView==TEXT("underwater");
    const bool ShallowDive=WaterView==TEXT("shallow-dive"), SurfaceReef=WaterView==TEXT("surface-reef");
    const bool CoastView=Beach || Strand || RockWash || Canopy || Underwater || Reef || MerchantWake || CrabView ||
        ReefSlope || TrenchSlope || BedView;
    const bool ShoreApproach=WaterView==TEXT("shore-approach");
    const bool Waterline = WaterView == TEXT("waterline");
    const bool SailOrbit = WaterView == TEXT("sail-orbit");
    const bool Pirate=WaterView==TEXT("pirate");
    const bool BuoyView=WaterView==TEXT("buoy");
    const bool MooredView=BuoyView || Pirate || WaterView==TEXT("ship-shadow");
    const bool Dolphin=WaterView==TEXT("dolphin"), DistantWhale=WaterView==TEXT("distant-whale");
    const bool Whale=WaterView==TEXT("whale") || DistantWhale;
    const bool EntryTransition=WaterView==TEXT("entry-transition");
    const bool Entry=WaterView==TEXT("entry") || EntryTransition, Shark=WaterView==TEXT("shark");
    const float Now=GetWorld()->GetTimeSeconds();
    if (WaterViewStart<0)
    {
        const auto* Street=Algo::FindByPredicate(Streets,[&](const FStreetView& V){return WaterView==V.Name;});
        FVector StreetFeet;
        if (Street)
        {
            using namespace Sailing::Meridian;
            StreetFeet=At(Street->Local,SampleCoast(OriginM+Street->Local).GroundM);
            const double Ground=Yacht->Explorer().GroundAt(StreetFeet,StreetFeet.Z+150.);
            if (Ground<StreetFeet.Z-85.) return;
            StreetFeet.Z=Ground;
        }
        const FName Tag=BuoyView ? TEXT("SailingChannelBuoy") : Pirate ? TEXT("SailingPirate") : TEXT("SailingMerchant");
        AStaticMeshActor* Subject=MooredView ? NearestTaggedMesh(GetWorld(), Tag) : nullptr;
        if (MooredView && !Subject)
        {
            UE_LOG(LogTemp, Warning, TEXT("The %s replay needs its moored subject in the level."), *WaterView);
            WaterView=TEXT("sail");
            return;
        }
        WaterViewStart=Now;
        if (WorldMenu) Player->ToggleWorld();
        else if (JetWake)
        {
            // Use the playable craft, its real seat and the normal helm controls.
            for (ASailingJetSki* Ski : Yacht->JetSkis())
            {
                if (!Ski || Ski->BerthName()!=TEXT("Long Cay") || Ski->IsTender() ||
                    Ski->IsExpedition() || Ski->IsHarbourLaunch() || Ski->IsMotoryacht()) continue;
                Yacht->ToggleExplorer();
                Yacht->Explorer().MountJetSki(*Ski);
                break;
            }
            if (!Yacht->Explorer().MountedJetSki())
            {
                UE_LOG(LogTemp,Error,TEXT("The jet-wake replay requires the jet ski at Long Cay"));
                FPlatformMisc::RequestExit(false);
                return;
            }
        }
        else if (WaterView==TEXT("castaway"))
        {
            TActorIterator<ASailingCastaway> Person(GetWorld());
            if (!Person || !Person->Wreck) return;
            const FVector Shore=Person->GetActorLocation();
            const FVector Seaward=(Person->Wreck->GetActorLocation()-Shore).GetSafeNormal2D();
            const FVector Along=FVector::CrossProduct(FVector::UpVector,Seaward);
            FVector Feet=Shore-365.*Seaward+215.*Along;
            Yacht->ToggleExplorer();
            auto& Explorer=Yacht->Explorer();
            Feet.Z=Explorer.GroundAt(Feet,Shore.Z+550.);
            Explorer.Arrive(*Yacht,Feet,true);
            const FRotator Look=(Shore+155.*Seaward+FVector(0,0,157.)-Explorer.GetComponentLocation()).Rotation();
            Explorer.Yaw=Look.Yaw;
            Explorer.Pitch=Look.Pitch;
            Explorer.SetWorldRotation(Look);
        }
        else if (PierClimb || PierMantle || PierSwim)
        {
            using namespace Sailing::Meridian;
            Yacht->ToggleExplorer();
            auto& Explorer=Yacht->Explorer();
            const auto* Plaza=Sailing::Islands::Cays().FindByPredicate([](const auto& Cay)
                { return FStringView(Cay.Name)==TEXT("Plaza Cay"); });
            const auto Head=PlazaDive && Plaza ? Plaza->Pier() : Port.Pier();
            const FVector2D XY=Head+(PierClimb ? FVector2D(12.49,0.) :
                PierMantle ? FVector2D(5.5,-Sailing::Islands::PierHalfWidth-.96) : FVector2D(5.,-5.));
            Explorer.Arrive(*Yacht,At(XY,Yacht->SurfaceHeightM(OriginM+XY)-(PierSwim && !PlazaDive ? 1.10 : 0.)),false);
            Explorer.Yaw=PierClimb ? 180. : 90.;
            Explorer.Pitch=PierSwim ? 0. : 4.;
            Explorer.Look(0.,0.);
            if (PierSwim && !PlazaDive) Explorer.bFloating=false;
            else if (PierClimb) Player->Sound().SetEnabled(true);
        }
        else if (Street)
        {
            Yacht->ToggleExplorer();
            auto& Explorer=Yacht->Explorer();
            Explorer.Yaw=Street->Yaw;
            Explorer.Pitch=Street->Pitch;
            Explorer.Arrive(*Yacht,StreetFeet,true);
            Explorer.SetWorldRotation(FRotator(Explorer.Pitch,Explorer.Yaw,0));
        }
        else if (ShoreWalk || Sand)
        {
            Yacht->ToggleExplorer();
            auto& Explorer = Yacht->Explorer();
            FVector Footing=(Sand || SwashWalk) ? FVector(32200,7590,0) : FVector(34850,10950,0);
            if (SandRock) Footing={28548,8409,0};
            Footing.Z = Explorer.GroundAt(Footing, 1200.);
            Explorer.State = ESkipperMode::Shore;
            Explorer.Yaw = SandRock ? -57.f : SwashWalk ? -26.f : Sand ? -96.f : 16.f;
            Explorer.Pitch = SandRock ? -43.f : SwashWalk ? -22.f : WaterView==TEXT("sand") ? -45.f : Sand ? -3.25f : -7.f;
            Explorer.StandAt(Footing, FVector::ZeroVector);
            Explorer.SetWorldLocationAndRotation(Footing+FVector(0,0,162),FRotator(Explorer.Pitch,Explorer.Yaw,0));
        }
        else if (!Entry && !Flare && !FirstPlayable && WaterView!=TEXT("chase"))
        {
            WaterCamera=GetWorld()->SpawnActor<ACameraActor>();
            WaterCamera->GetCameraComponent()->bConstrainAspectRatio=false;
            WaterCamera->GetCameraComponent()->SetFieldOfView(WaterView==TEXT("bow-spray") ? 55.f : 63.f);
            FVector Start=CoastView && !RockWash ? FVector(31000,4000,35) : FVector(0,0,35);
            FRotator Heading=FRotator::ZeroRotator;
            double SurgeCmS=(CoastView || AircraftView || Shark || Dolphin || Whale) ? 0 : 450;
            double Throttle=.9;
            if (ReefSlope || TrenchSlope)
                Start=ReefSlope ? FVector(1300,5400,35) : FVector(-54100,23500,35);
            if (BedView)
                Start=FVector((BedView->Eye+(BedView->bMeridian ? Sailing::Meridian::OriginM : FVector2D::ZeroVector))*100.,25.);
            if (IslandView)
            {
                Start=Sailing::Meridian::At((Landmark ? Tower : Port).Pier()-
                    (PierWaterline ? FVector2D(0.,5.65) : FVector2D(34.,29.)),.15);
                Heading=FRotator(0.,PierWaterline ? 0. : 60.,0.);
                SurgeCmS=Throttle=0.;
            }
            if (ShoreApproach)
            {
                Start={19600,-12200,12};
                SurgeCmS=600;
                Throttle=1;
            }
            if (BuoyView)
            {
                const FVector Mooring = Subject->GetActorLocation();
                const FVector Eye = Mooring + FVector(-730, -470, 275);
                const FVector Aim = Mooring + FVector(0, 0, 145);
                WaterCamera->SetActorLocationAndRotation(Eye, (Aim - Eye).Rotation());
                Start = Mooring + FVector(-1400, -840, 35);
                SurgeCmS = 0;
            }
            else if (Subject)
            {
                FTransform Pose=Subject->GetActorTransform();
                if (Pirate)
                {
                    const FVector Wreck=Pose.GetLocation();
                    Pose.SetLocation({Wreck.X,Wreck.Y,0});
                    Pose.SetRotation(FRotator(0,Pose.Rotator().Yaw,0).Quaternion());
                }
                Start=Pose.TransformPosition(Pirate ? FVector(-1250,-2300,35) : FVector(5170,-2250,42));
                Heading=Pirate ? Pose.Rotator() : Pose.TransformVectorNoScale({-.24,.97,0}).Rotation();
                const FVector Eye=Pose.TransformPosition(Pirate ? FVector(4000,-8950,1700) : FVector(5770,-4450,1460));
                const FVector Aim=Pose.TransformPosition(Pirate ? FVector(830,0,2010) : FVector(5050,-1630,130));
                if (Pirate) WaterCamera->GetCameraComponent()->SetFieldOfView(59);
                WaterCamera->SetActorLocationAndRotation(Eye,(Aim-Eye).Rotation());
                SurgeCmS=0;
            }
            Yacht->SetActorLocationAndRotation(Start,Heading,false,nullptr,ETeleportType::TeleportPhysics);
            auto* Body=CastChecked<UPrimitiveComponent>(Yacht->GetRootComponent());
            Body->SetPhysicsLinearVelocity(FVector(SurgeCmS,0,0));
            Yacht->SetEngineRunning(!CoastView && !AircraftView && !MooredView && !Shark && !Dolphin && !Whale && !Waterline && !SailOrbit &&
                !IslandView && WaterView!=TEXT("sail"));
            Yacht->SetThrottle(Yacht->ReadHelm().bEngineOn ? Throttle : 0);
            if (WakeReview)
            {
                Yacht->SelectView(EYachtView::Helm);
                Yacht->OrbitView(FVector2D(38.,16.)/USailingExplorer::LookDegreesPerCount);
            }
            else Player->SetViewTarget(WaterCamera.Get());
        }
    }
    const float Age=Now-WaterViewStart;
    if (FirstPlayable && StartupOverlay) return;
    if (PierClimb || PierMantle || PierSwim)
    {
        if (StartupOverlay || !Yacht->Meridian() || !Yacht->Meridian()->ArrivalSceneryReady()) return;
        if (PierClimb && GetWorld()->AllowAudioPlayback() && !Yacht->Meridian()->IslandAudio()->Ready()) return;
        if (EntryTime<0.) EntryTime=Now;
        if (PlazaDive)
        {
            // Cross the same local waterline in both directions using live swim controls.
            const double Elapsed=Now-EntryTime;
            const auto Hold=[Player](FKey Key,bool Down)
            {
                if (Player->IsInputKeyDown(Key)!=Down)
                    Player->InputKey(FInputKeyEventArgs::CreateSimulated(Key,Down ? IE_Pressed : IE_Released,Down ? 1.f : 0.f));
            };
            Hold(EKeys::C,Elapsed>=.45 && Elapsed<.95);
            Hold(EKeys::SpaceBar,Elapsed>=1.2 && Elapsed<2.65);
        }
        else if (PierSwim)
        {
            const bool Stroke=Now-EntryTime>=.5f && Now-EntryTime<10.5f;
            if (Player->IsInputKeyDown(EKeys::W)!=Stroke)
                Player->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::W,Stroke ? IE_Pressed : IE_Released,Stroke ? 1.f : 0.f));
        }
        else if (Now-EntryTime>=.9f && !bPierReplayStarted)
        {
            bPierReplayStarted=true;
            const FKey Key=PierMantle ? EKeys::SpaceBar : EKeys::E;
            Player->InputKey(FInputKeyEventArgs::CreateSimulated(Key,IE_Pressed,1.f));
            Player->InputKey(FInputKeyEventArgs::CreateSimulated(Key,IE_Released,0.f));
            const auto Expected=PierMantle ? ESkipperMode::PierMantle : ESkipperMode::PierLadder;
            UE_LOG(LogTemp,Display,TEXT("Pier replay took hold of the entrance: %d"),Yacht->Explorer().Mode()==Expected);
        }
    }
    if (Flare && !bReplayFlareFired && Age>=8.f)
    {
        bReplayFlareFired = true;
        Player->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::F, IE_Pressed, 1.f));
        Player->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::F, IE_Released, 0.f));
        return;
    }
    if (JetWake)
    {
        const auto Hold=[Player](FKey Key,bool Down)
        {
            if (Player->IsInputKeyDown(Key)!=Down)
                Player->InputKey(FInputKeyEventArgs::CreateSimulated(Key,Down ? IE_Pressed : IE_Released,1.f));
        };
        Hold(EKeys::W,Age>=6.f && Age<13.8f);
        Hold(EKeys::D,Age>=8.35f && Age<9.20f);
        Hold(EKeys::A,Age>=11.4f && Age<12.15f);
        auto& Rider=Yacht->Explorer();
        Rider.SetRearLook(Age>=10.3f && Age<13.45f);
        Rider.Pitch=-12.f-12.f*FMath::SmoothStep(9.8f,10.6f,Age)*(1.f-FMath::SmoothStep(12.8f,13.55f,Age));
    }
    if (ShoreWalk)
    {
        const bool Walk = Age>=8.f && Age<(SwashWalk ? 10.f : 13.f);
        if (Player->IsInputKeyDown(EKeys::W) != Walk)
            Player->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::W, Walk ? IE_Pressed : IE_Released, Walk ? 1.f : 0.f));
    }
    if (Entry)
    {
        if (Age<2) return;
        if (Yacht->Explorer().Mode()==ESkipperMode::Helm)
        {
            Player->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::T, IE_Pressed, 1.f));
            Player->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::T, IE_Released, 0.f));
        }
        if (EntryTransition)
        {
            if (Age<4.45f) return;
        }
        else
        {
            if (Yacht->Explorer().Mode()!=ESkipperMode::Swim) return;
            if (EntryTime<0) EntryTime=Now;
            if (Now-EntryTime<.23) return;
        }
        if (!EntryTransition && CapturedFrames==0 && !WaterFrames.IsEmpty())
        {
            const auto& Plume = Yacht->EntryBubbles();
            int32 Width,Height,Visible=0;
            Player->GetViewportSize(Width,Height);
            for (int32 I=0; I<Plume.GetInstanceCount(); ++I)
            {
                FTransform Bubble;
                FVector2D Pixel;
                if (Plume.GetInstanceTransform(I,Bubble,true) &&
                    Player->ProjectWorldLocationToScreen(Bubble.GetLocation(),Pixel) &&
                    Pixel.X>=0 && Pixel.Y>=0 && Pixel.X<Width && Pixel.Y<Height) ++Visible;
            }
            UE_LOG(LogTemp,Display,TEXT("Water entry capture: %d of %d bubbles in the diver's field of view"),Visible,Plume.GetInstanceCount());
        }
    }
    bool SubjectReady=true;
    if (WaterCamera.IsValid() && !MooredView)
    {
        const FVector Forward=Yacht->GetActorForwardVector().GetSafeNormal2D();
        const FVector Beam(-Forward.Y,Forward.X,0), Center=Yacht->GetActorLocation()*0.01;
        FVector Eye=Beach ? FVector(322,61,2.7) : Center-Forward*25+Beam*4+FVector(0,0,14);
        FVector Aim=Beach ? FVector(344,73,.32) : Center-Forward*6;
        // All three cuts share one physical turn and its undisturbed wake history.
        if (WakeReview && Age>=10.f && Player->GetViewTarget()!=WaterCamera.Get())
            Player->SetViewTarget(WaterCamera.Get());
        if (WaterView==TEXT("bow-spray") || (WakeReview && Age<12.f))
        {
            Eye=Center+Forward*8.+Beam*6.2+FVector(0.,0.,2.35);
            Aim=Center+Forward*3.4+Beam*1.95+FVector(0.,0.,.40);
        }
        if (SailOrbit)
        {
            // Sweep the sail across sky and sea, then hold the camera at each end.
            const double Phase = FMath::Fmod(double(Age), 4.);
            const double Pan = FMath::SmoothStep(.35, 1.2, Phase) - FMath::SmoothStep(2.35, 3.2, Phase);
            const double Angle = FMath::Lerp(-.85, .85, Pan);
            Eye = Center + 16. * (Beam * FMath::Cos(Angle) + Forward * FMath::Sin(Angle)) + FVector(0,0,5.);
            Aim = Center + Forward * FMath::Lerp(-4., 4., Pan) + FVector(0,0,6.);
        }
        if (Strand)
        {
            Eye={322,78.7,1.76};
            Aim={338,63.,.48};
        }
        if (WaterView==TEXT("sky-seam"))
        {
            // Cross the daylight panorama wrap at a shallow angle against blue sky.
            Eye={-12.,9.,5.8};
            Aim=Eye+FRotator(44.,155.,0.).Vector();
        }
        if (AircraftView)
        {
            // Observe the same flight path from one station for the whole pass.
            Eye={-12.,9.,5.8};
            const FName Subject=Contrail ? TEXT("Cruising airliner") :
                WaterView==TEXT("stunt") ? TEXT("Aerobatic plane") : TEXT("Sightseeing floatplane");
            TActorIterator<ASailingWeather> Weather(GetWorld());
            if (Weather)
            {
                TInlineComponentArray<UStaticMeshComponent*> Models(*Weather);
                for (const auto* Model : Models)
                    if (Model->GetFName()==Subject)
                    {
                        Aim=Model->GetComponentLocation()*.01;
                        SubjectReady=Model->IsVisible() && (Contrail || FVector::Dist2D(Aim,Eye)<164.);
                        if (WideContrail)
                        {
                            // Broadside from sea level, including the first minute of ice drift.
                            Eye={-6650.,4550.,5.8};
                            Aim-=Model->GetForwardVector()*4900.;
                        }
                        else if (Contrail) Aim -= Model->GetForwardVector() * 720.;
                    }
            }
        }
        if (RockWash)
        {
            // Match the reference tilt from the flooded foot of the rock
            // to the approaching set, keeping the same rock at frame left.
            Eye={374.1,59.5,4.15};
            const double Tilt=FMath::SmoothStep(8.,11.25,double(Age));
            const double Reach=FMath::Lerp(4.8,21.5,Tilt);
            Aim=Eye+FVector(-.949*Reach,-.315*Reach,-3.85);
        }
        if (MerchantWake)
        {
            const auto* Ship=Yacht->Traffic().FirstShip();
            if (!Ship) return;
            const FVector Hull=Ship->GetActorLocation()*.01, Bow=Ship->GetActorForwardVector(), BeamDir=Ship->GetActorRightVector();
            Aim=Hull-Bow*74.;
            Eye=Hull-Bow*205.+BeamDir*132.+FVector(0,0,97.);
        }
        if (CrabView)
        {
            const FVector Bank=SeabedCrab ? FVector(14.,15.,-1.7) : FVector(320.,82.,2.2);
            FVector Animal;
            SubjectReady=Age>1 && Yacht->Crabs().Nearest(SeabedCrab,Bank*100.,Animal);
            Aim=SubjectReady ? Animal*.01+FVector(0,0,SeabedCrab ? .07 : .035) : Bank;
            Eye=Aim+(SeabedCrab ? FVector(-.62,-.86,.58) : FVector(-.53,-.54,.42));
        }
        if (Underwater)
        {
            Eye={312,57,-1.15};
            Aim={316,59,.38};
        }
        if (ShallowDive || SurfaceReef)
        {
            // The same coral heads viewed from half a metre under the waves or deck height.
            Eye={-16,3,Yacht->SurfaceHeightM({-16,3})+(ShallowDive ? -.5 : 2.7)};
            Aim={13,19,-5};
        }
        if (ReefSlope || TrenchSlope)
        {
            Eye=ReefSlope ? FVector(13.,54.,-7.) : FVector(-541.,235.,-17.5);
            Aim=ReefSlope ? FVector(25.,73.,-20.5) : FVector(-561.,251.,-28.5);
        }
        if (BedView)
        {
            const FVector2D Offset=BedView->bMeridian ? Sailing::Meridian::OriginM : FVector2D::ZeroVector;
            const FVector2D Direction=(BedView->Look-BedView->Eye).GetSafeNormal();
            const FVector2D P=BedView->Eye+Offset+Direction*FMath::Clamp(double(Age)-8.,0.,6.)*.75;
            const FVector2D Q=BedView->Look+Offset;
            FVector NearBottom(P*100.,-400.),FarBottom(Q*100.,-420.),Up;
            Sailing::Seabed::HabitatGround(*Yacht,P*100.,NearBottom,Up);
            Sailing::Seabed::HabitatGround(*Yacht,Q*100.,FarBottom,Up);
            Eye=NearBottom*.01+FVector(0,0,BedView->Standoff);
            Aim=FarBottom*.01+FVector(0,0,.16);
        }
        if (WaterView==TEXT("volcano"))
        {
            Eye={490,-1000,4};
            Aim={920,-2050,143};
        }
        if (Reef)
        {
            const double Advance = FMath::Clamp(Age-8.,0.,10.)*.68;
            Eye={290+Advance,61,-2.7};
            Aim={322+Advance,70,-3.3};
        }
        if (Canopy)
        {
            Eye={348.5,109.5,5.6};
            Aim={382,117,7.3};
            if (Meadow || Understory || Grove)
            {
                // The replay camera stands on the same dry terrain as the planted roots.
                const FVector2D XY=Grove ? FVector2D(35540,12350) :
                    Meadow ? FVector2D(35050,11200) : FVector2D(36530,11840);
                FVector Soil,Normal;
                if (SailingCoastalGround(*Yacht,XY,Soil,Normal,10000.))
                {
                    Eye=Soil*.01+FVector(0,0,Meadow ? 1.16 : 1.12);
                    Aim=Eye+(Grove ? FVector(-2.25,2.58,-.39) :
                        Meadow ? FVector(9,3.14,.28) : FVector(3.1,-2.4,-.86));
                }
            }
        }
        if (Waterline)
        {
            Eye = Center - Forward*13.5 + Beam*9.5;
            Eye.Z = FMath::Max(Center.Z+3.1, Yacht->SurfaceHeightM(FVector2D(Eye))+1.4);
            Aim = Center + FVector(0,0,3.5);
        }
        if (Shark)
        {
            TActorIterator<ASailingSharks> School(GetWorld());
            if (School)
            {
                TInlineComponentArray<UStaticMeshComponent*> Animals(*School);
                if (Animals.Num())
                {
                    const UStaticMeshComponent& Body = *Animals[0];
                    const FVector Fin = Body.GetComponentLocation()*.01;
                    const FVector Heading = Body.GetForwardVector().GetSafeNormal2D();
                    Eye = Fin+(Fin-Center).GetSafeNormal2D()*7.5+Heading*.9;
                    Eye.Z = FMath::Max(1.75,Yacht->SurfaceHeightM(FVector2D(Eye))+.75);
                    Aim = Fin+Heading*.25-FVector(0,0,.30);
                    SubjectReady = Body.IsVisible();
                }
            }
        }
        if (Dolphin || Whale)
        {
            const TSubclassOf<AActor> Species = Dolphin ? ASailingDolphinPod::StaticClass() : ASailingWhales::StaticClass();
            AActor* Group = UGameplayStatics::GetActorOfClass(GetWorld(),Species);
            if (!Group || Group->IsHidden()) return;
            TInlineComponentArray<UStaticMeshComponent*> Bodies(Group);
            const FName Name = Dolphin ? FName(TEXT("Dolphin1")) : FName(DistantWhale ? TEXT("DistantWhale") : TEXT("SurfacingWhale"));
            const auto* Found = Bodies.FindByPredicate([&](const auto* Body){return Body->GetFName()==Name;});
            if (!Found || (!(*Found)->IsVisible() && (!Whale || CapturedFrames==0))) return;
            Aim = (*Found)->GetComponentLocation()*.01;
            const double Depth=Yacht->SurfaceHeightM(FVector2D(Aim))-Aim.Z;
            SubjectReady=Depth < (Dolphin ? .15 : .95);
            if (Whale)
            {
                Aim.Z+=FMath::Max(0.,Depth-.15);
                const auto& Print=Yacht->SurfaceImpacts().WhalePrints[DistantWhale ? 1 : 0];
                const float AgeOfPrint=Yacht->SeaFrame().TimeS-Print.B;
                if (Print.A>.5f && AgeOfPrint>=0 && AgeOfPrint<16.)
                {
                    const FVector2D Contact(Print.R,Print.G);
                    Aim=FMath::Lerp(Aim,FVector(Contact,Yacht->SurfaceHeightM(Contact)),
                        double(FMath::SmoothStep(0.f,1.3f,AgeOfPrint)));
                }
                const FVector Heading = (*Found)->GetForwardVector().GetSafeNormal2D();
                const FVector Side = FVector::CrossProduct(FVector::UpVector, Heading);
                Eye = Aim + Side*23. + Heading*8. + FVector(0,0,4.);
                Eye.Z=FMath::Max(Eye.Z,Yacht->SurfaceHeightM(FVector2D(Eye))+1.6);
            }
            else
                Eye=Aim+(*Found)->GetRightVector()*4.2+(*Found)->GetForwardVector()*.9+FVector(0,0,3.2);
        }
        if (ShoreApproach)
        {
            Eye={194,-151,9};
            Aim=FMath::Lerp(Center,FVector(224,-122,1.4),.18)+FVector(0,0,1.2);
        }
        if (IslandView)
        {
            using namespace Sailing::Meridian;
            const auto& Cay=Landmark ? Tower : Port;
            const auto Head=Cay.Pier();
            if (YachtShadow)
            {
                Eye=Center+FVector(-9.,-8.,28.);
                Aim=Center+FVector(2.,0.,0.);
            }
            else if (PierWaterline)
            {
                // Swimmer's eye between the catamaran and the wooden tee, facing the ladder.
                Eye=At(Head+FVector2D(-4.,-2.35))*.01;
                Eye.Z=Yacht->RenderedSurfaceHeightM(FVector2D(Eye))+.16;
                Aim=Eye+FVector(8.,.15,-.38);
            }
            else if (Overview)
            {
                Eye=At(Port.Centre+FVector2D(-680.,-405.),415.)*.01;
                Aim=At(FVector2D(40.,260.),0.)*.01;
            }
            else if (Houses)
            {
                // Look across the south-west corner towards the glazed side of Modern 15.
                FVector2D Path(-665.,468.), House(-658.,476.);
                if (WaterView==TEXT("juniper-house")) { Path={-613.,-31.}; House={-603.,-26.}; }
                if (WaterView==TEXT("mangrove-house")) { Path={525.,-324.}; House={517.,-332.}; }
                Eye=At(Path,SampleCoast(OriginM+Path).GroundM+1.56)*.01;
                Aim=At(House,SampleCoast(OriginM+House).GroundM+1.80)*.01;
            }
            else if (Landmark)
            {
                Eye=At(Head+FVector2D(-115.,-130.),28.)*.01;
                Aim=At(Cay.Centre,57.)*.01;
            }
            else
            {
                Eye=At(Head+FVector2D(-26.,-25.),6.8)*.01;
                Aim=At(Head+FVector2D(1.,19.),2.2)*.01;
            }
        }
        WaterCamera->SetActorLocationAndRotation(Eye*100,(Aim-Eye).Rotation());
        if (WaterView==TEXT("turn") || WakeReview) Yacht->SetRudder(Age>6 && Age<12 ? .73 : 0);
    }
    if ((!FirstPlayable && !PierClimb && !PierMantle && !PierSwim && !Entry && Age<(ShoreApproach ? 1. : 8.)) ||
        WaterFrames.IsEmpty() || (!SubjectReady && !CapturedFrames)) return;
    if (CapturedFrames<WaterFrameCount)
    {
        if (PierClimb && CapturedFrames==0)
            if (auto Device=GetWorld()->GetAudioDevice()) Device->StartRecording(nullptr,10.f);
        if (Sand && CapturedFrames==0)
        {
            FHitResult Ground;
            auto& Observer=Yacht->Explorer();
            Observer.GroundAt(Observer.Feet,Observer.Feet.Z+80.,&Ground);
            UE_LOG(LogTemp, Display, TEXT("Shore capture: footing %s on %s, eye %s, pitch %.1f, local water %.1f cm"),
                *Observer.Feet.ToCompactString(), *GetNameSafe(Ground.GetActor()),
                *Observer.GetComponentLocation().ToCompactString(), Observer.Pitch, Yacht->RenderedSurfaceHeightM(FVector2D(Observer.Feet)*.01)*100.);
        }
        const FString File=FPaths::Combine(WaterFrames,FString::Printf(TEXT("%04d.%s"),CapturedFrames,
            bCaptureJpeg ? TEXT("jpg") : TEXT("png")));
        CaptureTimes.Appendf(TEXT("%d,%.6f,%.6f\n"),CapturedFrames,Now,Yacht->SeaFrame().TimeS);
        FScreenshotRequest::RequestScreenshot(File,WorldMenu,false,false,FIntRect(),WorldMenu);
    }
    if (++CapturedFrames==WaterFrameCount+4)
    {
        if (PierClimb)
            if (auto Device=GetWorld()->GetAudioDevice())
            {
                float Channels=0,Rate=0;
                const auto& Mix=Device->StopRecording(nullptr,Channels,Rate);
                if (Mix.Num() && Channels>0)
                {
                    TArray<int16> PCM;PCM.Reserve(Mix.Num());
                    for (float Value : Mix) PCM.Add(int16(FMath::Clamp(Value,-1.f,1.f)*32767.f));
                    TArray<uint8> Wave;
                    SerializeWaveFile(Wave,reinterpret_cast<const uint8*>(PCM.GetData()),PCM.Num()*sizeof(int16),int32(Channels),int32(Rate));
                    FFileHelper::SaveArrayToFile(Wave,*FPaths::Combine(WaterFrames,TEXT("pier-mix.wav")));
                }
            }
        FFileHelper::SaveStringToFile(CaptureTimes,*FPaths::Combine(WaterFrames,TEXT("clock.csv")));
        FPlatformMisc::RequestExit(false,TEXT("Water capture complete"));
    }
}

void USailingViewportClient::RecordBenchmark(FIntPoint Size, double Now)
{
    if (bStartAlongside && !PrepareAlongsideBenchmark()) return;
    if (DiveReplay != EDiveReplay::None && !PrepareDiveBenchmark()) return;
    if (BenchmarkFrames == 0) BenchmarkStart = Now;
    const double FrameMs = (Now - PreviousFrame) * 1000.0;
    PreviousFrame = Now;
    if (++BenchmarkFrames <= 120 || Now - BenchmarkStart < 5.0) return;
    FrameTimesMs.Add(FrameMs);
    FDynamicResolutionStateInfos Dynamic;
    GEngine->GetDynamicResolutionCurrentStateInfos(Dynamic);
    const double Primary = Dynamic.Status==EDynamicResolutionStatus::Enabled || Dynamic.Status==EDynamicResolutionStatus::DebugForceEnabled
        ? Dynamic.ResolutionFractionApproximations[GDynamicPrimaryResolutionFraction] : FixedShadingFraction;
    const float Output=RequestedResolution.GetMin()>0 ? Sailing::RenderResolutionFraction(RequestedResolution,Size) : ReconstructionScale;
    const float Temporal=BudgetOutput.GetMin()>0 ? ShadingBudget.TemporalFraction() : 1.f;
    ShadingFractionSum+=Primary*Output*Temporal;
    OutputFractionSum+=Output*Temporal;
    if (ThreadTimesMs.Max() > 0)
        ThreadTimesMs.Emplace(FPlatformTime::ToMilliseconds(GGameThreadTime),FPlatformTime::ToMilliseconds(GRenderThreadTime),
            FPlatformTime::ToMilliseconds(GRHIThreadTime),FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles()));
    if (FrameTimesMs.Num() < MeasuredFrameCount) return;

    if (ThreadTimesMs.Num()==FrameTimesMs.Num())
    {
        FString Trace=TEXT("frame,wall_ms,game_ms,render_ms,rhi_ms,gpu_ms\n");
        for (int32 I=0; I<FrameTimesMs.Num(); ++I)
        {
            const auto& Timing=ThreadTimesMs[I];
            Trace.Appendf(TEXT("%d,%.3f,%.3f,%.3f,%.3f,%.3f\n"),I+1,FrameTimesMs[I],Timing.X,Timing.Y,Timing.Z,Timing.W);
        }
        FFileHelper::SaveStringToFile(Trace,*(BenchmarkPath+TEXT(".frames.csv")));
    }
    FrameTimesMs.Sort();
    double TotalMs = 0;
    int32 SlowFrames = 0, MissedTwo = 0, Hitches = 0, Over60 = 0;
    for (double Ms : FrameTimesMs)
    {
        TotalMs += Ms;
        if (Ms > 1000.0 / 60.0) ++Over60;
        if (Ms > 1000.0 / 30.0) ++SlowFrames;
        if (Ms > 2000.0 / 30.0) ++MissedTwo;
        if (Ms > 100.) ++Hitches;
    }
    const int32 Count = FrameTimesMs.Num();
    const FString Result = FString::Printf(
        TEXT("width,height,frames,average_fps,p95_frame_ms,frames_over_33_33_ms,p50_frame_ms,p99_frame_ms,max_frame_ms,frames_over_66_67_ms,frames_over_100_ms,mean_shading_percent,mean_reconstruction_percent,frames_over_16_67_ms\n%d,%d,%d,%.2f,%.2f,%d,%.2f,%.2f,%.2f,%d,%d,%.1f,%.1f,%d\n"),
        Size.X, Size.Y, Count, 1000.0 * Count / TotalMs, FrameTimesMs[FMath::CeilToInt(.95 * Count) - 1], SlowFrames,
        FrameTimesMs[(Count-1)/2], FrameTimesMs[FMath::CeilToInt(.99 * Count)-1], FrameTimesMs.Last(), MissedTwo, Hitches, 100.*ShadingFractionSum/Count,100.*OutputFractionSum/Count,Over60);
    const auto Setting=[](const TCHAR* Key)
    {
        const auto* Var=IConsoleManager::Get().FindConsoleVariable(Key);
        return Var ? Var->GetInt() : -1;
    };
    const FString Features=FString::Printf(TEXT("RHI=%s\nAA=%d\nNativeShading=%d\nRayTracing=%d\nLumenHardwareRayTracing=%d\nVirtualShadowMaps=%d\nReflectionDownsample=%d\nShadingMode=%d\nPinnedRayTracingLODs=%d\nRayTracingPoolMiB=%d\nFrameLimit=%d\nQueueSync=%d\n"),
        GDynamicRHI ? GDynamicRHI->GetName() : TEXT("None"),Setting(TEXT("r.AntiAliasingMethod")),int32(ShadingMode==Sailing::EShadingMode::Native),
        int32(IsRayTracingEnabled()),Setting(TEXT("r.Lumen.HardwareRayTracing")),Setting(TEXT("r.Shadow.Virtual.Enable")),
        Setting(TEXT("r.Lumen.Reflections.DownsampleFactor")),int32(ShadingMode),Setting(TEXT("r.RayTracing.NumAlwaysResidentLODs")),
        Setting(TEXT("r.RayTracing.ResidentGeometryMemoryPoolSizeInMB")),Setting(TEXT("t.MaxFPS")),Setting(TEXT("r.GTSyncType")));
    FFileHelper::SaveStringToFile(Features,*(BenchmarkPath+TEXT(".features.txt")));
    const bool bSaved = FFileHelper::SaveStringToFile(Result, *BenchmarkPath);
    BenchmarkPath.Reset();
    FPlatformMisc::RequestExitWithStatus(false, bSaved ? 0 : 1, TEXT("SailingBenchmark"));
}

bool USailingViewportClient::PrepareAlongsideBenchmark()
{
    UWorld* World = GetWorld();
    APlayerController* Player = World ? World->GetFirstPlayerController() : nullptr;
    ASailingYachtPawn* Yacht = Player ? Player->GetPawn<ASailingYachtPawn>() : nullptr;
    if (!Yacht) return false;
    if (AStaticMeshActor* Merchant = NearestTaggedMesh(World, TEXT("SailingMerchant")))
    {
        const FTransform Pose = Merchant->GetActorTransform();
        Yacht->SetActorLocationAndRotation(Pose.TransformPosition({-4800,-1570,35}), Pose.GetRotation(),
                                           false, nullptr, ETeleportType::TeleportPhysics);
        CastChecked<UPrimitiveComponent>(Yacht->GetRootComponent())->SetPhysicsLinearVelocity(Merchant->GetActorForwardVector()*260);
        Yacht->RecenterView();
    }
    bStartAlongside = false;
    return true;
}

bool USailingViewportClient::PrepareDiveBenchmark()
{
    auto* Player = GetWorld() ? Cast<ASailingPlayerController>(GetWorld()->GetFirstPlayerController()) : nullptr;
    auto* Yacht = Player ? Player->GetPawn<ASailingYachtPawn>() : nullptr;
    if (!Yacht) return false;
    const auto Key = [&](FKey Which, bool bDown)
    {
        Player->InputKey(FInputKeyEventArgs::CreateSimulated(Which, bDown ? IE_Pressed : IE_Released, bDown ? 1.f : 0.f));
    };
    if (DiveReplay == EDiveReplay::Leave)
    {
        Key(EKeys::T, true);
        Key(EKeys::T, false);
        DiveReplay = EDiveReplay::Submerge;
    }
    else if (DiveReplay == EDiveReplay::Submerge && Yacht->Explorer().Mode() == ESkipperMode::Swim)
    {
        Key(EKeys::C, true);
        DiveInputStart = GetWorld()->GetTimeSeconds();
        DiveReplay = EDiveReplay::Settle;
    }
    else if (DiveReplay == EDiveReplay::Settle && GetWorld()->GetTimeSeconds() - DiveInputStart > 2.4)
    {
        Key(EKeys::C, false);
        DiveReplay = EDiveReplay::None;
    }
    return DiveReplay == EDiveReplay::None;
}
