#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SailingMeridianAudio.generated.h"

class ASailingMegaIsland;
class ASailingYachtPawn;
class USailingVoyageSound;
class UAudioComponent;
class USoundBase;
class USoundMix;
struct FStreamableHandle;
namespace Sailing::Meridian { struct FArticulation; }

UCLASS()
class USailingMeridianAudio final : public UActorComponent
{
    GENERATED_BODY()
public:
    void BeginPlay() override;
    void EndPlay(EEndPlayReason::Type Reason) override;
    void Advance(ASailingMegaIsland& City, ASailingYachtPawn& Yacht, float Dt);
    void Event(FName Family, FVector Location=FVector::ZeroVector, float Gain=1.f);
    FString Greet(ASailingMegaIsland& City, int32 Agent, bool bService);
    float JawOpening(int32 Agent) const;
    Sailing::Meridian::FArticulation Articulation(int32 Agent) const;
    void SetTraversalAudio(float LineLoad, FVector Anchor, float AirspeedMps, FVector Pilot);
    bool Step(FVector Contact, int32 Surface, float Force);
    bool Ready() const { return bReady; }
    bool Covers(FVector WorldCm) const;
    int32 LiveLoops() const { return Loops.Num(); }

private:
    friend class FSailingResidentSpeechTest;
    void UpdateSpeech(ASailingMegaIsland& City, FVector Ear, float Depth);
    bool Speak(ASailingMegaIsland& City, int32 Agent, int32 Line, float Gain);
    void StopSpeech();
    TWeakObjectPtr<UAudioComponent> Speech;
    float SpeechLevel=0.f, SpeechProgress=0.f;
    int32 SpeechTake=INDEX_NONE;
    // Logical agents outlive the reusable render components.
    struct FVoiceHistory
    {
        TArray<int32> Direct;
        TArray<int32> Ambient;
    };
    TMap<int32,FVoiceHistory> History;
    int32 Speaker=INDEX_NONE, Reply=INDEX_NONE, ReplyLine=0;
    double ReplyAt=0., NextChat=0.;
    struct FLoop { TWeakObjectPtr<UAudioComponent> Voice; };
    void LoadBank();
    USoundBase* Find(const FString& Name) const;
    UAudioComponent* Voice(USoundBase* Source, FVector Location, bool bSpatial, float Gain, bool bUI=false);
    UAudioComponent* Loop(FName Key, const FString& Asset, FVector Location, float Gain, bool bSpatial=true);
    UAudioComponent* Loop(FName Key, USoundBase* Recording, FVector Location, float Gain, bool bSpatial=true);
    void Mix(const USailingVoyageSound& Sound);
    void Silence();
    void Engine(FName Slot, const FString& Profile, FVector Location, double Speed, double Max, float Load);
    UPROPERTY() TMap<FName,TObjectPtr<USoundBase>> Sounds;
    UPROPERTY() TObjectPtr<USoundMix> SoundMix;
    TSharedPtr<FStreamableHandle> Bank;
    TMap<FName,TArray<FName>> Variants;
    TMap<FName,int32> LastVariant;
    TMap<FName,FLoop> Loops;
    TSet<FName> Wanted;
    TArray<float> PreviousMix;
    FRandomStream Random;
    double UntilUpdate=0;
    uint8 LastMode=255;
    int32 AnnouncedEvent=INDEX_NONE;
    float LineTension=0,GliderSpeed=0,LastRoadSpeed=0;
    double BrakeCooldown=0;
    FVector LineAnchor=FVector::ZeroVector,GliderPilot=FVector::ZeroVector;
    bool bReady=false,bListening=false,bMixPushed=false,bFilter=false;
};
