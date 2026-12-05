#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Audio.h"
#include "AudioDevice.h"
#include "AudioDeviceManager.h"
#include "Editor.h"
#include "Components/AudioComponent.h"
#include "Engine/Level.h"
#include "Engine/LevelStreaming.h"
#include "Sound/SoundWave.h"
#include "Sound/SoundSubmix.h"
#include "UObject/StrongObjectPtr.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "ISubmixBufferListener.h"
#include "Misc/AutomationTest.h"
#include "Settings/LevelEditorMiscSettings.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "SailingExplorer.h"
#include "SailingMegaIsland.h"
#include "SailingMeridianAudio.h"
#include "SailingPlayerController.h"
#include "SailingTrial.h"
#include "SailingVoyageSound.h"
#include "Sound/AudioVolume.h"
#include "Tests/AutomationEditorCommon.h"

namespace
{
class FMeridianMasterProbe final : public ISubmixBufferListener
{
public:
    FCriticalSection Lock;
    TArray<int16> Samples;
    float Peak=0;
    int32 Channels=0,Rate=0;
    void OnNewSubmixBuffer(const USoundSubmix*,float* Data,int32 Count,int32 NumChannels,int32 SampleRate,double) override
    {
        FScopeLock Guard(&Lock);Channels=NumChannels;Rate=SampleRate;
        if (Samples.Num()+Count>SampleRate*NumChannels*90) return;
        for (int32 I=0;I<Count;++I)
        {
            if (!FMath::IsFinite(Data[I])) { Peak=2;continue; }
            Peak=FMath::Max(Peak,FMath::Abs(Data[I]));
            Samples.Add(int16(FMath::RoundToInt(FMath::Clamp(Data[I],-1.f,1.f)*32767.f)));
        }
    }
};

class FVisitMeridianMix final : public IAutomationLatentCommand
{
public:
    explicit FVisitMeridianMix(FAutomationTestBase& T) : Test(T),Started(FPlatformTime::Seconds()) {}
    bool Update() override
    {
        using namespace Sailing::Meridian;
        UWorld* World=GEditor->PlayWorld;
        const double Wall=FPlatformTime::Seconds();
        if (Wall-Started>180.) { Test.AddError(TEXT("Timed out waiting for playable Meridian and its audio device"));return true; }
        auto* PC=World ? Cast<ASailingPlayerController>(World->GetFirstPlayerController()) : nullptr;
        auto* Yacht=PC ? PC->GetPawn<ASailingYachtPawn>() : nullptr;
        if (Wall>=NextStatus)
        {
            FVector Ear=FVector::ZeroVector,Front,Right;
            if (PC) PC->GetAudioListenerPosition(Ear,Front,Right);
            UE_LOG(LogTemp,Display,TEXT("Meridian tour stage %d, controller %s, listener %s, mixer %d"),Stage,*GetNameSafe(PC),*Ear.ToCompactString(),World && World->GetAudioDevice() ? 1 : 0);
            NextStatus=Wall+15.;
        }
        if (!Yacht || !Yacht->Meridian()) return false;
        auto* City=Yacht->Meridian();
        auto* Audio=City->IslandAudio();
        if (Stage<0)
        {
            PC->Sound().SetEnabled(true);
            if (!Yacht->Explorer().Away()) Yacht->ToggleExplorer();
            Yacht->Explorer().Arrive(*Yacht,At({-258,-349},2.55),true);
            World->Exec(World,TEXT("stat audio"));
            Stage=0;return false;
        }
        if (!Audio->Ready() || !World->GetAudioDevice()) return false;
        auto Device=World->GetAudioDevice();
        if (!Meter)
        {
            // The native acoustic sublevel can finish streaming after the sound bank.
            const ULevel* RoomLevel=nullptr;
            for (const ULevelStreaming* Stream : World->GetStreamingLevels())
                if (Stream && Stream->IsLevelVisible() && Stream->GetWorldAssetPackageName().Contains(TEXT("MeridianAcoustics")))
                    RoomLevel=Stream->GetLoadedLevel();
            if (!RoomLevel) return false;
            int32 Volumes=0;
            for (const AActor* Actor : RoomLevel->Actors)
                if (Actor && Actor->IsA<AAudioVolume>()) ++Volumes;
            // Offscreen editor windows never acquire foreground audio focus.
            auto* Settings=GetMutableDefault<ULevelEditorMiscSettings>();
            bBackgroundAudio=Settings->bAllowBackgroundAudio;
            Settings->bAllowBackgroundAudio=true;
            FAudioDeviceManager::Get()->SetSoloDevice(Device.GetDeviceID());
            Device->SetTransientPrimaryVolume(PC->Sound().Volume(ESailingAudioBus::Master));
            Meter=MakeShared<FMeridianMasterProbe,ESPMode::ThreadSafe>();
            Meter->Samples.Reserve(48000*2*48);
            Device->RegisterSubmixBufferListener(Meter.ToSharedRef(),Device->GetMainSubmixObject());
            Test.TestEqual(TEXT("Six native acoustic volumes are present in the playable world"),Volumes,6);
            Next=Wall+1.5;return false;
        }
        MaxVoices=FMath::Max(MaxVoices,Device->GetNumActiveSources());
        if (Wall<Next) return false;
        if (Stage<12)
        {
            const FVector2D Stops[]={{211,63},{15,-365},{-258,-355},{-178,-125},{27,558},{-782,-60},
                {-322,-265},{-353,-205},{183,-51},{-62,-109},{454,-86},{-259,-77}};
            FVector Pos=At(Stops[Stage],FMath::Max(1.05,SampleCoast(OriginM+Stops[Stage]).GroundM+.03)+.11);
            Yacht->Explorer().Arrive(*Yacht,Pos,true);
            if (Stage>=6)
            {
                const bool bContained=City->UnderRoof(Pos+FVector(0,0,130));
                bool bAudio=false;
                for (TActorIterator<AAudioVolume> I(World);I;++I)
                    if (I->EncompassesPoint(Pos+FVector(0,0,130))) bAudio=true;
                Test.TestTrue(TEXT("Room tone and audio brush contain interior listener"),bContained && bAudio);
            }
            Audio->Step(Pos,Stage%6,.85f);
            if (Stage==1) Audio->Event(TEXT("Pos_CraneHook"),Pos+FVector(75,350,100),.45f);
            if (Stage==4) { Audio->Event(TEXT("Gadget_GrappleCast"),Pos,.28f);Audio->Event(TEXT("Gadget_GrappleCatch"),Pos+FVector(230,100,285),.3f);Audio->SetTraversalAudio(.6f,Pos+FVector(230,100,285),0,Pos); }
            if (Stage==5) Audio->SetTraversalAudio(0,Pos,12,Pos+FVector(0,0,150));
            if (Stage==6) Audio->SetTraversalAudio(0,Pos,0,Pos);
            if (Stage==6) Audio->Event(TEXT("NPC_Greet"),Pos+FVector(100,90,145),.4f);
            if (Stage==9) Audio->Event(TEXT("UI_BigIncome"),{},.4f);
            if (Stage==11) Audio->Event(TEXT("Int_Glasses"),Pos+FVector(120,-140,120),.4f);
            Test.AddInfo(FString::Printf(TEXT("Meridian listening position %d / persistent loops %d / mixer voices %d"),Stage+1,Audio->LiveLoops(),Device->GetNumActiveSources()));
            ++Stage;Next=Wall+2.4;return false;
        }
        Device->UnregisterSubmixBufferListener(Meter.ToSharedRef(),Device->GetMainSubmixObject());
        FAudioDeviceManager::Get()->SetSoloDevice(INDEX_NONE);
        GetMutableDefault<ULevelEditorMiscSettings>()->bAllowBackgroundAudio=bBackgroundAudio;
        FScopeLock Guard(&Meter->Lock);
        Test.TestTrue(TEXT("CoreAudio captured two independent output channels"),Meter->Channels==2);
        Test.TestTrue(TEXT("Master is audible and has headroom"),Meter->Peak>.01f && Meter->Peak<.8913f);
        Test.TestTrue(TEXT("Mixer remains below 29 active sources"),MaxVoices>0 && MaxVoices<=28);
        FString Output;
        if (FParse::Value(FCommandLine::Get(),TEXT("MeridianAudioCapture="),Output) && Meter->Samples.Num()>0)
        {
            TArray<uint8> Wave;SerializeWaveFile(Wave,reinterpret_cast<const uint8*>(Meter->Samples.GetData()),Meter->Samples.Num()*2,Meter->Channels,Meter->Rate);
            Test.TestTrue(TEXT("Stereo master capture written"),FFileHelper::SaveArrayToFile(Wave,*Output));
        }
        Test.AddInfo(FString::Printf(TEXT("Meridian master %.1f dBFS, %d Hz, %d voices peak"),20.f*FMath::LogX(10.f,Meter->Peak),Meter->Rate,MaxVoices));
        return true;
    }
private:
    FAutomationTestBase& Test;
    double Started=0,Next=0,NextStatus=0;
    int32 Stage=-1,MaxVoices=0;
    bool bBackgroundAudio=false;
    TSharedPtr<FMeridianMasterProbe,ESPMode::ThreadSafe> Meter;
};
// A separate observation bus hears only the measured mono prop after UE's spatial
// processing. The real district mix keeps playing on the ordinary master.
class FMeasureMeridianSpace final : public IAutomationLatentCommand
{
public:
    explicit FMeasureMeridianSpace(FAutomationTestBase& T) : Test(T) {}
    bool Update() override
    {
        using namespace Sailing::Meridian;
        UWorld* World=GEditor->PlayWorld;
        auto* PC=World ? Cast<ASailingPlayerController>(World->GetFirstPlayerController()) : nullptr;
        auto* Yacht=PC ? PC->GetPawn<ASailingYachtPawn>() : nullptr;
        if (!Yacht || !World->GetAudioDevice()) { Test.AddError(TEXT("The acoustic probe needs the live PIE device"));return true; }
        auto Device=World->GetAudioDevice();
        const double Now=FPlatformTime::Seconds();
        if (Now<Next) return false;
        if (Stage==-1)
        {
            auto* Settings=GetMutableDefault<ULevelEditorMiscSettings>();
            PreviousBackground=Settings->bAllowBackgroundAudio;
            Settings->bAllowBackgroundAudio=true;
            FAudioDeviceManager::Get()->SetSoloDevice(Device.GetDeviceID());
            const FVector2D Outside(-307.35,-262.);
            Yacht->Explorer().Arrive(*Yacht,At(Outside,SampleCoast(OriginM+Outside).GroundM+.1),true);
            Bus.Reset(NewObject<USoundSubmix>());
            Bus->bAutoDisable=false;
            Device->RegisterSoundSubmix(Bus.Get(),true);
            Meter=MakeShared<FMeridianMasterProbe,ESPMode::ThreadSafe>();
            Device->RegisterSubmixBufferListener(Meter.ToSharedRef(),*Bus);
            Voice.Reset(NewObject<UAudioComponent>(Yacht));
            Voice->bAutoActivate=false;
            Voice->SetSound(LoadObject<USoundWave>(nullptr,TEXT("/Game/Audio/MegaIsland/Spatial/SW_Pos_HVAC_Mono_Loop")));
            Voice->SetVolumeMultiplier(.6f);
            Voice->RegisterComponent();
            Next=Now+1.;Stage=0;return false;
        }
        if (Stage>0)
        {
            Voice->Stop();
            FScopeLock Guard(&Meter->Lock);
            const int32 Last=Meter->Samples.Num();
            const int32 First=FMath::Max(0,Last-48000);
            double L=0.,R=0.;
            for (int32 I=First;I+1<Last;I+=2)
            {
                L+=FMath::Square(Meter->Samples[I]/32768.);
                R+=FMath::Square(Meter->Samples[I+1]/32768.);
            }
            Energy[Stage-1]={L/FMath::Max(1,(Last-First)/2),R/FMath::Max(1,(Last-First)/2)};
            Meter->Samples.Reset();
        }
        if (Stage==4)
        {
            Device->UnregisterSubmixBufferListener(Meter.ToSharedRef(),*Bus);
            Voice->DestroyComponent();Device->UnregisterSoundSubmix(Bus.Get(),true);
            FAudioDeviceManager::Get()->SetSoloDevice(INDEX_NONE);
            GetMutableDefault<ULevelEditorMiscSettings>()->bAllowBackgroundAudio=PreviousBackground;
            const auto DB=[](double A,double B){ return 10.*FMath::LogX(10.,FMath::Max(A,1.e-15)/FMath::Max(B,1.e-15)); };
            const double Left=DB(Energy[0].X,Energy[0].Y),Right=DB(Energy[1].Y,Energy[1].X);
            const double Wall=DB(Energy[3].X+Energy[3].Y,Energy[2].X+Energy[2].Y);
            Test.AddInfo(FString::Printf(TEXT("Meridian acoustic probe: left %.2f dB, right %.2f dB, office wall %.2f dB"),Left,Right,Wall));
            Test.TestTrue(TEXT("Mono emitter pans towards each side of the listener"),Left>3. && Right>3.);
            Test.TestTrue(TEXT("Office wall attenuates an otherwise equidistant source"),Wall< -2.5);
            return true;
        }
        FVector Eye,Front,Right;
        PC->GetAudioListenerPosition(Eye,Front,Right);
        // Look along the wall so the two lateral trials also have unobstructed paths.
        if (Stage==0)
        {
            PC->SetAudioListenerOverride(nullptr,Eye,FRotator(0,180,0));
            Front=FVector(-1,0,0);Right=FVector(0,-1,0);
        }
        const FVector Offset=Stage==0 ? -Right : Stage==1 ? Right : Stage==2 ? FVector(1,0,0) : FVector(-1,0,0);
        const FVector Source=Eye+Offset*350.;
        FHitResult Block;
        FCollisionQueryParams Query(SCENE_QUERY_STAT(MeridianAcousticProbe),false,Yacht);
        const bool Hit=World->LineTraceSingleByChannel(Block,Eye,Source,ECC_Visibility,Query);
        Test.TestTrue(TEXT("Spatial listening path agrees with the office geometry"),Hit==(Stage==3));
        Voice->SetWorldLocation(Source);
        Voice->SetSubmixSend(Bus.Get(),1.f);
        Voice->Play(0.);
        ++Stage;Next=Now+1.65;
        if (Stage==4) bFinalListenerOverride=true;
        return false;
    }
    ~FMeasureMeridianSpace()
    {
        if (bFinalListenerOverride && GEditor && GEditor->PlayWorld)
            if (auto* PC=GEditor->PlayWorld->GetFirstPlayerController()) PC->ClearAudioListenerOverride();
    }
private:
    FAutomationTestBase& Test;
    TStrongObjectPtr<UAudioComponent> Voice;
    TStrongObjectPtr<USoundSubmix> Bus;
    TSharedPtr<FMeridianMasterProbe,ESPMode::ThreadSafe> Meter;
    FVector2D Energy[4]={};
    double Next=0;
    int32 Stage=-1;
    bool PreviousBackground=false,bFinalListenerOverride=false;
};

}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMeridianAudioPIE,"Sailing.Meridian.AudioPIE",EAutomationTestFlags::EditorContext | EAutomationTestFlags::NonNullRHI | EAutomationTestFlags::EngineFilter)
bool FMeridianAudioPIE::RunTest(const FString&)
{
    if (!FParse::Param(FCommandLine::Get(),TEXT("SailingMeridianVolatile"))) { AddInfo(TEXT("Use -SailingMeridianVolatile to run the isolated listening tour"));return true; }
    ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
    ADD_LATENT_AUTOMATION_COMMAND(FVisitMeridianMix(*this));
    ADD_LATENT_AUTOMATION_COMMAND(FMeasureMeridianSpace(*this));
    ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
    return true;
}
#endif
