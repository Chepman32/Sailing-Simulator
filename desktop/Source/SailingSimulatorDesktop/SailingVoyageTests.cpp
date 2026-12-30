#include "SailingPlayerController.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "AudioDevice.h"
#include "Components/AudioComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/BoxComponent.h"
#include "ISubmixBufferListener.h"
#include "Sound/SoundWave.h"
#include "Sound/SoundWaveProcedural.h"
#include "Engine/Engine.h"
#include "Engine/Texture2D.h"
#include "HAL/IConsoleManager.h"
#include "Engine/GameViewportClient.h"
#include "EngineUtils.h"
#include "ProceduralMeshComponent.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "Framework/Application/SlateApplication.h"
#include "InputKeyEventArgs.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "SailingExplorer.h"
#include "SailingIslandCoast.h"
#include "SailingEntryBubbles.h"
#include "SailingSignal.h"
#include "SailingTrial.h"
#include "SailingMarineTraffic.h"
#include "SailingVoyageSound.h"
#include "SailingWeather.h"
#include "Slate/SceneViewport.h"
#include "UnrealClient.h"

namespace
{
void SetKey(ASailingPlayerController& Player, FKey Key, bool Down)
{
    Player.InputKey(FInputKeyEventArgs::CreateSimulated(Key, Down ? IE_Pressed : IE_Released, Down ? 1.f : 0.f));
}
void TapKey(ASailingPlayerController& Player, FKey Key)
{
    SetKey(Player, Key, true);
    SetKey(Player, Key, false);
}

class FWatchSurfaceSwim : public IAutomationLatentCommand
{
public:
    FWatchSurfaceSwim(ASailingPlayerController& InPlayer, FAutomationTestBase& InTest)
        : Player(&InPlayer), Test(InTest) {}

    bool Update() override
    {
        auto* Yacht = Player.IsValid() ? Player->GetPawn<ASailingYachtPawn>() : nullptr;
        if (!Test.TestNotNull(TEXT("Playable yacht for the surface swim"), Yacht)) return true;
        const double Now = Yacht->GetWorld()->GetTimeSeconds();
        if (Start < 0.)
        {
            TapKey(*Player, EKeys::T);
            Start = Now;
        }
        const double Age = Now - Start;
        USailingExplorer& Explorer = Yacht->Explorer();
        if (Age < 5.5)
        {
            if (Explorer.Mode() == ESkipperMode::Swim)
            {
                FVector Eye;
                FRotator View;
                Player->GetPlayerViewPoint(Eye, View);
                const double Depth = Yacht->RenderedSurfaceHeightM(FVector2D(Eye)*.01) - Eye.Z*.01;
                PeakEntryDepth = FMath::Max(PeakEntryDepth, Depth);
            }
            return false;
        }
        if (Age < 13.)
        {
            if (Explorer.Mode() != ESkipperMode::Swim) return false;
            FVector Eye;
            FRotator View;
            Player->GetPlayerViewPoint(Eye, View);
            const double Clearance = Eye.Z - 100.*Yacht->SurfaceHeightM(FVector2D(Eye)*.01);
            MinClearanceCm = FMath::Min(MinClearanceCm, Clearance);
            if (Explorer.DepthM() > 0 || Explorer.PostProcessBlendWeight > 0) ++ImmersedFrames;
            ++Samples;
            return false;
        }

        if (Stage == 0)
        {
            Explorer.Look(0, (-62.f - Explorer.GetComponentRotation().Pitch) / .13f);
            Stage = 1;
            return false;
        }
        if (Age < 13.6) return false;
        if (Stage == 1)
        {
            Test.TestEqual(TEXT("Looking down while treading water keeps the head above water"), Explorer.DepthM(), 0.f);
            SetKey(*Player, EKeys::W, true);
            Stage = 2;
            return false;
        }
        if (Age < 15.) return false;
        if (Stage == 2)
        {
            SetKey(*Player, EKeys::W, false);
            FVector Eye;
            FRotator View;
            Player->GetPlayerViewPoint(Eye, View);
            const double CameraDepth = Yacht->RenderedSurfaceHeightM(FVector2D(Eye)*.01) - Eye.Z*.01;
            Test.AddInfo(FString::Printf(TEXT("Swimming forward looking down took the camera %.2f m below the waves"), CameraDepth));
            Test.TestTrue(TEXT("A forward stroke looking down dives from a settled floating camera"), CameraDepth > .6);
            SetKey(*Player, EKeys::SpaceBar, true);
            Stage = 3;
            return false;
        }
        if (Age < 18.) return false;
        if (Stage == 3)
        {
            SetKey(*Player, EKeys::SpaceBar, false);
            Test.TestEqual(TEXT("The swimmer resurfaced before the next dive"), Explorer.DepthM(), 0.f);
            TapKey(*Player, EKeys::SpaceBar);
            TapKey(*Player, EKeys::C);
            Stage = 4;
            return false;
        }
        if (Age < 19.7) return false;
        Test.AddInfo(FString::Printf(TEXT("The next C tap took the swimmer %.2f m below the waves"), Explorer.DepthM()));
        Test.TestTrue(TEXT("A dive tapped during a surface kick carries on underwater after re-entry"), Explorer.DepthM() > .6f);
        Test.AddInfo(FString::Printf(TEXT("Entry reached %.2f m; lowest surface camera clearance %.1f cm over %d frames"),
            PeakEntryDepth, MinClearanceCm, Samples));
        Test.TestTrue(TEXT("The live overboard camera plunges about two metres before surfacing"),
            PeakEntryDepth >= 1.8 && PeakEntryDepth <= 2.5);
        Test.TestTrue(TEXT("The floating view clears the waves with room for the near plane"), Samples > 30 && MinClearanceCm >= 15.);
        Test.TestEqual(TEXT("The underwater view stays off during the surface swim"), ImmersedFrames, 0);
        if (Explorer.Away()) TapKey(*Player, EKeys::T);
        return true;
    }

private:
    TWeakObjectPtr<ASailingPlayerController> Player;
    FAutomationTestBase& Test;
    double Start = -1., MinClearanceCm = TNumericLimits<double>::Max();
    double PeakEntryDepth = 0.;
    int32 Samples = 0, ImmersedFrames = 0, Stage = 0;
};

// Optional on-device capture of settled frames and the live station. The normal
// regression suite needs neither the network nor a writable screenshot directory.
class FInspectVoyage : public IAutomationLatentCommand
{
  public:
    FInspectVoyage(ASailingPlayerController& InPlayer, FAutomationTestBase& InTest, FString InFolder, bool bLive)
        : Player(&InPlayer), Test(InTest), Folder(MoveTemp(InFolder)), bCheckLive(bLive)
    {
    }
    bool Update() override
    {
        if (!Player.IsValid()) return true;
        const double Now = FPlatformTime::Seconds();
        if (Now < Next) return false;
        const auto Tap = [&](FKey Key) { TapKey(*Player.Get(), Key); };
        const auto Photo = [&](const TCHAR* Name) {
            if (!Folder.IsEmpty()) FScreenshotRequest::RequestScreenshot(FPaths::Combine(Folder, Name), false, false);
        };
        switch (Stage++)
        {
        case 0:
            Tap(EKeys::Q);
            Next = Now + .9;
            break;
        case 1:
            Photo(TEXT("coral-chart.png"));
            Next = Now + .5;
            break;
        case 2:
            Tap(EKeys::Q);
            Tap(EKeys::T);
            Next = Now + 4.6;
            break;
        case 3:
            SetKey(*Player.Get(), EKeys::C, true);
            Tap(EKeys::F);
            Next = Now + 2.4;
            break;
        case 4:
            SetKey(*Player.Get(), EKeys::C, false);
            Photo(TEXT("coral-dive.png"));
            Next = Now + .6;
            break;
        case 5:
            Tap(EKeys::T);
            Tap(EKeys::F);
            Next = Now + 2.1;
            break;
        case 6:
            Photo(TEXT("coral-signal.png"));
            Next = Now + .6;
            break;
        case 7:
            Tap(EKeys::R);
            if (!bCheckLive) return true;
            Tap(EKeys::O);
            Tap(EKeys::M);
            Test.TestEqual(TEXT("The live check tuned Groove Salad"), Player->Sound().Station(), 0);
            Started = Now;
            Next = Now + .3;
            break;
        default:
            if (!Player->Sound().StreamPlaying() && Now - Started < 48)
            {
                Next = Now + .3;
                return false;
            }
            Test.TestTrue(TEXT("A live SomaFM station plays through the native media player"),
                          Player->Sound().StreamPlaying());
            Tap(EKeys::M);
            return true;
        }
        return false;
    }

  private:
    TWeakObjectPtr<ASailingPlayerController> Player;
    FAutomationTestBase& Test;
    FString Folder;
    bool bCheckLive;
    int Stage = 0;
    double Next = 0, Started = 0;
};

class FVoyageMixMeter final : public ISubmixBufferListener
{
public:
    void OnNewSubmixBuffer(const USoundSubmix*, float* Data, int32 Count, int32, int32, double) override
    {
        float Peak = 0;
        for (int32 I = 0; I < Count; ++I) Peak = FMath::Max(Peak, FMath::Abs(Data[I]));
        LatestPeak.Store(Peak);
    }

    TAtomic<float> LatestPeak{0};
};

class FCheckRecordedAudio final : public IAutomationLatentCommand
{
public:
    FCheckRecordedAudio(ASailingPlayerController& InPlayer, FAutomationTestBase& InTest)
        : Player(&InPlayer), Test(InTest), Device(InPlayer.GetWorld()->GetAudioDevice()), bOriginalSound(InPlayer.Sound().Enabled()) {}

    ~FCheckRecordedAudio() override
    {
        for (const auto& Voice : Voices)
            if (auto* Component = Voice.Component.Get()) Component->OnAudioSingleEnvelopeValueNative.Remove(Voice.Handle);
        if (Device && Meter) Device->UnregisterSubmixBufferListener(Meter.ToSharedRef(), Device->GetMainSubmixObject());
        if (Player.IsValid() && Player->Sound().Enabled() != bOriginalSound) TapKey(*Player,EKeys::M);
    }

    bool Update() override
    {
        if (!Player.IsValid() || !Device) return true;
        auto* Yacht = Player->GetPawn<ASailingYachtPawn>();
        if (!Yacht) return true;
        const double Now = FPlatformTime::Seconds();
        if (!Meter)
        {
            Meter = MakeShared<FVoyageMixMeter, ESPMode::ThreadSafe>();
            Device->RegisterSubmixBufferListener(Meter.ToSharedRef(), Device->GetMainSubmixObject());
            // Prepare the lazily created components before their playback starts.
            TapKey(*Player, EKeys::M);
            if (Player->Sound().Enabled()) TapKey(*Player, EKeys::M);
            for (UAudioComponent* Component : TInlineComponentArray<UAudioComponent*>(Player.Get()))
            {
                if (Component->GetName().StartsWith(TEXT("TrafficMotor")) ||
                    Component->GetFName() == TEXT("UnderwaterAmbienceVoice") ||
                    Component->GetFName() == TEXT("UnderwaterWhaleVoice") ||
                    Component->GetFName() == TEXT("JetSkiEngineVoice") ||
                    Component->GetFName() == TEXT("PropellerVoice") ||
                    Component->GetFName() == TEXT("WhaleSurfaceVoice") ||
                    Component->GetFName().GetPlainNameString() == TEXT("SkipperFootstepVoice")) continue;
                const auto* Sound = Component->GetSound();
                if (!Sound) continue;
                if (Sound->GetFName() == TEXT("MarineDiesel"))
                {
                    EngineVoice = Component;
                    const auto* Recording = Cast<USoundWave>(Sound);
                    Test.TestTrue(TEXT("The engine recording loops"), Recording && Recording->bLooping);
                }
                auto Peak = MakeShared<float>(0);
                const FDelegateHandle Handle = Component->OnAudioSingleEnvelopeValueNative.AddLambda(
                    [Peak](const UAudioComponent*, const USoundWave*, float Value) { *Peak = FMath::Max(*Peak, Value); });
                Voices.Add({Component, Sound->GetName(), Handle, Peak});
            }
            Test.TestEqual(TEXT("The surface ambience and four recorded sources are connected"), Voices.Num(), 5);
            Test.TestTrue(TEXT("The yacht has an engine recording"), EngineVoice.IsValid());
            TapKey(*Player, EKeys::M);
            Yacht->SetEngineRunning(true);
            Yacht->SetThrottle(0);
            TapKey(*Player, EKeys::J);
            TapKey(*Player, EKeys::B);
            const FVector Offshore = Yacht->GetActorLocation() + Yacht->GetActorForwardVector().GetSafeNormal2D()*16000.;
            Player->Sound().WhaleImpact(Offshore, .8f);
            Deadline = Now + 5.;
            return false;
        }

        if (Stage == EStage::Idle)
        {
            const float Mixed = Meter->LatestPeak.Load();
            const bool bAllHeard = !Voices.ContainsByPredicate([](const FVoice& Voice) { return *Voice.Peak <= .002f; });
            if (Now < Deadline && (!bAllHeard || Mixed <= .002f)) return false;
            for (const auto& Voice : Voices)
                Test.TestTrue(Voice.Name + TEXT(" produces decoded audio"), *Voice.Peak > .002f);
            Test.TestTrue(TEXT("The mixed audio reaches the device output"), Mixed > .002f);
            if (const auto* Engine = EngineVoice.Get())
            {
                IdlePitch = Engine->PitchMultiplier;
                IdleVolume = Engine->VolumeMultiplier;
            }
            Yacht->SetThrottle(.8);
            Stage = EStage::UnderPower;
            Deadline = Now + .35;
            return false;
        }
        if (Now < Deadline) return false;
        if (Stage == EStage::UnderPower)
        {
            const auto* Engine = EngineVoice.Get();
            Test.TestTrue(TEXT("Opening the throttle raises the playing engine's pitch and volume"),
                Engine && Engine->IsPlaying() && Engine->PitchMultiplier > IdlePitch && Engine->VolumeMultiplier > IdleVolume);
            TapKey(*Player, EKeys::M);
            Yacht->SetEngineRunning(false);
            Yacht->SetThrottle(0);
            Stage = EStage::Muted;
            Deadline = Now + .6;
            return false;
        }
        Test.TestTrue(TEXT("The mixer goes quiet after muting"), Meter->LatestPeak.Load() < .002f);
        return true;
    }

private:
    enum class EStage { Idle, UnderPower, Muted };
    struct FVoice
    {
        TWeakObjectPtr<UAudioComponent> Component;
        FString Name;
        FDelegateHandle Handle;
        TSharedPtr<float> Peak;
    };
    TWeakObjectPtr<ASailingPlayerController> Player;
    FAutomationTestBase& Test;
    FAudioDeviceHandle Device;
    bool bOriginalSound;
    TSharedPtr<FVoyageMixMeter, ESPMode::ThreadSafe> Meter;
    TArray<FVoice> Voices;
    TWeakObjectPtr<UAudioComponent> EngineVoice;
    double Deadline = 0;
    float IdlePitch = 0, IdleVolume = 0;
    EStage Stage = EStage::Idle;
};

class FWatchUnderwaterAudio final : public IAutomationLatentCommand
{
public:
    FWatchUnderwaterAudio(ASailingPlayerController& InPlayer, FAutomationTestBase& InTest)
        : Player(&InPlayer), Test(InTest), bOriginalSound(InPlayer.Sound().Enabled()) {}

    ~FWatchUnderwaterAudio() override
    {
        if (Bed.IsValid()) Bed->OnAudioSingleEnvelopeValueNative.Remove(BedListener);
        if (Call.IsValid()) Call->OnAudioSingleEnvelopeValueNative.Remove(CallListener);
    }

    bool Update() override
    {
        auto* Yacht = Player.IsValid() ? Player->GetPawn<ASailingYachtPawn>() : nullptr;
        if (!Test.TestNotNull(TEXT("The dive has a playable yacht"), Yacht)) return true;
        const double Now = Yacht->GetWorld()->GetTimeSeconds();
        const float Depth = Yacht->Explorer().DepthM();
        const auto WaitFor = [&](EStage Next, double Seconds) {
            Stage = Next;
            Deadline = Now + Seconds;
        };
        const auto Playing = [](const UAudioComponent* Voice) {
            return Voice && Voice->IsPlaying() && Voice->GetPlayState() != EAudioComponentPlayState::Paused;
        };
        switch (Stage)
        {
        case EStage::Start:
            if (!bOriginalSound) TapKey(*Player, EKeys::M);
            WaitFor(EStage::Helm, .6);
            return false;
        case EStage::Helm:
            if (Now < Deadline) return false;
            for (const auto* Voice : TInlineComponentArray<UAudioComponent*>(Player.Get()))
                if (Voice->GetFName() == TEXT("UnderwaterAmbienceVoice") || Voice->GetFName() == TEXT("UnderwaterWhaleVoice"))
                    Test.TestFalse(TEXT("Underwater recordings are silent at the helm"), Playing(Voice));
            // The start off Skipper Cay and the previous test's berth are
            // inside the whale exclusion zone. Exercise real playback offshore.
            TapKey(*Player, EKeys::T);
            Yacht->Explorer().Arrive(*Yacht,FVector(-70000.,-60000.,-180.),false);
            SetKey(*Player, EKeys::C, true);
            WaitFor(EStage::Descend, 10.);
            return false;
        case EStage::Descend:
            if (Depth < 1.2f) break;
            for (auto* Voice : TInlineComponentArray<UAudioComponent*>(Player.Get()))
            {
                if (Voice->GetFName() == TEXT("UnderwaterAmbienceVoice")) Bed = Voice;
                if (Voice->GetFName() == TEXT("UnderwaterWhaleVoice")) Call = Voice;
            }
            if (!Bed.IsValid() || !Call.IsValid()) break;
            BedListener = Bed->OnAudioSingleEnvelopeValueNative.AddLambda(
                [this](const UAudioComponent*, const USoundWave*, float Level) { bHeardBed |= Level > .001f; });
            CallListener = Call->OnAudioSingleEnvelopeValueNative.AddLambda(
                [this](const UAudioComponent*, const USoundWave* Wave, float Level) {
                    if (Wave && Level > .001f) HeardCalls.Add(Wave->GetFName());
                });
            // The mixer enables envelope callbacks when each voice starts.
            TapKey(*Player, EKeys::M);
            TapKey(*Player, EKeys::M);
            SetKey(*Player, EKeys::C, false);
            WaitFor(EStage::Listen, 80.);
            return false;
        case EStage::Listen:
            if (!bHeardBed || !HeardCalls.Contains(TEXT("UnderwaterWhaleSong")) ||
                !HeardCalls.Contains(TEXT("UnderwaterWhaleHaunting")) ||
                !HeardCalls.Contains(TEXT("UnderwaterWhaleCreepy"))) break;
            Test.TestTrue(TEXT("All four recordings were heard while submerged"), Depth > .5f);
            if (Bed.IsValid())
            {
                const auto* Recording = Cast<USoundWave>(Bed->GetSound());
                Test.TestTrue(TEXT("The full underwater bed loops"), Recording && Recording->bLooping && Recording->Duration > 616.f);
            }
            TapKey(*Player, EKeys::M);
            WaitFor(EStage::Mute, .55);
            return false;
        case EStage::Mute:
            if (Now < Deadline) return false;
            Test.TestFalse(TEXT("Muting silences the underwater bed and calls"), Playing(Bed.Get()) || Playing(Call.Get()));
            TapKey(*Player, EKeys::M);
            WaitFor(EStage::Resume, 5.);
            return false;
        case EStage::Resume:
            if (!Playing(Bed.Get())) break;
            SetKey(*Player, EKeys::SpaceBar, true);
            WaitFor(EStage::Ascend, 8.);
            return false;
        case EStage::Ascend:
            if (Depth > .05f) break;
            SetKey(*Player, EKeys::SpaceBar, false);
            WaitFor(EStage::Fade, .9);
            return false;
        case EStage::Fade:
            if (Now < Deadline) return false;
            Test.TestTrue(TEXT("Surfacing pauses the ambient bed for the next dive"),
                Bed.IsValid() && Bed->GetPlayState() == EAudioComponentPlayState::Paused);
            Test.TestFalse(TEXT("Surfacing stops the whale calls"), Playing(Call.Get()));
            Restore(*Yacht);
            return true;
        }
        if (Now < Deadline) return false;
        Test.AddError(FString::Printf(TEXT("Underwater audio timed out at stage %d. Heard the bed: %d, distinct calls: %d"),
            static_cast<int32>(Stage), bHeardBed, HeardCalls.Num()));
        Restore(*Yacht);
        return true;
    }

private:
    enum class EStage { Start, Helm, Descend, Listen, Mute, Resume, Ascend, Fade };
    void Restore(ASailingYachtPawn& Yacht)
    {
        SetKey(*Player, EKeys::C, false);
        SetKey(*Player, EKeys::SpaceBar, false);
        if (Yacht.Explorer().Away()) TapKey(*Player, EKeys::T);
        if (Player->Sound().Enabled() != bOriginalSound) TapKey(*Player, EKeys::M);
    }

    TWeakObjectPtr<ASailingPlayerController> Player;
    FAutomationTestBase& Test;
    TWeakObjectPtr<UAudioComponent> Bed, Call;
    FDelegateHandle BedListener, CallListener;
    TSet<FName> HeardCalls;
    double Deadline = 0.;
    EStage Stage = EStage::Start;
    bool bOriginalSound, bHeardBed = false;
};
} // namespace

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingAudioOutputTest, "Sailing.Audio.DeviceOutput",
                                 EAutomationTestFlags::ClientContext | EAutomationTestFlags::NonNullRHI |
                                     EAutomationTestFlags::EngineFilter)

bool FSailingAudioOutputTest::RunTest(const FString&)
{
    UGameViewportClient* Client = GEngine->GameViewport;
    auto* Player = Client ? Cast<ASailingPlayerController>(Client->GetWorld()->GetFirstPlayerController()) : nullptr;
    if (!TestNotNull(TEXT("Local sailing player"), Player)) return false;
    if (!Player->GetWorld()->AllowAudioPlayback())
    {
        AddInfo(TEXT("Audio is disabled for this test run"));
        return true;
    }
    if (!TestTrue(TEXT("The game has an audio device"), Player->GetWorld()->GetAudioDevice().IsValid())) return false;
    ADD_LATENT_AUTOMATION_COMMAND(FCheckRecordedAudio(*Player, *this));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingTrafficAudioTest,"Sailing.Audio.MarineTraffic",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::NonNullRHI | EAutomationTestFlags::EngineFilter)

bool FSailingTrafficAudioTest::RunTest(const FString&)
{
    auto* World=GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
    auto* PC=World ? Cast<ASailingPlayerController>(World->GetFirstPlayerController()) : nullptr;
    const auto* Yacht=PC ? PC->GetPawn<ASailingYachtPawn>() : nullptr;
    if (!Yacht || !World->AllowAudioPlayback()) return false;
    auto& Mix=PC->Sound();
    const bool bWasOn=Mix.Enabled(), bWasAudible=Mix.EngineAudible();
    Mix.SetEnabled(true);
    if (!bWasAudible) Mix.ToggleEngineAudio();
    const int32 Count=Yacht->Traffic().ShipCount();
    TestEqual(TEXT("Two underway cargo ships"),Count,2);
    const float Bus=Mix.Volume(ESailingAudioBus::Engine);
    TestTrue(TEXT("Engine channel is audible"),Bus>0.f);
    for (int32 I=0; I<Count; ++I)
    {
        const auto Stem=Yacht->Traffic().EnginePosition(I);
        if (!TestTrue(TEXT("Underway engine has a world location"),Stem.IsSet())) continue;
        Mix.UpdateTraffic(*Yacht,*Stem+FVector(0,2400.,0),0.f);
        auto* C=Mix.TrafficVoices[I].Get();
        if (!TestNotNull(TEXT("Independent ship voice"),C)) continue;
        const auto* Wave=Cast<USoundWave>(C->GetSound());
        TestTrue(TEXT("Spatial looping diesel at the stern"),Wave && Wave->bLooping && C->IsPlaying() &&
            C->bAllowSpatialization && C->GetComponentLocation().Equals(*Stem,.01));
        const float Near=C->VolumeMultiplier;
        Mix.UpdateTraffic(*Yacht,*Stem+FVector(0,23000.,0),0.f);
        const float Far=C->VolumeMultiplier;
        Mix.UpdateTraffic(*Yacht,*Stem+FVector(0,23000.,0),4.f);
        TestTrue(TEXT("Hull proximity, distance and immersion"),Near>.72f*Bus && Far>.20f*Bus && Far<Near &&
            C->VolumeMultiplier<Far && C==Mix.TrafficVoices[I].Get());
        AddInfo(FString::Printf(TEXT("Hull %d, 24 m %.3f, 230 m %.3f, submerged %.3f"),I,Near,Far,C->VolumeMultiplier));
        Mix.ToggleEngineAudio();
        Mix.UpdateTraffic(*Yacht,*Stem,0.f);
        TestTrue(TEXT("Disabling engine audio fades the ship"),!C->IsPlaying() ||
            C->GetPlayState()==EAudioComponentPlayState::FadingOut);
        Mix.ToggleEngineAudio();
    }
    if (!bWasAudible) Mix.ToggleEngineAudio();
    Mix.SetEnabled(bWasOn);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingLocalFlights,"Sailing.Voyage.LocalFlights",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::NonNullRHI | EAutomationTestFlags::EngineFilter)

bool FSailingLocalFlights::RunTest(const FString&)
{
    auto* World=GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
    auto* PC=World ? Cast<ASailingPlayerController>(World->GetFirstPlayerController()) : nullptr;
    ASailingWeather* Weather=nullptr;
    if (PC)
        if (TActorIterator<ASailingWeather> It{World};It) Weather=*It;
    if (!Weather || !PC->PlayerCameraManager) { AddError(TEXT("Flight checks need a live yacht camera"));return false; }
    const auto* Ink=LoadObject<UTexture2D>(nullptr,TEXT("/Game/Coastal/Textures/T_FlightBanner.T_FlightBanner"));
    if (!TestNotNull(TEXT("The tow has its print texture"),Ink)) return false;
    const int32 Anisotropy=IConsoleManager::Get().FindConsoleVariable(TEXT("r.MaxAnisotropy"))->GetInt();
    AddInfo(FString::Printf(TEXT("Printed banner %dx%d, %d mips, %dx anisotropy"),
        Ink->GetSizeX(),Ink->GetSizeY(),Ink->GetNumMips(),Anisotropy));
    TestTrue(TEXT("The print has a filtered mip chain on the active renderer"),
        Ink->GetSizeX()>=4096 && Ink->GetSizeY()>=1024 && Ink->GetNumMips()>=12 && Anisotropy>=8);
    if (!TestNotNull(TEXT("The aerobatic aircraft has its cooked mesh"),Weather->StuntPlane->GetStaticMesh().Get())) return false;
    if (!TestNotNull(TEXT("The sky receives the airliner tracks"),Weather->DistantSky.Get())) return false;
    // Offscreen mouse capture can leave the camera looking straight up.
    auto* Yacht=PC->GetPawn<ASailingYachtPawn>();
    if (!Yacht) return false;
    const auto PreviousView=Yacht->CurrentView();
    Yacht->SelectView(EYachtView::Helm);
    Yacht->RecenterView();
    Yacht->OrbitView({205.,-55.});
    Yacht->Tick(0.f);
    PC->PlayerCameraManager->UpdateCamera(1.f/60.f);
    int32 W,H,InView=0,Inverted=0,Quiet=0;
    PC->GetViewportSize(W,H);
    const FVector Eye=PC->PlayerCameraManager->GetCameraLocation();
    TArray<int32> Begins;
    Weather->FlightNumber=INDEX_NONE;
    bool bActive=false,bSmokeOnly=true,bTowing=true;
    bool bAligned=true,bContinuous=true;
    double LowestTowM=DBL_MAX;
    for (int32 Tick=0;Tick<=360*10;++Tick)
    {
        Weather->UpdateAircraft(Tick*.1f,Eye);
        if (Tick%10==0)
        {
            auto CheckFlight=[&](UStaticMeshComponent& Model,FName Track,FName Route)
            {
                const auto Jet=Weather->DistantSky->K2_GetVectorParameterValue(Track);
                const auto Path=Weather->DistantSky->K2_GetVectorParameterValue(Route);
                bAligned &= Model.GetStaticMesh() && Model.IsVisible() &&
                    FVector(Jet.R,Jet.G,Jet.B).Equals(Model.GetComponentLocation()*.01,.01) &&
                    FVector(Path.R,Path.G,0.).Equals(Model.GetForwardVector()*172.,.01);
                // Allow eight seconds for formation and twenty for the exit fade.
                return Jet.A>28.f && Jet.A<Path.B-20.f;
            };
            const bool Near=CheckFlight(*Weather->Airliner,TEXT("JetTrack"),TEXT("JetRoute"));
            const bool Offshore=CheckFlight(*Weather->CrossingAirliner,TEXT("CrossingTrack"),TEXT("CrossingRoute"));
            bContinuous &= Near || Offshore;
        }
        const bool Active=Weather->LowAircraft.IsSet();
        if (Active && !bActive) Begins.Add(Tick);
        if (!Active) ++Quiet;
        bActive=Active;
        bTowing &= Weather->Floatplane->IsVisible()==Weather->TowBanner->IsVisible();
        if (Weather->Floatplane->IsVisible())
            LowestTowM=FMath::Min(LowestTowM,Weather->Floatplane->GetComponentLocation().Z*.01);
        if (Tick==120 || Tick==2535)
        {
            const auto* Cloth=Weather->TowBanner->GetProcMeshSection(0);
            bTowing &= Weather->TowBanner->IsVisible() && Weather->TowBanner->GetMaterial(0) &&
                Cloth && Cloth->SectionLocalBox.GetSize().Size()>4500. &&
                Cloth->ProcIndexBuffer.Num()==(Cloth->ProcVertexBuffer.Num()/2-1)*6 &&
                Cloth->ProcVertexBuffer.Last().UV0.Equals(FVector2D(1.,1.));
            AddInfo(FString::Printf(TEXT("Tow cloth material %s"),*GetNameSafe(Weather->TowBanner->GetMaterial(0))));
            FString Folder;
            if (Tick==2535 && FParse::Value(FCommandLine::Get(),TEXT("SailingInteractionShots="),Folder))
            {
                const auto Capture=[&](const TCHAR* Name)
                {
                    World->GetGameViewport()->GetGameViewport()->Draw(false);
                    FScreenshotRequest::RequestScreenshot(FPaths::Combine(Folder,Name),false,false);
                    World->GetGameViewport()->GetGameViewport()->Draw(false);
                };
                Capture(TEXT("flight-banner.png"));
                Weather->UpdateAircraft(373.5f,Eye);
                Capture(TEXT("flight-banner-reverse.png"));
            }
        }
        if (!Weather->StuntPlane->IsVisible()) continue;
        bSmokeOnly &= Weather->DisplaySmoke->IsVisible() && !Weather->TowBanner->IsVisible();
        FVector2D Pixel;
        if (PC->ProjectWorldLocationToScreen(Weather->StuntPlane->GetComponentLocation(),Pixel) &&
            Pixel.X>=0 && Pixel.X<W && Pixel.Y>=0 && Pixel.Y<H) ++InView;
        if (Weather->StuntPlane->GetUpVector().Z<-.8) ++Inverted;
    }
    TestTrue(TEXT("There are 120 seconds between scheduled light-aircraft passes"),
        Begins.Num()==4 && Begins[1]-Begins[0]==1200 && Begins[2]-Begins[1]==1200 && Begins[3]-Begins[2]==1200);
    TestTrue(TEXT("Every floatplane pass tows the banner"),bTowing);
    TestTrue(TEXT("The tow stays above 98 metres including the vertical oscillation"),LowestTowM>=98. && LowestTowM<DBL_MAX);
    TestTrue(TEXT("Every cycle leaves 95 seconds between low passes"),Quiet==2850);
    TestTrue(TEXT("Both sky tracks match their aircraft positions and velocities"),bAligned);
    TestTrue(TEXT("A developed contrail remains when the other flight wraps"),bContinuous);
    TestTrue(TEXT("The red plane completes a vertical loop"),Inverted>=10);
    TestTrue(TEXT("Aerobatic smoke and aircraft share the pass"),bSmokeOnly);
    TestTrue(TEXT("The aerobatic display crosses the normal player viewport"),InView>=12);
    AddInfo(FString::Printf(TEXT("Stunt plane in player viewport for %.1f s, inverted for %.1f s."),InView*.1,Inverted*.1));
    Weather->FlightNumber=INDEX_NONE;
    Yacht->SelectView(PreviousView);
    Weather->UpdateAircraft(World->GetTimeSeconds(),Eye);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingVolcanoCadence,"Sailing.Voyage.VolcanoCadence",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::NonNullRHI | EAutomationTestFlags::EngineFilter)

bool FSailingVolcanoCadence::RunTest(const FString&)
{
    auto* World=GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
    if (!World || !World->GetMapName().EndsWith(TEXT("CoralPass"))) return false;
    TActorIterator<ASailingWeather> It(World);
    if (!TestTrue(TEXT("The vent is grounded in the Coral Pass crater"),It && It->VolcanoVentCm.IsSet())) return false;
    auto& Weather=**It;
    Weather.UpdateVolcano(899.);
    TestFalse(TEXT("There is no burst before 15 minutes of game time"),Weather.LavaBombs->IsVisible());
    Weather.UpdateVolcano(906.);
    FTransform Bomb;
    TestTrue(TEXT("Glowing ejecta travel out above the crater"),
        Weather.LavaBombs->IsVisible() && Weather.LavaBombs->GetInstanceTransform(0,Bomb,true) &&
        Bomb.GetScale3D().X>0. && Bomb.GetLocation().Z-Weather.VolcanoVentCm->Z>3000.);
    Weather.UpdateVolcano(1799.);
    TestFalse(TEXT("The eruption clears well before the next cycle"),Weather.LavaBombs->IsVisible());
    Weather.UpdateVolcano(1806.);
    TestTrue(TEXT("Ejecta return at 30 minutes"),Weather.LavaBombs->IsVisible());
    Weather.UpdateVolcano(World->GetTimeSeconds());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingAircraftSoundTest, "Sailing.Audio.AircraftPass",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::NonNullRHI | EAutomationTestFlags::EngineFilter)

bool FSailingAircraftSoundTest::RunTest(const FString&)
{
    UWorld* World = GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
    auto* Player = World ? Cast<ASailingPlayerController>(World->GetFirstPlayerController()) : nullptr;
    if (!TestNotNull(TEXT("Local sailing player"), Player)) return false;
    if (!World->AllowAudioPlayback())
    {
        AddInfo(TEXT("Audio is disabled for this test run"));
        return true;
    }
    auto& Sound = Player->Sound();
    const bool bWasEnabled = Sound.Enabled();
    const float Initial = Sound.Volume(ESailingAudioBus::World);
    Sound.SetEnabled(true);
    Sound.SetVolume(ESailingAudioBus::World, 1.f);
    TActorIterator<ASailingWeather> It(World);
    if (!It) return false;
    auto* Weather=*It;
    const auto Eye=Player->PlayerCameraManager->GetCameraLocation();
    const auto Advance=[&](float Time)
    {
        Weather->UpdateAircraft(Time,Eye);
        Sound.TickComponent(1.f/60.f,LEVELTICK_All,nullptr);
        return FindObjectFast<UAudioComponent>(Player,TEXT("PropellerVoice"));
    };
    for (int32 Pass : {0,1})
    {
        const float Start=120.f*Pass;
        UAudioComponent* Voice=Advance(Start+1.f);
        if (!TestNotNull(TEXT("The engine starts on approach"),Voice)) break;
        const auto* Clip=Cast<USoundWave>(Voice->GetSound());
        const FName Expected=Pass ? TEXT("AerobaticEngine") : TEXT("BannerEngine");
        TestTrue(TEXT("Distinct continuous mono engine"),Clip && Clip->bLooping && Clip->NumChannels==1 &&
            Clip->GetFName()==Expected && Clip->GetDuration()>6.f);
        const float ApproachPitch=Voice->PitchMultiplier;
        for (int32 I=2; I<=48; ++I)
        {
            Advance(Start+.5f*I);
            const auto& Flight=Weather->AircraftSound();
            if (!TestTrue(TEXT("Audible throughout approach, loop and departure"),Flight.IsSet() && Voice->IsPlaying() &&
                Voice->VolumeMultiplier>.01f && Voice->bAllowSpatialization &&
                Voice->GetComponentLocation().Equals(Flight->PositionCm,1.))) break;
            if (I==20)
            {
                const float Gain=Voice->VolumeMultiplier;
                Sound.SetVolume(ESailingAudioBus::World,.2f);
                TestEqual(TEXT("World volume scales the aircraft"),Voice->VolumeMultiplier,.2f*Gain,.0001f);
                Voice->Stop();
                Sound.SetVolume(ESailingAudioBus::World,1.f);
            }
        }
        TestTrue(TEXT("Doppler follows radial velocity"),ApproachPitch>1.f && Voice->PitchMultiplier<1.f);
        Advance(Start+26.f);
        TestFalse(TEXT("The voice stops between passes"),Voice->IsPlaying());
    }
    Weather->FlightNumber=INDEX_NONE;
    Advance(World->GetTimeSeconds());
    Sound.SetVolume(ESailingAudioBus::World,Initial);
    Sound.SetEnabled(bWasEnabled);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingUnderwaterAudioTest, "Sailing.Audio.UnderwaterAmbience",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::NonNullRHI | EAutomationTestFlags::EngineFilter)

bool FSailingUnderwaterAudioTest::RunTest(const FString&)
{
    UWorld* World = GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
    auto* Player = World ? Cast<ASailingPlayerController>(World->GetFirstPlayerController()) : nullptr;
    if (!TestNotNull(TEXT("Local sailing player"), Player)) return false;
    if (!World->AllowAudioPlayback())
    {
        AddInfo(TEXT("Audio is disabled for this test run"));
        return true;
    }
    ADD_LATENT_AUTOMATION_COMMAND(FWatchUnderwaterAudio(*Player, *this));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingCoastalWhaleAudioTest, "Sailing.Audio.CoastalWhaleCalls",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::NonNullRHI | EAutomationTestFlags::EngineFilter)

bool FSailingCoastalWhaleAudioTest::RunTest(const FString&)
{
    auto* World=GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
    auto* Player=World ? Cast<ASailingPlayerController>(World->GetFirstPlayerController()) : nullptr;
    auto* Yacht=Player ? Player->GetPawn<ASailingYachtPawn>() : nullptr;
    if (!TestNotNull(TEXT("Coral Pass player"),Yacht)) return false;
    if (!World->AllowAudioPlayback()) { AddInfo(TEXT("Audio disabled for this run")); return true; }
    auto& Sound=Player->Sound();
    auto& Diver=Yacht->Explorer();
    const bool WasEnabled=Sound.Enabled(), WasAway=Diver.Away();
    Sound.SetEnabled(false);
    Sound.SetEnabled(true);
    if (!WasAway) Yacht->ToggleExplorer();
    const auto Listen=[&](FVector2D Metres,double Depth,float Dt) {
        Diver.Arrive(*Yacht,FVector(Metres*100.,-Depth*100.-24.),false);
        Diver.SetMovement({},false,false,true);
        Diver.Advance(*Yacht,1.f/60.f);
        Diver.SetWorldLocation(FVector(Metres*100.,Diver.GetComponentLocation().Z));
        Sound.TickComponent(Dt,LEVELTICK_All,nullptr);
    };
    const FVector2D Offshore(-700.,-600.), Quay(488.,-154.);
    Listen(Quay,5.,1.f);
    UAudioComponent *Bed=nullptr,*Call=nullptr,*Water=nullptr,*Impact=nullptr;
    for (auto* Voice : TInlineComponentArray<UAudioComponent*>(Player))
    {
        if (Voice->GetFName()==TEXT("UnderwaterAmbienceVoice")) Bed=Voice;
        if (Voice->GetFName()==TEXT("UnderwaterWhaleVoice")) Call=Voice;
        if (Voice->GetFName()==TEXT("WhaleImpactVoice")) Impact=Voice;
        if (Cast<USoundWaveProcedural>(Voice->GetSound())) Water=Voice;
    }
    if (TestNotNull(TEXT("Recorded whale ambience"),Bed) && TestNotNull(TEXT("Whale recording player"),Call) &&
        TestNotNull(TEXT("Procedural water ambience"),Water) && TestNotNull(TEXT("Whale splash"),Impact))
    {
        TestTrue(TEXT("Ordinary water ambience plays at the harbour"),Water->IsPlaying() && Sound.SamplesWritten()>0);
        TestEqual(TEXT("The long recording containing whale song is silent at the quay"),Bed->VolumeMultiplier,0.f);
        TestFalse(TEXT("Diving at the Coral Pass quay starts no whale call"),Call->IsPlaying());
        const FVector Listener=Yacht->WorldFocus();
        Sound.WhaleImpact(Listener+FVector(1500.,0.,0.),.7f);
        TestTrue(TEXT("Splash is low-passed but audible at the submerged quay"),
            Impact->VolumeMultiplier>0.f && Impact->bEnableLowPassFilter && !Impact->AttenuationOverrides.bAttenuate);
        const float Full=.82f*Sound.Volume(ESailingAudioBus::World);
        for (double Distance : {0.,30.,100.,200.,364.9})
        {
            Sound.WhaleImpact(Listener+FVector(Distance*100.,0.,0.),1.4f);
            TestEqual(TEXT("The actual spatial component has the capped, distance-adjusted gain"),
                Impact->VolumeMultiplier,Full*USailingVoyageSound::ImpactAttenuation(Distance),.0001f);
            AddInfo(FString::Printf(TEXT("Submerged splash at %.1f m, gain %.3f, LPF %.0f Hz"),
                Distance,Impact->VolumeMultiplier/Full,Impact->LowPassFilterFrequency));
        }
        float Previous=1.f;
        for (int32 Metres=0; Metres<=365; ++Metres)
        {
            const float Gain=USailingVoyageSound::ImpactAttenuation(Metres);
            TestTrue(TEXT("Splash rolloff is monotonic, with a 30 m plateau and a 30% floor"),
                Gain<=Previous && Gain>=.30f && (Metres>30 || Gain==1.f));
            Previous=Gain;
        }
        TestEqual(TEXT("Beyond the scene radius"),USailingVoyageSound::ImpactAttenuation(366.),0.f);
        Listen(Offshore,7.,1.f);
        TestTrue(TEXT("Whales sing offshore while the yacht stays at its berth"),Call->IsPlaying() && Call->VolumeMultiplier>0.f);
        const float OffshoreVolume=Call->VolumeMultiplier;
        const float OffshoreBed=Bed->VolumeMultiplier;
        TestTrue(TEXT("The recorded ambience joins the water noise offshore"),Bed->IsPlaying() && OffshoreBed>0.f);
        Sound.WhaleImpact(Yacht->WorldFocus()+FVector(28000.,0.,0.),1.f);
        TestTrue(TEXT("The offshore splash reaches the submerged listener"),Impact->VolumeMultiplier>=.30f*Full);
        Listen({595.,-154.},8.,.1f);
        TestTrue(TEXT("Calls fade in beyond the 100 metre buffer"),
            Call->IsPlaying() && Call->VolumeMultiplier>0.f && Call->VolumeMultiplier<OffshoreVolume &&
            Bed->VolumeMultiplier>0.f && Bed->VolumeMultiplier<OffshoreBed);
        Listen({582.5,-154.},8.,.1f); // Exactly 100 m from the quay's east face.
        TestTrue(TEXT("Entering the 100 metre buffer silences an ongoing call immediately"),
            !Call->IsPlaying() && Call->VolumeMultiplier==0.f && Bed->VolumeMultiplier==0.f && Water->IsPlaying());
        const float WorldLevel=Sound.Volume(ESailingAudioBus::World);
        Sound.SetVolume(ESailingAudioBus::World,.35f);
        Sound.SetVolume(ESailingAudioBus::World,WorldLevel);
        TestEqual(TEXT("Changing mixer settings in port keeps calls silent"),Call->VolumeMultiplier,0.f);
        TestEqual(TEXT("Changing the mix keeps the embedded whale song silent"),Bed->VolumeMultiplier,0.f);
        Listen(Sailing::Meridian::OriginM+FVector2D(-258.,-405.),5.,12.f);
        TestFalse(TEXT("The sheltered Meridian marina remains quiet at depth"),Call->IsPlaying());
        Listen({368.,38.},3.,12.f);
        TestFalse(TEXT("The same exclusion applies off an ordinary island beach"),Call->IsPlaying());
        Listen(Offshore,4.,1.f);
        TestTrue(TEXT("Returning to open water resumes the calls and the long recording"),
            Call->IsPlaying() && Bed->GetPlayState()==EAudioComponentPlayState::Playing && Bed->VolumeMultiplier>0.f);
    }
    Sound.SetEnabled(false);
    if (!WasAway) Yacht->ToggleExplorer();
    Sound.SetEnabled(WasEnabled);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingFootstepAudioTest, "Sailing.Audio.Footsteps",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::NonNullRHI | EAutomationTestFlags::EngineFilter)

bool FSailingFootstepAudioTest::RunTest(const FString&)
{
    auto* World = GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
    auto* Player = World ? Cast<ASailingPlayerController>(World->GetFirstPlayerController()) : nullptr;
    auto* Yacht = Player ? Player->GetPawn<ASailingYachtPawn>() : nullptr;
    if (!TestNotNull(TEXT("A live yacht for the footstep test"), Yacht)) return false;
    auto& Explorer = Yacht->Explorer();
    auto& Sound = Player->Sound();
    AActor* ShelfActor = World->SpawnActor<AActor>();
    if (!TestNotNull(TEXT("Flat footing for dry and wading steps"), ShelfActor)) return false;
    const FVector XY = Yacht->GetActorLocation() + FVector(4200, 4200, 0);
    const double Water = Yacht->RenderedSurfaceHeightM(FVector2D(XY) * .01) * 100.;
    auto* Shelf = NewObject<UBoxComponent>(ShelfActor);
    ShelfActor->SetRootComponent(Shelf);
    Shelf->SetBoxExtent({1500, 1500, 20});
    Shelf->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    Shelf->SetCollisionResponseToAllChannels(ECR_Ignore);
    Shelf->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
    Shelf->RegisterComponent();
    Shelf->SetWorldLocation({XY.X, XY.Y, Water + 85.});
    const bool bWasEnabled = Sound.Enabled();
    const float OriginalVolume = Sound.Volume(ESailingAudioBus::World);
    Sound.SetEnabled(true);
    Sound.SetVolume(ESailingAudioBus::World, 1.f);
    TArray<const USoundWave*> Played;
    TMap<UAudioComponent*, FDelegateHandle> Listeners;
    for (auto* Voice : TInlineComponentArray<UAudioComponent*>(Player))
    {
        if (Voice->GetFName().GetPlainNameString() != TEXT("SkipperFootstepVoice")) continue;
        Listeners.Add(Voice, Voice->OnAudioPlayStateChangedNative.AddLambda(
            [&, Voice](const UAudioComponent*, EAudioComponentPlayState State) {
                if (State == EAudioComponentPlayState::Playing)
                    if (const auto* Clip = Cast<USoundWave>(Voice->GetSound())) Played.Add(Clip);
            }));
    }
    const auto Advance = [&](int32 Frames) {
        for (int32 I = 0; I < Frames; ++I)
        {
            Explorer.Advance(*Yacht, 1.f / 60.f);
            Sound.TickComponent(1.f / 60.f, LEVELTICK_All, nullptr);
        }
    };
    const auto PlayedSurface = [&](const TCHAR* Prefix) {
        return Played.ContainsByPredicate([&](const USoundWave* Clip) { return Clip->GetName().StartsWith(Prefix); });
    };
    const auto MeasureGait = [&](int32 Frames) {
        FVector Peak = FVector::ZeroVector;
        for (int32 I = 0; I < Frames; ++I)
        {
            Advance(1);
            FMinimalViewInfo View;
            Explorer.GetCameraView(1.f/60.f, View);
            const FVector Offset = View.Location - Explorer.GetComponentLocation();
            Peak = Peak.ComponentMax(FVector(Offset.Size2D(), FMath::Abs(Offset.Z), FMath::Abs(View.Rotation.Roll)));
        }
        return Peak;
    };
    TapKey(*Player, EKeys::T);
    Advance(300);
    int32 Entries=0;
    for (const USoundWave* Clip : Played) Entries+=Clip->GetFName()==TEXT("WaterEntry");
    TestEqual(TEXT("One overboard jump plays one entry sound"),Entries,1);
    Explorer.SetWorldLocation({XY.X, XY.Y, Water + 145.});
    Advance(10);
    TestTrue(TEXT("The skipper can stand on dry ground"), Explorer.Mode() == ESkipperMode::Shore);
    const auto Before = Explorer.LastFootfall().Sequence;
    const FVector WalkStart = Explorer.GetComponentLocation();
    Explorer.SetMovement({1., 0.}, false, false, false);
    Advance(18);
    const FVector AtPace = Explorer.GetComponentLocation();
    const double AccelerationTravel = FVector::Dist2D(WalkStart, AtPace);
    TestTrue(TEXT("A short press covers less than a metre from rest"), AccelerationTravel > 70 && AccelerationTravel < 90);
    const FVector WalkPeak = MeasureGait(42);
    TestTrue(TEXT("Walk shifts over each foot with a small vertical dip and roll"),
        WalkPeak.X > .9 && WalkPeak.Y > 1.2 && WalkPeak.Z > .15);
    TestEqual(TEXT("Dry ground pace is 3.6 m/s"), FVector::Dist2D(AtPace, Explorer.GetComponentLocation()), 252., 1.);
    TestEqual(TEXT("Footfalls follow the distance walked"), int32(Explorer.LastFootfall().Sequence - Before), 3);
    for (int32 I = 0; I < 7; ++I)
    {
        Explorer.SetMovement({I % 2 == 0 ? -1. : 1., 0.}, false, false, false);
        Advance(60);
    }
    Explorer.SetMovement({0., 0.}, false, false, false);
    const FVector BrakeStart = Explorer.GetComponentLocation();
    Advance(20);
    const FVector Stopped = Explorer.GetComponentLocation();
    const double BrakeTravel = FVector::Dist2D(BrakeStart, Stopped);
    TestTrue(TEXT("The skipper stops within 25 cm without snapping"), BrakeTravel > 12 && BrakeTravel < 25);
    Advance(10);
    TestTrue(TEXT("The skipper comes to a full stop"), FVector::Dist2D(Stopped, Explorer.GetComponentLocation()) < .1);
    TestTrue(TEXT("Head motion settles at rest"), MeasureGait(5).IsNearlyZero(.02));
    TSet<const USoundWave*> GroundClips;
    const USoundWave* Previous = nullptr;
    bool bNoConsecutiveRepeat = true;
    for (const USoundWave* Clip : Played)
    {
        if (!Clip->GetName().StartsWith(TEXT("Walk_Sand_"))) continue;
        bNoConsecutiveRepeat &= Clip != Previous;
        Previous = Clip;
        GroundClips.Add(Clip);
    }
    TestEqual(TEXT("Walking plays all six sand recordings"), GroundClips.Num(), 6);
    TestTrue(TEXT("Consecutive steps use different recordings"), bNoConsecutiveRepeat);
    UAudioComponent* Footstep = nullptr;
    for (const auto& Listener : Listeners)
        if (!Footstep || Listener.Key->VolumeMultiplier > Footstep->VolumeMultiplier) Footstep = Listener.Key;
    if (TestNotNull(TEXT("Footsteps have a mixer voice"), Footstep))
    {
        const float Gain = Footstep->VolumeMultiplier;
        TestTrue(TEXT("The footfall has positive gain"), Gain > 0.f);
        Sound.SetVolume(ESailingAudioBus::World, .2f);
        TestEqual(TEXT("World volume scales footfalls"), Footstep->VolumeMultiplier, Gain * .2f, .001f);
        Sound.SetVolume(ESailingAudioBus::World, 1.f);
    }

    Explorer.Arrive(*Yacht, {XY.X, XY.Y, Water + 105.}, true);
    Explorer.SetMovement({1., 0.}, true, false, false);
    Advance(25);
    TestTrue(TEXT("Sprinting uses a separate impact recording"), PlayedSurface(TEXT("Run_Sand_")));
    const FVector RunStart = Explorer.GetComponentLocation();
    const FVector RunPeak = MeasureGait(15);
    TestTrue(TEXT("Running deepens the dip while keeping the horizon stable"),
        RunPeak.Y > 1.5*WalkPeak.Y && RunPeak.Y < 3. && RunPeak.X < 2.2 && RunPeak.Z < .45);
    TestEqual(TEXT("Sprint reaches 2.4 times dry walking pace"),
        FVector::Dist2D(RunStart, Explorer.GetComponentLocation()), 216., 1.);

    // Both the player's contacts and the residents' animation notifies use the same physical surface.
    const struct { const TCHAR* Material; const TCHAR* Bank; } Finishes[] = {
        {TEXT("WoodPier"),TEXT("Wood")}, {TEXT("Grass"),TEXT("Grass")},
        {TEXT("InteriorTile"),TEXT("Tile")}, {TEXT("Metal"),TEXT("Metal")},
        {TEXT("DryRock"),TEXT("Rock")}, {TEXT("Asphalt"),TEXT("Asphalt")}
    };
    for (const auto& Finish : Finishes)
    {
        auto* Material=LoadObject<UPhysicalMaterial>(nullptr,*(FString(TEXT("/Game/Coastal/Physics/PM_"))+Finish.Material));
        if (!TestNotNull(Finish.Material,Material)) continue;
        // These contacts all run in one game frame. Rebuild the query shape before tracing again.
        Shelf->SetPhysMaterialOverride(Material);
        Shelf->RecreatePhysicsState();
        FHitResult FinishHit;
        FCollisionQueryParams FinishQuery(SCENE_QUERY_STAT(SailingStepTest),true,Yacht);
        FinishQuery.bReturnPhysicalMaterial=true;
        const FVector Centre(XY.X,XY.Y,Water+105.);
        World->LineTraceSingleByChannel(FinishHit,Centre+FVector(0,0,10),Centre-FVector(0,0,10),ECC_Visibility,FinishQuery);
        TestTrue(Finish.Material,FinishHit.GetComponent()==Shelf);
        AddInfo(FString::Printf(TEXT("Surface %s, query %s"),Finish.Material,*GetNameSafe(FinishHit.PhysMaterial.Get())));
        for (bool bFast : {false,true})
        {
            Explorer.Arrive(*Yacht,{XY.X,XY.Y,Water+105.},true);
            Played.Reset();
            Explorer.SetMovement({1.,0.},bFast,false,false);
            Advance(40);
            const FString Prefix=FString(bFast ? TEXT("Run_") : TEXT("Walk_"))+Finish.Bank+TEXT("_");
            const FString Heard=Played.IsEmpty() ? TEXT("silence") : Played.Last()->GetName();
            AddInfo(FString::Printf(TEXT("Surface %s, expected %s, heard %s"),Finish.Material,*Prefix,*Heard));
            TestTrue(Prefix,PlayedSurface(*Prefix));
            if (!bFast)
            {
                const auto* Step=Sound.ResidentFootstep(int32(Explorer.LastFootfall().Surface));
                TestTrue(TEXT("Resident and player hear the same surface"),Step && Step->GetName().StartsWith(Prefix));
            }
        }
    }
    Shelf->SetPhysMaterialOverride(nullptr);
    Shelf->RecreatePhysicsState();
    FHitResult Beach;
    Beach.PhysMaterial=LoadObject<UPhysicalMaterial>(nullptr,TEXT("/Game/Coastal/Physics/PM_Sand"));
    const auto Wet=USailingExplorer::GroundFootSurface(Beach,-10.);
    const auto* WetClip=Sound.ResidentFootstep(int32(Wet));
    TestTrue(TEXT("The wet band has its own sound before a splash is due"),
        WetClip && WetClip->GetName().StartsWith(TEXT("Walk_WetSand_")));

    TapKey(*Player, EKeys::T);
    TapKey(*Player, EKeys::T);
    Advance(300);
    FVector Ladder = Yacht->GetActorTransform().TransformPosition({-542, 229, 20});
    Ladder.Z = Yacht->RenderedSurfaceHeightM(FVector2D(Ladder) * .01) * 100. + 15.;
    Explorer.SetWorldLocation(Ladder);
    Advance(1);
    TapKey(*Player, EKeys::E);
    TestTrue(TEXT("The stern ladder puts the skipper on deck"),Explorer.Mode()==ESkipperMode::Deck);
    const FVector BoardedAt=Explorer.ShoreFooting();
    const uint32 BoardedStep=Explorer.LastFootfall().Sequence;
    Explorer.SetMovement({1., 0.}, false, false, false);
    Advance(45);
    AddInfo(FString::Printf(TEXT("Stern walk: %s to %s, %u contacts, mode %d"),*BoardedAt.ToCompactString(),
        *Explorer.ShoreFooting().ToCompactString(),Explorer.LastFootfall().Sequence-BoardedStep,int32(Explorer.Mode())));
    TestTrue(TEXT("The skipper can walk up the open stern steps into the cockpit"),
        FVector::Dist2D(BoardedAt,Explorer.ShoreFooting())>=150. && Explorer.LastFootfall().Sequence>BoardedStep);
    TestTrue(TEXT("Walking after climbing aboard plays a deck recording"), PlayedSurface(TEXT("Walk_Deck_")));

    TapKey(*Player, EKeys::T);
    TapKey(*Player, EKeys::T);
    Advance(300);
    Shelf->SetWorldLocation({XY.X, XY.Y, Water - 70.});
    Explorer.SetWorldLocation({XY.X, XY.Y, Water + 46.});
    Advance(2);
    Played.Reset();
    Explorer.SetMovement({1., 0.}, false, false, false);
    Advance(65);
    TestTrue(TEXT("Walking in the shallows plays moving-water recordings"), PlayedSurface(TEXT("Walk_Water_")));
    ShelfActor->Destroy();
    const FVector2D Sea(-120.,-160.);
    for (bool bDive : {false,true})
    {
        for (bool bFast : {false,true})
        {
            Explorer.Arrive(*Yacht,FVector(Sea*100.,Yacht->RenderedSurfaceHeightM(Sea)*100.-120.),false);
            Explorer.SetMovement({1.,0.},bFast,!bDive,bDive);
            Advance(70);
            Played.Reset();
            Advance(90);
            const TCHAR* Prefix=bDive ? (bFast ? TEXT("Kick_") : TEXT("Dive_")) : (bFast ? TEXT("Sprint_") : TEXT("Swim_"));
            TestTrue(FString(TEXT("Resolved water strokes use "))+Prefix,PlayedSurface(Prefix));
        }
    }
    Explorer.ClearInput();
    Played.Reset();
    Advance(90);
    TestFalse(TEXT("No paddling when stationary"),PlayedSurface(TEXT("Swim_")) || PlayedSurface(TEXT("Sprint_")) ||
        PlayedSurface(TEXT("Dive_")) || PlayedSurface(TEXT("Kick_")));
    if (Explorer.Away()) TapKey(*Player, EKeys::T);
    for (const auto& Listener : Listeners) Listener.Key->OnAudioPlayStateChangedNative.Remove(Listener.Value);
    Sound.SetVolume(ESailingAudioBus::World, OriginalVolume);
    Sound.SetEnabled(bWasEnabled);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingSurfaceSwimTest, "Sailing.Voyage.FloatingCamera",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::NonNullRHI | EAutomationTestFlags::EngineFilter)

bool FSailingSurfaceSwimTest::RunTest(const FString&)
{
    UWorld* World = GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
    auto* Player = World ? Cast<ASailingPlayerController>(World->GetFirstPlayerController()) : nullptr;
    if (!TestNotNull(TEXT("Local sailing player"), Player)) return false;
    ADD_LATENT_AUTOMATION_COMMAND(FWatchSurfaceSwim(*Player, *this));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingSwimControlsTest, "Sailing.Voyage.SwimControls",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::NonNullRHI | EAutomationTestFlags::EngineFilter)

bool FSailingSwimControlsTest::RunTest(const FString&)
{
    UWorld* World = GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
    auto* Player = World ? Cast<ASailingPlayerController>(World->GetFirstPlayerController()) : nullptr;
    auto* Yacht = Player ? Player->GetPawn<ASailingYachtPawn>() : nullptr;
    if (!TestNotNull(TEXT("Play world with a local yacht"), Yacht)) return false;
    auto& Explorer = Yacht->Explorer();
    auto& Slate = FSlateApplication::Get();
    Slate.SetAllUserFocusToGameViewport();
    const auto Key = [&](FKey Which, bool Down) {
        const FKeyEvent Event(Which, {}, 0, false, 0, 0);
        if (Down) Slate.ProcessKeyDownEvent(Event);
        else Slate.ProcessKeyUpEvent(Event);
    };
    const auto Tap = [&](FKey Which) { Key(Which, true); Key(Which, false); };
    const auto Advance = [&](int32 Frames) {
        for (int32 I = 0; I < Frames; ++I)
        {
            Player->PlayerTick(1.f / 60);
            Explorer.Advance(*Yacht, 1.f / 60);
        }
    };
    const auto SwimDistance = [&](int32 Frames) {
        const FVector Start = Explorer.GetComponentLocation();
        Advance(Frames);
        return FVector::Dist2D(Start, Explorer.GetComponentLocation());
    };

    Key(EKeys::LeftShift, true);
    Tap(EKeys::T);
    Advance(360);
    TestTrue(TEXT("The skipper is floating before the dive"),
        Explorer.Mode() == ESkipperMode::Swim && Explorer.DepthM() < .05f);
    // Give a deliberate multi-metre descent sufficient clearance under the swimmer,
    // independent of the berth or ship left by the preceding voyage test.
    const FVector2D OpenWater(-120.,-160.);
    Explorer.SetWorldLocation(FVector(OpenWater*100.,Yacht->RenderedSurfaceHeightM(OpenWater)*100.+46.));
    Key(EKeys::W, true);
    Advance(90);
    const double HeldSprint = SwimDistance(24);
    Key(EKeys::LeftShift, false);
    Advance(90);
    const double SurfaceCruise = SwimDistance(24);
    TestFalse(TEXT("The air gauge is hidden when floating"),Explorer.ShowAirGauge());
    TestEqual(TEXT("Surface swimming covers 69 cm in 0.4 seconds"), SurfaceCruise, 69., 1.5);
    TestEqual(TEXT("Surface sprint reaches 3.5 times cruise speed"), HeldSprint, 241.5, 1.5);
    TestTrue(TEXT("Shift held when going overboard still accelerates swimming"), HeldSprint > 1.8 * SurfaceCruise);
    Key(EKeys::LeftShift, true);
    const double SurfaceSprint = SwimDistance(24);
    Key(EKeys::LeftShift, false);
    Key(EKeys::W, false);
    Advance(90);
    TestTrue(TEXT("Shift noticeably accelerates surface swimming within one stroke"),
        SurfaceCruise > 35. && SurfaceSprint > 2.7 * SurfaceCruise);

#if PLATFORM_MAC
    constexpr int32 CKeyCode = 0x08;
    constexpr uint32 CyrillicEs = 0x441;
    Slate.OnKeyDown(CKeyCode, CyrillicEs, false);
    Slate.OnKeyUp(CKeyCode, CyrillicEs, false);
#else
    Tap(EKeys::C);
#endif
    Advance(90);
    TestTrue(TEXT("Tapping C from the surface takes the camera fully underwater"),
        Explorer.DepthM() > .5f);
    const float BeforeDescent = Explorer.DepthM();
    Explorer.Look(0, (65.f - Explorer.GetComponentRotation().Pitch) / .13f);
    Key(EKeys::W, true);
    Key(EKeys::LeftControl, true);
    Advance(75);
    Key(EKeys::LeftControl, false);
    AddInfo(FString::Printf(TEXT("Ctrl with forward input at 65 degrees up: %.2f m to %.2f m"),
        BeforeDescent, Explorer.DepthM()));
    TestTrue(TEXT("Holding Ctrl descends even when swimming forward while looking up"),
        Explorer.DepthM() > BeforeDescent + .75f);

    Explorer.Look(0, -Explorer.GetComponentRotation().Pitch / .13f);
    Advance(90);
    const double UnderwaterCruise = SwimDistance(24);
    TestTrue(TEXT("The air gauge follows the submerged swimmer"),Explorer.ShowAirGauge());
    Key(EKeys::RightShift, true);
    const double UnderwaterSprint = SwimDistance(24);
    Advance(90);
    const double HeldUnderwaterSprint = SwimDistance(24);
    Key(EKeys::RightShift, false);
    Advance(90);
    const double ReleasedSprint = SwimDistance(24);
    Key(EKeys::W, false);
    TestTrue(TEXT("Shift noticeably accelerates underwater swimming within one stroke"),
        Explorer.DepthM() > .5f && UnderwaterCruise > 55. && UnderwaterSprint > 2.7 * UnderwaterCruise);
    TestEqual(TEXT("Underwater swimming covers 105 cm in 0.4 seconds"), UnderwaterCruise, 105., 1.5);
    TestEqual(TEXT("Underwater sprint reaches 3.5 times cruise speed"), HeldUnderwaterSprint, 367.5, 1.5);
    TestEqual(TEXT("Releasing Shift restores cruising speed"), ReleasedSprint, UnderwaterCruise, 3.);
    AddInfo(FString::Printf(TEXT("Distance in 0.4 s at cruise and sprint: surface %.0f/%.0f cm, underwater %.0f/%.0f cm"),
        SurfaceCruise, SurfaceSprint, UnderwaterCruise, UnderwaterSprint));

    Key(EKeys::SpaceBar, true);
    Advance(300);
    TestEqual(TEXT("Space returns the skipper to the surface"), Explorer.DepthM(), 0.f);
    Tap(EKeys::C);
    Advance(48);
    TestTrue(TEXT("A fresh dive takes priority over the Space key still held after surfacing"),
        Explorer.DepthM() > .5f);
    const float AfterDuckDive = Explorer.DepthM();
    Key(EKeys::RightControl, true);
    Advance(75);
    const float AfterHeldDive = Explorer.DepthM();
    TestTrue(TEXT("Holding Ctrl continues the dive past the initial stroke"),
        AfterHeldDive > AfterDuckDive + 1.f);

    Key(EKeys::SpaceBar, false);
    Key(EKeys::SpaceBar, true);
    Advance(78);
    TestTrue(TEXT("A fresh press of Space takes the swimmer back toward the surface"),
        Explorer.DepthM() < AfterHeldDive - .5f);
    Key(EKeys::RightControl, false);
    Key(EKeys::SpaceBar, false);

    // Lower a test shelf within the wading hysteresis to leave the player
    // standing in deep enough water to dive without first walking farther out.
    AActor* ShelfActor = World->SpawnActor<AActor>();
    if (TestNotNull(TEXT("Wading test shelf"), ShelfActor))
    {
        const FVector Eye = Explorer.GetComponentLocation();
        const double Water = Yacht->RenderedSurfaceHeightM(FVector2D(Eye) * .01) * 100.;
        auto* Shelf = NewObject<UBoxComponent>(ShelfActor);
        ShelfActor->SetRootComponent(Shelf);
        Shelf->SetBoxExtent({300, 300, 20});
        Shelf->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
        Shelf->SetCollisionResponseToAllChannels(ECR_Ignore);
        Shelf->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
        Shelf->RegisterComponent();
        Shelf->SetWorldLocation({Eye.X, Eye.Y, Water - 115});
        Explorer.SetWorldLocation({Eye.X, Eye.Y, Water + 46});
        Advance(2);
        TestTrue(TEXT("A shallow shelf allows standing"), Explorer.Mode() == ESkipperMode::Shore);

        Shelf->SetWorldLocation({Eye.X, Eye.Y, Water - 153});
        Advance(36);
        TestTrue(TEXT("The skipper is still wading before the dive"), Explorer.Mode() == ESkipperMode::Shore);
        Tap(EKeys::LeftControl);
        Advance(51);
        TestTrue(TEXT("Ctrl starts a dive from deeper wading water"),
            Explorer.Mode() == ESkipperMode::Swim && Explorer.DepthM() > .55f);
        ShelfActor->Destroy();
    }
    if (Explorer.Away()) Tap(EKeys::T);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingVoyageTest, "Sailing.Voyage.WebExplorationAndSignals",
                                 EAutomationTestFlags::ClientContext | EAutomationTestFlags::NonNullRHI |
                                     EAutomationTestFlags::EngineFilter)

bool FSailingVoyageTest::RunTest(const FString& Parameters)
{
    UGameViewportClient* Client = GEngine->GameViewport;
    auto* Player = Client ? Cast<ASailingPlayerController>(Client->GetWorld()->GetFirstPlayerController()) : nullptr;
    auto* Yacht = Player ? Player->GetPawn<ASailingYachtPawn>() : nullptr;
    if (!TestNotNull(TEXT("Play world with a local yacht"), Yacht)) return false;
    auto& Explorer = Yacht->Explorer();
    const auto Tap = [&](FKey Key) { TapKey(*Player, Key); };
    const auto Advance = [&](int Frames) {
        for (int I = 0; I < Frames; ++I)
        {
            Player->PlayerTick(1.f / 60);
            Explorer.Advance(*Yacht, 1.f / 60);
        }
    };
    TestTrue(TEXT("A fresh voyage starts with sound enabled"), Player->Sound().Enabled());
    TestEqual(TEXT("Startup ambience leaves the radio off"), Player->Sound().Station(), -1);
    if (Player->Sound().Enabled()) Tap(EKeys::M);
    Tap(EKeys::J);
    Tap(EKeys::B);
    TestFalse(TEXT("Signal keys do not unmute the game"), Player->Sound().Enabled());
    Tap(EKeys::M);
    Tap(EKeys::J);
    Tap(EKeys::B);
    int RecordedVoices=0;
    TInlineComponentArray<UAudioComponent*> Voices(Player);
    for (UAudioComponent* Voice : Voices)
    {
        auto* Clip=Cast<USoundWave>(Voice->GetSound());
        if (!Clip) continue;
        const FName Name=Clip->GetFName();
        const bool IsMotor=Name==TEXT("MarineDiesel");
        if (!IsMotor && Name!=TEXT("MarineHorn") && Name!=TEXT("ShipBell")) continue;
        ++RecordedVoices;
        TestEqual(TEXT("Only the engine recording loops"),bool(Clip->bLooping),IsMotor);
        TestTrue(TEXT("The recorded clip has audio"),Clip->Duration>1.f);
        if (!IsMotor && Player->GetWorld()->AllowAudioPlayback())
            TestTrue(TEXT("The signal key starts its recorded voice"),Voice->IsPlaying());
    }
    TestEqual(TEXT("All three recorded voices are bound to the player"),RecordedVoices,3);
    Tap(EKeys::M);
    const int64 MutedSamples = Player->Sound().SamplesWritten();
    Tap(EKeys::J);
    Tap(EKeys::B);
    Advance(2);
    TestFalse(TEXT("Signals respect the mute switch"), Player->Sound().Enabled());
    TestEqual(TEXT("The muted mixer stops producing samples"), Player->Sound().SamplesWritten(), MutedSamples);
    Tap(EKeys::Q);
    TestTrue(TEXT("Q opens a chart of the actual placed islands"),
             Player->GetPanel() == ESailingPanel::Chart && Player->ChartView().IslandCount() == 8);
    FSceneViewport* Scene = Client->GetGameViewport();
    if (!TestNotNull(TEXT("Chart viewport"), Scene)) return false;
    const FIntPoint Size = Scene->GetSizeXY();
    const FGeometry Geometry = FGeometry::MakeRoot(FVector2D(Size), FSlateLayoutTransform());
    const TSet<FKey> Buttons{EKeys::LeftMouseButton};
    const FVector2D Middle(Size.X * .5, Size.Y * .5);
    const FVector2D DragEnd = Middle + FVector2D(85, 35);
    const FVector2D OriginalCenter = Player->ChartView().Center;
    Scene->OnMouseButtonDown(Geometry, FPointerEvent(0, Middle, Middle, Buttons, EKeys::LeftMouseButton, 0, {}));
    Scene->OnMouseButtonUp(Geometry, FPointerEvent(0, DragEnd, Middle, Buttons, EKeys::LeftMouseButton, 0, {}));
    TestTrue(TEXT("Dragging pans the chart in world coordinates"), !Player->ChartView().bFollowing &&
             FVector2D::Distance(OriginalCenter, Player->ChartView().Center) > 10);
    const double Scale = Player->ChartView().MetersPerPixel;
    Player->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::MouseWheelAxis, IE_Axis, 1.f));
    TestTrue(TEXT("The scroll wheel changes chart scale"), Player->ChartView().MetersPerPixel < Scale);
    Tap(EKeys::R);
    TestTrue(TEXT("R follows the skipper on the chart"), Player->ChartView().bFollowing);
    Tap(EKeys::N);
    Tap(EKeys::Tab);
    TestTrue(TEXT("Tab opens the equipment panel"), Player->GetPanel() == ESailingPanel::Gear);
    Tap(EKeys::Escape);
    for (int I = 0; I < 4; ++I)
        Tap(EKeys::O);
    TestEqual(TEXT("Four forward selections reach the on-board station"), Player->Sound().Station(), 3);
    Tap(EKeys::M);
    Advance(2);
    TestTrue(TEXT("M activates an actual generated audio buffer"),
             Player->Sound().Enabled() && Player->Sound().SamplesWritten() > 0);
    Tap(EKeys::J);
    Tap(EKeys::B);
    Tap(EKeys::M);
    Tap(EKeys::O);
    TestEqual(TEXT("The radio cycles back to off"), Player->Sound().Station(), -1);
    Tap(EKeys::O);
    SetKey(*Player, EKeys::LeftShift, true);
    Player->PlayerTick(.016f);
    Tap(EKeys::O);
    SetKey(*Player, EKeys::LeftShift, false);
    TestEqual(TEXT("Shift+O on the first station wraps back to the band"), Player->Sound().Station(), 3);
    Tap(EKeys::O);
    TestEqual(TEXT("A released Shift immediately restores forward radio tuning"), Player->Sound().Station(), -1);
    Tap(EKeys::G);
    const ASailingSignal* Green = Player->CurrentSignal();
    if (TestNotNull(TEXT("G stages a signal"), Green))
    {
        TestTrue(TEXT("G selects green"), Green->IsGreen());
        TestTrue(TEXT("The camera cuts to the launch immediately"), Player->GetViewTarget() == Green);
        TestTrue(TEXT("The first frame places the signal on the yacht"), Green->GetActorLocation().Equals(
            Yacht->GetActorTransform().TransformPosition({-380, 165, 291}), 1.));
        TestEqual(TEXT("The rocket has not moved on the opening frame"), Green->Age(), 0.f);
    }
    Yacht->SetEngineRunning(true);
    Yacht->SetThrottle(.65);
    const uint32 BeforeWaterEntry = Explorer.LastWaterEntry().Sequence;
    Tap(EKeys::T);
    TestFalse(TEXT("Leaving a powered yacht cuts the engine"),Yacht->ReadHelm().bEngineOn);
    TestEqual(TEXT("The abandoned throttle is neutral"),Yacht->ReadHelm().Throttle,0.);
    TestTrue(TEXT("Overboard captures the mouse and heaves the yacht to"),
             Explorer.Away() && !Player->bShowMouseCursor && Yacht->ReadHelm().bHoveTo);
    float MaximumEntryDepth = 0;
    bool bContactBeforeSubmersion = false;
    for (int I=0; I<225; ++I)
    {
        Advance(1);
        MaximumEntryDepth = FMath::Max(MaximumEntryDepth,Explorer.DepthM());
        bContactBeforeSubmersion |= Explorer.Mode() == ESkipperMode::Leap &&
                                    Explorer.LastWaterEntry().Sequence > BeforeWaterEntry;
    }
    AddInfo(FString::Printf(TEXT("Overboard entry reached %.2f m"),MaximumEntryDepth));
    TestTrue(TEXT("An unassisted jump carries the eyes about two metres underwater"),
             MaximumEntryDepth>=1.8f && MaximumEntryDepth<=2.5f);
    TestTrue(TEXT("The leap ends in the water"), Explorer.Mode() == ESkipperMode::Swim);
    TestTrue(TEXT("Splash contact occurs before the eyes go underwater"), bContactBeforeSubmersion);
    TestEqual(TEXT("The leap emits one surface impact"), Explorer.LastWaterEntry().Sequence-BeforeWaterEntry, 1u);
    auto& Bubbles = Yacht->EntryBubbles();
    int32 SmallBubbles=0, MediumBubbles=0, LargeBubbles=0;
    for (int32 I=0; I<Bubbles.GetInstanceCount(); ++I)
    {
        FTransform Bubble;
        Bubbles.GetInstanceTransform(I,Bubble,true);
        const double Radius = Bubble.GetScale3D().GetMax()*50.;
        if (Radius<.65) ++SmallBubbles;
        else if (Radius<1.8) ++MediumBubbles;
        else ++LargeBubbles;
    }
    TestTrue(TEXT("Going overboard entrains pinhead, intermediate and large bubbles"),
             SmallBubbles>8 && MediumBubbles>6 && LargeBubbles>2 && Bubbles.GetInstanceCount()<=88);
    TestTrue(TEXT("Bubbles use the optical skin"), Bubbles.GetMaterial(0) && Bubbles.GetMaterial(0)->GetFName()==TEXT("M_EntryBubble"));
    for (int32 I=0; I<300 && Bubbles.IsComponentTickEnabled(); ++I)
        Bubbles.TickComponent(1.f/60,LEVELTICK_All,nullptr);
    TestTrue(TEXT("The entry plume clears completely"), Bubbles.GetInstanceCount()==0 && !Bubbles.IsComponentTickEnabled());
    SetKey(*Player, EKeys::W, true);
    const FVector BeforeSwim = Explorer.GetComponentLocation();
    Advance(36);
    SetKey(*Player, EKeys::W, false);
    TestTrue(TEXT("W swims without advancing the throttle"),
             FVector::Dist2D(BeforeSwim, Explorer.GetComponentLocation()) > 16 && Yacht->ReadHelm().Throttle == 0);
    const float BeforeLook = Explorer.GetComponentRotation().Yaw;
    Player->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::MouseX, IE_Axis, 100));
    TestTrue(TEXT("Captured mouse deltas look around"),
             FMath::Abs(FMath::FindDeltaAngleDegrees(BeforeLook, Explorer.GetComponentRotation().Yaw)) > 10);
    Tap(EKeys::F);
    TestTrue(TEXT("Underwater F switches on the dive torch"), Explorer.TorchOn());
    SetKey(*Player, EKeys::C, true);
    Advance(90);
    SetKey(*Player, EKeys::C, false);
    TestTrue(TEXT("Diving consumes air below the wave surface"),
             Explorer.DepthM() > .65f && Explorer.AirFraction() < 1);
    Tap(EKeys::Q);
    const FVector Frozen = Explorer.GetComponentLocation();
    Advance(15);
    TestTrue(TEXT("The chart releases the cursor and freezes the swimmer"),
             Player->bShowMouseCursor && Frozen.Equals(Explorer.GetComponentLocation()));
    Tap(EKeys::N);
    TestFalse(TEXT("Closing the chart restores first-person mouse capture"), Player->bShowMouseCursor);

    // Enter the shallows on the surveyed Light Cay, then test the real terrain.
    Explorer.SetWorldLocation({27200, -12200, 95});
    Advance(6);
    TestTrue(TEXT("Shallow water becomes walkable shore"), Explorer.Mode() == ESkipperMode::Shore);
    const FVector ShoreStart = Explorer.GetComponentLocation();
    SetKey(*Player, EKeys::W, true);
    SetKey(*Player, EKeys::LeftShift, true);
    Advance(12);
    SetKey(*Player, EKeys::W, false);
    SetKey(*Player, EKeys::LeftShift, false);
    TestTrue(TEXT("The skipper can move on the island"),
             FVector::Dist2D(ShoreStart, Explorer.GetComponentLocation()) > 10);
    // Let the last downhill stride settle before jumping from rest.
    Advance(26);
    const double Standing = Explorer.GetComponentLocation().Z;
    Tap(EKeys::SpaceBar);
    Advance(7);
    AddInfo(FString::Printf(TEXT("Jump height change %.2f cm"), Explorer.GetComponentLocation().Z - Standing));
    TestTrue(TEXT("Space jumps from the ground"), Explorer.GetComponentLocation().Z > Standing + 10);
    Tap(EKeys::T);
    Tap(EKeys::T);
    Advance(210);
    FVector Ladder = Yacht->GetActorTransform().TransformPosition({-542, 229, 20});
    const auto Sea = Yacht->SeaFrame();
    Ladder.Z = Sailing::SampleSea(FVector2D(Ladder) * .01, Sea.TimeS, 0, Sea.Scale).HeightM * 100 + 15;
    Explorer.SetWorldLocation(Ladder);
    Advance(1);
    Tap(EKeys::E);
    TestTrue(TEXT("E boards at the actual stern steps"),
             Explorer.Mode() == ESkipperMode::Deck &&
                 Yacht->GetActorTransform().InverseTransformPosition(Explorer.GetComponentLocation()).Z > 150);
    const FVector DeckStart = Explorer.GetComponentLocation();
    SetKey(*Player, EKeys::W, true);
    Advance(14);
    SetKey(*Player, EKeys::W, false);
    TestTrue(TEXT("Deck walking follows the yacht frame"),
             Explorer.Mode() == ESkipperMode::Deck && FVector::Dist2D(DeckStart, Explorer.GetComponentLocation()) > 12);
    Tap(EKeys::E);
    TestTrue(TEXT("E takes the nearby helm and releases the mouse"),
             !Explorer.Away() && Player->bShowMouseCursor && !Yacht->ReadHelm().bHoveTo);
    if (Explorer.Away()) Tap(EKeys::T);
    FString Shots;
    FParse::Value(FCommandLine::Get(), TEXT("SailingVoyageShots="), Shots);
    const bool bLive = FParse::Param(FCommandLine::Get(), TEXT("SailingLiveRadioCheck"));
    if (!Shots.IsEmpty() || bLive) ADD_LATENT_AUTOMATION_COMMAND(FInspectVoyage(*Player, *this, Shots, bLive));
    return true;
}
#endif
