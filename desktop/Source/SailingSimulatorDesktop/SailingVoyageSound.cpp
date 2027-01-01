#include "SailingVoyageSound.h"
#include "SailingMeridianAudio.h"
#include "AudioDevice.h"
#include "SailingLocalization.h"

#include "Components/AudioComponent.h"
#include "GameFramework/PlayerController.h"
#include "UObject/ConstructorHelpers.h"
#include "MediaPlayer.h"
#include "MediaSoundComponent.h"
#include "Misc/ConfigCacheIni.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundWaveProcedural.h"
#include "TimerManager.h"
#include "SailingExplorer.h"
#include "SailingJetSki.h"
#include "SailingMegaIsland.h"
#include "SailingMarineTraffic.h"
#include "Components/StaticMeshComponent.h"
#include "SailingMusicLibrary.h"
#include "SailingPlayerController.h"
#include "SailingTrial.h"
#include "SailingViewportClient.h"
#include "SailingVoyageSession.h"
#include "SailingWeather.h"

namespace
{
// Indexed by the surface of the actual contact, in USailingExplorer::EFootSurface order.
constexpr struct FStepSound { const TCHAR* Name; float Gain, LowPass; } StepSounds[] = {
    {TEXT("Deck"),    .16f, 6900.f}, {TEXT("Wood"),    .18f, 7400.f},
    {TEXT("Sand"),    .16f, 5400.f}, {TEXT("WetSand"), .16f, 4600.f},
    {TEXT("Grass"),   .15f, 6200.f}, {TEXT("Rock"),    .16f, 7200.f},
    {TEXT("Water"),   .17f, 5800.f}, {TEXT("Asphalt"), .16f, 7500.f},
    {TEXT("Tile"),    .14f, 7200.f}, {TEXT("Metal"),   .14f, 8100.f}
};
static_assert(UE_ARRAY_COUNT(StepSounds) == int32(USailingExplorer::EFootSurface::Count));
constexpr int Rate = 24000, Block = 1024;
constexpr int BufferedBlocks = 5;
constexpr float RadioGain = .43f;
constexpr double ImpactRadiusM = 365.;
constexpr double WhaleQuietRadiusM = 100.;
constexpr double WhaleFullVolumeM = 125.;
constexpr float FirstWhaleCallDelayS = .65f;
constexpr int32 BandStation = 3, LocalStation = 4;
const TCHAR* const SoundSection = TEXT("Sailing.Sound");
const TCHAR* const MixKeys[] = {TEXT("Music"), TEXT("World"), TEXT("Engine"), TEXT("Master"), TEXT("Ambience"), TEXT("Effects"), TEXT("People"), TEXT("Interface")};
static_assert(UE_ARRAY_COUNT(MixKeys) == int32(ESailingAudioBus::Count));
const TCHAR* const Stations[] = {TEXT("SomaFM · Groove Salad"), TEXT("SomaFM · Underground 80s"),
                                 TEXT("SomaFM · Heavyweight Reggae"), TEXT("Onboard shanty band")};
const TCHAR* const Channels[] = {TEXT("groovesalad"), TEXT("u80s"), TEXT("reggae")};
const TCHAR* const Servers[] = {TEXT("ice2"), TEXT("ice4"), TEXT("ice1"), TEXT("ice")};
float SinTone(double Phase)
{
    return FMath::Sin(UE_DOUBLE_TWO_PI * Phase);
}
} // namespace

USailingVoyageSound::USailingVoyageSound()
{
    PrimaryComponentTick.bCanEverTick = true;
    PrimaryComponentTick.bStartWithTickEnabled = false;
    PrimaryComponentTick.bTickEvenWhenPaused = true;
    static ConstructorHelpers::FObjectFinder<USoundWave> Motor(TEXT("/Game/Coastal/Audio/MarineDiesel"));
    static ConstructorHelpers::FObjectFinder<USoundWave> Typhon(TEXT("/Game/Coastal/Audio/MarineHorn"));
    static ConstructorHelpers::FObjectFinder<USoundWave> Chime(TEXT("/Game/Coastal/Audio/ShipBell"));
    static ConstructorHelpers::FObjectFinder<USoundWave> Splash(TEXT("/Game/Coastal/Audio/WhaleImpact"));
    static ConstructorHelpers::FObjectFinder<USoundWave> Ambience(TEXT("/Game/Coastal/Audio/UnderwaterAmbience"));
    static ConstructorHelpers::FObjectFinder<USoundWave> WhaleSong(TEXT("/Game/Coastal/Audio/UnderwaterWhaleSong"));
    static ConstructorHelpers::FObjectFinder<USoundWave> WhaleHaunting(TEXT("/Game/Coastal/Audio/UnderwaterWhaleHaunting"));
    static ConstructorHelpers::FObjectFinder<USoundWave> WhaleCreepy(TEXT("/Game/Coastal/Audio/UnderwaterWhaleCreepy"));
    static ConstructorHelpers::FObjectFinder<USoundWave> JetSki(TEXT("/Game/Coastal/Audio/JetSkiEngine"));
    static ConstructorHelpers::FObjectFinder<USoundWave> Banner(TEXT("/Game/Coastal/Audio/BannerEngine"));
    static ConstructorHelpers::FObjectFinder<USoundWave> Stunt(TEXT("/Game/Coastal/Audio/AerobaticEngine"));
    static ConstructorHelpers::FObjectFinder<USoundWave> Outboard(TEXT("/Game/Coastal/Audio/Outboard"));
    static ConstructorHelpers::FObjectFinder<USoundWave> Fluke(TEXT("/Game/Coastal/Audio/Fluke"));
    static ConstructorHelpers::FObjectFinder<USoundWave> Spout(TEXT("/Game/Coastal/Audio/Spout"));
    DieselRecording = Motor.Object;
    HornRecording = Typhon.Object;
    BellRecording = Chime.Object;
    WhaleRecording = Splash.Object;
    UnderwaterRecording = Ambience.Object;
    JetSkiRecording = JetSki.Object;
    BannerRecording=Banner.Object;
    StuntRecording=Stunt.Object;
    OutboardRecording=Outboard.Object;
    FlukeRecording=Fluke.Object;
    SpoutRecording=Spout.Object;
    for (USoundWave* Call : {WhaleSong.Object, WhaleHaunting.Object, WhaleCreepy.Object})
        if (Call) UnderwaterCalls.Add(Call);
    const auto LoadBank = [this](FFootstepBank& Bank, const FString& Prefix, int32 Count)
    {
        Bank.First = FootstepRecordings.Num();
        for (int32 Variant = 1; Variant <= Count; ++Variant)
        {
            const FString Path = Count == 1 ? Prefix : Prefix + FString::Printf(TEXT("%02d"), Variant);
            const ConstructorHelpers::FObjectFinder<USoundWave> Step(*Path);
            if (Step.Object) FootstepRecordings.Add(Step.Object);
        }
        Bank.Count = FootstepRecordings.Num() - Bank.First;
    };
    for (const auto& Surface : StepSounds)
    {
        const FString Root = TEXT("/Game/Coastal/Audio/Footsteps/");
        LoadBank(WalkBanks.AddDefaulted_GetRef(), Root + TEXT("Walk_") + Surface.Name + TEXT("_"), 6);
        LoadBank(RunBanks.AddDefaulted_GetRef(), Root + TEXT("Run_") + Surface.Name + TEXT("_"), 6);
    }
    // Residents share the recordings but never draw from the player's shuffle.
    ResidentBanks = WalkBanks;
    const struct { const TCHAR* Prefix; int32 Count; } Banks[] = {
        {TEXT("/Game/Coastal/Audio/Swim_"), 6},
        {TEXT("/Game/Coastal/Audio/Sprint_"), 6},
        {TEXT("/Game/Coastal/Audio/Dive_"), 6},
        {TEXT("/Game/Coastal/Audio/Kick_"), 6},
        {TEXT("/Game/Coastal/Audio/WaterEntry"), 1},
        {TEXT("/Game/Coastal/Audio/LiftWater"), 1},
        {TEXT("/Game/Coastal/Audio/Exhale"), 1}
    };
    static_assert(UE_ARRAY_COUNT(Banks) == int32(EFootstepSample::Count));
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(Banks); ++Index)
        LoadBank(FootstepBanks[Index], Banks[Index].Prefix, Banks[Index].Count);
    FootstepRandom.GenerateNewSeed();
}

void USailingVoyageSound::LoadPreferences()
{
    bool bSoundOn = true;
    GConfig->GetBool(SoundSection, TEXT("Enabled"), bSoundOn, GGameUserSettingsIni);
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(MixKeys); ++Index)
    {
        float Level = 1.f;
        GConfig->GetFloat(SoundSection, MixKeys[Index], Level, GGameUserSettingsIni);
        Levels[Index] = FMath::IsFinite(Level) ? FMath::Clamp(Level, 0.f, 1.f) : 1.f;
    }
#if PLATFORM_MAC
    if (!Sailing::IsTitleWorld(GetWorld())) LocalMusic = MakeShared<FSailingMusicLibrary>();
#endif
    SetEnabled(bSoundOn);
    UpdateVoiceVolumes();
}

void USailingVoyageSound::SavePreferences() const
{
    GConfig->SetBool(SoundSection, TEXT("Enabled"), bEnabled, GGameUserSettingsIni);
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(MixKeys); ++Index)
        GConfig->SetFloat(SoundSection, MixKeys[Index], Levels[Index], GGameUserSettingsIni);
    GConfig->Flush(false, GGameUserSettingsIni);
}

void USailingVoyageSound::Toggle()
{
    SetEnabled(!bEnabled);
    SavePreferences();
}

void USailingVoyageSound::SetVolume(ESailingAudioBus Bus, float Level)
{
    const int32 Index = int32(Bus);
    Levels[Index] = FMath::Clamp(Level, 0.f, 1.f);
    GConfig->SetFloat(SoundSection, MixKeys[Index], Levels[Index], GGameUserSettingsIni);
    UpdateVoiceVolumes();
}

void USailingVoyageSound::UpdateVoiceVolumes()
{
    const float World = Volume(ESailingAudioBus::World), Engine = Volume(ESailingAudioBus::Engine);
    const float Music = Volume(ESailingAudioBus::Music);
    if (GetWorld()) if (auto Device=GetWorld()->GetAudioDevice()) Device->SetTransientPrimaryVolume(
        (ReadyToPlay() || (bEnabled && Sailing::IsTitleWorld(GetWorld()))) ? Volume(ESailingAudioBus::Master) : 0.f);
    if (SurfaceWhale) SurfaceWhale->SetVolumeMultiplier(SurfaceGain*World);
    if (Horn) Horn->SetVolumeMultiplier(.50f * World);
    if (Bell) Bell->SetVolumeMultiplier(.68f * World);
    if (Whale) Whale->SetVolumeMultiplier(WhaleImpactVolume());
    for (int32 Index = 0; Index < FootstepVoices.Num(); ++Index)
        FootstepVoices[Index]->SetVolumeMultiplier(FootstepGains[Index] * World * Volume(ESailingAudioBus::Effects));
    const float WhaleMix = ImmersionGain * OffshoreWhaleGain * World;
    if (UnderwaterBed) UnderwaterBed->SetVolumeMultiplier(.19f * WhaleMix);
    if (UnderwaterWhale) UnderwaterWhale->SetVolumeMultiplier(.29f * WhaleMix);
    if (Diesel) Diesel->SetVolumeMultiplier(DieselGain * Engine);
    if (JetSkiVoice) JetSkiVoice->SetVolumeMultiplier(JetSkiGain * Engine);
    if (AircraftVoice) AircraftVoice->SetVolumeMultiplier(AircraftGain * World);
    if (Radio) Radio->SetVolumeMultiplier(RadioGain * Music);
#if PLATFORM_MAC
    if (LocalMusic) LocalMusic->SetVolume(.72f * Music * Volume(ESailingAudioBus::Master));
#endif
}

UAudioComponent* USailingVoyageSound::MakeVoice(USoundWave* Recording, FName Name)
{
    auto* Voice = NewObject<UAudioComponent>(GetOwner(), Name);
    Voice->bAutoActivate = false;
    Voice->bAllowSpatialization = false;
    Voice->SetSound(Recording);
    Voice->RegisterComponent();
    return Voice;
}

void USailingVoyageSound::StartSpeaker()
{
    if (!Speaker)
    {
        Speaker = MakeVoice(nullptr);
        Diesel = MakeVoice(DieselRecording);
        Horn = MakeVoice(HornRecording);
        Bell = MakeVoice(BellRecording);
        for (int32 Index = 0; Index < FootstepVoiceCount; ++Index)
        {
            auto* Voice = MakeVoice(nullptr, FName(TEXT("SkipperFootstepVoice"), Index));
            FSoundAttenuationSettings Close;
            Close.bAttenuate = Close.bSpatialize = false;
            Voice->AdjustAttenuation(Close);
            FootstepVoices.Add(Voice);
        }
        if (WhaleRecording)
        {
            Whale = MakeVoice(WhaleRecording, TEXT("WhaleImpactVoice"));
            Whale->bAllowSpatialization = true;
            FSoundAttenuationSettings Attenuation;
            // The component pans in 3D. A second engine rolloff would defeat the gain floor.
            Attenuation.bSpatialize = true;
            Attenuation.bAttenuate = Attenuation.bAttenuateWithLPF = false;
            Whale->AdjustAttenuation(Attenuation);
        }
        PCM.SetNumUninitialized(Block);
        UpdateVoiceVolumes();
    }
    // A fresh buffer avoids the render thread draining or resetting the next
    // session's samples while the previous playback is stopping.
    Wave = NewObject<USoundWaveProcedural>(this);
    Wave->SetSampleRate(Rate);
    Wave->NumChannels = 1;
    Wave->Duration = INDEFINITELY_LOOPING_DURATION;
    Wave->SoundGroup = SOUNDGROUP_Default;
    Speaker->SetSound(Wave);
    for (int32 I = 0; I < BufferedBlocks; ++I) FillBlock(0, 1, 0);
    Speaker->Play();
    NextSpeakerStart = FPlatformTime::Seconds() + .5;
}

void USailingVoyageSound::StartPlayback()
{
    const auto* Viewport=Cast<USailingViewportClient>(GetWorld()->GetGameViewport());
    if (Viewport && Viewport->IsStartupLoading()) return;
    bPlaybackStarted=true;
    const auto* Player=Cast<APlayerController>(GetOwner());
    if (const auto* Yacht=Player ? Player->GetPawn<ASailingYachtPawn>() : nullptr)
    {
        LastFootfall=Yacht->Explorer().LastFootfall().Sequence;
        LastSwimStroke=Yacht->Explorer().SwimStrokeSequence();
        LastEntry=Yacht->Explorer().LastWaterEntry().Sequence;
        LastBreath=Yacht->Explorer().SwimBreathSequence();
    }
    StartSpeaker();
    UpdateVoiceVolumes();
    ApplyStation();
}

void USailingVoyageSound::SetEnabled(bool bEnable)
{
    if (bEnabled == bEnable) return;
    bEnabled = bEnable;
    const bool bMenu = Sailing::IsTitleWorld(GetWorld());
    SetComponentTickEnabled(bEnable && !bMenu);
    if (bMenu)
    {
        UpdateVoiceVolumes();
        return;
    }
    if (bEnabled)
    {
        StartPlayback();
        return;
    }
    bPlaybackStarted=false;
    UpdateVoiceVolumes();
    ApplyStation();
    if (Speaker)
    {
        Speaker->Stop();
        Diesel->Stop();
        Horn->Stop();
        Bell->Stop();
        GetWorld()->GetTimerManager().ClearTimer(WhaleDelay);
        if (Whale) Whale->Stop();
        if (UnderwaterBed) UnderwaterBed->Stop();
        if (UnderwaterWhale) UnderwaterWhale->Stop();
        if (JetSkiVoice) JetSkiVoice->Stop();
        if (AircraftVoice) AircraftVoice->Stop();
        for (UAudioComponent* Voice : TrafficVoices) if (Voice) Voice->Stop();
        if (SurfaceWhale) SurfaceWhale->Stop();
        DieselLoad=CraftLoad=0.f;
        for (UAudioComponent* Voice : FootstepVoices)
            Voice->Stop();
        for (float& Gain : FootstepGains) Gain = 0.f;
        ImmersionGain = 0;
        OffshoreWhaleGain = 0;
        bUnderwater = false;
        CityAudio={};
        Crackle=VoiceBand=0;
        BurstStart = -1000000;
    }
}

void USailingVoyageSound::Tune(int Direction)
{
#if PLATFORM_MAC
    const int32 Last = LocalMusic && LocalMusic->Count() > 0 ? LocalStation : BandStation;
#else
    constexpr int32 Last = BandStation;
#endif
    if (Direction < 0) Selected = Selected <= 0 ? Last : Selected - 1;
    else Selected = Selected == Last ? -1 : Selected + 1;
    ApplyStation();
}

#if PLATFORM_MAC
bool USailingVoyageSound::IsLocalStation() const { return Selected == LocalStation; }

bool USailingVoyageSound::PlayLocalTrack(int32 Track)
{
    if (!LocalMusic || !LocalMusic->Select(Track)) return false;
    Selected = LocalStation;
    ApplyStation();
    return true;
}

void USailingVoyageSound::StopLocalMusic()
{
    if (!IsLocalStation()) return;
    Selected = -1;
    ApplyStation();
}
#endif

void USailingVoyageSound::ApplyStation()
{
    if (Media) Media->Close();
    if (Radio) Radio->Stop();
    Server = 0;
    bExhausted = bStreamStarted = false;
    SongStart = SampleIndex;
#if PLATFORM_MAC
    if (LocalMusic)
    {
        if (IsLocalStation() && LocalMusic->CurrentTrack() == INDEX_NONE) LocalMusic->Select(0);
        LocalMusic->SetActive(ReadyToPlay() && IsLocalStation());
    }
#endif
    if (!ReadyToPlay() || Selected < 0 || Selected >= UE_ARRAY_COUNT(Channels)) return;
    if (!Media)
    {
        Media = NewObject<UMediaPlayer>(this);
        Media->PlayOnOpen = true;
        Radio = NewObject<UMediaSoundComponent>(GetOwner());
        Radio->bAutoActivate = false;
        Radio->bAllowSpatialization = false;
        Radio->SetMediaPlayer(Media);
        Radio->SetVolumeMultiplier(RadioGain * Volume(ESailingAudioBus::Music));
        Radio->RegisterComponent();
    }
    Radio->Start();
    TryServer();
}

void USailingVoyageSound::TryServer()
{
    bStreamStarted = false;
    Radio->SetEnableEnvelopeFollowing(true);
    Media->Close();
    while (Server < UE_ARRAY_COUNT(Servers))
    {
        const int Candidate = Server++;
        const FString Suffix = Candidate == UE_ARRAY_COUNT(Servers) - 1 ? TEXT("") : TEXT("-128-mp3");
        const FString URL =
            FString::Printf(TEXT("https://%s.somafm.com/%s%s"), Servers[Candidate], Channels[Selected], *Suffix);
        ConnectingSince = FPlatformTime::Seconds();
        if (Media->OpenUrl(URL)) return;
    }
    bExhausted = true;
    Radio->Stop();
}

bool USailingVoyageSound::StreamPlaying() const
{
    return bStreamStarted && Media && Media->IsPlaying();
}

FString USailingVoyageSound::StationLabel() const
{
    using Sailing::Localization::String;
    if (Selected < 0) return String(TEXT("Radio off"));
#if PLATFORM_MAC
    if (IsLocalStation())
    {
        FString Label = String(TEXT("My music"));
        if (const int32 Track = LocalMusic->CurrentTrack(); Track != INDEX_NONE)
            Label += TEXT(" · ") + LocalMusic->Title(Track);
        return bEnabled ? Label : Label + String(TEXT(" · muted"));
    }
#endif
    FString Result = String(Stations[Selected]);
    if (!bEnabled) return Result + String(TEXT(" · muted"));
    if (Selected < UE_ARRAY_COUNT(Channels) && !StreamPlaying())
        Result += String(bExhausted ? TEXT(" · unavailable") : TEXT(" · tuning"));
    return Result;
}

void USailingVoyageSound::Cue(ESailingCue Kind)
{
    if (!ReadyToPlay()) return;
    if (Kind == ESailingCue::Horn)
        Horn->Play();
    else if (Kind == ESailingCue::Bell)
        Bell->Play();
    else if (Kind==ESailingCue::LiftWater)
        PlayFootstep(EFootstepSample::Lift,.21f,.96f,6700.f);
    else if (Kind==ESailingCue::Dig)
        PlayContact(RunBanks[int32(USailingExplorer::EFootSurface::Sand)], .55f, .76f, 7600.f);
    else
        BurstStart = SampleIndex;
}

void USailingVoyageSound::WhaleSurface(FVector Position, bool bBlow, float Strength)
{
    if (!ReadyToPlay() || !Whale || bUnderwater) return;
    if (!SurfaceWhale)
    {
        SurfaceWhale=MakeVoice(nullptr,TEXT("WhaleSurfaceVoice"));
        SurfaceWhale->bAllowSpatialization=true;
        FSoundAttenuationSettings Attenuation;
        Attenuation.bSpatialize = Attenuation.bAttenuate = Attenuation.bAttenuateWithLPF = true;
        Attenuation.AttenuationShapeExtents = FVector(6500., 0., 0.);
        Attenuation.FalloffDistance = 30000.f;
        Attenuation.LPFRadiusMin = 4500.f;
        Attenuation.LPFRadiusMax = 31500.f;
        Attenuation.LPFFrequencyAtMin = 11000.f;
        Attenuation.LPFFrequencyAtMax = 1800.f;
        SurfaceWhale->AdjustAttenuation(Attenuation);
    }
    SurfaceGain=bBlow ? .22f : .23f+.22f*Strength;
    SurfaceWhale->SetSound(bBlow ? SpoutRecording.Get() : FlukeRecording.Get());
    SurfaceWhale->SetWorldLocation(Position);
    SurfaceWhale->SetVolumeMultiplier(SurfaceGain*Volume(ESailingAudioBus::World));
    SurfaceWhale->Play();
}

void USailingVoyageSound::WhaleImpact(FVector Position, float Force)
{
    const auto* Player = Cast<APlayerController>(GetOwner());
    const auto* Yacht=Player ? Player->GetPawn<ASailingYachtPawn>() : nullptr;
    if (!bEnabled || !Whale || !Yacht) return;
    // Moving the chase camera must not move the skipper or the sound delay.
    const double DistanceCm=FVector::Dist(Yacht->WorldFocus(),Position);
    if (DistanceCm > ImpactRadiusM*100.) return;
    Force=FMath::Clamp(Force,0.f,1.f); // Keep the 0.82 peak ceiling even on hard landings.
    Whale->SetWorldLocation(Position);
    WhaleGain = FMath::Lerp(.55f, .82f, Force);
    UpdateImpactMix();
    Whale->SetPitchMultiplier(FMath::Lerp(1.04f, .94f, Force));
    constexpr double SoundSpeedCmS = 34300.;
    const float Delay = FMath::Max(.01, DistanceCm / SoundSpeedCmS);
    GetWorld()->GetTimerManager().SetTimer(WhaleDelay, this, &USailingVoyageSound::PlayWhaleImpact, Delay, false);
}

void USailingVoyageSound::PlayWhaleImpact()
{
    if (!bEnabled || !Whale) return;
    UpdateImpactMix();
    if (Whale->VolumeMultiplier>0.f) Whale->Play();
}

float USailingVoyageSound::ImpactAttenuation(double DistanceM)
{
    if (DistanceM>ImpactRadiusM) return 0.f;
    const double Range=FMath::Max(0.,DistanceM-30.)/105.;
    return float(.30+.70/(1.+Range*Range));
}

float USailingVoyageSound::WhaleImpactVolume() const
{
    const auto* Player = Cast<APlayerController>(GetOwner());
    const auto* Yacht=Player ? Player->GetPawn<ASailingYachtPawn>() : nullptr;
    if (!Whale || !Yacht) return 0.f;
    const double DistanceM=FVector::Distance(Whale->GetComponentLocation(),Yacht->WorldFocus())*.01;
    return WhaleGain*Volume(ESailingAudioBus::World)*ImpactAttenuation(DistanceM);
}

void USailingVoyageSound::UpdateImpactMix()
{
    Whale->SetVolumeMultiplier(WhaleImpactVolume());
    // UE's filter setters only enqueue commands for already active voices.
    // Seed the component as well so delayed playback starts with the right filter.
    if (Whale->bEnableLowPassFilter!=bUnderwater)
    {
        Whale->bEnableLowPassFilter=bUnderwater;
        Whale->LowPassFilterFrequency=2300.f;
        Whale->SetLowPassFilterEnabled(bUnderwater);
        Whale->SetLowPassFilterFrequency(Whale->LowPassFilterFrequency);
    }
}

void USailingVoyageSound::UpdateUnderwater(const ASailingYachtPawn& Yacht, float Depth, float DeltaTime)
{
    const bool bWasUnderwater = bUnderwater;
    // Use two depths so a wave brushing the camera does not restart the sound.
    bUnderwater = Depth >= (bWasUnderwater ? .06f : .22f);
    const bool bEntering = bUnderwater && !bWasUnderwater;
    if (Whale && (Whale->IsPlaying() || bWasUnderwater!=bUnderwater)) UpdateImpactMix();
    if (bEntering)
    {
        if (SurfaceWhale) SurfaceWhale->Stop();
        if (!UnderwaterBed && UnderwaterRecording)
            UnderwaterBed = MakeVoice(UnderwaterRecording, TEXT("UnderwaterAmbienceVoice"));
        if (!UnderwaterWhale && !UnderwaterCalls.IsEmpty())
            UnderwaterWhale = MakeVoice(nullptr, TEXT("UnderwaterWhaleVoice"));
        NextCallIn = FirstWhaleCallDelayS;
    }
    if (!bUnderwater && ImmersionGain <= 0) return;

    const auto* Shore = Yacht.ShoreGeometry();
    const FVector2D ListenerM = FVector2D(Yacht.Explorer().GetComponentLocation()) * .01;
    const double Distance = Shore ? Shore->OffshoreDistanceM(ListenerM, WhaleFullVolumeM) : 0.;
    const float CoastGain = FMath::SmoothStep(WhaleQuietRadiusM, WhaleFullVolumeM, Distance);
    const bool bWasOffshore = OffshoreWhaleGain > 0.f;
    OffshoreWhaleGain = CoastGain;
    ImmersionGain = FMath::FInterpConstantTo(ImmersionGain, bUnderwater ? 1.f : 0.f,
        DeltaTime, bUnderwater ? 1.8f : 2.7f);
    if (!bUnderwater && ImmersionGain <= 0)
    {
        if (UnderwaterBed) UnderwaterBed->SetPaused(true);
        if (UnderwaterWhale) UnderwaterWhale->Stop();
        return;
    }
    // The long Saturn 3 ambience also contains whale song. The separate water noise in FillBlock
    // continues throughout a dive, including when both whale recordings fall silent.
    const float WhaleMix = ImmersionGain * OffshoreWhaleGain * Volume(ESailingAudioBus::World);
    if (UnderwaterBed)
    {
        UnderwaterBed->SetVolumeMultiplier(.19f * WhaleMix);
        if (OffshoreWhaleGain <= 0.f && bWasOffshore)
            UnderwaterBed->SetPaused(true);
        else if (OffshoreWhaleGain > 0.f && bUnderwater && (bEntering || !bWasOffshore))
        {
            UnderwaterBed->SetPaused(false);
            if (!UnderwaterBed->IsPlaying()) UnderwaterBed->Play();
        }
    }
    if (!UnderwaterWhale) return;
    UnderwaterWhale->SetVolumeMultiplier(.29f * WhaleMix);
    if (OffshoreWhaleGain <= 0.f)
    {
        if (UnderwaterWhale->IsPlaying()) UnderwaterWhale->Stop();
        NextCallIn = FirstWhaleCallDelayS;
        return;
    }
    if (!bUnderwater || UnderwaterWhale->IsPlaying()) return;

    NextCallIn -= DeltaTime;
    if (NextCallIn > 0) return;
    UnderwaterWhale->SetSound(UnderwaterCalls[NextWhaleCall]);
    UnderwaterWhale->Play();
    NextWhaleCall = (NextWhaleCall + 1) % UnderwaterCalls.Num();
    NextCallIn = 13.f;
}

// Traffic can pass the listener offshore, outside every island audio zone.
void USailingVoyageSound::UpdateTraffic(const ASailingYachtPawn& Yacht,FVector Ear,float Depth)
{
    const auto& Traffic=Yacht.Traffic();
    const auto Boats=Yacht.Meridian() ? Yacht.Meridian()->RouteBoats() : TConstArrayView<TObjectPtr<UStaticMeshComponent>>();
    const int32 Count=Traffic.ShipCount()+Boats.Num();
    if (TrafficVoices.Num()<Count) TrafficVoices.SetNum(Count);
    const float Bus=Volume(ESailingAudioBus::Engine);
    for (int32 I=0; I<TrafficVoices.Num(); ++I)
    {
        const bool bShip=I<Traffic.ShipCount();
        const int32 Slot=I-Traffic.ShipCount();
        TOptional<FVector> Position;
        if (bShip) Position=Traffic.EnginePosition(I);
        else if (Boats.IsValidIndex(Slot) && IsValid(Boats[Slot]) && Boats[Slot]->IsVisible())
            Position=Boats[Slot]->Bounds.Origin;
        auto& Voice=TrafficVoices[I];
        const float Range=bShip ? 880.f : 190.f;
        const float Distance=Position ? FVector::Distance(Position.GetValue(),Ear)*.01 : Range;
        if (!bEngineAudible || Bus<=0.f || Distance>=Range)
        {
            if (Voice && Voice->IsPlaying() && Voice->GetPlayState()!=EAudioComponentPlayState::FadingOut)
                Voice->FadeOut(.18f,0.f);
            continue;
        }
        if (!Voice)
        {
            Voice=MakeVoice(bShip ? DieselRecording.Get() : OutboardRecording.Get(),
                FName(*FString::Printf(TEXT("TrafficMotor%d"),I)));
            Voice->bAllowSpatialization=true;
            FSoundAttenuationSettings Spatial;
            Spatial.bSpatialize=true;
            Spatial.bAttenuate=false; // distance envelope below, in metres
            Spatial.NonSpatializedRadiusEnd=bShip ? 2000.f : 250.f;
            Voice->AdjustAttenuation(Spatial);
            Voice->SetLowPassFilterEnabled(true);
            Voice->SetPitchMultiplier(bShip ? .62f+.068f*I : .81f+.046f*Slot);
        }
        const float Falloff=(1.f-FMath::SmoothStep(.67f*Range,Range,Distance))/
            (1.f+FMath::Square(Distance/(bShip ? 194.f : 46.f)));
        Voice->SetWorldLocation(*Position);
        Voice->SetVolumeMultiplier(Bus*Falloff*(bShip ? .85f : .56f)/(1.f+.29f*Depth));
        Voice->SetLowPassFilterFrequency((bShip ? 2500.f : 5000.f)/((1.f+1.6f*Depth)*(1.f+2.f*Distance/Range)));
        if (!Voice->IsPlaying() || Voice->GetPlayState()==EAudioComponentPlayState::FadingOut)
            Voice->FadeIn(.32f,1.f,I*.52f);
    }
}

void USailingVoyageSound::UpdateMotors(const ASailingYachtPawn& Yacht, float Depth, float DeltaTime)
{
    const ASailingJetSki* Craft=Yacht.Explorer().MountedJetSki();
    const auto& Helm=Yacht.ReadHelm();
    const float Bus=Volume(ESailingAudioBus::Engine);
    // Let revs build under load and ease back more slowly on throttle release.
    const auto Rev=[DeltaTime](float& Load,float Input)
    {
        const float Target=FMath::Min(1.f,FMath::Abs(Input));
        Load=FMath::Lerp(Load,Target,1.f-FMath::Exp(-DeltaTime*(Target>Load ? 5.8f : 3.4f)));
    };
    if (!Craft && Helm.bEngineOn && bEngineAudible)
    {
        Rev(DieselLoad,Helm.Throttle);
        const float Distance=FVector::Distance(Yacht.WorldFocus(),Yacht.GetActorLocation())*.01;
        DieselGain=(.34f+.38f*DieselLoad)/((1.f+.42f*Depth)*(1.f+FMath::Square(Distance/36.f)));
        Diesel->SetLowPassFilterEnabled(true);
        Diesel->SetLowPassFilterFrequency((2600.f+3500.f*DieselLoad)/(1.f+Depth*2.f));
        Diesel->SetPitchMultiplier(.78f+.52f*DieselLoad);
        Diesel->SetVolumeMultiplier(DieselGain*Bus);
        if (!Diesel->IsPlaying() || Diesel->GetPlayState()==EAudioComponentPlayState::FadingOut) Diesel->FadeIn(.16f);
    }
    else
    {
        DieselLoad=0.f;
        if (Diesel->IsPlaying() && Diesel->GetPlayState()!=EAudioComponentPlayState::FadingOut) Diesel->FadeOut(.18f,0.f);
    }
    if (!Craft || !bEngineAudible)
    {
        CraftLoad=0.f;
        if (JetSkiVoice && JetSkiVoice->IsPlaying() && JetSkiVoice->GetPlayState()!=EAudioComponentPlayState::FadingOut)
            JetSkiVoice->FadeOut(.15f,0.f);
        return;
    }
    // The marina tender shares the motoryacht movement model, but uses an
    // outboard. Select its equipment before checking the base hull class.
    const bool bOutboard=Craft->IsTender() || Craft->IsHarbourLaunch();
    const bool bHeavy=!bOutboard && (Craft->IsMotoryacht() || Craft->IsExpedition());
    USoundWave* Engine=bHeavy ? DieselRecording.Get() : bOutboard ? OutboardRecording.Get() : JetSkiRecording.Get();
    if (!JetSkiVoice)
    {
        JetSkiVoice=MakeVoice(Engine,TEXT("JetSkiEngineVoice"));
        JetSkiVoice->SetLowPassFilterEnabled(true);
    }
    if (JetSkiVoice->GetSound()!=Engine)
    {
        JetSkiVoice->Stop();
        JetSkiVoice->SetSound(Engine);
        CraftLoad=0.f;
    }
    Rev(CraftLoad,Craft->EngineLoad());
    const float Pitch=bHeavy ? .72f+.42f*CraftLoad : bOutboard ? .72f+.59f*CraftLoad : .61f+.49f*CraftLoad;
    JetSkiVoice->SetPitchMultiplier(Pitch);
    JetSkiGain=bHeavy ? .38f+.40f*CraftLoad : bOutboard ? .32f+.39f*CraftLoad : .22f+.30f*CraftLoad;
    JetSkiVoice->SetVolumeMultiplier(JetSkiGain*Bus);
    JetSkiVoice->SetLowPassFilterFrequency((bHeavy ? 2650.f : 3300.f)+4200.f*CraftLoad);
    if (!JetSkiVoice->IsPlaying() || JetSkiVoice->GetPlayState()==EAudioComponentPlayState::FadingOut) JetSkiVoice->FadeIn(.12f);
}

void USailingVoyageSound::PlayFootstep(EFootstepSample Sample, float Gain, float Pitch, float LowPass)
{
    PlayContact(FootstepBanks[int32(Sample)], Gain, Pitch, LowPass);
}

USoundWave* USailingVoyageSound::ResidentFootstep(int32 Surface)
{
    return ResidentBanks.IsValidIndex(Surface) ? ChooseContact(ResidentBanks[Surface]) : nullptr;
}

USoundWave* USailingVoyageSound::ChooseContact(FFootstepBank& Bank)
{
    if (Bank.Count == 0) return nullptr;
    if (Bank.Remaining.IsEmpty())
    {
        for (int32 Index = 0; Index < Bank.Count; ++Index)
            Bank.Remaining.Add(Bank.First + Index);
    }
    int32 Choice = FootstepRandom.RandRange(0, Bank.Remaining.Num() - 1);
    if (Bank.Remaining.Num() > 1 && Bank.Remaining[Choice] == Bank.Last)
        Choice = (Choice + FootstepRandom.RandRange(1, Bank.Remaining.Num() - 1)) % Bank.Remaining.Num();
    Bank.Last = Bank.Remaining[Choice];
    Bank.Remaining.RemoveAtSwap(Choice);

    return FootstepRecordings[Bank.Last];
}

void USailingVoyageSound::PlayContact(FFootstepBank& Bank, float Gain, float Pitch, float LowPass)
{
    USoundWave* Clip = ChooseContact(Bank);
    if (!Clip || Gain <= 0.f) return;
    auto* Voice = FootstepVoices[NextFootstepVoice].Get();
    float& Level = FootstepGains[NextFootstepVoice];
    NextFootstepVoice = (NextFootstepVoice + 1) % FootstepVoices.Num();
    if (Voice->IsPlaying()) Voice->Stop();
    Level = Gain * FootstepRandom.FRandRange(.95f, 1.05f);
    Voice->SetSound(Clip);
    Voice->SetVolumeMultiplier(Level * Volume(ESailingAudioBus::World) * Volume(ESailingAudioBus::Effects));
    Voice->SetPitchMultiplier(Pitch * FootstepRandom.FRandRange(.968f, 1.032f));
    Voice->SetLowPassFilterEnabled(true);
    Voice->SetLowPassFilterFrequency(LowPass);
    Voice->Play();
}

void USailingVoyageSound::UpdateFootsteps(const ASailingYachtPawn& Yacht)
{
    const auto& Explorer = Yacht.Explorer();
    const auto& Entry=Explorer.LastWaterEntry();
    if (Entry.Sequence!=LastEntry)
    {
        LastEntry=Entry.Sequence;
        const float Force=FMath::SmoothStep(145.f,740.f,Entry.ImpactCmS);
        if (Entry.ImpactCmS>=230.f) PlayFootstep(EFootstepSample::Entry,.26f+.27f*Force,1.08f-.15f*Force,9200.f);
        else PlayFootstep(EFootstepSample::Lift,.18f,.89f,5300.f);
    }
    if (LastBreath!=Explorer.SwimBreathSequence() && bUnderwater)
        PlayFootstep(EFootstepSample::Exhale,.108f,.97f,1460.f);
    LastBreath=Explorer.SwimBreathSequence();
    const uint32 Stroke=Explorer.SwimStrokeSequence();
    if (LastSwimStroke!=Stroke && Explorer.Mode()==ESkipperMode::Swim)
    {
        const float Effort=Explorer.SwimEffort();
        const bool bFast=Explorer.FastStroke();
        const auto Sample=bUnderwater ? (bFast ? EFootstepSample::Kick : EFootstepSample::Dive)
                                     : (bFast ? EFootstepSample::Sprint : EFootstepSample::Swim);
        PlayFootstep(Sample,(bUnderwater ? .19f : .225f)+.095f*Effort,.93f+.10f*Effort,
            bUnderwater ? 1650.f : 7300.f);
    }
    LastSwimStroke=Stroke;
    const auto& Step = Explorer.LastFootfall();
    if (Step.Sequence == LastFootfall) return;
    LastFootfall = Step.Sequence;
    if (Explorer.Mode() != ESkipperMode::Shore && Explorer.Mode() != ESkipperMode::Deck) return;
    const int32 Surface = int32(Step.Surface);
    auto& Bank = Step.bRunning ? RunBanks[Surface] : WalkBanks[Surface];
    const auto& Profile = StepSounds[Surface];
    // Preserve each take's attack and decay. Travel distance already sets the cadence.
    const float Depth = Step.Surface == USailingExplorer::EFootSurface::Water
        ? FMath::SmoothStep(.06f, .45f, Step.WaterDepthM) : 0.f;
    PlayContact(Bank, (Profile.Gain + .07f * Depth) * Step.Strength, 1.f - .13f * Depth,
                Profile.LowPass + 1900.f * Depth);
}

void USailingVoyageSound::FillBlock(float Speed, float Weather, float Depth)
{
    // The ambient queue stays independent of the contact-driven water sounds.
    static constexpr int Notes[] = {9, 9, 9, 9, 9, 9, 9, 5, 2, 5,  9,  9,  7,  7, 7, 7, 7, 7, 7, 4, 0, 4,
                                    7, 7, 9, 9, 9, 9, 9, 9, 9, 10, 12, 14, 12, 9, 7, 4, 0, 2, 2, 2, 2, 2};
    const float Wet = FMath::Clamp(Depth / .8f, 0.f, 1.f);
    const bool bCity=CityAudio.Machinery+CityAudio.Tyres+CityAudio.Fire+CityAudio.Welding+CityAudio.Rain>.003f;
    for (int32 I = 0; I < Block; ++I, ++SampleIndex)
    {
        const double T = double(SampleIndex) / Rate;
        NoiseSeed = 1664525u * NoiseSeed + 1013904223u;
        const float Noise = (NoiseSeed >> 8) * (2.f / 16777216.f) - 1;
        LowNoise += (Noise - LowNoise) * .035f;
        SeaNoise += (LowNoise - SeaNoise) * .065f;
        const float Surf = .65f + .35f * SinTone(T * .19 + .18f * SinTone(T * .47));
        float Sample = SeaNoise * (.235f + .15f * Weather) + LowNoise * (.095f + .043f * Speed) * Surf;
        Sample *= 1.f-.78f*Wet;
        const double Burst = double(SampleIndex - BurstStart) / Rate;
        if (Burst < .43) Sample += LowNoise * .85f * FMath::Exp(-7 * Burst);
        if (bCity)
        {
            const float Breath=.45f+.55f*FMath::Square(SinTone(T*.71+.27*SinTone(T*.29)));
            VoiceBand+=(Noise-VoiceBand)*.18f;
            Crackle*=.927f;
            if (Noise>.997f) Crackle=Noise-.66f;
            Sample*=1.f-.68f*CityAudio.Enclosure;
            Sample+=CityAudio.Machinery*(.011f*SinTone(T*51.9)+.006f*SinTone(T*103.6)+.045f*SeaNoise);
            Sample+=CityAudio.Tyres*.18f*(LowNoise-.70f*SeaNoise)*(.74f+.26f*Surf);
            Sample+=CityAudio.Rain*(Noise-VoiceBand)*(.016f+.07f*Crackle);
            Sample+=CityAudio.Fire*(Crackle*(Noise+1.f)*.23f+LowNoise*.045f);
            Sample+=CityAudio.Welding*(.095f*(Noise-LowNoise)+.035f*SinTone(T*109.)*Breath);
        }
        Sample *= Volume(ESailingAudioBus::World);
        if (Selected == BandStation)
        {
            const double Beat = double(SampleIndex - SongStart) / Rate * 3.92;
            const int Note = int(Beat) % UE_ARRAY_COUNT(Notes);
            const double NoteTime = FMath::Frac(Beat) / 3.92;
            const double Phase = NoteTime * (293.665 * FMath::Pow(2., Notes[Note] / 12.));
            const float Envelope = FMath::Min(1., NoteTime * 70) * FMath::Exp(-5 * NoteTime);
            Sample += Volume(ESailingAudioBus::Music) * Envelope *
                (.17f * SinTone(Phase) + .052f * SinTone(Phase * 2) + .025f * SinTone(Phase * 3));
        }
        PCM[I] = int16(FMath::Clamp(Sample, -.92f, .92f) * 32767);
    }
    Wave->QueueAudio(reinterpret_cast<uint8*>(PCM.GetData()), Block * sizeof(int16));
}

void USailingVoyageSound::UpdateAircraft(const ASailingPlayerController& Player, float Depth)
{
    const auto* Weather = Player.WorldWeather();
    const auto* Flight = Weather && Weather->AircraftSound() ? &Weather->AircraftSound().GetValue() : nullptr;
    if (!Flight)
    {
        if (AircraftVoice && AircraftVoice->IsPlaying()) AircraftVoice->Stop();
        return;
    }
    USoundWave* Engine=Flight->bStunt ? StuntRecording.Get() : BannerRecording.Get();
    if (!AircraftVoice)
    {
        if (!GetWorld()->AllowAudioPlayback()) return;
        AircraftVoice = MakeVoice(Engine, TEXT("PropellerVoice"));
        AircraftVoice->bAllowSpatialization = true;
        FSoundAttenuationSettings Attenuation;
        Attenuation.bSpatialize = true;
        Attenuation.bAttenuate = false;
        AircraftVoice->AdjustAttenuation(Attenuation);
        AircraftVoice->SetLowPassFilterEnabled(true);
    }
    if (AircraftVoice->GetSound()!=Engine)
    {
        AircraftVoice->Stop();
        AircraftVoice->SetSound(Engine);
    }
    const float Range=Flight->RangeM;
    const float DistanceGain=1.f/FMath::Sqrt(1.f+FMath::Square(Range/118.f));
    AircraftGain=(Flight->bStunt ? .54f : .47f)*Flight->Envelope*DistanceGain/(1.f+3.f*Depth);
    AircraftVoice->SetWorldLocation(Flight->PositionCm);
    AircraftVoice->SetVolumeMultiplier(AircraftGain*Volume(ESailingAudioBus::World));
    AircraftVoice->SetPitchMultiplier(343.f/(343.f+FMath::Clamp(Flight->RecessionMps,-60.f,60.f)));
    const float Air=FMath::Lerp(12800.f,3200.f,FMath::SmoothStep(80.f,600.f,Range));
    AircraftVoice->SetLowPassFilterFrequency(FMath::Lerp(Air,650.f,FMath::SmoothStep(.07f,.9f,Depth)));
    if (!AircraftVoice->IsPlaying()) AircraftVoice->Play();
}

void USailingVoyageSound::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTick)
{
    Super::TickComponent(DeltaTime, TickType, ThisTick);
    if (bEnabled && !bPlaybackStarted) StartPlayback();
#if PLATFORM_MAC
    if (LocalMusic) LocalMusic->Tick();
#endif
    if (TickType == LEVELTICK_PauseTick) return;
    const auto* Player = Cast<ASailingPlayerController>(GetOwner());
    if (const auto* Yacht = Player ? Player->GetPawn<ASailingYachtPawn>() : nullptr) Update(*Player, *Yacht, DeltaTime);
}

void USailingVoyageSound::Update(const ASailingPlayerController& Player, const ASailingYachtPawn& Yacht, float DeltaTime)
{
    if (!ReadyToPlay()) return;
    if (!Speaker->IsPlaying() && FPlatformTime::Seconds() >= NextSpeakerStart)
    {
        Speaker->Play();
        NextSpeakerStart = FPlatformTime::Seconds() + .5;
    }
    if (Selected >= 0 && Selected < UE_ARRAY_COUNT(Channels) && Media && !bExhausted)
    {
        // A live connection can advertise playback before its first audio packet.
        // Try the next relay if the mixer stays silent.
        if (!bStreamStarted && Media->IsPlaying() && Radio->GetEnvelopeValue() > .0001f)
        {
            bStreamStarted = true;
            Radio->SetEnableEnvelopeFollowing(false);
        }
        if (Media->HasError() || (bStreamStarted && !Media->IsPlaying()) ||
            (!bStreamStarted && FPlatformTime::Seconds() - ConnectingSince > 12))
            TryServer();
    }
    const float Depth = Yacht.Explorer().DepthM();
    FMeridianSoundLevels Target=Depth<.4f && Yacht.Meridian() ? Yacht.Meridian()->SoundAt(Yacht.WorldFocus()) : FMeridianSoundLevels{};
    if (Yacht.Meridian() && Yacht.Meridian()->IslandAudio()->Covers(Yacht.WorldFocus()))
    { const float Enclosure=Target.Enclosure; Target={}; Target.Enclosure=Enclosure; }
    const float Blend=1.f-FMath::Exp(-DeltaTime*4.f);
    for (float FMeridianSoundLevels::* Level : {&FMeridianSoundLevels::Machinery,&FMeridianSoundLevels::Tyres,
        &FMeridianSoundLevels::Fire,&FMeridianSoundLevels::Welding,&FMeridianSoundLevels::Rain,
        &FMeridianSoundLevels::Enclosure}) CityAudio.*Level=FMath::Lerp(CityAudio.*Level,Target.*Level,Blend);
    UpdateUnderwater(Yacht, Depth, DeltaTime);
    UpdateFootsteps(Yacht);
    FVector Ear, Front, Right;
    Player.GetAudioListenerPosition(Ear,Front,Right);
    UpdateTraffic(Yacht,Ear,Depth);
    UpdateMotors(Yacht, Depth, DeltaTime);
    UpdateAircraft(Player, Depth);
    for (int I = 0; I < BufferedBlocks && Wave->GetAvailableAudioByteCount() < Block * BufferedBlocks * int(sizeof(int16)); ++I)
        FillBlock(Yacht.GetVelocity().Size2D() * .002, Yacht.SeaFrame().Scale, Depth);
}

void USailingVoyageSound::EndPlay(const EEndPlayReason::Type Reason)
{
    SetComponentTickEnabled(false);
#if PLATFORM_MAC
    LocalMusic.Reset();
#endif
    GetWorld()->GetTimerManager().ClearTimer(WhaleDelay);
    if (Media) Media->Close();
    if (Radio) Radio->Stop();
    for (UAudioComponent* Voice : FootstepVoices)
        Voice->DestroyComponent();
    for (auto* Voice : {Diesel.Get(), Horn.Get(), Bell.Get(), Speaker.Get(), Whale.Get(), SurfaceWhale.Get(), UnderwaterBed.Get(),
                        UnderwaterWhale.Get(), JetSkiVoice.Get(), AircraftVoice.Get()})
        if (Voice) Voice->DestroyComponent();
    for (UAudioComponent* Voice : TrafficVoices) if (Voice) Voice->DestroyComponent();
    Super::EndPlay(Reason);
}
