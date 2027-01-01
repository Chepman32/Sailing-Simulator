#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/TimerHandle.h"
#include "SailingCitySound.h"
#include "SailingVoyageSound.generated.h"

class ASailingYachtPawn;
class ASailingJetSki;
class ASailingPlayerController;
class UAudioComponent;
class UMediaPlayer;
class UMediaSoundComponent;
class USoundWave;
class USoundWaveProcedural;
#if PLATFORM_MAC
class FSailingMusicLibrary;
#endif

enum class ESailingCue : uint8 { Horn, Bell, Flare, LiftWater, Dig };
enum class ESailingAudioBus : uint8 { Music, World, Engine, Master, Ambience, Effects, People, Interface, Count };

UCLASS()
class USailingVoyageSound : public UActorComponent
{
    GENERATED_BODY()
public:
    USailingVoyageSound();
    USoundWave* ResidentFootstep(int32 Surface);
    void LoadPreferences();
    void SavePreferences() const;
    void SetEnabled(bool bEnable);
    void Toggle();
    float Volume(ESailingAudioBus Bus) const { return Levels[int32(Bus)]; }
    void SetVolume(ESailingAudioBus Bus, float Level);
#if PLATFORM_MAC
    FSailingMusicLibrary& MusicLibrary() const { return *LocalMusic; }
    bool PlayLocalTrack(int32 Track);
    void StopLocalMusic();
    bool IsLocalStation() const;
#endif
    void Tune(int Direction);
    void Cue(ESailingCue Kind);
    void WhaleSurface(FVector Position, bool bBlow, float Strength);
    void WhaleImpact(FVector Position, float Force);
    static float ImpactAttenuation(double DistanceM);
    void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTick) override;
    void EndPlay(const EEndPlayReason::Type Reason) override;
    bool Enabled() const { return bEnabled; }
    bool ReadyToPlay() const { return bEnabled && bPlaybackStarted; }
    bool EngineAudible() const { return bEngineAudible; }
    void ToggleEngineAudio() { bEngineAudible = !bEngineAudible; }
    int Station() const { return Selected; }
    FString StationLabel() const;
    bool StreamPlaying() const;
    int64 SamplesWritten() const { return SampleIndex; }

private:
    friend class FSailingTrafficAudioTest;
    enum class EFootstepSample : uint8 { Swim, Sprint, Dive, Kick, Entry, Lift, Exhale, Count };
    struct FFootstepBank
    {
        int32 First = 0;
        int32 Count = 0;
        int32 Last = INDEX_NONE;
        TArray<int32, TInlineAllocator<10>> Remaining;
    };
    static constexpr int32 FootstepVoiceCount = 6;

    void StartPlayback();
    void StartSpeaker();
    void Update(const ASailingPlayerController& Player, const ASailingYachtPawn& Yacht, float DeltaTime);
    void UpdateUnderwater(const ASailingYachtPawn& Yacht, float Depth, float DeltaTime);
    float WhaleImpactVolume() const;
    void UpdateImpactMix();
    void UpdateMotors(const ASailingYachtPawn& Yacht, float Depth, float DeltaTime);
    void UpdateTraffic(const ASailingYachtPawn& Yacht, FVector Ear, float Depth);
    void UpdateAircraft(const ASailingPlayerController& Player, float Depth);
    void UpdateFootsteps(const ASailingYachtPawn& Yacht);
    USoundWave* ChooseContact(FFootstepBank& Bank);
    void PlayFootstep(EFootstepSample Sample, float Gain, float Pitch, float LowPass);
    void PlayContact(FFootstepBank& Bank, float Gain, float Pitch, float LowPass);
    void UpdateVoiceVolumes();
    void ApplyStation();
    void TryServer();
    UAudioComponent* MakeVoice(USoundWave* Recording, FName Name = NAME_None);
    void PlayWhaleImpact();
    void FillBlock(float Speed, float Weather, float Depth);
    UPROPERTY() TObjectPtr<USoundWaveProcedural> Wave;
    UPROPERTY() TObjectPtr<UAudioComponent> Speaker;
    UPROPERTY() TObjectPtr<UMediaPlayer> Media;
    UPROPERTY() TObjectPtr<UMediaSoundComponent> Radio;
    UPROPERTY() TObjectPtr<USoundWave> DieselRecording;
    UPROPERTY() TObjectPtr<USoundWave> HornRecording;
    UPROPERTY() TObjectPtr<USoundWave> BellRecording;
    UPROPERTY() TObjectPtr<USoundWave> WhaleRecording;
    UPROPERTY() TObjectPtr<USoundWave> UnderwaterRecording;
    UPROPERTY() TObjectPtr<USoundWave> JetSkiRecording;
    UPROPERTY() TObjectPtr<USoundWave> OutboardRecording;
    UPROPERTY() TObjectPtr<USoundWave> BannerRecording;
    UPROPERTY() TObjectPtr<USoundWave> StuntRecording;
    UPROPERTY() TObjectPtr<USoundWave> FlukeRecording;
    UPROPERTY() TObjectPtr<USoundWave> SpoutRecording;
    UPROPERTY() TObjectPtr<UAudioComponent> SurfaceWhale;
    UPROPERTY() TArray<TObjectPtr<USoundWave>> UnderwaterCalls;
    UPROPERTY() TArray<TObjectPtr<USoundWave>> FootstepRecordings;
    UPROPERTY() TObjectPtr<UAudioComponent> Diesel;
    UPROPERTY() TObjectPtr<UAudioComponent> Horn;
    UPROPERTY() TObjectPtr<UAudioComponent> Bell;
    UPROPERTY() TObjectPtr<UAudioComponent> Whale;
    UPROPERTY() TObjectPtr<UAudioComponent> UnderwaterBed;
    UPROPERTY() TObjectPtr<UAudioComponent> UnderwaterWhale;
    UPROPERTY() TObjectPtr<UAudioComponent> JetSkiVoice;
    UPROPERTY() TObjectPtr<UAudioComponent> AircraftVoice;
    UPROPERTY() TArray<TObjectPtr<UAudioComponent>> TrafficVoices;
    UPROPERTY() TArray<TObjectPtr<UAudioComponent>> FootstepVoices;
#if PLATFORM_MAC
    TSharedPtr<FSailingMusicLibrary> LocalMusic;
#endif
    FTimerHandle WhaleDelay;
    TArray<int16> PCM;
    int Selected = -1, Server = 0;
    int64 SampleIndex = 0, BurstStart = -1000000, SongStart = 0;
    double ConnectingSince = 0;
    double NextSpeakerStart = 0;
    float LowNoise = 0, SeaNoise = 0;
    FMeridianSoundLevels CityAudio;
    float Crackle=0,VoiceBand=0;
    float ImmersionGain = 0, OffshoreWhaleGain = 0, NextCallIn = 0;
    float Levels[int32(ESailingAudioBus::Count)] = {1.f,1.f,1.f,1.f,1.f,1.f,1.f,1.f};
    float DieselGain = 0, JetSkiGain = 0, WhaleGain = 0;
    float AircraftGain = 0;
    float DieselLoad = 0, CraftLoad = 0, SurfaceGain = 0;
    int32 NextWhaleCall = 0;
    int32 NextFootstepVoice = 0;
    FRandomStream FootstepRandom;
    FFootstepBank FootstepBanks[int32(EFootstepSample::Count)];
    TArray<FFootstepBank> WalkBanks, RunBanks, ResidentBanks;
    float FootstepGains[FootstepVoiceCount] = {};
    uint32 NoiseSeed = 134597;
    uint32 LastFootfall = 0;
    uint32 LastSwimStroke=0, LastEntry=0, LastBreath=0;
    bool bEnabled = false, bExhausted = false, bStreamStarted = false, bEngineAudible = true;
    bool bPlaybackStarted = false;
    bool bUnderwater = false;
};
