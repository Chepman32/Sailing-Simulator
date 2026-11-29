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
class ULevelStreamingDynamic;
struct FStreamableHandle;

UCLASS()
class USailingMeridianAudio final : public UActorComponent
{
    GENERATED_BODY()
public:
    void BeginPlay() override;
    void EndPlay(EEndPlayReason::Type Reason) override;
    void Advance(ASailingMegaIsland& City, ASailingYachtPawn& Yacht, float Dt);
    void Event(FName Family, FVector Location=FVector::ZeroVector, float Gain=1.f);
    void SetTraversalAudio(float LineLoad, FVector Anchor, float AirspeedMps, FVector Pilot);
    bool Step(FVector Contact, int32 Surface, float Force);
    bool Ready() const { return bReady; }
    bool Covers(FVector WorldCm) const;
    int32 LiveLoops() const { return Loops.Num() + (Zone!=nullptr); }

private:
    struct FLoop { TWeakObjectPtr<UAudioComponent> Voice; FName Asset; };
    void LoadBank();
    USoundBase* Find(const FString& Name) const;
    UAudioComponent* Voice(USoundBase* Source, FVector Location, bool bSpatial, float Gain, bool bUI=false);
    UAudioComponent* Loop(FName Key, const FString& Asset, FVector Location, float Gain, bool bSpatial=true);
    void Mix(const USailingVoyageSound& Sound);
    void Silence();
    void Zones(const FVector2D& Local, float Night, float Interior, float Gain, float Dt);
    void Engine(FName Slot, const FString& Profile, FVector Location, double Speed, double Max, float Load);
    UPROPERTY() TMap<FName,TObjectPtr<USoundBase>> Sounds;
    UPROPERTY() TObjectPtr<USoundMix> SoundMix;
    UPROPERTY() TObjectPtr<ULevelStreamingDynamic> Level;
    UPROPERTY() TObjectPtr<UAudioComponent> Zone;
    TSharedPtr<FStreamableHandle> Bank;
    TMap<FName,TArray<FName>> Variants;
    TMap<FName,int32> LastVariant;
    TMap<FName,FLoop> Loops;
    TSet<FName> Wanted;
    TArray<float> PreviousMix;
    FRandomStream Random;
    FIntPoint Pair={INDEX_NONE,INDEX_NONE};
    double UntilUpdate=0, AccentIn=10, StrokeIn=0, BreathIn=0, WeldIn=0, InteriorAccentIn=4;
    int32 LastRoom=INDEX_NONE;
    uint8 LastMode=255;
    uint32 LastEntry=0;
    int32 AnnouncedEvent=INDEX_NONE;
    float LineTension=0,GliderSpeed=0,LastRoadSpeed=0;
    double BrakeCooldown=0;
    FVector LineAnchor=FVector::ZeroVector,GliderPilot=FVector::ZeroVector;
    bool bReady=false,bListening=false,bMixPushed=false,bFilter=false;
    float SmoothedBlend=0,SmoothedInterior=0;
};
