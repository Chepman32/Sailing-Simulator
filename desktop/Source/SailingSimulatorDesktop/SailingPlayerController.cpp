#include "SailingPlayerController.h"
#include "SailingPhonePhotos.h"
#include "SailingVoyageMenu.h"
#include "SailingVoyageSession.h"
#include "SailingMeridianAudio.h"
#include "SailingMegaIsland.h"

#include "SailingExplorer.h"
#include "SailingSignal.h"
#include "SailingVoyageSound.h"
#include "GameFramework/HUDHitBox.h"
#include "InputKeyEventArgs.h"
#include "Kismet/GameplayStatics.h"
#include "SailingTrial.h"
#include "SailingWeather.h"
#include "SailingWorldPanel.h"
#include "SailingViewportClient.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/GameUserSettings.h"
#include "HAL/IConsoleManager.h"
#include "Misc/ConfigCacheIni.h"
#include "RenderResource.h"
#include "RenderUtils.h"
#include "RHI.h"
#include "Scalability.h"
#include "UnrealClient.h"
#include "Widgets/SViewport.h"
#include "Widgets/SWindow.h"

#include "Framework/Application/IInputProcessor.h"
#include "Kismet/KismetSystemLibrary.h"
#include "SailingWallet.h"
#include "SailingLocalization.h"
#include "SailingCollection.h"
#if PLATFORM_MAC
#include "Mac/MacSystemIncludes.h"
#endif

class FSailingGameKeyboard final : public IInputProcessor
{
public:
    explicit FSailingGameKeyboard(ASailingPlayerController* InPlayer) : Player(InPlayer) {}
    void SetFocusTargets(TSharedPtr<SWidget> Viewport, TSharedPtr<SWidget> Settings)
    {
        GameViewport = Viewport;
        WorldPanel = Settings;
    }

    void Tick(float, FSlateApplication&, TSharedRef<ICursor>) override {}
    bool HandleKeyDownEvent(FSlateApplication& Slate, const FKeyEvent& Event) override
    {
        const auto Focus = Slate.GetUserFocusedWidget(Event.GetUserIndex());
        const auto Settings = WorldPanel.Pin();
        const auto Game = GameViewport.Pin();
        const bool bGameFocus = Focus && ((Game && (Focus == Game || Game->HasUserFocusedDescendants(Event.GetUserIndex()))) ||
            (Settings && (Focus == Settings || Settings->HasUserFocusedDescendants(Event.GetUserIndex()))));
        if (Player.IsValid() && bGameFocus && !Event.GetModifierKeys().AnyModifiersDown() &&
            ((Event.GetKey()==EKeys::Tab && Player->GetPanel()!=ESailingPanel::Pause) ||
                (Event.GetKey()==EKeys::Escape && Player->GetPanel()==ESailingPanel::Gear)))
        {
            if (!Event.IsRepeat()) Player->ToggleInventory();
            return true;
        }
        return RouteUnmappedKey(Slate, Event, true);
    }

    bool HandleKeyUpEvent(FSlateApplication& Slate, const FKeyEvent& Event) override
    {
        return RouteUnmappedKey(Slate, Event, false);
    }

private:
    TWeakObjectPtr<ASailingPlayerController> Player;
#if PLATFORM_MAC
    static FKey SailingKey(uint32 Code)
    {
        switch (Code)
        {
        case kVK_ANSI_A: return EKeys::A;
        case kVK_ANSI_B: return EKeys::B;
        case kVK_ANSI_C: return EKeys::C;
        case kVK_ANSI_D: return EKeys::D;
        case kVK_ANSI_E: return EKeys::E;
        case kVK_ANSI_F: return EKeys::F;
        case kVK_ANSI_G: return EKeys::G;
        case kVK_ANSI_H: return EKeys::H;
        case kVK_ANSI_I: return EKeys::I;
        case kVK_ANSI_J: return EKeys::J;
        case kVK_ANSI_K: return EKeys::K;
        case kVK_ANSI_L: return EKeys::L;
        case kVK_ANSI_M: return EKeys::M;
        case kVK_ANSI_N: return EKeys::N;
        case kVK_ANSI_O: return EKeys::O;
        case kVK_ANSI_P: return EKeys::P;
        case kVK_ANSI_Q: return EKeys::Q;
        case kVK_ANSI_R: return EKeys::R;
        case kVK_ANSI_S: return EKeys::S;
        case kVK_ANSI_T: return EKeys::T;
        case kVK_ANSI_U: return EKeys::U;
        case kVK_ANSI_V: return EKeys::V;
        case kVK_ANSI_W: return EKeys::W;
        case kVK_ANSI_X: return EKeys::X;
        case kVK_ANSI_Y: return EKeys::Y;
        case kVK_ANSI_Z: return EKeys::Z;
        case kVK_ANSI_0: return EKeys::Zero;
        case kVK_ANSI_1: return EKeys::One;
        case kVK_ANSI_2: return EKeys::Two;
        case kVK_ANSI_3: return EKeys::Three;
        case kVK_ANSI_4: return EKeys::Four;
        case kVK_ANSI_5: return EKeys::Five;
        case kVK_ANSI_6: return EKeys::Six;
        case kVK_ANSI_7: return EKeys::Seven;
        case kVK_ANSI_8: return EKeys::Eight;
        case kVK_ANSI_9: return EKeys::Nine;
        case kVK_ANSI_Comma: return EKeys::Comma;
        default: return EKeys::Invalid;
        }
    }

    bool RouteUnmappedKey(FSlateApplication& Slate, const FKeyEvent& Event, bool bDown) const
    {
        // Slate makes non-bindable character keys for unrecognized letters.
        // Send the physical binding through the same focus path as a mapped key.
        if (Event.GetKey().IsBindableToActions() || (bDown && (Event.IsCommandDown() || Event.IsAltDown()))) return false;
        const uint32 User = Event.GetUserIndex();
        const auto Focused = Slate.GetUserFocusedWidget(User);
        if (!Focused) return false;
        const auto Settings = WorldPanel.Pin();
        if (Focused != GameViewport.Pin() && !(Settings && (Focused == Settings || Settings->HasUserFocusedDescendants(User))))
            return false;
        const FKey Key = SailingKey(Event.GetKeyCode());
        if (!Key.IsValid()) return false;
        const FKeyEvent Normalized(Key, Event.GetModifierKeys(), Event.GetInputDeviceId(), Event.IsRepeat(),
            0, Event.GetKeyCode(), int32(User));
        if (bDown) Slate.ProcessKeyDownEvent(Normalized);
        else Slate.ProcessKeyUpEvent(Normalized);
        return true;
    }

#else
    bool RouteUnmappedKey(FSlateApplication&, const FKeyEvent&, bool) const { return false; }
#endif
    TWeakPtr<SWidget> GameViewport;
    TWeakPtr<SWidget> WorldPanel;
};

ASailingPlayerController::ASailingPlayerController()
{
    bShowMouseCursor = true;
    VoyageSound = CreateDefaultSubobject<USailingVoyageSound>(TEXT("VoyageAudio"));
}

void ASailingPlayerController::BeginPlay()
{
    Super::BeginPlay();
    if (!IsLocalController()) return;
    if (FSlateApplication::IsInitialized())
    {
        GameKeyboard = MakeShared<FSailingGameKeyboard>(this);
        FSlateApplication::Get().RegisterInputPreProcessor(GameKeyboard, 0);
    }
    float SavedSensitivity=1.f;
    GConfig->GetFloat(TEXT("Sailing.Controls"),TEXT("MouseSensitivity"),SavedSensitivity,GGameUserSettingsIni);
    SetMouseSensitivity(SavedSensitivity);
    bMouseScaleDirty=false;
    if (!Sailing::IsTitleWorld(GetWorld())) UpdatePointerMode();
    Weather = Cast<ASailingWeather>(UGameplayStatics::GetActorOfClass(this, ASailingWeather::StaticClass()));
    int32 SavedQuality=0;
    GConfig->GetInt(TEXT("Sailing.World"),TEXT("Graphics"),SavedQuality,GGameUserSettingsIni);
    FParse::Value(FCommandLine::Get(), TEXT("SailingGraphics="), SavedQuality);
    ApplyGraphics(SavedQuality);
    int32 SavedLimit=60;
    GConfig->GetInt(TEXT("Sailing.World"),TEXT("FrameLimit"),SavedLimit,GGameUserSettingsIni);
    ApplyFrameLimit(SavedLimit);
    if (auto* Viewport=GetWorld()->GetGameViewport(); Viewport && !Sailing::IsTitleWorld(GetWorld()))
    {
        const auto Cursor=MakeSailingCursor();
        for (const auto Type : {EMouseCursor::Default, EMouseCursor::Hand, EMouseCursor::CardinalCross})
            Viewport->SetSoftwareCursorWidget(Type,Cursor);
    }
    VoyageSound->LoadPreferences();
    if (Sailing::UsesVoyageSlots(GetWorld()))
        GetWorld()->OnWorldBeginPlay.AddUObject(this, &ASailingPlayerController::StartVoyageSession);
}

void ASailingPlayerController::EndPlay(const EEndPlayReason::Type Reason)
{
    if (MenuWidget)
    {
        MenuWidget->RemoveFromParent();
        MenuWidget = nullptr;
        SettingsWidget.Reset();
    }
    if (GameKeyboard && FSlateApplication::IsInitialized())
        FSlateApplication::Get().UnregisterInputPreProcessor(GameKeyboard);
    GameKeyboard.Reset();
    if (PhonePhotos) PhonePhotos->Stop();
    CloseMarkerName();
    if (SettingsWidget.IsValid() && GetWorld()->GetGameViewport())
        GetWorld()->GetGameViewport()->RemoveViewportWidgetContent(SettingsWidget.ToSharedRef());
    SettingsWidget.Reset();
    SaveMouseSensitivity();
    Super::EndPlay(Reason);
}

void ASailingPlayerController::ApplyGraphics(int32 Choice)
{
    struct FProfile
    {
        int32 ScalabilityLevel;
        float Min, Max;
        float NaniteEdge;
        int32 FogCell, FogLayers, CloudShadow, ShadowSamples, SkySamples, ReflectionSamples;
    };
    constexpr FProfile Profiles[] = {
        {2, 66.67f,100,1.2f, 12,64,128,24,52,32}, // Auto
        {0, 52,72,2.5f,      16,48,96,16,32,16},  // Low
        {1, 58,84,1.6f,      14,64,128,24,48,24}, // Medium
        {2, 72,100,1.f,      10,80,224,32,64,40}, // High
        {3, 62,100,.75f,     10,80,224,28,56,32}  // Ultra
    };
    GraphicsChoice=FMath::Clamp(Choice,0,4);
    const FProfile& P=Profiles[GraphicsChoice];
    AppliedQuality=P.ScalabilityLevel+1;
    // A settings change on the title screen should not compile scene shaders.
    if (Sailing::IsTitleWorld(GetWorld())) return;
    auto Quality = Scalability::GetQualityLevels();
    const float ResolutionQuality = Quality.ResolutionQuality;
    Quality.SetFromSingleQualityLevel(P.ScalabilityLevel);
    Quality.ResolutionQuality = ResolutionQuality;
    if (P.ScalabilityLevel == 1) Quality.GlobalIlluminationQuality = 0;
    Scalability::SetQualityLevels(Quality);

    const auto Set=[](const TCHAR* Name,auto Value) {
        if (auto* Var=IConsoleManager::Get().FindConsoleVariable(Name)) Var->Set(Value,ECVF_SetByGameOverride);
    };
    Set(TEXT("r.DynamicRes.MinScreenPercentage"),P.Min);
    Set(TEXT("r.DynamicRes.MaxScreenPercentage"),P.Max);
    const bool bDetailedWater = P.ScalabilityLevel >= 2;
    const bool bUltra = P.ScalabilityLevel == 3;
    auto* Client = Cast<USailingViewportClient>(GetWorld()->GetGameViewport());
    if (Client) Client->SetUltra(bUltra);
    const bool bFast = PLATFORM_MAC && bUltra && Client && Client->GetShadingMode()==Sailing::EShadingMode::Target60;
    const bool bNative = bUltra && (!PLATFORM_MAC || (Client && Client->GetShadingMode()==Sailing::EShadingMode::Native));
    // Reserve time for the display composite and frame-to-frame GPU variance.
    const bool bBalanced = bUltra && !bNative && !bFast;
    const float BudgetMs = bFast ? 12.f : bUltra ? 22.f : bDetailedWater ? 33.33f : 16.67f;
    Set(TEXT("r.DynamicRes.FrameTimeBudget"),BudgetMs);
    Set(TEXT("r.Water.SingleLayer.Reflection"),bFast ? 3 : bUltra ? 1 : bDetailedWater ? 3 : 2);
    const bool bUseTSR = !bFast && (!PLATFORM_MAC || bDetailedWater);
    Set(TEXT("r.AntiAliasingMethod"),int32(bUseTSR ? AAM_TSR : AAM_TemporalAA));
    Set(TEXT("r.Tonemapper.Sharpen"),0.f);
    Set(TEXT("r.FilmGrain"),0);
    // Keep a small amount of quantization dither for long sky gradients.
    // The full 8-bit pattern otherwise survives on dark hulls and sails.
    Set(TEXT("r.BackbufferQuantizationDitheringOverride"),10);
    // Temporal upscaling otherwise adds a negative bias even at 1:1.
    // Cap it at half a mip on scaled frames so sand and bark don't
    // repeatedly resolve detail finer than the shading grid.
    Set(TEXT("r.ViewTextureMipBias.Offset"),0.f);
    Set(TEXT("r.ViewTextureMipBias.Min"),-.5f);
    // Bilinear reconstruction keeps scaled views free of bright rims around spray.
    Set(TEXT("r.Upscale.Quality"),1);
    // Supersample the native history. During camera motion retain enough
    // subpixel samples to reconstruct diagonals on the coarser shading grid.
    Set(TEXT("r.TSR.History.ScreenPercentage"),bNative ? 150 : 100);
    Set(TEXT("r.TSR.Velocity.WeightClampingSampleCount"),bBalanced ? 6.f : 4.f);
    Set(TEXT("r.TSR.History.SampleCount"),bDetailedWater ? 20 : 12);
    Set(TEXT("r.TSR.ShadingRejection.SampleCount"),3.f);
    Set(TEXT("r.TSR.History.UpdateQuality"),bUltra ? 3 : P.ScalabilityLevel);
    Set(TEXT("r.TSR.RejectionAntiAliasingQuality"),bUltra ? 2 : P.ScalabilityLevel > 0 ? 1 : 0);
    Set(TEXT("r.MaxAnisotropy"),bUltra ? 16 : 8);
    // Reconstruct a glossy lobe from neighbouring rays on rough water and
    // keep the cheaper screen traces for the frame-rate preset.
    Set(TEXT("r.Water.SingleLayer.Reflection.DownsampleFactor"),bUltra && !bFast ? 1 : 2);
    Set(TEXT("r.Water.SingleLayer.Reflection.ScreenSpaceReconstruction"),int32(bUltra && !bFast));
    Set(TEXT("r.Water.SingleLayer.Reflection.Denoising"),int32(bUltra && !bFast));
    Set(TEXT("r.SSR.Quality"),bFast ? 2 : bUltra ? 4 : GraphicsChoice == 3 ? 3 : P.ScalabilityLevel > 0 ? 2 : 0);
    // Filter screen-space reflections before the moving water normal and
    // shoreline are composited. Lumen has its own history on detailed Ultra.
    Set(TEXT("r.SSR.Temporal"),int32(bFast || (bDetailedWater && !bUltra)));
#if PLATFORM_MAC
    Set(TEXT("r.Shadow.Virtual.Enable"),int32(bDetailedWater && !bFast));
    // On Metal the moving shore requires fresh sun pages. In Native, drawing
    // their casters directly is cheaper than building a second depth hierarchy
    // to reject hidden casters. Keep the shadow atlas and SMRT sampling intact.
    auto& CVars=IConsoleManager::Get();
    if (auto* ShadowHZB=CVars.FindConsoleVariable(TEXT("r.Shadow.Virtual.UseHZB")))
    {
        const auto* RedrawSun=CVars.FindConsoleVariable(TEXT("r.Shadow.Virtual.Cache.ForceInvalidateDirectional"));
        if (bNative && RedrawSun && RedrawSun->GetInt()!=0) ShadowHZB->Set(0,ECVF_SetByGameOverride);
        else ShadowHZB->Unset(ECVF_SetByGameOverride);
    }
#endif
    Set(TEXT("r.Lumen.TranslucencyReflections.FrontLayer.Allow"),int32(bDetailedWater && !bFast));
    // Give foliage penumbras several independent rays. Keep the ray march
    // shorter on Metal and leave the performance preset's cascades alone.
    const int32 SunShadowSamples=bFast ? 2 : bNative ? 6 : bDetailedWater ? 4 : 2;
    Set(TEXT("r.Shadow.Virtual.SMRT.SamplesPerRayDirectional"),SunShadowSamples);
    // Match the dither radius to the dense shadow pages near the player.
    // Wide jitter on the penumbra shows up as moving flecks under foliage.
    Set(TEXT("r.Shadow.Virtual.SMRT.TexelDitherScaleDirectional"),bUltra ? 1.f : 1.5f);
    Set(TEXT("r.Shadow.Virtual.SMRT.TexelDitherScaleLocal"),bUltra ? 1.25f : 1.5f);
    Set(TEXT("r.Lumen.ScreenProbeGather.RadianceCache.NumProbesToTraceBudget"),bFast ? 16 : bNative ? 128 : bBalanced ? 64 : GraphicsChoice == 3 ? 40 : 32);
    // The translucent shore, spray and opaque beach share the same sky lighting.
    // Spend the high-frequency samples on moving water and leaf silhouettes.
    Set(TEXT("r.Lumen.TranslucencyVolume.ShareRadianceCacheWithOpaque"),1);
    Set(TEXT("r.Lumen.ScreenProbeGather.RadianceCache.ProbeResolution"),bFast ? 8 : 16);
    // Resolve tiny gaps between roots and terrain on the native grid.
    Set(TEXT("r.Lumen.ScreenProbeGather.ShortRangeAO.DownsampleFactor"),bNative ? 1 : 2);
    Set(TEXT("r.Lumen.ScreenProbeGather.ShortRangeAO.Temporal"),1);
    Set(TEXT("r.Lumen.ScreenProbeGather.ShortRangeAO.Temporal.NeighborhoodClampScale"),1.25f);
    Set(TEXT("r.Lumen.Reflections.BilateralFilter.NumSamples"),bNative ? 12 : bBalanced ? 8 : 4);
    Set(TEXT("r.Lumen.Reflections.ScreenSpaceReconstruction.NumSamples"),bUltra && !bFast ? 12 : 3);
    Set(TEXT("r.Lumen.Reflections.DenoiserTonemapRange"),5.f);
    Set(TEXT("r.Lumen.ScreenProbeGather.Temporal.MaxFramesAccumulated"),bDetailedWater ? 14.f : 10.f);
    Set(TEXT("r.Lumen.Reflections.DownsampleFactor"),bUltra && !bFast ? 1 : 2);
    Set(TEXT("r.Lumen.ScreenProbeGather.DownsampleFactor"),bFast ? 48 : bNative ? 16 : bDetailedWater ? 24 : 32);
    Set(TEXT("r.Water.SingleLayer.RefractionDownsampleFactor"),bUltra && !bFast ? 1 : 2);
    const int32 SunShadowRays=bFast ? 2 : bNative ? (PLATFORM_MAC ? 6 : 8) : bDetailedWater ? 4 : 2;
    Set(TEXT("r.Shadow.Virtual.SMRT.RayCountDirectional"),SunShadowRays);
    Set(TEXT("r.Nanite.MaxPixelsPerEdge"),bFast ? 2.5f : P.NaniteEdge);
    Set(TEXT("r.VolumetricFog.GridPixelSize"),bFast ? 20 : bNative ? 6 : P.FogCell);
    Set(TEXT("r.VolumetricFog.GridSizeZ"),bFast ? 48 : bNative ? 128 : P.FogLayers);
    Set(TEXT("r.VolumetricCloud.ShadowMap.MaxResolution"),bFast ? 96 : P.CloudShadow);
    Set(TEXT("r.VolumetricCloud.ShadowMap.RaySampleMaxCount"),bFast ? 12 : P.ShadowSamples);
    Set(TEXT("r.VolumetricCloud.ViewRaySampleMaxCount"),bFast ? 24 : P.SkySamples);
    Set(TEXT("r.VolumetricCloud.ReflectionRaySampleMaxCount"),P.ReflectionSamples);
#if PLATFORM_MAC
    // Preserve the device/scalability settings when switching back to native.
    static const struct { const TCHAR* Name; const TCHAR* Value; } FastSettings[] = {
        {TEXT("r.GTSyncType"),TEXT("1")},
        {TEXT("r.TemporalAA.Upsampling"),TEXT("1")}, {TEXT("r.TemporalAA.Quality"),TEXT("2")},
        {TEXT("r.Nanite.PrimaryRaster.PixelsPerEdgeScaling"),TEXT("35")}, {TEXT("r.Nanite.PrimaryRaster.TimeBudgetMs"),TEXT("1.6")},
        {TEXT("r.Nanite.ShadowRaster.TimeBudgetMs"),TEXT("1.25")}, {TEXT("r.LightShaftDownSampleFactor"),TEXT("6")},
        {TEXT("r.Nanite.DicingRate"),TEXT("4")}, {TEXT("r.Shadow.CSM.MaxCascades"),TEXT("2")}, {TEXT("r.Shadow.MaxCSMResolution"),TEXT("1024")},
        {TEXT("r.Lumen.ScreenProbeGather.TracingOctahedronResolution"),TEXT("4")}, {TEXT("r.LensFlareQuality"),TEXT("1")},
        // Exposure, bloom and diffuse irradiance do not need the final display grid.
        {TEXT("r.PostProcessing.QuarterResolutionDownsample"),TEXT("1")},
        {TEXT("r.Lumen.ScreenProbeGather.IntegrateDownsampleFactor"),TEXT("2")},
        {TEXT("r.LumenScene.SurfaceCache.CardCapturesPerFrame"),TEXT("2")}, {TEXT("r.LumenScene.SurfaceCache.CardCaptureFactor"),TEXT("256")},
        {TEXT("r.LumenScene.SurfaceCache.CardCaptureRefreshFraction"),TEXT("0.03125")},
        {TEXT("r.Lumen.TranslucencyVolume.GridPixelSize"),TEXT("64")},
        {TEXT("r.SeparateTranslucencyScreenPercentage"),TEXT("50")},
        {TEXT("r.SSR.HalfResSceneColor"),TEXT("1")}, {TEXT("r.TranslucencyLightingVolume.Dim"),TEXT("24")}
    };
    for (const auto& Entry : FastSettings)
        if (auto* Var=IConsoleManager::Get().FindConsoleVariable(Entry.Name))
        {
            if (bFast) Var->Set(Entry.Value,ECVF_SetByGameOverride);
            else Var->Unset(ECVF_SetByGameOverride);
        }
#endif
    bool bHardwareRT=false;
    if (GetWorld()->WorldType == EWorldType::Game && GIsRHIInitialized)
    {
        const bool bSupportsLumenRT = GRHISupportsInlineRayTracing ||
            (GRHISupportsRayTracingShaders && GRHISupportsRayTracingDispatchIndirect);
        const auto Mode = GetRayTracingMode();
        // Query the active Metal/D3D shader platform; Lumen also supports distance-field tracing.
        // Animated canopies and passing ships constantly change the tracing scene.
        // Reserve their acceleration structures for native output on Metal.
        bHardwareRT = bNative && bSupportsLumenRT && (Mode == ERayTracingMode::Dynamic || IsRayTracingEnabled());
        if (Mode == ERayTracingMode::Dynamic) Set(TEXT("r.RayTracing.Enable"),int32(bHardwareRT));
        Set(TEXT("r.Lumen.HardwareRayTracing"),int32(bHardwareRT));
    }
    if (Weather) Weather->SetGraphicsQuality(P.ScalabilityLevel,bFast,bHardwareRT);
}

void ASailingPlayerController::ApplyFrameLimit(int32 Limit)
{
    FrameLimit=Limit==30 || Limit==60 ? Limit : 0;
    if (auto* Cap=IConsoleManager::Get().FindConsoleVariable(TEXT("t.MaxFPS")))
        Cap->Set(Sailing::IsTitleWorld(GetWorld()) ? 90 : FrameLimit,ECVF_SetByGameOverride);
}

bool ASailingPlayerController::WorldChoiceSelected(EWorldSetting Row,int32 Index) const
{
    const auto* Yacht=GetPawn<ASailingYachtPawn>();
    switch (Row)
    {
    case EWorldSetting::Lighting: return Weather && Weather->LightingChoice()==Index;
    case EWorldSetting::Weather: return Weather && Weather->WeatherChoice()==Index;
    case EWorldSetting::Graphics: return GraphicsChoice==Index;
    case EWorldSetting::FrameLimit: return FrameLimit==(Index==0 ? 30 : Index==1 ? 60 : 0);
    case EWorldSetting::Shading:
        if (const auto* Client = Cast<USailingViewportClient>(GetWorld()->GetGameViewport()))
            return Index == int32(Client->GetShadingMode());
        return false;
    case EWorldSetting::Camera: return Yacht && int32(Yacht->CurrentView())==Index;
    case EWorldSetting::Audio: return (Index==0 && VoyageSound->Enabled()) || (Index==1 && VoyageSound->EngineAudible());
    }
    return false;
}

void ASailingPlayerController::SetWorldChoice(EWorldSetting Row,int32 Index)
{
    if (!(MenuWidget && MenuWidget->IsSettings()) && Panel != ESailingPanel::World &&
        !(Panel == ESailingPanel::Pause && Pause == ESailingPausePage::Graphics &&
            (Row == EWorldSetting::Graphics || Row == EWorldSetting::FrameLimit)) &&
        !(Panel == ESailingPanel::Pause && Pause == ESailingPausePage::Preview && Row == EWorldSetting::Graphics)) return;
    switch (Row)
    {
    case EWorldSetting::Lighting: if (Weather) Weather->SelectLighting(Index); break;
    case EWorldSetting::Weather: if (Weather) Weather->SelectWeather(Index); break;
    case EWorldSetting::Shading:
        if (CanChooseShading() && Index>=0 && Index<=int32(Sailing::EShadingMode::Target60))
        {
            CastChecked<USailingViewportClient>(GetWorld()->GetGameViewport())->SetShadingMode(static_cast<Sailing::EShadingMode>(Index));
            ApplyGraphics(GraphicsChoice);
        }
        break;
    case EWorldSetting::Graphics:
        ApplyGraphics(Index);
        GConfig->SetInt(TEXT("Sailing.World"),TEXT("Graphics"),GraphicsChoice,GGameUserSettingsIni);
        GEngine->GetGameUserSettings()->SaveSettings();
        break;
    case EWorldSetting::FrameLimit:
        if (Index>=0 && Index<=2)
        {
            ApplyFrameLimit(Index==0 ? 30 : Index==1 ? 60 : 0);
            GConfig->SetInt(TEXT("Sailing.World"),TEXT("FrameLimit"),FrameLimit,GGameUserSettingsIni);
            GConfig->Flush(false,GGameUserSettingsIni);
        }
        break;
    case EWorldSetting::Camera:
        if (auto* Yacht=GetPawn<ASailingYachtPawn>(); Yacht && !Yacht->Explorer().Away() && Index>=0 && Index<4)
            Yacht->SelectView(static_cast<EYachtView>(Index));
        break;
    case EWorldSetting::Audio:
        if (Index==0) VoyageSound->Toggle();
        else if (Index==1) VoyageSound->ToggleEngineAudio();
        else if (Index==2 || Index==3) VoyageSound->Tune(Index==2 ? -1 : 1);
        break;
    }
}

bool ASailingPlayerController::CanChangeResolution() const
{
    const auto* Viewport = Cast<USailingViewportClient>(GetWorld()->GetGameViewport());
    return GetWorld()->WorldType == EWorldType::Game && Viewport && Viewport->Viewport &&
        Viewport->GetWindow().IsValid() && FSlateApplication::IsInitialized();
}

bool ASailingPlayerController::CanChooseShading() const
{
    const auto* Client = Cast<USailingViewportClient>(GetWorld()->GetGameViewport());
    return Client && Client->OffersShadingBudget();
}

FIntPoint ASailingPlayerController::WorldResolution() const
{
    const auto* Client = Cast<USailingViewportClient>(GetWorld()->GetGameViewport());
    return Client ? Client->RenderResolution() : FIntPoint::ZeroValue;
}

Sailing::FDisplayModes ASailingPlayerController::WorldDisplayModes() const
{
    if (!CanChangeResolution()) return {};
    const auto* Client = GetWorld()->GetGameViewport();
    return Sailing::ReadDisplayModes(*Client->Viewport,*Client->GetWindow());
}

void ASailingPlayerController::SetWorldResolution(FIntPoint Size)
{
    if (Panel != ESailingPanel::World && !(Panel == ESailingPanel::Pause && Pause == ESailingPausePage::Graphics)) return;
    if (!CanChangeResolution() || (Size != FIntPoint::ZeroValue && !WorldDisplayModes().Sizes.Contains(Size))) return;
    CastChecked<USailingViewportClient>(GetWorld()->GetGameViewport())->SetRenderResolution(Size);
}

FString ASailingPlayerController::WorldReadout() const
{
    const auto* Yacht=GetPawn<ASailingYachtPawn>();
    if (!Yacht || !Weather) return {};
    const auto Sea=Yacht->SeaFrame();
    const auto* Viewport=Cast<USailingViewportClient>(GetWorld()->GetGameViewport());
    using Sailing::Localization::String;
    return FString::Printf(TEXT("%s   ·   %.0f FPS   ·   %s %.1f m   ·   %s %.0f kn"),
        *String(Weather->ClimateName()), Viewport ? Viewport->FramesPerSecond() : 0.f,
        *String(TEXT("Waves")), Sailing::SignificantWaveHeight(Sea.Scale),
        *String(TEXT("Wind")), Sailing::TrueWind(Sea.TimeS, Sea.Scale).Size() * Sailing::KnotsPerMps);
}

bool ASailingPlayerController::IsDriving() const
{
    const auto* Yacht=GetPawn<ASailingYachtPawn>();
    if (!Yacht) return false;
    const auto Mode=Yacht->Explorer().Mode();
    return Mode==ESkipperMode::Helm || Mode==ESkipperMode::JetSki ||
        Mode==ESkipperMode::RoadCar || Mode==ESkipperMode::SurveyCraft;
}

void ASailingPlayerController::ToggleWorld()
{
    if (Panel==ESailingPanel::World) { OpenPanel(WorldReturn); return; }
    WorldReturn = Panel;
    if (auto* Yacht=GetPawn<ASailingYachtPawn>()) { Yacht->SetCinematic(false); EndSignalView(*Yacht); }
    OpenPanel(ESailingPanel::World);
}

void ASailingPlayerController::UpdatePointerMode()
{
    const bool bLook = Panel == ESailingPanel::None || Panel == ESailingPanel::Phone;
    bShowMouseCursor = !bLook;
    auto* Viewport = GetWorld()->GetGameViewport();
    if (!Viewport) return;
    Viewport->SetUseSoftwareCursorWidgets(!MenuWidget);
    const TSharedPtr<SWidget> GameWidget = Viewport->GetGameViewportWidget();
    if (GameKeyboard) GameKeyboard->SetFocusTargets(GameWidget, SettingsWidget);
    const TSharedPtr<SWidget> Focus = SettingsWidget.IsValid() ? SettingsWidget : GameWidget;
    if (const auto Window = Viewport->GetWindow(); Window.IsValid() && Focus.IsValid() && GetWorld()->WorldType == EWorldType::Game)
        Window->SetWidgetToFocusOnActivate(Focus);
    if (bLook)
    {
        Viewport->SetMouseCaptureMode(EMouseCaptureMode::CapturePermanently);
        FInputModeGameOnly Mode;
        Mode.SetConsumeCaptureMouseDown(false);
        SetInputMode(Mode);
    }
    else if (SettingsWidget.IsValid())
    {
        Viewport->SetMouseCaptureMode(EMouseCaptureMode::NoCapture);
        const auto Previous = SettingsWidget == GearPreviousSettings ? GearPreviousFocus.Pin() : nullptr;
        const auto Target = Previous ? Previous : SettingsWidget;
        FInputModeUIOnly Mode;
        Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
        Mode.SetWidgetToFocus(Target);
        SetInputMode(Mode);
        // Input mode queues focus for the next viewport tick. A second key can
        // already arrive while UI-only mode is ignoring input on the viewport.
        if (FSlateApplication::IsInitialized())
            FSlateApplication::Get().SetKeyboardFocus(Target, EFocusCause::SetDirectly);
    }
    else
    {
        Viewport->SetMouseCaptureMode(EMouseCaptureMode::CaptureDuringMouseDown);
        FInputModeGameAndUI Mode;
        Mode.SetHideCursorDuringCapture(false);
        Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
        Mode.SetWidgetToFocus(Focus);
        SetInputMode(Mode);
    }
}

void ASailingPlayerController::Notice(FString Message)
{
    RecentNotice = MoveTemp(Message);
    NoticeUntil = FPlatformTime::Seconds() + 2.8;
}

FString ASailingPlayerController::NoticeText() const
{
    if (FPlatformTime::Seconds()<NoticeUntil) return RecentNotice;
    using Sailing::Missions::ETrial;
    if (Panel==ESailingPanel::None && (Handset.Practice.Active==ETrial::Helm || Handset.Practice.Active==ETrial::Dive))
        return Handset.Practice.Progress();
    return {};
}

void ASailingPlayerController::EndSignalView(ASailingYachtPawn& Yacht)
{
    if (!SignalShot.IsValid()) return;
    SignalShot.Reset();
    SetViewTargetWithBlend(&Yacht, .25f);
}

void ASailingPlayerController::Signal(ASailingYachtPawn& Yacht, FKey Key, bool bHandheld)
{
    if (Key == EKeys::J || Key == EKeys::B)
    {
        const bool bHorn = Key == EKeys::J;
        if (bHorn && Yacht.Meridian() && Yacht.Meridian()->Driving())
            Yacht.Meridian()->IslandAudio()->Event(TEXT("Veh_Honk"),Yacht.WorldFocus(),.52f);
        else VoyageSound->Cue(bHorn ? ESailingCue::Horn : ESailingCue::Bell);
        FString Label = Sailing::Localization::String(bHorn ? TEXT("Horn") : TEXT("Bell"));
        if (!VoyageSound->Enabled()) Label += Sailing::Localization::String(TEXT(" · M for sound"));
        Notice(MoveTemp(Label));
        return;
    }
    const float Now = GetWorld()->GetTimeSeconds();
    if (Now - LastFlareTime < 1.4f) return;
    FTransform Muzzle;
    if (bHandheld)
    {
        FVector Eye;
        FRotator Rotation;
        GetPlayerViewPoint(Eye, Rotation);
        Muzzle = USailingHandTools::Muzzle(Eye, Rotation);
        const FVector Axis = Muzzle.GetUnitAxis(EAxis::X);
        const FCollisionQueryParams Query(SCENE_QUERY_STAT(HandheldFlare), true);
        if (Axis.Z < .12 || GetWorld()->LineTraceTestByChannel(Eye, Muzzle.GetLocation(), ECC_Visibility, Query) ||
            GetWorld()->LineTraceTestByChannel(Muzzle.GetLocation(), Muzzle.GetLocation()+Axis*600., ECC_Visibility, Query))
        {
            Notice(TEXT("Aim up at open sky"));
            return;
        }
    }
    else Belt = {};
    Flares.RemoveAll([](const TWeakObjectPtr<ASailingSignal>& Flare) { return !Flare.IsValid(); });
    if (Flares.Num() >= 3)
    {
        Flares[0]->Destroy();
        Flares.RemoveAt(0);
    }
    auto* Flare = GetWorld()->SpawnActor<ASailingSignal>(bHandheld ? Muzzle.GetLocation() : Yacht.GetActorLocation(), FRotator::ZeroRotator);
    if (!Flare) return;
    const bool bGreen = Key == EKeys::G;
    Flare->Light(bGreen, Yacht, bHandheld ? &Muzzle : nullptr);
    Flares.Add(Flare);
    LastFlareTime = Now;
    if (!bHandheld)
    {
        SignalShot = Flare;
        SetViewTarget(Flare);
    }
    Notice(bGreen ? TEXT("Green flare") : TEXT("Red flare"));
}

void ASailingPlayerController::ToggleSkipper(ASailingYachtPawn& Yacht, bool bCastOff)
{
    const bool bHoldingLeftShift = bLeftShift;
    const bool bHoldingRightShift = bRightShift;
    EndSignalView(Yacht);
    // The on-screen deck button still lets the skipper walk aboard while tied up.
    const bool bDepart = bCastOff && Yacht.ReadHelm().Mooring.Active();
    if (!bDepart || Yacht.Explorer().Away()) Yacht.ToggleExplorer();
    if (bDepart) Yacht.ReleaseMooring();
    FlushPressedKeys();
    UpdatePointerMode();
    if (Yacht.Explorer().Away())
    {
        // Changing mouse capture clears key state while Shift may still be held.
        bLeftShift = bHoldingLeftShift;
        bRightShift = bHoldingRightShift;
    }
}

bool ASailingPlayerController::HasShortcutModifier(bool bIgnoreControl) const
{
    return (!bIgnoreControl && (IsInputKeyDown(EKeys::LeftControl) || IsInputKeyDown(EKeys::RightControl))) ||
           IsInputKeyDown(EKeys::LeftCommand) || IsInputKeyDown(EKeys::RightCommand) ||
           IsInputKeyDown(EKeys::LeftAlt) || IsInputKeyDown(EKeys::RightAlt);
}

void ASailingPlayerController::FlushPressedKeys()
{
    Belt = {};
    PickupPressTime=-1.;
    Super::FlushPressedKeys();
    bLeftShift = bRightShift = false;
    bRearLook=false;
    Drag = EDrag::None;
    bTapCandidate = false;
    LastTapTime = -1;
    if (auto* Yacht = GetPawn<ASailingYachtPawn>())
    {
        Yacht->Explorer().ClearInput();
        Yacht->SetRearLook(false);
        if (auto* City=Yacht->Meridian()) { City->CarInput=FVector2D::ZeroVector; City->VerticalInput=0; }
    }
}

void ASailingPlayerController::OpenPanel(ESailingPanel Next)
{
    if (Next==ESailingPanel::Phone)
        if (auto* Boat=GetPawn<ASailingYachtPawn>(); !Boat || FPhonePhotos::Submerged(*this,*Boat))
        {
            if (Panel==ESailingPanel::None) Notice(Sailing::Localization::String(TEXT("Phone unavailable underwater")));
            Next=ESailingPanel::None;
        }
    CloseMarkerName();
    const bool bReturning = Panel == ESailingPanel::Gear && Next == GearReturn;
    const bool bPause = Next == ESailingPanel::Pause;
    const bool bStayPaused=bPause || (Next==ESailingPanel::Gear && GearReturn==ESailingPanel::Pause) ||
        (Next==ESailingPanel::Controls && bHelpFromPause);
    if (bStayPaused != IsPaused() && !SetPause(bStayPaused)) return;
    auto* Viewport = GetWorld()->GetGameViewport();
    const bool bHadSettings = SettingsWidget.IsValid();
    if (bHadSettings && Viewport) Viewport->RemoveViewportWidgetContent(SettingsWidget.ToSharedRef());
    SettingsWidget.Reset();
    if (Panel!=Next) InterfaceCue(TEXT("UI_Tab"));
    if (Next==ESailingPanel::Phone)
    {
        SelectedHabitat=INDEX_NONE;
        if (!bReturning) Handset.Open(Sailing::Phone::EApp::Home);
    }
    if (Panel==ESailingPanel::Phone && Next!=ESailingPanel::Gear) Handset.Open(Sailing::Phone::EApp::Home);
    if (Panel==ESailingPanel::Phone && Next!=Panel)
    {
        if (PhonePhotos) PhonePhotos->Stop();
        Touch={};
    }
    Panel = Next;
    if (Viewport && (Panel == ESailingPanel::World || Panel == ESailingPanel::Pause))
    {
        if (!bReturning) Pause = ESailingPausePage::Menu;
        SettingsWidget = bReturning && GearPreviousSettings ? GearPreviousSettings :
            (bPause ? MakeSailingPausePanel(*this) : MakeSailingWorldPanel(*this));
        Viewport->AddViewportWidgetContent(SettingsWidget.ToSharedRef(), 25);
    }
    if (auto* Yacht = GetPawn<ASailingYachtPawn>())
    {
        Yacht->Explorer().SetFrozen(Next != ESailingPanel::None);
        if (Next == ESailingPanel::Chart) Chart.Open(*GetWorld(), *Yacht);
    }
    if (Next != ESailingPanel::None && GetHUD()) GetHUD()->bShowHUD = true;
    FlushPressedKeys();
    UpdatePointerMode();
    if (bHadSettings && !SettingsWidget.IsValid() && FSlateApplication::IsInitialized())
        FSlateApplication::Get().SetAllUserFocusToGameViewport();
    if (bReturning && !SettingsWidget && GearPreviousFocus.IsValid() && FSlateApplication::IsInitialized())
        FSlateApplication::Get().SetKeyboardFocus(GearPreviousFocus.Pin(), EFocusCause::SetDirectly);
    if (Next != ESailingPanel::Gear)
    {
        GearPreviousSettings.Reset();
        GearPreviousFocus.Reset();
        GearReturn = ESailingPanel::None;
    }
}

void ASailingPlayerController::ShowPauseHelp()
{
    if (Panel!=ESailingPanel::Pause) return;
    bHelpFromPause=true;
    OpenPanel(ESailingPanel::Controls);
}

void ASailingPlayerController::ToggleInventory()
{
    if (MarkerNameWidget) { CloseMarkerName(); return; }
    if ((Panel==ESailingPanel::Pause && Pause==ESailingPausePage::Preview) || bHelpFromPause) return;
    auto* Yacht = GetPawn<ASailingYachtPawn>();
    if (!Yacht) return;
    if (Panel == ESailingPanel::Gear)
    {
        const bool bRestoreView = bGearCinematic;
        OpenPanel(GearReturn);
        if (bRestoreView) Yacht->SetCinematic(true);
        return;
    }
    GearReturn = Panel;
    GearPreviousSettings = SettingsWidget;
    if (FSlateApplication::IsInitialized()) GearPreviousFocus = FSlateApplication::Get().GetKeyboardFocusedWidget();
    bGearCinematic = Yacht->IsCinematic();
    if (bGearCinematic) Yacht->SetCinematic(false);
    OpenPanel(ESailingPanel::Gear);
}

bool ASailingPlayerController::IsFreeArrival(const ASailingYachtPawn& Yacht) const
{
    return Yacht.Meridian() && Chart.Arrival() && Yacht.Meridian()->FreeArrival(*Chart.Arrival());
}

void ASailingPlayerController::InterfaceCue(FName Family)
{
    if (const auto* Yacht=GetPawn<ASailingYachtPawn>(); Yacht && Yacht->Meridian())
        Yacht->Meridian()->IslandAudio()->Event(Family,{},.38f);
}

FString ASailingPlayerController::CollectionHint() const
{
    const auto Sets=Sailing::Collection::Sets();
    return Sailing::Localization::String(Sets.IsValidIndex(SelectedHabitat) ? Sets[SelectedHabitat].Hint :
        TEXT("Select a collection for a habitat hint."));
}

void ASailingPlayerController::OpenMeridian(EMeridianService Service)
{
    if (Service==EMeridianService::Market)
    {
        ToggleInventory();
        bCatalogue=true;
        return;
    }
    PortService=Service;
    OpenPanel(ESailingPanel::Meridian);
}

void ASailingPlayerController::MeridianAction(ASailingYachtPawn& Yacht, int32 Index)
{
    auto* City=Yacht.Meridian();
    auto* Purse=GetGameInstance()->GetSubsystem<USailingWallet>();
    if (Panel!=ESailingPanel::Meridian || !City || !Purse || !City->ServiceActions(PortService,*Purse).IsValidIndex(Index)) return;
    const FVector Before=Yacht.Explorer().GetComponentLocation();
    InterfaceCue(TEXT("UI_Click"));
    const FString Message=City->ServiceAction(PortService,Index,Yacht,*Purse);
    if (City->Driving() || City->Surveying() || FVector::DistSquared(Before,Yacht.Explorer().GetComponentLocation())>FMath::Square(420.)) ClosePanel();
    if (!Message.IsEmpty()) Notice(Sailing::Localization::String(Message));
}

void ASailingPlayerController::TravelToPin(ASailingYachtPawn& Yacht)
{
    auto* Wallet = GetGameInstance()->GetSubsystem<USailingWallet>();
    const bool bFree=IsFreeArrival(Yacht);
    if (Panel != ESailingPanel::Chart || !Chart.Arrival() || (!bFree && !Wallet->CanTravel())) return;
    const bool bAboard = !Yacht.Explorer().Away();
    if (!Yacht.TravelTo(*Chart.Arrival())) { Chart.RefreshArrival(Yacht); return; }
    if (!bFree) Wallet->PayFare();
    if (auto* City=Yacht.Meridian()) City->OnTravel(*Wallet);
    if (bAboard) Chart.BreakTrack();
    if (Chart.MissionKind()==ESailingMission::None) Chart.ClearWaypoint();
    else Chart.RefreshArrival(Yacht);
    Handset.Practice.Previous.Reset();
    Handset.Practice.bSubmerged=false;
    Chart.Recenter(Yacht);
    ClosePanel();
    Notice(Sailing::Localization::Format(TEXT("Arrived  ·  {0} coins left"), {Wallet->Balance()}));
}

void ASailingPlayerController::QuitToDesktop()
{
    VoyageSound->SavePreferences();
    UKismetSystemLibrary::QuitGame(this, this, EQuitPreference::Quit, false);
}

const USailingWallet& ASailingPlayerController::Wallet() const
{
    return *GetGameInstance()->GetSubsystem<USailingWallet>();
}

const ASailingWeather* ASailingPlayerController::WorldWeather() const { return Weather.Get(); }

int64 ASailingPlayerController::Coins() const { return Wallet().Balance(); }

void ASailingPlayerController::ClosePanel()
{
    if (Panel == ESailingPanel::Gear) ToggleInventory();
    else if (bHelpFromPause)
    {
        bHelpFromPause=false;
        OpenPanel(ESailingPanel::Pause);
        OpenPausePage(ESailingPausePage::Controls);
    }
    else OpenPanel(ESailingPanel::None);
}

void ASailingPlayerController::SetMouseSensitivity(float Value)
{
    const float Scale=FMath::IsFinite(Value) ? FMath::Clamp(Value,MinMouseSensitivity,MaxMouseSensitivity) : 1.f;
    if (Scale==MouseScale) return;
    MouseScale=Scale;
    bMouseScaleDirty=true;
}

void ASailingPlayerController::SaveMouseSensitivity()
{
    if (!bMouseScaleDirty) return;
    GConfig->SetFloat(TEXT("Sailing.Controls"),TEXT("MouseSensitivity"),MouseScale,GGameUserSettingsIni);
    GConfig->Flush(false,GGameUserSettingsIni);
    bMouseScaleDirty=false;
}

void ASailingPlayerController::OpenPausePage(ESailingPausePage Page)
{
    if (Panel != ESailingPanel::Pause || Pause == Page) return;
    if (Pause == ESailingPausePage::Sound) VoyageSound->SavePreferences();
    if (Pause == ESailingPausePage::Controls) SaveMouseSensitivity();
    Pause = Page;
    OnPausePageChanged.Broadcast(Page);
}

void ASailingPlayerController::BackFromPause()
{
    if (Panel != ESailingPanel::Pause) return;
    if (Pause == ESailingPausePage::Menu) ResumeFromPause();
    else if (Pause == ESailingPausePage::Preview) OpenPausePage(ESailingPausePage::Graphics);
    else OpenPausePage(Pause == ESailingPausePage::Music ? ESailingPausePage::Sound : ESailingPausePage::Menu);
}

void ASailingPlayerController::ResumeFromPause()
{
    if (Panel != ESailingPanel::Pause) return;
    if (Pause == ESailingPausePage::Sound) VoyageSound->SavePreferences();
    if (Pause == ESailingPausePage::Controls) SaveMouseSensitivity();
    ClosePanel();
}

bool ASailingPlayerController::CanUseGear(ESailingGear Gear) const
{
    const auto* Yacht = GetPawn<ASailingYachtPawn>();
    if (!Yacht) return false;
    const auto& Explorer = Yacht->Explorer();
    if (IsPaused()) return false;
    if (Gear == ESailingGear::Torch)
        return Explorer.Away() && Explorer.Mode() != ESkipperMode::Leap && Explorer.Mode() != ESkipperMode::JetSki;
    const bool bFlare = Gear == ESailingGear::RedFlare || Gear == ESailingGear::GreenFlare;
    return bFlare && !Explorer.Away() && GetWorld()->GetTimeSeconds() - LastFlareTime >= 1.4f;
}

void ASailingPlayerController::UseGear(ASailingYachtPawn& Yacht)
{
    if (Panel != ESailingPanel::Gear || !CanUseGear()) return;
    if (SelectedGear() == ESailingGear::Torch)
    {
        Yacht.Explorer().ToggleTorch();
        return;
    }
    const FKey Key = SelectedGear() == ESailingGear::RedFlare ? EKeys::F : EKeys::G;
    OpenPanel(ESailingPanel::None);
    if (Panel == ESailingPanel::None) Signal(Yacht, Key);
}

FBox2D ASailingPlayerController::ChartPlot(const ASailingTrialHUD* HUD) const
{
    int32 Width, Height;
    GetViewportSize(Width, Height);
    return FSailingChart::Plot(FVector2D(Width, Height) / (HUD ? HUD->InputScale() : 1.));
}

bool ASailingPlayerController::InputKey(const FInputKeyEventArgs& Params)
{
    if (MenuWidget) return true;
    if (!Params.IsSimulatedInput())
        if (const auto* Viewport = Cast<USailingViewportClient>(GetWorld()->GetGameViewport());
            Viewport && Viewport->IsStartupLoading()) return true;
    const bool bHandled = Super::InputKey(Params);
    ASailingYachtPawn* Yacht = GetPawn<ASailingYachtPawn>();
    if (!Yacht || !IsLocalController()) return bHandled;

    const FKey Key = Params.Key == EKeys::Gamepad_Special_Right ||
        (Params.Key == EKeys::Gamepad_FaceButton_Right && Panel != ESailingPanel::None) ? EKeys::Escape : Params.Key;
    // A chord sees the modifier at the key event, even when its press or
    // release and O arrive between the same two player ticks.
    if (Key == EKeys::LeftShift || Key == EKeys::RightShift)
    {
        bool& Shift = Key == EKeys::LeftShift ? bLeftShift : bRightShift;
        if (Params.Event == IE_Pressed) Shift = true;
        else if (Params.Event == IE_Released) Shift = false;
        return bHandled;
    }
    USailingExplorer& Explorer = Yacht->Explorer();
    if (Panel==ESailingPanel::None && ToolInput(*Yacht,Params)) return true;
    if (Panel==ESailingPanel::None && Key==EKeys::MiddleMouseButton &&
        ((Params.Event==IE_Pressed && IsDriving()) || (Params.Event==IE_Released && bRearLook)))
    {
        bRearLook=Params.Event==IE_Pressed;
        Yacht->SetRearLook(bRearLook);
        return true;
    }
    if ((Panel==ESailingPanel::None || Panel==ESailingPanel::Phone) &&
        Params.Event==IE_Axis && (Key==EKeys::MouseX || Key==EKeys::MouseY))
    {
        if (bRearLook) return true;
        // Ignore cursor re-centering while the loading screen owns the view.
        // Offscreen replays must never orbit with the desktop cursor.
        static const bool bOffscreen=FParse::Param(FCommandLine::Get(),TEXT("RenderOffscreen"));
        if (!Params.IsSimulatedInput() && bOffscreen) return true;
        // Captured mouse coordinates stay centred. Accumulate raw movement
        // even if the player drags back to the original aim before releasing.
        if (PickupPressTime>=0.) PickupMotion+=FMath::Abs(Params.AmountDepressed);
        const float Delta=Params.AmountDepressed*MouseScale/Belt.Magnification();
        const FVector2D Motion(Key==EKeys::MouseX ? Delta : 0.f,Key==EKeys::MouseY ? Delta : 0.f);
        if (Explorer.Away()) Explorer.Look(Motion.X,Motion.Y);
        else Yacht->OrbitView({Motion.X,-Motion.Y});
        return true;
    }
    // Phone actions come exclusively from PhoneKey. Keep the captured axes above.
    if (Panel==ESailingPanel::Phone && (Key.IsMouseButton() || Key==EKeys::MouseWheelAxis ||
        Key==EKeys::MouseScrollUp || Key==EKeys::MouseScrollDown)) return true;
    if (Key == EKeys::LeftMouseButton)
    {
        if (Panel==ESailingPanel::None && Yacht->PhoneLift()>0.f) return true;
        if (Explorer.Away() && Panel==ESailingPanel::None)
        {
            // Panel changes clear the preceding tap, so a menu click cannot
            // become a pickup when Slate delivers the rest of a double click.
            if (Params.Event==IE_Pressed || (Params.Event==IE_DoubleClick && LastTapTime>=0.))
            {
                PickupPressTime=FPlatformTime::Seconds();
                PickupMotion=0.f;
            }
            else if (Params.Event==IE_Released && PickupPressTime>=0.)
            {
                const double Held=FPlatformTime::Seconds()-PickupPressTime;
                PickupPressTime=-1.;
                if (Held>.35 || PickupMotion>5.f)
                {
                    LastTapTime=-1.;
                    return true;
                }
                LastTapTime=FPlatformTime::Seconds();
                auto& Wallet=*GetGameInstance()->GetSubsystem<USailingWallet>();
                if (const auto Result=Explorer.CollectPickup(*Yacht,Wallet); Result && !Result->IsEmpty())
                    Notice(Sailing::Localization::String(*Result));
            }
            return true;
        }
        FVector2D Position;
        if (Params.Viewport)
        {
            // A captured drag may end beyond the viewport. Keep the release
            // coordinates so the throttle can clamp to the end of its track.
            FIntPoint Mouse;
            Params.Viewport->GetMousePos(Mouse);
            Position = FVector2D(Mouse);
        }
        else if (!GetMousePosition(Position.X, Position.Y))
        {
            Drag = EDrag::None;
            LastTapTime = -1;
            return bHandled;
        }
        ASailingTrialHUD* HUD = Cast<ASailingTrialHUD>(GetHUD());
        if (Params.Event == IE_Released)
            ReleasePointer(Position, *Yacht, HUD);
        else if (Params.Event == IE_Pressed || Params.Event == IE_DoubleClick)
            PressPointer(Position, *Yacht, HUD);
        return true;
    }
    const bool bCrouchKey = Key == EKeys::LeftControl || Key == EKeys::RightControl;
    const bool bSwimVerticalKey = Explorer.Mode() == ESkipperMode::Swim && (Key == EKeys::SpaceBar || Key == EKeys::C);
    if (HasShortcutModifier(bSwimVerticalKey) && !(Explorer.Away() && bCrouchKey)) return bHandled;
    if (Key == EKeys::MouseWheelAxis && Params.Event == IE_Axis)
    {
        if (Panel == ESailingPanel::Chart)
        {
            const auto* HUD = Cast<ASailingTrialHUD>(GetHUD());
            const double Scale = HUD ? HUD->InputScale() : 1.;
            const FBox2D Plot = ChartPlot(HUD);
            int32 Width, Height;
            GetViewportSize(Width, Height);
            FVector2D Mouse(Width * .5, Height * .5);
            GetMousePosition(Mouse.X, Mouse.Y);
            Mouse /= Scale;
            Chart.Zoom(Params.AmountDepressed, Plot.IsInside(Mouse) ? Mouse - Plot.GetCenter() : FVector2D::ZeroVector);
        }
        else if (Panel == ESailingPanel::None && !Explorer.Away())
            Yacht->ZoomView(Params.AmountDepressed);
        return true;
    }
    if (Params.Event != IE_Pressed) return bHandled;
    if (Key == EKeys::Tab)
    {
        ToggleInventory();
        return true;
    }
    if (Panel == ESailingPanel::Pause && Key != EKeys::Escape && Key != EKeys::M) return true;
    if (bHelpFromPause && Key!=EKeys::H && Key!=EKeys::Escape && Key!=EKeys::M) return true;
    if (Panel==ESailingPanel::Gear && GearReturn==ESailingPanel::Pause &&
        (Key==EKeys::Comma || Key==EKeys::H || Key==EKeys::Q || Key==EKeys::N)) return true;
    const bool bWorldShortcut=Key==EKeys::Y && !bLeftShift && !bRightShift && IsDriving() &&
        (Panel==ESailingPanel::None || Panel==ESailingPanel::World);
    if (Key==EKeys::Comma || bWorldShortcut || (Key==EKeys::Escape && Panel==ESailingPanel::World))
    {
        ToggleWorld();
        return true;
    }
    if (Key == EKeys::Escape)
    {
        if (Panel == ESailingPanel::Pause)
            BackFromPause();
        else if (Panel != ESailingPanel::None)
            ClosePanel();
        else if (Yacht->IsCinematic())
            Yacht->SetCinematic(false);
        else if (SignalShot.IsValid())
            EndSignalView(*Yacht);
        else
            OpenPanel(ESailingPanel::Pause);
        return true;
    }
    if (Key == EKeys::M)
    {
        VoyageSound->Toggle();
        Notice(VoyageSound->Enabled() ? TEXT("Sound on") : TEXT("Sound off"));
        return true;
    }
    if (Key == EKeys::H)
    {
        Yacht->SetCinematic(false);
        if (Panel == ESailingPanel::Controls) ClosePanel();
        else OpenPanel(ESailingPanel::Controls);
        return true;
    }
    if (Key==EKeys::I && Yacht->Meridian() && !Explorer.Incapacitated())
    {
        if (Panel==ESailingPanel::Phone) ClosePanel();
        else if (Panel==ESailingPanel::None && !Explorer.Climbing())
        {
            EndSignalView(*Yacht);
            Yacht->SetCinematic(false);
            OpenPanel(ESailingPanel::Phone);
        }
        return true;
    }
    if (Key == EKeys::Q || Key == EKeys::N)
    {
        const ESailingPanel Target = ESailingPanel::Chart;
        if (Panel == ESailingPanel::World) return bHandled;
        EndSignalView(*Yacht);
        Yacht->SetCinematic(false);
        if (Panel == Target) ClosePanel();
        else OpenPanel(Target);
        return true;
    }
    if (Panel==ESailingPanel::Phone) return PhoneKey(Key);
    if (Panel == ESailingPanel::Gear)
    {
        if (Key == EKeys::One || Key == EKeys::Two) bCatalogue = Key == EKeys::Two;
        else if (Key == EKeys::Enter || Key == EKeys::SpaceBar) ActivateInventory(*Yacht);
        else if (Key == EKeys::C && bCatalogue) CraftInventory(*Yacht);
        else if (Key == EKeys::X && !bCatalogue) SellSelection(IsInputKeyDown(EKeys::LeftShift) || IsInputKeyDown(EKeys::RightShift));
        else if (Key == EKeys::B) RecoverMarker(*Yacht);
        else
        {
            const int32 I = InventorySelection(), Cols = InventoryColumns();
            if (Key == EKeys::Left && I % Cols > 0) SelectInventorySlot(I - 1);
            if (Key == EKeys::Right && I % Cols < Cols - 1) SelectInventorySlot(I + 1);
            if (Key == EKeys::Up) SelectInventorySlot(I - Cols);
            if (Key == EKeys::Down) SelectInventorySlot(I + Cols);
        }
        return true;
    }
    if (Panel == ESailingPanel::Chart)
    {
        if (Key == EKeys::R) Chart.Recenter(*Yacht);
        else if (Key == EKeys::F) Chart.Fit(ChartPlot(Cast<ASailingTrialHUD>(GetHUD())).GetSize(), *Yacht);
        else if (Key == EKeys::BackSpace || Key == EKeys::Delete) Chart.ClearWaypoint();
        else if (Key == EKeys::Enter) Chart.SetWaypoint(Chart.Center, *Yacht);
        else if (Key == EKeys::Equals || Key == EKeys::Hyphen) Chart.Zoom(Key == EKeys::Equals ? 1. : -1., FVector2D::ZeroVector);
        else if (Key == EKeys::Up || Key == EKeys::Down || Key == EKeys::Left || Key == EKeys::Right)
            Chart.Pan(FVector2D(Key == EKeys::Left ? 60. : Key == EKeys::Right ? -60. : 0.,
                               Key == EKeys::Up ? 60. : Key == EKeys::Down ? -60. : 0.));
        else if (Key == EKeys::T)
        {
            ClosePanel();
            ToggleSkipper(*Yacht, true);
        }
        else return bHandled;
        return true;
    }
    if (Panel==ESailingPanel::Meridian)
    {
        if (Key==EKeys::One) MeridianAction(*Yacht,0);
        else if (Key==EKeys::Two) MeridianAction(*Yacht,1);
        else if (Key==EKeys::Three) MeridianAction(*Yacht,2);
        else if (Key==EKeys::Four) MeridianAction(*Yacht,3);
        else if (Key==EKeys::Five) MeridianAction(*Yacht,4);
        else if (Key==EKeys::Six) MeridianAction(*Yacht,5);
        else if (Key==EKeys::Seven) MeridianAction(*Yacht,6);
        else if (Key==EKeys::E) ClosePanel();
        else return bHandled;
        return true;
    }
    if (Key == EKeys::T && Panel == ESailingPanel::None)
    {
        ToggleSkipper(*Yacht, true);
        return true;
    }
    if (Panel != ESailingPanel::None) return bHandled;
    if (Explorer.Away())
    {
        if (Key == EKeys::E || Key==EKeys::Gamepad_FaceButton_Left)
        {
            auto& Wallet=*GetGameInstance()->GetSubsystem<USailingWallet>();
            const FString Result=Explorer.Interact(*Yacht,Wallet);
            if (!Result.IsEmpty()) Notice(Sailing::Localization::String(Result));
            if (!Explorer.Away())
            {
                FlushPressedKeys();
                UpdatePointerMode();
            }
        }
        else if (Explorer.Mode() == ESkipperMode::JetSki)
        {
            if (Key != EKeys::R) return bHandled;
            Explorer.RecenterJetSkiView();
        }
        else if (Key == EKeys::SpaceBar)
            Explorer.Jump();
        else if (Key == EKeys::C || bCrouchKey)
            Explorer.CrouchOrDive(*Yacht);
        else if (Key == EKeys::F)
            Explorer.ToggleTorch();
        else if (Explorer.Mode()==ESkipperMode::Shore && (Key==EKeys::K || Key==EKeys::G) &&
            Yacht->Meridian() && Yacht->Meridian()->HasTraversalKit())
        {
            const FString Result=Explorer.UseTraversalKit(*Yacht,Key==EKeys::G);
            if (!Result.IsEmpty()) Notice(Sailing::Localization::String(Result));
        }
        else
            return bHandled;
        return true;
    }
    if ((Key==EKeys::E || Key==EKeys::Gamepad_FaceButton_Left) && Yacht->Meridian())
    {
        FString Result;
        if (Yacht->Meridian()->HelmAction(*Yacht,*GetGameInstance()->GetSubsystem<USailingWallet>(),Result))
        {
            if (!Result.IsEmpty()) Notice(Sailing::Localization::String(Result));
            return true;
        }
    }
    if (Key == EKeys::V || Key == EKeys::R || Key == EKeys::P) EndSignalView(*Yacht);
    if (Key == EKeys::J || Key == EKeys::B || Key == EKeys::F || Key == EKeys::G)
    {
        if (!Yacht->IsCinematic()) Signal(*Yacht, Key);
        return true;
    }
    if (Key == EKeys::O || Key == EKeys::Zero)
    {
        VoyageSound->Tune(bLeftShift || bRightShift ? -1 : 1);
        Notice(VoyageSound->StationLabel());
        return true;
    }
    if (Key == EKeys::V)
        Yacht->CycleView();
    else if (Key == EKeys::P)
        Yacht->SetCinematic(!Yacht->IsCinematic());
    else if (Key == EKeys::R)
        Yacht->RecenterView();
    else if (Key == EKeys::C)
        Yacht->SetRudder(0);
    else if (Key == EKeys::SpaceBar)
    {
        Yacht->SetEngineRunning(!Yacht->ReadHelm().bEngineOn);
        if (Drag == EDrag::Throttle) Drag = EDrag::None;
    }
    else if (Key == EKeys::W || Key == EKeys::Up || Key == EKeys::S || Key == EKeys::Down)
    {
        // A directional start must not briefly engage the last, opposite gear.
        // Space still restarts with the saved lever position.
        const auto& Helm=Yacht->ReadHelm();
        if (!Helm.bEngineOn || (Helm.Mooring.Active() && !Helm.Mooring.bReleasing))
        {
            const bool bAhead = Key==EKeys::W || Key==EKeys::Up;
            const double Direction = bAhead ? 1. : -1.;
            if (Helm.Throttle*Direction<=.08) Yacht->SetThrottle(Direction*.12);
            Yacht->SetEngineRunning(true);
        }
    }
    else if (Key == EKeys::Y && (bLeftShift || bRightShift))
        Yacht->ResumeAutoTrim();
    else if (Weather && Key == EKeys::L)
        Weather->RequestLightning();
    else if (Weather && Key == EKeys::One)
        Weather->SelectCondition(0);
    else if (Weather && Key == EKeys::Two)
        Weather->SelectCondition(1);
    else if (Weather && Key == EKeys::Three)
        Weather->SelectCondition(2);
    else if (Weather && Key == EKeys::Four)
        Weather->SelectCondition(3);
    else
        return bHandled;
    return true;
}

void ASailingPlayerController::PostProcessInput(float DeltaTime, bool bGamePaused)
{
    Super::PostProcessInput(DeltaTime, bGamePaused);
    ASailingYachtPawn* Yacht = GetPawn<ASailingYachtPawn>();
    if (!Yacht) return;
    if (Drag == EDrag::Chart && Panel == ESailingPanel::Chart)
    {
        FVector2D Mouse;
        if (GetMousePosition(Mouse.X, Mouse.Y)) MovePointer(Mouse, *Yacht, Cast<ASailingTrialHUD>(GetHUD()));
    }
    if (bGamePaused) return;
    AdvanceVoyageClock(DeltaTime);
    if (MenuWidget) return;
    AdvanceTools(*Yacht, DeltaTime);
    if (Panel==ESailingPanel::Phone) AdvancePhone(DeltaTime,*Yacht);
    USailingExplorer& Explorer = Yacht->Explorer();
    auto& Practice=Handset.Practice;
    if (Practice.Active!=Sailing::Missions::ETrial::None &&
        Practice.Advance(DeltaTime,FVector2D(Yacht->GetActorLocation())*.01,!Explorer.Away(),
                         Explorer.Mode()==ESkipperMode::Swim,Explorer.DepthM()))
        Notice(Practice.Finish(*Yacht,*GetGameInstance()->GetSubsystem<USailingWallet>()));
    const auto& Entry = Explorer.LastWaterEntry();
    if (LastWaterEntry != Entry.Sequence)
    {
        LastWaterEntry = Entry.Sequence;
        const float Force = FMath::Clamp(Entry.ImpactCmS/650.f,.08f,1.f);
        Yacht->DisturbSurface(Entry.ContactCm,.34f*Force);
        if (Weather) Weather->SkipperSplash(*Yacht,Entry.ContactCm,Entry.VelocityCmS,Force,true);
    }
    const auto& Step = Explorer.LastFootfall();
    if (LastSplashingStep != Step.Sequence)
    {
        LastSplashingStep = Step.Sequence;
        if (Step.WaterDepthM > .05f && Step.Surface == USailingExplorer::EFootSurface::Water)
        {
            const float Force = FMath::SmoothStep(.05f,.68f,Step.WaterDepthM)*Step.Strength;
            Yacht->DisturbSurface(Step.ContactCm,.012f+.034f*Force);
            if (Weather) Weather->SkipperSplash(*Yacht,Step.ContactCm,Step.VelocityCmS,Force,false);
        }
    }
    Chart.Track(*Yacht);
    if (SignalShot.IsValid() && SignalShot->Age() > 5.5f) EndSignalView(*Yacht);
    if (Panel == ESailingPanel::Chart)
    {
        if (Chart.bFollowing) Chart.Recenter(*Yacht);
    }
    if (Panel != ESailingPanel::None || Belt.bOpen || (!Explorer.Away() && HasShortcutModifier()))
    {
        if (auto* City=Yacht->Meridian()) { City->CarInput=FVector2D::ZeroVector; City->VerticalInput=0; }
        Yacht->DriveHelm(DeltaTime, 0, 0, 0);
        return;
    }
    const int32 Steering = int32(IsInputKeyDown(EKeys::D) || IsInputKeyDown(EKeys::Right)) -
                           int32(IsInputKeyDown(EKeys::A) || IsInputKeyDown(EKeys::Left));
    const int32 Throttle = int32(IsInputKeyDown(EKeys::W) || IsInputKeyDown(EKeys::Up)) -
                           int32(IsInputKeyDown(EKeys::S) || IsInputKeyDown(EKeys::Down));
    if (auto* City=Yacht->Meridian(); City && (City->Driving() || City->Surveying()))
    {
        City->CarInput=FVector2D(Throttle,Steering);
        City->VerticalInput=int32(IsInputKeyDown(EKeys::SpaceBar))-int32(IsInputKeyDown(EKeys::C) || IsInputKeyDown(EKeys::LeftControl) || IsInputKeyDown(EKeys::RightControl));
        return;
    }
    if (Explorer.Away())
    {
        Explorer.SetMovement(
            FVector2D(Throttle, Steering), bLeftShift || bRightShift,
            IsInputKeyDown(EKeys::SpaceBar),
            IsInputKeyDown(EKeys::C) || IsInputKeyDown(EKeys::LeftControl) || IsInputKeyDown(EKeys::RightControl));
        return;
    }
    const int32 Ease = int32(IsInputKeyDown(EKeys::Z)) - int32(IsInputKeyDown(EKeys::X));
    Yacht->DriveHelm(DeltaTime, Steering, Throttle, Ease);
    FVector2D Position;
    if (Drag != EDrag::None && GetMousePosition(Position.X, Position.Y))
    {
        MovePointer(Position, *Yacht, Cast<ASailingTrialHUD>(GetHUD()));
    }
}

bool ASailingPlayerController::PanelButton(FName Name, ASailingYachtPawn& Yacht, const ASailingTrialHUD& HUD)
{
    if (Name == TEXT("Close")) ClosePanel();
    else if (Panel==ESailingPanel::Meridian && Name.GetNumber()>0 && Name.GetPlainNameString()==TEXT("MeridianAction"))
        MeridianAction(Yacht,Name.GetNumber()-1);
    else if (Name == TEXT("GearPage")) ToggleInventory();
    else if (Name == TEXT("FastTravel")) TravelToPin(Yacht);
    else if (Name == TEXT("ChartPage")) OpenPanel(ESailingPanel::Chart);
    else if (Name == TEXT("Follow")) Chart.Recenter(Yacht);
    else if (Name == TEXT("FitChart")) Chart.Fit(ChartPlot(&HUD).GetSize(), Yacht);
    else if (Name == TEXT("ClearWaypoint")) Chart.ClearWaypoint();
    else if (Name == TEXT("ZoomIn")) Chart.Zoom(1, FVector2D::ZeroVector);
    else if (Name == TEXT("ZoomOut")) Chart.Zoom(-1, FVector2D::ZeroVector);
    else if (Panel == ESailingPanel::Gear)
    {
        if (Name == TEXT("HoldPage") || Name == TEXT("CataloguePage")) bCatalogue = Name == TEXT("CataloguePage");
        else if (Name == TEXT("UseGear")) ActivateInventory(Yacht);
        else if (Name == TEXT("CraftGear")) CraftInventory(Yacht);
        else if (Name == TEXT("SellOne")) SellSelection(false);
        else if (Name == TEXT("SellStack")) SellSelection(true);
        else if (Name == TEXT("RecoverMarker")) RecoverMarker(Yacht);
        else if (Name == TEXT("SellCrabs") && !bCatalogue && Sailing::Cargo::IsCrab(SelectedGear()))
            GetGameInstance()->GetSubsystem<USailingWallet>()->SellCrabs();
        else if (Name.GetNumber() > 0 && Name.GetPlainNameString() == TEXT("GearEntry"))
            SelectInventorySlot(Name.GetNumber() - 1);
        else return false;
    }
    else return false;
    return true;
}

void ASailingPlayerController::PressPointer(FVector2D Position, ASailingYachtPawn& Yacht, ASailingTrialHUD* HUD)
{
    Drag = EDrag::None;
    // A click on the descending handset must not pick up a find behind it.
    if ((Panel==ESailingPanel::None && Yacht.PhoneLift()>0.f) ||
        Panel==ESailingPanel::Phone) return;
    PressPosition = LastPosition = Position;
    const FHUDHitBox* Box =
        HUD && HUD->bShowHUD && !Yacht.IsCinematic() ? HUD->GetHitBoxAtCoordinates(Position) : nullptr;
    const FName Name = Box ? Box->GetName() : NAME_None;
    if (Box && (Name != TEXT("Throttle") || Yacht.ReadHelm().bEngineOn || Yacht.ReadHelm().Mooring.Active()))
    {
        LastTapTime = -1;
        if (Panel != ESailingPanel::None && PanelButton(Name, Yacht, *HUD)) return;
        if (Name == TEXT("World"))
            ToggleWorld();
        else if (Name == TEXT("Help"))
            OpenPanel(ESailingPanel::Controls);
        else if (Name == TEXT("Chart"))
            OpenPanel(ESailingPanel::Chart);
        else if (Panel == ESailingPanel::None)
        {
            if (Name == TEXT("Engine"))
                Yacht.SetEngineRunning(!Yacht.ReadHelm().bEngineOn);
            else if (Name == TEXT("View"))
            {
                EndSignalView(Yacht);
                Yacht.CycleView();
            }
            else if (Name == TEXT("Overboard"))
                ToggleSkipper(Yacht);
            else if (Name == TEXT("Sound"))
            {
                VoyageSound->Toggle();
                Notice(VoyageSound->Enabled() ? TEXT("Sound on") : TEXT("Sound off"));
            }
            else if (Name == TEXT("Radio"))
            {
                VoyageSound->Tune(1);
                Notice(VoyageSound->StationLabel());
            }
            else if (Name == TEXT("Horn"))
                Signal(Yacht, EKeys::J);
            else if (Name == TEXT("Bell"))
                Signal(Yacht, EKeys::B);
            else if (Name == TEXT("Red"))
                Signal(Yacht, EKeys::F);
            else if (Name == TEXT("Green"))
                Signal(Yacht, EKeys::G);
            else if (Name == TEXT("Throttle"))
            {
                Drag = EDrag::Throttle;
                Yacht.SetThrottle(HUD->ThrottleAt(Position.Y));
            }
        }
        return;
    }
    if (Panel == ESailingPanel::Chart)
    {
        if (ChartPlot(HUD).IsInside(Position / (HUD ? HUD->InputScale() : 1.)))
        {
            Drag = EDrag::Chart;
            bTapCandidate = true;
        }
        return;
    }
    if (Panel != ESailingPanel::None) return;
    EndSignalView(Yacht);
    Drag = EDrag::View;
    PressTime = FPlatformTime::Seconds();
    bTapCandidate = true;
}

void ASailingPlayerController::MovePointer(FVector2D Position, ASailingYachtPawn& Yacht, const ASailingTrialHUD* HUD)
{
    const float Scale = HUD ? HUD->InputScale() : 1.f;
    if (Drag == EDrag::Chart)
    {
        if (bTapCandidate && FVector2D::DistSquared(Position, PressPosition) <= FMath::Square(6. * Scale)) return;
        bTapCandidate = false;
        Chart.Pan((Position - LastPosition) / Scale);
    }
    else if (Drag == EDrag::View)
    {
        const float DragThreshold = (Yacht.IsCinematic() ? 10.f : 8.f) * Scale;
        if (FVector2D::DistSquared(Position, PressPosition) > FMath::Square(DragThreshold))
        {
            bTapCandidate = false;
            LastTapTime = -1;
        }
    }
    else if (Drag == EDrag::Throttle)
    {
        if (HUD && (Yacht.ReadHelm().bEngineOn || Yacht.ReadHelm().Mooring.Active()))
            Yacht.SetThrottle(HUD->ThrottleAt(Position.Y));
        else Drag = EDrag::None;
    }
    LastPosition = Position;
}

void ASailingPlayerController::ReleasePointer(FVector2D Position, ASailingYachtPawn& Yacht, const ASailingTrialHUD* HUD)
{
    MovePointer(Position, Yacht, HUD);
    if (Drag == EDrag::Chart && bTapCandidate)
    {
        const FBox2D Plot = ChartPlot(HUD);
        const FVector2D Cursor = Position / (HUD ? HUD->InputScale() : 1.);
        if (Plot.IsInside(Cursor)) Chart.SetWaypoint(Chart.WorldAt(Cursor, Plot), Yacht);
    }
    else if (Drag == EDrag::View)
    {
        const double Now = FPlatformTime::Seconds();
        if (Yacht.IsCinematic())
        {
            if (bTapCandidate && Now - PressTime < .45) Yacht.SetCinematic(false);
            LastTapTime = -1;
        }
        else if (bTapCandidate && Now - PressTime <= .30)
        {
            const double TapRadius = 24.0 * (HUD ? HUD->InputScale() : 1.f);
            const bool bDoubleTap =
                Now - LastTapTime <= .35 && FVector2D::DistSquared(Position, LastTapPosition) <= TapRadius * TapRadius;
            if (bDoubleTap) Yacht.RecenterView();
            LastTapTime = bDoubleTap ? -1 : Now;
            LastTapPosition = Position;
        }
        else
            LastTapTime = -1;
    }
    Drag = EDrag::None;
}
