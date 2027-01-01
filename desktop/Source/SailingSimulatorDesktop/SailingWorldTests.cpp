#if WITH_DEV_AUTOMATION_TESTS
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/PostProcessVolume.h"
#include "EngineUtils.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/HUDHitBox.h"
#include "HAL/IConsoleManager.h"
#include "InputKeyEventArgs.h"
#include "Misc/AutomationTest.h"
#include "Misc/ConfigCacheIni.h"
#include "SailingPlayerController.h"
#include "SailingTrial.h"
#include "SailingViewportClient.h"
#include "SailingVoyageSound.h"
#include "SailingWeather.h"
#include "SceneUtils.h"
#include "Slate/SceneViewport.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingDisplayTest,"Sailing.Controls.DisplayModes",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)
bool FSailingDisplayTest::RunTest(const FString&)
{
    const TArray<FIntPoint> Reported{{5120,2880},{1920,1200},{3840,2160},{960,600},{3440,1440},
        {1280,720},{1920,1200},{4096,2160},{1366,768}};
    const TArray<FIntPoint> Wide{{1280,720},{1920,1200},{3440,1440},{3840,2160}};
    const TArray<FIntPoint> Laptop{{1280,720},{1920,1200}};
    TestTrue(TEXT("The display offers one reported size per resolution tier"),
        Sailing::SelectableResolutions(Reported,{5120,2880}) == Wide);
    TestTrue(TEXT("Scaled modes beyond a smaller panel are omitted"),
        Sailing::SelectableResolutions(Reported,{1920,1200}) == Laptop);
    TestTrue(TEXT("A sub-HD display offers no invented mode"),
        Sailing::SelectableResolutions(Reported,{1024,600}).IsEmpty());
    TestEqual(TEXT("720p renders at half scale on a 1440p display"),
        Sailing::RenderResolutionFraction({1280,720},{2560,1440}),.5f);
    TestEqual(TEXT("A different aspect ratio fits within both render dimensions"),
        Sailing::RenderResolutionFraction({1920,1080},{2560,1600}),.675f);
    TestEqual(TEXT("Native uses full resolution"),
        Sailing::RenderResolutionFraction({3840,2160},{3840,2160}),1.f);
    TestEqual(TEXT("An old selection above the current display is capped at native"),
        Sailing::RenderResolutionFraction({3840,2160},{1920,1080}),1.f);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingShadingBudgetTest,"Sailing.Controls.UltraShadingBudget",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)
bool FSailingShadingBudgetTest::RunTest(const FString&)
{
    const FIntPoint UHD(3840,2160);
    TestTrue(TEXT("4K enables the shading choice"), Sailing::FShadingBudget::AppliesTo(UHD));
    TestFalse(TEXT("1080p keeps the selected pixel density"), Sailing::FShadingBudget::AppliesTo({1920,1080}));
    Sailing::FShadingBudget Budget;
    Budget.Reset(UHD);
    const float Initial = Budget.Update(0);
    TestEqual(TEXT("A 4K view starts with a 1440p shading grid"), Initial, 2.f/3.f, .001f);
    const float StartingAllocation = Budget.AllocationFraction();
    for (int32 I=0; I<5; ++I) TestEqual(TEXT("Wait for outstanding GPU measurements"), Budget.Update(55), Initial);
    TestTrue(TEXT("An expensive window reduces the grid"), Budget.Update(55) < Initial);
    for (int32 I=0; I<60; ++I) Budget.Update(32);
    TestEqual(TEXT("Moderate load retains full 4K reconstruction"),Budget.TemporalFraction(),1.f);
    TestEqual(TEXT("Full 4K reconstruction keeps at least a 1080p input"),Budget.Update(0),.5f);
    TestEqual(TEXT("Shading fluctuations reuse the current allocation"), Budget.AllocationFraction(), StartingAllocation);
    for (int32 I=0; I<72; ++I) Budget.Update(90);
    const float Floor = Budget.Update(0);
    TestEqual(TEXT("Severe load still reconstructs at least 1440p"),Budget.TemporalFraction(),2.f/3.f,.001f);
    TestEqual(TEXT("The primary grid stays within 2x of reconstruction"),Floor,.5f*Budget.TemporalFraction(),.001f);
    TestEqual(TEXT("1440p reconstruction reserves room for 1440x810 shading at UHD"), Budget.AllocationFraction(), .375f);
    for (int32 I=0; I<24; ++I) TestEqual(TEXT("Short headroom does not cause oscillation"), Budget.Update(8), Floor);
    for (int32 I=0; I<2400; ++I)
    {
        const float Primary = Budget.Update(8);
        if (Primary > Budget.AllocationFraction()) AddError(TEXT("Recovery exceeded its scene texture allocation"));
    }
    TestEqual(TEXT("Full 4K reconstruction returns with sustained headroom"),Budget.TemporalFraction(),1.f);
    TestEqual(TEXT("A fast GPU can return to one sample per output pixel"), Budget.Update(0), 1.f);
    Budget.Reset({2560,1440});
    TestEqual(TEXT("1440p starts from a 1080p grid after a display change"), Budget.Update(0), .75f);
    Budget.Reset(UHD,Sailing::EShadingMode::Target60);
    const float FastInitial=Budget.Update(0);
    TestEqual(TEXT("The 60 Hz controller starts with full display reconstruction"),Budget.TemporalFraction(),1.f);
    for (int32 I=0; I<48; ++I) Budget.Update(19.f);
    TestTrue(TEXT("The 60 Hz controller responds before a 30 Hz frame is late"),Budget.Update(0)<FastInitial);
    for (int32 I=0; I<72; ++I) Budget.Update(26.f);
    TestEqual(TEXT("Sustained load bounds post-processing independently"),Budget.TemporalFraction(),.5f);
    TestEqual(TEXT("Target 60 retains at least a 720p input at 4K"),Budget.Update(0),1.f/3.f,.001f);
    TestEqual(TEXT("Target 60 also releases unused scene texture space"),Budget.AllocationFraction(),.375f);
    for (int32 I=0; I<3600; ++I) Budget.Update(7.f);
    TestEqual(TEXT("Cheaper scenes recover full display reconstruction"),Budget.TemporalFraction(),1.f);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingWorldTest,"Sailing.Controls.WorldPanel",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::NonNullRHI | EAutomationTestFlags::EngineFilter)
bool FSailingWorldTest::RunTest(const FString&)
{
    auto* Client=GEngine->GameViewport.Get();
    auto* Player=Client ? Cast<ASailingPlayerController>(Client->GetWorld()->GetFirstPlayerController()) : nullptr;
    if (!TestNotNull(TEXT("Local player"),Player)) return false;
    const auto Tap=[&](FKey Key) {
        Player->InputKey(FInputKeyEventArgs::CreateSimulated(Key,IE_Pressed,1));
        Player->InputKey(FInputKeyEventArgs::CreateSimulated(Key,IE_Released,0));
    };
    auto* HUD=Cast<ASailingTrialHUD>(Player->GetHUD());
    auto* View=Client->GetGameViewport();
    if (!TestNotNull(TEXT("Live HUD"),HUD) || !TestNotNull(TEXT("Live viewport"),View)) return false;
    const FVector2D Screen=FVector2D(View->GetSizeXY());
    const double Scale=HUD->InputScale();
    const double ActionY=34*Scale;
    TArray<FName> Buttons;
    double WorldX=-1.0;
    for (double X=350*Scale; X<Screen.X; X+=4*Scale)
    {
        const auto* Box=HUD->GetHitBoxAtCoordinates({X,ActionY},true);
        if (!Box) continue;
        Buttons.AddUnique(Box->GetName());
        if (Box->GetName()==TEXT("World")) WorldX=X;
    }
    const TArray<FName> Expected{TEXT("World"),TEXT("View"),TEXT("Chart"),TEXT("Help"),TEXT("Sound"),TEXT("Radio"),TEXT("Overboard")};
    if (!TestTrue(TEXT("All seven HUD actions share one row and have hit targets"),Buttons==Expected)) return false;
    TestTrue(TEXT("The active yacht does not show a mouse pointer"),!Player->ShouldShowMouseCursor() && WorldX>=0.);
    Tap(EKeys::Y);
    if (!TestTrue(TEXT("Y at the helm opens World and shows the pointer"),
        Player->GetPanel()==ESailingPanel::World && Player->ShouldShowMouseCursor())) return false;
    Player->SetWorldChoice(EWorldSetting::Lighting,4);
    TestTrue(TEXT("Twilight can be selected on the normal world panel"),
        Player->WorldChoiceSelected(EWorldSetting::Lighting,4));
    Player->SetWorldChoice(EWorldSetting::Lighting,2);
    Player->SetWorldChoice(EWorldSetting::Weather,5);
    TestTrue(TEXT("Storm can be selected independently at night"),Player->WorldChoiceSelected(EWorldSetting::Weather,5) &&
        Player->WorldChoiceSelected(EWorldSetting::Lighting,2));
    Player->SetWorldChoice(EWorldSetting::Weather,ASailingWeather::CalmChoice);
    TestTrue(TEXT("Calm keeps the selected lighting and releases automatic weather"),
        Player->WorldChoiceSelected(EWorldSetting::Weather,ASailingWeather::CalmChoice) &&
        !Player->WorldChoiceSelected(EWorldSetting::Weather,ASailingWeather::AutoChoice) &&
        Player->WorldChoiceSelected(EWorldSetting::Lighting,2));
    Player->SetWorldChoice(EWorldSetting::Weather,7);
    TestTrue(TEXT("Automatic weather is selectable"),Player->WorldChoiceSelected(EWorldSetting::Weather,7));
    const bool Heard=Player->Sound().EngineAudible(),Master=Player->Sound().Enabled();
    Player->SetWorldChoice(EWorldSetting::Audio,1);
    TestTrue(TEXT("Engine audio is independent of the master"),Heard!=Player->Sound().EngineAudible() && Master==Player->Sound().Enabled());
    Player->SetWorldChoice(EWorldSetting::Audio,1);
    int32 Original=0;
    const bool Saved=GConfig->GetInt(TEXT("Sailing.World"),TEXT("Graphics"),Original,GGameUserSettingsIni);
    Player->SetWorldChoice(EWorldSetting::Graphics,0);
    auto& CVars = IConsoleManager::Get();
    TestEqual(TEXT("Auto budgets one thirtieth of a second for the sea"),
        CVars.FindConsoleVariable(TEXT("r.DynamicRes.FrameTimeBudget"))->GetFloat(),33.33f);
    TestEqual(TEXT("Auto reports the applied high quality tier"),Player->AppliedQualityIndex(),3);
    const int32 OriginalCap=Player->WorldChoiceSelected(EWorldSetting::FrameLimit,0) ? 0 :
        Player->WorldChoiceSelected(EWorldSetting::FrameLimit,1) ? 1 : 2;
    for (int32 Option : {0,1,2})
    {
        Player->SetWorldChoice(EWorldSetting::FrameLimit,Option);
        const int32 FPS=Option==0 ? 30 : Option==1 ? 60 : 0;
        int32 Stored=-1;
        GConfig->GetInt(TEXT("Sailing.World"),TEXT("FrameLimit"),Stored,GGameUserSettingsIni);
        TestTrue(TEXT("The cap is active, selected, and saved"),
            Player->WorldChoiceSelected(EWorldSetting::FrameLimit,Option) &&
            CVars.FindConsoleVariable(TEXT("t.MaxFPS"))->GetInt()==FPS && Stored==FPS);
    }
    Player->SetWorldChoice(EWorldSetting::FrameLimit,OriginalCap);
    TestEqual(TEXT("Auto reflects the yacht and land in the sea"),
        CVars.FindConsoleVariable(TEXT("r.Water.SingleLayer.Reflection"))->GetInt(),3);
    TestEqual(TEXT("Auto uses the measured sky budget above the water"),
        CVars.FindConsoleVariable(TEXT("r.VolumetricCloud.ViewRaySampleMaxCount"))->GetFloat(),52.f);
    Player->SetWorldChoice(EWorldSetting::Graphics,1);
    TestEqual(TEXT("Low graphics changes the renderer budget"),IConsoleManager::Get().FindConsoleVariable(
        TEXT("r.DynamicRes.MaxScreenPercentage"))->GetFloat(),72.f);
    TestEqual(TEXT("Low restores the faster water budget"),
        CVars.FindConsoleVariable(TEXT("r.DynamicRes.FrameTimeBudget"))->GetFloat(),16.67f);
    const auto ReadCVar = [&CVars](const TCHAR* Name) { return CVars.FindConsoleVariable(Name)->GetInt(); };
    TestEqual(TEXT("Low uses inexpensive sky reflections"),ReadCVar(TEXT("r.Water.SingleLayer.Reflection")),2);
    TestEqual(TEXT("Low disables volumetric fog"),ReadCVar(TEXT("r.VolumetricFog")),0);
    TestEqual(TEXT("Scaled Low frames use a non-ringing reconstruction filter"),ReadCVar(TEXT("r.Upscale.Quality")),1);
    TestEqual(TEXT("Low skips Lumen GI"),ReadCVar(TEXT("r.Lumen.DiffuseIndirect.Allow")),0);
    TestEqual(TEXT("Low skips Nanite displacement"),ReadCVar(TEXT("r.Nanite.Tessellation")),0);
    Player->SetWorldChoice(EWorldSetting::Graphics,3);
    TestEqual(TEXT("High enables volumetric fog"),ReadCVar(TEXT("r.VolumetricFog")),1);
    TestEqual(TEXT("High retains light shaft support"),ReadCVar(TEXT("r.LightShaftQuality")),1);
    TestEqual(TEXT("High resolves the first reflected pane"),ReadCVar(TEXT("r.Lumen.TranslucencyReflections.FrontLayer.Allow")),1);
    TestEqual(TEXT("High uses Lumen GI"),ReadCVar(TEXT("r.Lumen.DiffuseIndirect.Allow")),1);
    TestEqual(TEXT("High reconstructs fine vegetation with TSR"),ReadCVar(TEXT("r.AntiAliasingMethod")),int32(AAM_TSR));
    TestEqual(TEXT("High enables Nanite displacement"),ReadCVar(TEXT("r.Nanite.Tessellation")),1);
    TestEqual(TEXT("High uses screen-space water reflections"),ReadCVar(TEXT("r.Water.SingleLayer.Reflection")),3);
    TestEqual(TEXT("High uses higher quality screen-space rays"),ReadCVar(TEXT("r.SSR.Quality")),3);
    TestEqual(TEXT("High stabilizes screen-space water reflections"),ReadCVar(TEXT("r.SSR.Temporal")),1);
    Player->SetWorldChoice(EWorldSetting::Graphics,4);
    int32 SavedMode=0;
    const bool bHadMode=GConfig->GetInt(TEXT("Sailing.World"),TEXT("ShadingMode"),SavedMode,GGameUserSettingsIni);
    const int32 OriginalShading=Player->WorldChoiceSelected(EWorldSetting::Shading,2) ? 2 :
        Player->WorldChoiceSelected(EWorldSetting::Shading,1) ? 1 : 0;
    if (Player->CanChooseShading()) Player->SetWorldChoice(EWorldSetting::Shading,1);
    TestEqual(TEXT("Ultra increases VSM sampling and resolution"),ReadCVar(TEXT("sg.ShadowQuality")),3);
    TestEqual(TEXT("Ultra takes six samples per sun shadow ray"),ReadCVar(TEXT("r.Shadow.Virtual.SMRT.SamplesPerRayDirectional")),6);
    TestEqual(TEXT("Switching to Ultra keeps spatial reconstruction free of overshoot"),ReadCVar(TEXT("r.Upscale.Quality")),1);
    TestEqual(TEXT("Ultra uses Lumen reflections for water"),ReadCVar(TEXT("r.Water.SingleLayer.Reflection")),1);
    TestEqual(TEXT("Ultra resolves lit translucency shadows"),ReadCVar(TEXT("r.Shadow.Virtual.TranslucentQuality")),1);
    TestEqual(TEXT("Ultra samples reflections across the full water grid"),ReadCVar(TEXT("r.Water.SingleLayer.Reflection.DownsampleFactor")),1);
    TestEqual(TEXT("Ultra retains depth detail in the shadowed fog"),ReadCVar(TEXT("r.VolumetricFog.GridSizeZ")),128);
    TestEqual(TEXT("Ultra reconstructs rough water reflections"),ReadCVar(TEXT("r.Water.SingleLayer.Reflection.ScreenSpaceReconstruction")),1);
    TestEqual(TEXT("Native resolves contact occlusion at shading resolution"),
        ReadCVar(TEXT("r.Lumen.ScreenProbeGather.ShortRangeAO.DownsampleFactor")),1);
    TestEqual(TEXT("Ultra retains fine silhouettes in TSR history"),ReadCVar(TEXT("r.TSR.History.UpdateQuality")),3);
    TestEqual(TEXT("Ultra traces reflections at full shading resolution"),ReadCVar(TEXT("r.Lumen.Reflections.DownsampleFactor")),1);
#if PLATFORM_MAC
    TestEqual(TEXT("Sail silhouettes use temporal supersampling on Metal"),
        ReadCVar(TEXT("r.AntiAliasingMethod")), int32(AAM_TSR));
    if (Player->CanChooseShading())
    {
        const FIntPoint SelectedOutput = Player->WorldResolution();
        const int32 NativeFrameLimit = ReadCVar(TEXT("t.MaxFPS"));
        const int32 NativeSync = ReadCVar(TEXT("r.GTSyncType"));
        for (int32 Mode : {2,0,1})
        {
            Player->SetWorldChoice(EWorldSetting::Shading, Mode);
            TestTrue(TEXT("Every shading mode is selectable"), Player->WorldChoiceSelected(EWorldSetting::Shading, Mode));
            TestEqual(TEXT("Shading changes preserve the selected output"), Player->WorldResolution(), SelectedOutput);
            TestEqual(TEXT("Shading leaves the frame limit alone"),ReadCVar(TEXT("t.MaxFPS")),NativeFrameLimit);
            TestEqual(TEXT("Metal queue pacing follows the selected profile"),ReadCVar(TEXT("r.GTSyncType")),Mode==2 ? 1 : NativeSync);
            TestEqual(TEXT("Metal reserves virtual shadows for detailed modes"),ReadCVar(TEXT("r.Shadow.Virtual.Enable")),Mode==2 ? 0 : 1);
            TestEqual(TEXT("The shading budget follows the frame target"),
                ReadCVar(TEXT("r.DynamicRes.FrameTimeBudget")),Mode==2 ? 12 : 22);
            TestEqual(TEXT("Only native oversamples the TSR history"),
                ReadCVar(TEXT("r.TSR.History.ScreenPercentage")),Mode==1 ? 150 : 100);
            TestEqual(TEXT("Target 30 retains extra subpixel samples in motion"),
                ReadCVar(TEXT("r.TSR.Velocity.WeightClampingSampleCount")),Mode==0 ? 6 : 4);
            TestEqual(TEXT("No profile applies a sharpening pass"),ReadCVar(TEXT("r.Tonemapper.Sharpen")),0);
            TestEqual(TEXT("Film grain stays disabled across profile changes"),ReadCVar(TEXT("r.FilmGrain")),0);
            TestEqual(TEXT("Fine dither stays below one 8-bit level"),
                ReadCVar(TEXT("r.BackbufferQuantizationDitheringOverride")),10);
            TestEqual(TEXT("Reflection filtering follows the shading budget"),
                ReadCVar(TEXT("r.Lumen.Reflections.BilateralFilter.NumSamples")),Mode==1 ? 12 : Mode==0 ? 8 : 4);
            TestEqual(TEXT("Detailed water integrates neighbouring rays"),
                ReadCVar(TEXT("r.Lumen.Reflections.ScreenSpaceReconstruction.NumSamples")),Mode==2 ? 3 : 12);
            TestEqual(TEXT("Scaled textures stay within half a mip of the pixel footprint"),
                CVars.FindConsoleVariable(TEXT("r.ViewTextureMipBias.Min"))->GetFloat(),-.5f);
            TestEqual(TEXT("Only screen-space water uses the SSR history"),
                ReadCVar(TEXT("r.SSR.Temporal")),Mode==2 ? 1 : 0);
            if (Mode==2)
                TestEqual(TEXT("Fast mode filters temporally upsampled inputs"),ReadCVar(TEXT("r.TemporalAA.Quality")),2);
            else
            {
                TestEqual(TEXT("Stable highlights retain twenty samples"),ReadCVar(TEXT("r.TSR.History.SampleCount")),20);
                TestEqual(TEXT("Metal retains enough reflection history"),
                    ReadCVar(TEXT("r.Lumen.Reflections.Temporal.MaxFramesAccumulated")),12);
            }
            if (Mode!=1) TestEqual(TEXT("The performance profiles use distance fields"),
                ReadCVar(TEXT("r.Lumen.HardwareRayTracing")),0);
            TestEqual(TEXT("Glass reflections follow the active profile"),
                ReadCVar(TEXT("r.Lumen.TranslucencyReflections.FrontLayer.Allow")),Mode==2 ? 0 : 1);
            TestEqual(TEXT("Shore shadows preserve the opaque depth buffer"),ReadCVar(TEXT("r.Water.SingleLayer.DepthPrepass")),0);
            TestEqual(TEXT("The moving shore view refreshes directional shadow depth on Metal"),
                ReadCVar(TEXT("r.Shadow.Virtual.Cache.ForceInvalidateDirectional")),1);
            TestEqual(TEXT("Only Native bypasses the virtual shadow occlusion hierarchy"),
                ReadCVar(TEXT("r.Shadow.Virtual.UseHZB")),Mode==1 ? 0 : 1);
            if (Mode==1)
            {
                TestEqual(TEXT("Native keeps six directional shadow rays"),
                    ReadCVar(TEXT("r.Shadow.Virtual.SMRT.RayCountDirectional")),6);
                TestEqual(TEXT("Native keeps the full reflection filter"),
                    ReadCVar(TEXT("r.Lumen.Reflections.BilateralFilter.NumSamples")),12);
                TestEqual(TEXT("Native keeps the radiance probe budget"),
                    ReadCVar(TEXT("r.Lumen.ScreenProbeGather.RadianceCache.NumProbesToTraceBudget")),128);
            }
            TestEqual(TEXT("Temporal reconstruction follows the selected frame budget"),ReadCVar(TEXT("r.AntiAliasingMethod")),
                Mode==2 ? int32(AAM_TemporalAA) : int32(AAM_TSR));
            TestEqual(TEXT("Native and 30 Hz restore full reflection sampling"),ReadCVar(TEXT("r.Lumen.Reflections.DownsampleFactor")),Mode==2 ? 2 : 1);
            TestEqual(TEXT("Water reconstruction follows the selected reflection method"),
                ReadCVar(TEXT("r.Water.SingleLayer.Reflection.ScreenSpaceReconstruction")),Mode==2 ? 0 : 1);
        }
        Player->SetWorldChoice(EWorldSetting::Shading,OriginalShading);
        if (!bHadMode) GConfig->RemoveKey(TEXT("Sailing.World"),TEXT("ShadingMode"),GGameUserSettingsIni);
    }
#endif
    Player->SetWorldChoice(EWorldSetting::Graphics,1);
    TestEqual(TEXT("Switching down releases screen-space reflections"),ReadCVar(TEXT("r.SSR.Quality")),0);
    TestEqual(TEXT("Switching down releases Ultra's optics"),ReadCVar(TEXT("r.LensFlareQuality")),0);
    TestEqual(TEXT("Switching down releases hardware RT"),ReadCVar(TEXT("r.Lumen.HardwareRayTracing")),0);
    Player->SetWorldChoice(EWorldSetting::Graphics,Original);
    if (!Saved)
    {
        GConfig->RemoveKey(TEXT("Sailing.World"),TEXT("Graphics"),GGameUserSettingsIni);
        GConfig->Flush(false,GGameUserSettingsIni);
    }
    const auto Display = Player->WorldDisplayModes();
    TestTrue(TEXT("The game viewport identifies an active monitor and its output dimensions"),
        Display.MonitorIndex!=INDEX_NONE && Display.Desktop.GetMin()>0);
    if (!Display.Sizes.IsEmpty())
    {
        TestTrue(TEXT("At most four fixed resolutions leave room for Adaptive"), Display.Sizes.Num() <= 4);
        const FIntPoint OriginalSize=Player->WorldResolution();
        const FIntPoint OriginalOutput=View->GetSizeXY();
        const FIntPoint OriginalSystemResolution(GSystemResolution.ResX,GSystemResolution.ResY);
        const auto OriginalMode=View->GetWindowMode();
        if (!FSlateApplication::Get().IsRenderingOffScreen())
            TestTrue(TEXT("The standalone game starts fullscreen"),OriginalMode==EWindowMode::WindowedFullscreen);
        FString OriginalSetting;
        const bool bHadSetting = GConfig->GetString(TEXT("Sailing.World"),TEXT("RenderResolution"),OriginalSetting,GGameUserSettingsIni);
        FString Listed;
        for (FIntPoint Size : Display.Sizes) Listed += FString::Printf(TEXT(" %dx%d"),Size.X,Size.Y);
        AddInfo(FString::Printf(TEXT("Display %s, desktop %dx%d, selectable:%s"),
            *Display.MonitorID,Display.Desktop.X,Display.Desktop.Y,*Listed));
        AddInfo(FString::Printf(TEXT("Fullscreen output %dx%d, mode %d"),
            OriginalOutput.X, OriginalOutput.Y, int32(OriginalMode)));
        TestTrue(TEXT("Legacy window sizes below 720p stay out of the menu"), !Display.Sizes.Contains(FIntPoint(960,600)));
        const FIntPoint* Other=Display.Sizes.FindByPredicate([&](FIntPoint Size) {
            return Size!=OriginalSize && Size!=Display.Desktop && Sailing::RenderResolutionFraction(Size,OriginalOutput) < 1.f;
        });
        if (Other)
        {
            Player->SetWorldResolution(*Other);
            TestEqual(TEXT("The selected render size appears in the settings"),Player->WorldResolution(),*Other);
            TestEqual(TEXT("The backbuffer still fills the display"),View->GetSizeXY(),OriginalOutput);
            TestEqual(TEXT("The display mode is unchanged"),View->GetWindowMode(),OriginalMode);
            TestEqual(TEXT("No physical display mode change is requested"),
                FIntPoint(GSystemResolution.ResX,GSystemResolution.ResY),OriginalSystemResolution);
            TestEqual(TEXT("A fixed output bypasses the engine's adaptive resolution"),ReadCVar(TEXT("r.DynamicRes.OperationMode")),0);
            FString SavedResolution;
            GConfig->GetString(TEXT("Sailing.World"),TEXT("RenderResolution"),SavedResolution,GGameUserSettingsIni);
            TestEqual(TEXT("The render size is saved for the next launch"),SavedResolution,Other->ToString());
            Player->SetWorldResolution({960,600});
            TestEqual(TEXT("An unsupported selection keeps the previous render size"),Player->WorldResolution(),*Other);
            Player->SetWorldResolution(FIntPoint::ZeroValue);
            // Ultra Native keeps its full input grid even at the automatic
            // display size. Exercise the governor in a profile that uses it,
            // then verify that restoring Native clears the override again.
            auto* ViewportClient=CastChecked<USailingViewportClient>(Client);
            const bool bOwnsShading=Original==4 && ViewportClient->GetShadingMode()!=Sailing::EShadingMode::Target30;
            if (bOwnsShading)
            {
                TestEqual(TEXT("Automatic output preserves the selected Ultra shading mode"),
                    ReadCVar(TEXT("r.DynamicRes.OperationMode")),0);
                Player->SetWorldChoice(EWorldSetting::Graphics,0);
            }
            TestEqual(TEXT("Adaptive re-enables the resolution governor"),ReadCVar(TEXT("r.DynamicRes.OperationMode")),2);
            if (bOwnsShading)
            {
                Player->SetWorldChoice(EWorldSetting::Graphics,Original);
                TestEqual(TEXT("Restoring Ultra restores its shading policy"),
                    ReadCVar(TEXT("r.DynamicRes.OperationMode")),0);
            }
            // A saved size can belong to a disconnected display or an offscreen run.
            ViewportClient->SetRenderResolution(OriginalSize);
            if (bHadSetting) GConfig->SetString(TEXT("Sailing.World"),TEXT("RenderResolution"),*OriginalSetting,GGameUserSettingsIni);
            else GConfig->RemoveKey(TEXT("Sailing.World"),TEXT("RenderResolution"),GGameUserSettingsIni);
            GConfig->Flush(false,GGameUserSettingsIni);
        }
    }
    Player->SetWorldChoice(EWorldSetting::Lighting,0);
    Player->SetWorldChoice(EWorldSetting::Weather,0);
    Tap(EKeys::Escape);
    TestTrue(TEXT("Escape closes the panel and returns the helm"),Player->GetPanel()==ESailingPanel::None);
    Tap(EKeys::Comma);
    TestTrue(TEXT("Comma reopens World"),Player->GetPanel()==ESailingPanel::World);
    Tap(EKeys::Comma);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingWeatherColorTest,"Sailing.Controls.WeatherColor",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::NonNullRHI | EAutomationTestFlags::EngineFilter)
bool FSailingWeatherColorTest::RunTest(const FString&)
{
    UWorld* World = GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
    if (!TestNotNull(TEXT("Playable world"),World)) return false;
    TActorIterator<ASailingWeather> Weather(World);
    TActorIterator<APostProcessVolume> Volume(World);
    if (!Weather || !Volume) { AddError(TEXT("Coral Pass needs weather and a post-process volume")); return false; }
    const int32 OriginalLight = Weather->LightingChoice(), OriginalWeather = Weather->WeatherChoice();
    const auto& S = Volume->Settings;
    const auto Chroma = [&S] { return S.ColorSaturation.X*S.ColorSaturation.W*S.ColorSaturationMidtones.X*S.ColorSaturationMidtones.W; };
    Weather->SelectCondition(0);
    Weather->Tick(16.f);
    const float SunEV = S.AutoExposureBias;
    const double SunChroma = Chroma();
    TestEqual(TEXT("Clear daylight keeps neutral midtone saturation"),SunChroma,1.,.001);
    TestTrue(TEXT("Coral Pass meters HDR with a trimmed histogram"), S.bOverride_AutoExposureMethod &&
        S.AutoExposureMethod==AEM_Histogram && S.AutoExposureMinBrightness<0 && S.AutoExposureMaxBrightness>=15.f &&
        S.AutoExposureLowPercent<S.AutoExposureHighPercent && S.AutoExposureHighPercent<100.f &&
        S.bOverride_HistogramLogMin && S.bOverride_HistogramLogMax &&
        S.HistogramLogMin<S.AutoExposureMinBrightness && S.HistogramLogMax>=S.AutoExposureMaxBrightness);
    TestTrue(TEXT("The lens retains fine detail and limits highlight bloom"), S.SceneFringeIntensity==0.f &&
        S.MotionBlurAmount==0.f && S.BloomThreshold>1.f && S.BloomIntensity<.2f && S.VignetteIntensity<.1f);
    TestTrue(TEXT("The world camera disables grain and sharpening"),
        S.bOverride_FilmGrainIntensity && S.FilmGrainIntensity==0.f && S.bOverride_Sharpen && S.Sharpen==0.f);
    int32 DenoisePasses=0;
    for (const FWeightedBlendable& Entry : S.WeightedBlendables.Array)
    {
        if (Entry.Object && Entry.Object->GetFName()==TEXT("M_CoastalDenoise") && Entry.Weight>0.f)
            ++DenoisePasses;
    }
    TestEqual(TEXT("The resolved scene gets exactly one denoising pass unless bypassed"),DenoisePasses,
        FParse::Param(FCommandLine::Get(),TEXT("SailingNoDenoise")) ? 0 : 1);
    Weather->SelectWeather(4);
    Weather->Tick(.1f);
    const float ChangingEV = S.AutoExposureBias;
    Weather->Tick(16.f);
    TestTrue(TEXT("A downpour darkens progressively"),SunEV>ChangingEV && ChangingEV>S.AutoExposureBias);
    TestTrue(TEXT("A downpour gently reduces midtone chroma"),Chroma()>=.95 && Chroma()<SunChroma);
    TestTrue(TEXT("Rain does not oversaturate green foliage"),Chroma()<1.10 && S.ColorSaturationShadows.W<=1.);
    TestTrue(TEXT("White specular reflections inherit the illuminant"),S.ColorGainHighlights.X==S.ColorGainHighlights.Y &&
        S.ColorGainHighlights.Y==S.ColorGainHighlights.Z);
    TestTrue(TEXT("Shelter bounds local contrast changes without sharpening"),
        S.LocalExposureHighlightContrastScale>=.915f && S.LocalExposureHighlightContrastScale<=1.f &&
        S.LocalExposureShadowContrastScale>=.87f && S.LocalExposureShadowContrastScale<=1.f && S.Sharpen==0.f);
    const float RainEV = S.AutoExposureBias;
    Weather->SelectLighting(2);
    Weather->Tick(16.f);
    TestTrue(TEXT("A rainy night stays darker and retains neutral midtones"),S.AutoExposureBias<RainEV &&
        Chroma()>=.95 && Chroma()<=1.);
    Weather->SelectLighting(0);
    Weather->SelectWeather(0);
    Weather->Tick(16.f);
    TestEqual(TEXT("Clearing weather restores daylight exposure"),S.AutoExposureBias,SunEV,.002f);
    TestEqual(TEXT("Clearing weather restores daylight colour"),Chroma(),SunChroma,.002);
    Weather->SelectLighting(OriginalLight);
    Weather->SelectWeather(OriginalWeather);
    return true;
}
#endif
