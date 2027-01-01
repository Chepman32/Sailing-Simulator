#include "SailingViewportClient.h"

#include "Components/ExponentialHeightFogComponent.h"
#include "Components/PrimitiveComponent.h"
#include "DynamicRHI.h"
#include "DynamicResolutionState.h"
#include "Engine/GameEngine.h"
#include "EngineUtils.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/LocalFogVolume.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/IConsoleManager.h"
#include "InputKeyEventArgs.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "PipelineStateCache.h"
#include "RenderTimer.h"
#include "SailingExplorer.h"
#include "SailingJetSki.h"
#include "SailingPlayerController.h"
#include "SailingTrial.h"
#include "SceneView.h"
#include "UnrealClient.h"

// Only allocated for -SailingFirstPerson -SailingBenchmark=... .
// Run all three legs in the same world to avoid including startup in the
// timings. The captures used to inspect water are deliberately independent.
struct USailingViewportClient::FFirstPersonRun
{
    enum ELeg { Helm, Beach, Ski, Done } Leg=Helm;
    double Entered=0., Previous=0., Distance=0.;
    FVector LastLocation=FVector::ZeroVector;
    int64 PreviousUTC=0;
    int32 Warmup=0, Count=0, Settling=0;
    bool bEast=true, bCompareFog=false, bProfilePasses=false, bSingleLeg=false;
    FString CSV=TEXT("leg,frame,wall_ms,game_ms,render_ms,rhi_ms,gpu_ms,x_m,y_m,travel_m,sea_s,sea_scale,width,height,shading_percent,reconstruction_percent,psos,emission,engine_frame,utc_interval_ms\n");
};

void USailingViewportClient::MeasureFirstPerson(FSceneViewFamily& Family,double Now)
{
    // Reset the route after the initial async load. Otherwise the yacht can
    // travel well past the starting island while the audio bank streams.
    if (IsStartupLoading() || (!FirstPersonRun && IsAsyncLoading())) return;
    const int64 UTC=FDateTime::UtcNow().GetTicks();
    const auto Fail=[](const TCHAR* Reason)
    {
        UE_LOG(LogTemp,Error,TEXT("First person benchmark: %s"),Reason);
        FPlatformMisc::RequestExitWithStatus(false,1,TEXT("SailingFirstPerson"));
    };
    auto* PC=Cast<ASailingPlayerController>(GetWorld()->GetFirstPlayerController());
    auto* Yacht=PC ? PC->GetPawn<ASailingYachtPawn>() : nullptr;
    if (!Yacht || PC->GetViewTarget()!=Yacht) return Fail(TEXT("Player camera is unavailable"));
    const FIntPoint Size=Family.RenderTarget->GetSizeXY();
    const float Secondary=Family.SecondaryViewFraction;
    if (Size!=RequestedResolution || !bUltra || ShadingMode!=Sailing::EShadingMode::Native ||
        !FMath::IsNearlyEqual(Secondary,1.f) || !FMath::IsNearlyEqual(FixedShadingFraction,1.f))
        return Fail(TEXT("Expected Ultra Native with matching output and shading dimensions"));
    using FRun=FFirstPersonRun;
    constexpr const TCHAR* Legs[]={TEXT("helm"),TEXT("beach"),TEXT("ski")};
    static auto* const FogEmission=IConsoleManager::Get().FindConsoleVariable(TEXT("r.VolumetricFog.Emissive"));
    static auto* const Hardware=IConsoleManager::Get().FindConsoleVariable(TEXT("r.Lumen.HardwareRayTracing"));
    if (!FogEmission || !Hardware || !Family.EngineShowFlags.LumenGlobalIllumination ||
        !Family.EngineShowFlags.LumenReflections || (Hardware->GetInt() && !IsRayTracingEnabled()))
        return Fail(TEXT("Expected the complete Native lighting pipeline"));
    if (!FirstPersonRun)
    {
        if (!FParse::Param(FCommandLine::Get(),TEXT("SailingMeridianVolatile")) ||
            FApp::UseFixedTimeStep() || GEngine->bUseFixedFrameRate || !WaterView.IsEmpty() || !WaterFrames.IsEmpty())
            return Fail(TEXT("Use real time, a volatile save and no video capture"));
        const auto CVar=[](const TCHAR* Name)
        {
            const auto* Var=IConsoleManager::Get().FindConsoleVariable(Name);
            return Var ? Var->GetInt() : -1;
        };
        if (CVar(TEXT("r.DynamicRes.OperationMode"))!=0 || CVar(TEXT("t.MaxFPS"))!=0)
            return Fail(TEXT("Disable the frame limit and dynamic resolution"));
        // The two shipping scenes have scattering fog only. A light, a flash
        // or a volumetric cloud does not write material emission into VBufferB.
        int32 FogCount=0;
        for (TActorIterator<AExponentialHeightFog> It(GetWorld()); It; ++It)
        {
            const auto* Fog=It->GetComponent();
            if (!Fog || !Fog->VolumetricFogEmissive.IsAlmostBlack())
                return Fail(TEXT("Scene has emissive height fog"));
            ++FogCount;
        }
        if (FogCount!=1 || TActorIterator<ALocalFogVolume>(GetWorld()))
            return Fail(TEXT("Unexpected fog volumes in this scene"));
        FString Features=FString::Printf(
            TEXT("RHI=%s\nAA=%d\nRayTracing=%d\nLumenHardwareRayTracing=%d\nVirtualShadowMaps=%d\nReflectionDownsample=%d\nWaterDownsample=%d\nShadingMode=%d\nFrameLimit=0\nDynamicResolution=0\nVSync=%d\nPresentation=%s\n"),
            GDynamicRHI->GetName(),CVar(TEXT("r.AntiAliasingMethod")),int32(IsRayTracingEnabled()),
            CVar(TEXT("r.Lumen.HardwareRayTracing")),CVar(TEXT("r.Shadow.Virtual.Enable")),
            CVar(TEXT("r.Lumen.Reflections.DownsampleFactor")),CVar(TEXT("r.Water.SingleLayer.Reflection.DownsampleFactor")),
            int32(ShadingMode),CVar(TEXT("r.VSync")),FSlateApplication::Get().IsRenderingOffScreen() ? TEXT("Offscreen") : TEXT("Window"));
        FirstPersonRun=MakeShared<FRun>();
        FString Only;
        if (FParse::Value(FCommandLine::Get(),TEXT("SailingBenchmarkLeg="),Only))
        {
            int32 Index=0;
            while (Index<FRun::Done && Only!=Legs[Index]) ++Index;
            if (Index==FRun::Done) return Fail(TEXT("Expected helm, beach or ski"));
            FirstPersonRun->Leg=FRun::ELeg(Index);
            FirstPersonRun->bSingleLeg=true;
            Features.Appendf(TEXT("SingleLeg=%s\n"),Legs[Index]);
        }
        Features.Appendf(TEXT("AudioDisabled=%d\n"),int32(FParse::Param(FCommandLine::Get(),TEXT("nosound"))));
        FirstPersonRun->bCompareFog=FParse::Param(FCommandLine::Get(),TEXT("SailingCompareFog"));
#if !UE_BUILD_SHIPPING
        FirstPersonRun->bProfilePasses=FParse::Param(FCommandLine::Get(),TEXT("SailingProfilePasses"));
#endif
        Features.Appendf(TEXT("ProfilePasses=%d\n"),int32(FirstPersonRun->bProfilePasses));
        // Post-process settings describe what the view requests. A diagnostic
        // console override can still prevent those passes from executing.
        Features.Appendf(TEXT("AllowLumenGI=%d\nAllowLumenReflections=%d\nWaterReflectionMode=%d\n"),
            CVar(TEXT("r.Lumen.DiffuseIndirect.Allow")),CVar(TEXT("r.Lumen.Reflections.Allow")),
            CVar(TEXT("r.Water.SingleLayer.Reflection")));
        Features.Appendf(TEXT("FogEmission=%d\nFogGridPixelSize=%d\nFogGridZ=%d\nFogAB=%d\nTSRHistoryPercent=%d\n"),
            FogEmission->GetInt(),CVar(TEXT("r.VolumetricFog.GridPixelSize")),CVar(TEXT("r.VolumetricFog.GridSizeZ")),
            int32(FirstPersonRun->bCompareFog),CVar(TEXT("r.TSR.History.ScreenPercentage")));
        // Record the resolved camera settings as well as the scalability
        // switches. The post-process volume controls hit lighting and bounces.
        if (Family.Views.IsEmpty()) return Fail(TEXT("No game view for lighting checks"));
        const auto& Lighting=Family.Views[0]->FinalPostProcessSettings;
        Features.Appendf(TEXT("LumenGI=%d\nLumenReflections=%d\nHitLighting=%d\nReflectionBounces=%d\n")
                         TEXT("ReflectionQuality=%.2f\nGatherQuality=%.2f\nFrontLayer=%d\n"),
            int32(Lighting.DynamicGlobalIlluminationMethod==EDynamicGlobalIlluminationMethod::Lumen),
            int32(Lighting.ReflectionMethod==EReflectionMethod::Lumen),
            int32(Lighting.LumenRayLightingMode==ELumenRayLightingModeOverride::HitLightingForReflections),
            int32(Lighting.LumenMaxReflectionBounces),Lighting.LumenReflectionQuality,
            Lighting.LumenFinalGatherQuality,int32(Lighting.LumenFrontLayerTranslucencyReflections));
        Features.Appendf(TEXT("ReflectionFilterSamples=%d\nReflectionResolveSamples=%d\nProbeSpacing=%d\n")
                         TEXT("ShadowRays=%d\nShadowSamples=%d\nShadowPages=%d\nShadowHZB=%d\n"),
            CVar(TEXT("r.Lumen.Reflections.BilateralFilter.NumSamples")),
            CVar(TEXT("r.Lumen.Reflections.ScreenSpaceReconstruction.NumSamples")),
            CVar(TEXT("r.Lumen.ScreenProbeGather.DownsampleFactor")),
            CVar(TEXT("r.Shadow.Virtual.SMRT.RayCountDirectional")),
            CVar(TEXT("r.Shadow.Virtual.SMRT.SamplesPerRayDirectional")),
            CVar(TEXT("r.Shadow.Virtual.MaxPhysicalPages")),CVar(TEXT("r.Shadow.Virtual.UseHZB")));
        if (!FFileHelper::SaveStringToFile(Features,*(BenchmarkPath+TEXT(".features.txt"))))
            return Fail(TEXT("Cannot save the active renderer settings"));
    }

    auto& Run=*FirstPersonRun;
    if (Run.Leg==FRun::Done) return;
    auto& Explorer=Yacht->Explorer();
    const auto Hold=[PC](FKey Key,bool Down)
    {
        if (PC->IsInputKeyDown(Key)!=Down)
            PC->InputKey(FInputKeyEventArgs::CreateSimulated(Key,Down ? IE_Pressed : IE_Released,Down ? 1.f : 0.f));
    };
    if (!Run.Warmup)
    {
        if (Run.Leg==FRun::Helm)
        {
            Yacht->SelectView(EYachtView::Helm);
            Yacht->SetActorLocationAndRotation(FVector(0,0,35),FRotator::ZeroRotator,false,nullptr,ETeleportType::TeleportPhysics);
            auto* Hull=CastChecked<UPrimitiveComponent>(Yacht->GetRootComponent());
            Hull->SetPhysicsLinearVelocity(FVector(450.,0.,0.));
            Hull->SetPhysicsAngularVelocityInRadians(FVector::ZeroVector);
            Yacht->SetEngineRunning(true);
            Yacht->SetThrottle(.65);
        }
        else if (Run.Leg==FRun::Beach)
        {
            Yacht->SetThrottle(0.);
            Yacht->SetEngineRunning(false);
            Yacht->ToggleExplorer();
            FVector Feet(32200.,8100.,0.);
            Feet.Z=Explorer.GroundAt(Feet,1200.);
            Explorer.Yaw=-90.f;
            Explorer.Pitch=-16.f;
            Explorer.Arrive(*Yacht,Feet,true);
        }
        else
        {
            if (Explorer.Mode()==ESkipperMode::Helm) Yacht->ToggleExplorer();
            for (ASailingJetSki* Craft : Yacht->JetSkis())
            {
                if (!Craft || Craft->BerthName()!=TEXT("Long Cay") || Craft->IsMotoryacht() ||
                    Craft->IsTender() || Craft->IsHarbourLaunch() || Craft->IsExpedition()) continue;
                Explorer.MountJetSki(*Craft);
                break;
            }
        }
        Run.Entered=Now;
        UE_LOG(LogTemp,Display,TEXT("First person warmup: %s, %dx%d"),Legs[Run.Leg],Size.X,Size.Y);
    }

    const auto Mode=Explorer.Mode();
    if ((Run.Leg==FRun::Helm && (Mode!=ESkipperMode::Helm || Yacht->CurrentView()!=EYachtView::Helm)) ||
        (Run.Leg==FRun::Beach && Mode!=ESkipperMode::Shore) ||
        (Run.Leg==FRun::Ski && !Explorer.MountedJetSki()))
        return Fail(TEXT("Route left its first-person mode"));

    const FVector Location=Yacht->WorldFocus();
    if (Run.Leg==FRun::Beach)
    {
        // Walk parallel to the water while looking at the breakers.
        if (Location.X>33100.) Run.bEast=false;
        if (Location.X<31700.) Run.bEast=true;
        Hold(EKeys::D,Run.bEast);
        Hold(EKeys::A,!Run.bEast);
    }
    if (Run.Leg==FRun::Ski && Run.Warmup>=36)
    {
        Hold(EKeys::W,true);
        // Two shallow changes of course, then continue out through the pass.
        Hold(EKeys::D,Run.Distance>14. && Run.Distance<21.);
        Hold(EKeys::A,Run.Distance>55. && Run.Distance<63.);
    }

    // Sample an already moving view and leave room for the GPU readback
    // before recording. Keep these diagnostic runs out of acceptance data.
    if (Run.bProfilePasses && Run.Warmup==44)
    {
        UE_LOG(LogTemp,Display,TEXT("Sailing GPU pass capture: %s"),Legs[Run.Leg]);
        GEngine->DeferredCommands.Add(TEXT("r.ProfileGPU.ShowUI 0"));
        GEngine->DeferredCommands.Add(TEXT("r.ProfileGPU.TableFormatting 0"));
        GEngine->DeferredCommands.Add(TEXT("r.ProfileGPU.ThresholdPercent 0.05"));
        GEngine->DeferredCommands.Add(TEXT("ProfileGPU"));
        if (Run.Leg==FRun::Beach)
        {
            GEngine->DeferredCommands.Add(TEXT("rhi.DumpResourceMemory 140"));
            GEngine->DeferredCommands.Add(TEXT("rhi.DumpMemory"));
        }
    }
    const int32 PSOs=PipelineStateCache::NumActivePrecacheRequests();
    if (++Run.Warmup<=60 || (!Run.Count && (Now-Run.Entered<3. || PSOs || IsAsyncLoading())))
    {
        Run.Previous=Now;
        Run.PreviousUTC=UTC;
        Run.LastLocation=Location;
        return;
    }
    Run.Distance+=FVector::Dist2D(Location,Run.LastLocation)*.01;
    Run.LastLocation=Location;
    const auto Sea=Yacht->SeaFrame();
    // Alternate matched blocks in one launch. Reverse their order halfway
    // through each leg so clock drift does not favour the cheaper variant.
    const int32 Target=MeasuredFrameCount*(Run.bCompareFog ? 2 : 1);
    if (Run.bCompareFog)
    {
        const int32 Block=Run.Count*8/Target;
        const int32 Enabled=(Block==1 || Block==2 || Block==4 || Block==7) ? 1 : 0;
        if (Enabled!=FogEmission->GetInt())
        {
            FogEmission->Set(Enabled,ECVF_SetByConsole);
            if (Enabled!=FogEmission->GetInt()) return Fail(TEXT("Cannot switch fog emission buffer"));
            Run.Settling=8;
        }
        if (Run.Settling>0)
        {
            --Run.Settling;
            Run.Previous=Now;
            Run.PreviousUTC=UTC;
            return;
        }
    }
    Run.CSV.Appendf(TEXT("%s,%d,%.4f,%.4f,%.4f,%.4f,%.4f,%.3f,%.3f,%.3f,%.5f,%.3f,%d,%d,%.2f,%.2f,%d,%d,%llu,%.4f\n"),
        Legs[Run.Leg],++Run.Count,1000.*(Now-Run.Previous),
        FPlatformTime::ToMilliseconds(GGameThreadTime),FPlatformTime::ToMilliseconds(GRenderThreadTime),
        FPlatformTime::ToMilliseconds(GRHIThreadTime),FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles()),
        Location.X*.01,Location.Y*.01,Run.Distance,Sea.TimeS,Sea.Scale,Size.X,Size.Y,
        100.*Secondary*FixedShadingFraction,100.*Secondary,PSOs,FogEmission->GetInt(),GFrameCounter,
        FTimespan(UTC-Run.PreviousUTC).GetTotalMilliseconds());
    Run.Previous=Now;
    Run.PreviousUTC=UTC;
    if (Run.Count<Target) return;
    UE_LOG(LogTemp,Display,TEXT("First person measured: %s %d frames, %.2f m"),Legs[Run.Leg],Run.Count,Run.Distance);
    if (Run.Distance<2.) return Fail(TEXT("Player did not move"));
    if (Run.bCompareFog) FogEmission->Set(0,ECVF_SetByConsole);
    if (!FFileHelper::SaveStringToFile(Run.CSV,*BenchmarkPath)) return Fail(TEXT("Unable to save frame trace"));
    Hold(EKeys::A,false);
    Hold(EKeys::D,false);
    Hold(EKeys::W,false);
    Run.Leg=Run.bSingleLeg ? FRun::Done : FRun::ELeg(int32(Run.Leg)+1);
    Run.Warmup=Run.Count=0;
    Run.Distance=0.;
    if (Run.Leg==FRun::Done)
    {
        FPlatformMisc::RequestExit(false,TEXT("SailingFirstPerson"));
    }
}
