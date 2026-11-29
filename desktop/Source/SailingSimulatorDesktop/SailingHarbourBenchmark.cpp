#include "SailingViewportClient.h"

#include "Components/PrimitiveComponent.h"
#include "ContentStreaming.h"
#include "DynamicRHI.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "InputKeyEventArgs.h"
#include "Misc/FileHelper.h"
#include "PipelineStateCache.h"
#include "RenderTimer.h"
#include "SailingExplorer.h"
#include "SailingMegaIsland.h"
#include "SailingPlayerController.h"
#include "SailingTrial.h"
#include "SailingVoyageSound.h"
#include "SailingWeather.h"
#include "UnrealClient.h"

using namespace Sailing::Meridian;

void USailingViewportClient::UpdateHarbourRoute(FIntPoint Size, double Now)
{
    auto* Player=GetWorld() ? Cast<ASailingPlayerController>(GetWorld()->GetFirstPlayerController()) : nullptr;
    auto* Yacht=Player ? Player->GetPawn<ASailingYachtPawn>() : nullptr;
    auto* City=Yacht ? Yacht->Meridian() : nullptr;
    if (!City) return;

    const auto Key=[&](FKey Which,bool bPressed)
    {
        Player->InputKey(FInputKeyEventArgs::CreateSimulated(Which,bPressed ? IE_Pressed : IE_Released,bPressed ? 1.f : 0.f));
    };
    const auto Tap=[&](FKey Which)
    {
        Player->FlushPressedKeys();
        Key(Which,true);
        Key(Which,false);
    };
    const FVector2D Start(-258.,-605.);
    // Coast channel, inside the breakwaters, turn along the marina and stop seaward of M07.
    const FVector2D Stops[]={{-258.,-483.},{-237.,-388.},{-211.,-337.},{-182.,-313.}};
    constexpr double BerthX=BerthU[6];
    const FVector2D Landing(BerthX+5.5,QuayV-FloatSetbackM-2.65);
    const FVector2D Walk[]={{BerthX+7.35,QuayV-FloatSetbackM},{BerthX+7.35,QuayV+1.8},
        {BerthX+7.35,-282.},{BerthX+19.5,-282.}};
    if (!bHarbourRoutePrepared)
    {
        bHarbourRoutePrepared=true;
        const FVector Pose=At(Start,Yacht->SurfaceHeightM(OriginM+Start)+.08);
        Yacht->SetActorLocationAndRotation(Pose,FRotator(0,90,0),false,nullptr,ETeleportType::TeleportPhysics);
        auto* Body=CastChecked<UPrimitiveComponent>(Yacht->GetRootComponent());
        Body->SetPhysicsLinearVelocity(FVector::ZeroVector);
        Body->SetPhysicsAngularVelocityInRadians(FVector::ZeroVector);
        Yacht->SetThrottle(0.);
        Yacht->SetEngineRunning(false);
        Yacht->RecenterView();
        Player->Sound().SetEnabled(true);
        const TActorIterator<ASailingWeather> Weather(GetWorld());
        if (Weather) HarbourWeather=*Weather;
        return;
    }
    if (StartupOverlay) return;

    auto& Explorer=Yacht->Explorer();
    const FVector Location=Yacht->WorldFocus();
    const FVector2D Here=LocalXY(Location);
    const double Speed=Yacht->GetVelocity().Size2D()*.01;
    constexpr const TCHAR* Legs[]={TEXT("approach"),TEXT("harbour"),TEXT("landing"),TEXT("leap"),
        TEXT("swim"),TEXT("ladder"),TEXT("pier"),TEXT("street")};
    const auto After=[&](EHarbourLeg Next) { HarbourLeg=Next; HarbourLegStart=Now; };
    if (HarbourStart<0.)
    {
        HarbourStart=HarbourPreviousFrame=HarbourLegStart=HarbourNextImage=Now;
        Yacht->SetEngineRunning(true);
        return;
    }

    if (Now>=HarbourNextSample)
    {
        HarbourNextSample=Now+.2;
        HarbourPendingDistricts=City->PendingDistricts(LocalXY(Yacht->CoastalViewLocation()));
        auto& Streaming=IStreamingManager::Get();
        HarbourWantedMips=Streaming.IsRenderAssetStreamingEnabled(EStreamableRenderAssetType::Texture)
            ? Streaming.GetRenderAssetStreamingManager().GetNumWantingResources() : 0;
    }
    int32 Image=INDEX_NONE;
    if (bHarbourRouteCapture && Now>=HarbourNextImage)
    {
        HarbourNextImage=Now+1./16.;
        Image=HarbourImages++;
        const FString Name=FString::Printf(TEXT("%05d.jpg"),Image);
        FScreenshotRequest::RequestScreenshot(FPaths::Combine(HarbourRoutePath,Name),false,false);
    }
    const float Output=Sailing::RenderResolutionFraction(RequestedResolution,Size);
    const float Temporal=ShadingMode==Sailing::EShadingMode::Target60 ? ShadingBudget.TemporalFraction() : 1.f;
    HarbourFrames.Add({float(Now-HarbourStart),float((Now-HarbourPreviousFrame)*1000.),
        float(FPlatformTime::ToMilliseconds(GGameThreadTime)),float(FPlatformTime::ToMilliseconds(GRenderThreadTime)),
        float(FPlatformTime::ToMilliseconds(GRHIThreadTime)),float(FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles())),
        float(Here.X),float(Here.Y),float(Speed),Explorer.DepthM(),100.f*Output*Temporal*FixedShadingFraction,
        100.f*Output*Temporal,HarbourWantedMips,HarbourPendingDistricts,Image,PipelineStateCache::NumActivePrecacheRequests(),HarbourLeg});
    HarbourPreviousFrame=Now;

    const auto Look=[&](FVector2D Destination,float DesiredPitch)
    {
        const FVector2D Direction=Destination-Here;
        const float Turn=FMath::FindDeltaAngleDegrees(Explorer.Yaw,float(FMath::RadiansToDegrees(FMath::Atan2(Direction.Y,Direction.X))));
        const float Dt=GetWorld()->GetDeltaSeconds();
        Explorer.Look(FMath::Clamp(Turn,-165.f*Dt,165.f*Dt)/.13f,
            FMath::Clamp(DesiredPitch-Explorer.Pitch,-68.f*Dt,68.f*Dt)/.13f);
        return FMath::Abs(Turn);
    };
    const TCHAR* Failure=nullptr;
    switch (HarbourLeg)
    {
    case EHarbourLeg::Approach:
    case EHarbourLeg::Harbour:
    case EHarbourLeg::Landing:
    {
        const FVector2D Goal=Stops[HarbourWaypoint];
        const FVector2D Offset=Goal-Here;
        const double Distance=Offset.Size();
        const bool bLast=HarbourWaypoint==UE_ARRAY_COUNT(Stops)-1;
        const FRotator Pose=Yacht->GetActorRotation();
        const double Angle=FMath::FindDeltaAngleDegrees(Pose.Yaw,FMath::RadiansToDegrees(FMath::Atan2(Offset.Y,Offset.X)));
        const double YawSpeed=FMath::RadiansToDegrees(CastChecked<UPrimitiveComponent>(Yacht->GetRootComponent())->GetPhysicsAngularVelocityInRadians().Z);
        const double Ahead=FVector2D::DotProduct(FVector2D(Yacht->GetActorForwardVector()).GetSafeNormal(),FVector2D(Yacht->GetVelocity()))*.01;
        if (bLast && Distance<6.5 && Speed<2.5)
        {
            Tap(EKeys::T);
            if (Explorer.Mode()!=ESkipperMode::Leap) Failure=TEXT("T did not leave the unmoored helm");
            After(EHarbourLeg::Leap);
        }
        else if (!bLast && (Distance<11. ||
            FVector2D::DotProduct(Offset,Goal-(HarbourWaypoint ? Stops[HarbourWaypoint-1] : Start))<=0.))
        {
            ++HarbourWaypoint;
            After(HarbourWaypoint==UE_ARRAY_COUNT(Stops)-1 ? EHarbourLeg::Landing : EHarbourLeg::Harbour);
        }
        else
        {
            const double TargetSpeed=bLast ? FMath::Clamp((Distance-2.)*.16,1.25,4.6) : HarbourWaypoint==0 ? 8.2 : 6.3;
            const double RequestedSpeed=TargetSpeed*FMath::Lerp(.34,1.,FMath::Clamp(1.-FMath::Abs(Angle)/85.,0.,1.));
            Yacht->SetRudder(FMath::Clamp(Angle*.039-YawSpeed*.028,-1.,1.));
            Yacht->SetThrottle(FMath::Clamp(.025+TargetSpeed*TargetSpeed*.005+(RequestedSpeed-Ahead)*.36,-.72,.86));
        }
        break;
    }
    case EHarbourLeg::Leap:
        if (Explorer.Mode()==ESkipperMode::Swim)
        {
            Key(EKeys::W,true);
            After(EHarbourLeg::Swim);
        }
        else if (Explorer.Mode()!=ESkipperMode::Leap) Failure=TEXT("The yacht exit did not reach the water");
        break;
    case EHarbourLeg::Swim:
        Look(Landing,0.f);
        if (FVector2D::DistSquared(Here,Landing)<FMath::Square(1.9) &&
            City->ExplorerPrompt(*Yacht).StartsWith(TEXT("E   Climb the pier ladder")))
        {
            Tap(EKeys::E);
            if (Explorer.Mode()==ESkipperMode::PierLadder)
            {
                Key(EKeys::W,false);
                HarbourWaypoint=0;
                After(EHarbourLeg::Ladder);
            }
            else Key(EKeys::W,true);
        }
        break;
    case EHarbourLeg::Ladder:
        if (Explorer.Mode()==ESkipperMode::Shore) After(EHarbourLeg::Pier);
        else if (Explorer.Mode()!=ESkipperMode::PierLadder) Failure=TEXT("The ladder did not reach its dry landing");
        break;
    case EHarbourLeg::Pier:
    case EHarbourLeg::Street:
        if (Explorer.Mode()!=ESkipperMode::Shore) Failure=TEXT("The player left the pier or ramp unexpectedly");
        else if (HarbourWaypoint<UE_ARRAY_COUNT(Walk))
        {
            const FVector2D Target=Walk[HarbourWaypoint];
            if (FVector2D::DistSquared(Here,Target)<FMath::Square(HarbourWaypoint>=2 ? .80 : .52))
            {
                Key(EKeys::W,false);
                if (++HarbourWaypoint==3) After(EHarbourLeg::Street);
            }
            else
            {
                const float Turn=Look(Target,-5.f);
                const bool bForward=Turn<22.f;
                if (Player->IsInputKeyDown(EKeys::W)!=bForward) Key(EKeys::W,bForward);
            }
        }
        break;
    }

    const bool bFinished=HarbourLeg==EHarbourLeg::Street && HarbourWaypoint==UE_ARRAY_COUNT(Walk) && Now-HarbourLegStart>=5.;
    const bool bOnFoot=HarbourLeg>=EHarbourLeg::Swim;
    if (!Failure && (Now-HarbourStart>180. || (bOnFoot && Now-HarbourLegStart>27.)))
        Failure=TEXT("Timed out while navigating");
    if (!Failure && !bFinished) return;
    Key(EKeys::W,false);
    FString Trace=TEXT("elapsed_s,phase,wall_ms,game_ms,render_ms,rhi_ms,gpu_ms,x_m,y_m,yacht_mps,depth_m,shading_pct,reconstructed_pct,wanted_mips,pending_districts,psos,image\n");
    Trace.Reserve(512+HarbourFrames.Num()*110);
    for (const FHarbourFrame& F : HarbourFrames)
        Trace.Appendf(TEXT("%.6f,%s,%.4f,%.3f,%.3f,%.3f,%.3f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%d,%d,%u,%d\n"),
            F.Seconds,Legs[static_cast<int32>(F.Leg)],F.WallMs,F.GameMs,F.RenderMs,F.RHIMs,F.GPUMs,
            F.X,F.Y,F.Speed,F.Depth,F.Primary,F.Reconstructed,F.WantedMips,F.PendingDistricts,F.PSOs,F.Image);
    const auto Setting=[](const TCHAR* Name)
    {
        const auto* Var=IConsoleManager::Get().FindConsoleVariable(Name);
        return Var ? Var->GetInt() : -1;
    };
    const auto* Weather=HarbourWeather.Get();
    const FString Features=FString::Printf(
        TEXT("Result=%s\nLastPhase=%s\nWidth=%d\nHeight=%d\nPreset=%d\nShadingMode=%d\nRHI=%s\nWeather=%s\nRain=%.2f\nFullscreen=%d\n")
        TEXT("FrameLimit=%d\nVSync=%d\nParallelTranslate=%d\nResourcePrecache=%d\nRayTracing=%d\nLumenHardwareRayTracing=%d\nReferenceResidency=%d\nPinnedLODs=%d\nRayPoolMiB=%d\nWarningPercent=%d\nCapture=%d\n"),
        Failure ? Failure : TEXT("complete"),Legs[static_cast<int32>(HarbourLeg)],Size.X,Size.Y,
        Player->QualityIndex(),static_cast<int32>(ShadingMode),GDynamicRHI ? GDynamicRHI->GetName() : TEXT("None"),
        Weather ? Weather->ClimateName() : TEXT("Unknown"),Weather ? Weather->Rainfall() : -1.f,Viewport && Viewport->IsFullscreen(),
        Setting(TEXT("t.MaxFPS")),Setting(TEXT("r.VSync")),Setting(TEXT("r.RHICmd.ParallelTranslate.Enable")),Setting(TEXT("r.PSOPrecache.Resources")),
        IsRayTracingEnabled(),Setting(TEXT("r.Lumen.HardwareRayTracing")),
        Setting(TEXT("r.RayTracing.UseReferenceBasedResidency")),Setting(TEXT("r.RayTracing.NumAlwaysResidentLODs")),
        Setting(TEXT("r.RayTracing.ResidentGeometryMemoryPoolSizeInMB")),
        Setting(TEXT("r.RayTracing.Debug.GeometryMemoryPool.AlwaysResidentWarningPercentage")),bHarbourRouteCapture);
    const bool bSaved=FFileHelper::SaveStringToFile(Trace,*FPaths::Combine(HarbourRoutePath,TEXT("frames.csv"))) &&
        FFileHelper::SaveStringToFile(Features,*FPaths::Combine(HarbourRoutePath,TEXT("run.txt")));
    HarbourRoutePath.Reset();
    FPlatformMisc::RequestExitWithStatus(false,bSaved && !Failure ? 0 : 1,TEXT("SailingHarbourRoute"));
}
