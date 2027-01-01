#include "SailingMeridianAudio.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Components/AudioComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/AssetManager.h"
#include "Engine/GameInstance.h"
#include "Engine/StreamableManager.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "SailingCrowdMotion.h"
#include "SailingExplorer.h"
#include "SailingHarbourFX.h"
#include "SailingMegaIsland.h"
#include "SailingPlayerController.h"
#include "SailingPortState.h"
#include "SailingTrial.h"
#include "SailingVoyageSound.h"
#include "SailingWeather.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundClass.h"
#include "Sound/SoundMix.h"
#include "Sound/SoundWave.h"

using namespace Sailing::Meridian;
namespace
{
const TCHAR* Root=TEXT("/Game/Audio/MegaIsland/");
constexpr int32 OriginalPairs=6;
enum class EContext : uint8
{
    General, Hello, Service, Weather, Wet, Rain, Sun, Morning, Evening, Moon, Coast, Plane, Close, Return, Secret, ReplyOnly
};
struct FLine { const TCHAR* Text; EContext Cue=EContext::General; };
constexpr FLine Lines[]={
    {TEXT("Hey there!"), EContext::Hello},
    {TEXT("How's it going?"), EContext::Hello},
    {TEXT("How's the weather out there?"), EContext::Weather},
    {TEXT("Good to see you."), EContext::Hello},
    {TEXT("Hey, need a hand?"), EContext::Service},
    {TEXT("Take care.")},
    {TEXT("See you around.")},
    {TEXT("Ever sail by moonlight?"), EContext::Moon},
    {TEXT("The reef glows after dark."), EContext::Moon},
    {TEXT("Found any sea glass?")},
    {TEXT("Green's my lucky color.")},
    {TEXT("Can you tie a bowline?")},
    {TEXT("My aunt taught me to sail.")},
    {TEXT("Hear that gull?"), EContext::Coast},
    {TEXT("A gull stole my lunch again.")},
    {TEXT("Seen the mail boat?")},
    {TEXT("The captain owes me coffee.")},
    {TEXT("Know the way to Glass Cay?")},
    {TEXT("Look for the tall tower.")},
    {TEXT("Who painted that dinghy?")},
    {TEXT("My brother loves yellow.")},
    {TEXT("Ever hear whales sing?"), EContext::Coast},
    {TEXT("You feel it in your ribs."), EContext::ReplyOnly},
    {TEXT("How was the crossing?"), EContext::Hello},
    {TEXT("The current can be tricky.")},
    {TEXT("Do you dive much?"), EContext::Coast},
    {TEXT("Try diving under the pier.")},
    {TEXT("What brings you ashore?"), EContext::Hello},
    {TEXT("I'm here for fresh mangoes.")},
    {TEXT("Any luck fishing?")},
    {TEXT("The little ones bite first.")},
    {TEXT("Did you spot the plane?"), EContext::Plane},
    {TEXT("I almost read that banner."), EContext::Plane},
    {TEXT("Have you been to Moon Shell?")},
    {TEXT("I grew up on Moon Shell.")},
    {TEXT("Smell that salt air?")},
    {TEXT("It gets into everything."), EContext::ReplyOnly},
    {TEXT("Want a sailing tip?")},
    {TEXT("Watch the water change color.")},
    {TEXT("What's your boat called?")},
    {TEXT("My boat's named after Mum.")},
    {TEXT("Do you collect shells?")},
    {TEXT("I leave shells for the crabs.")},
    {TEXT("Ready to cast off?")},
    {TEXT("Check your lines first.")},
    {TEXT("Seen my red hat?")},
    {TEXT("The wind took my favorite hat.")},
    {TEXT("What's beyond the reef?")},
    {TEXT("There's a wreck past the reef.")},
    {TEXT("Can you keep a secret?"), EContext::Secret},
    {TEXT("Even the fish gossip here."), EContext::Secret},
    {TEXT("Got a minute?")},
    {TEXT("I could use a break.")},
    {TEXT("Mind the wet boards."), EContext::Wet},
    {TEXT("Fine rain for the palms."), EContext::Rain},
    {TEXT("Morning, early bird!"), EContext::Morning},
    {TEXT("Good evening, skipper."), EContext::Evening},
    {TEXT("Bright sun today!"), EContext::Sun},
    {TEXT("I can hear you just fine."), EContext::Close},
    {TEXT("Plenty of room over here."), EContext::Close},
    {TEXT("Back so soon?"), EContext::Return},
    {TEXT("Need supplies for the trip?"), EContext::Service},
    {TEXT("Welcome to the islands!"), EContext::Hello},
};
constexpr int32 BankSize=402+4*(OriginalPairs+UE_ARRAY_COUNT(Lines));
constexpr int32 DirectHistory=52;
constexpr int32 AlwaysEligible()
{
    int32 Count=0;
    for (const auto& Line : Lines)
        switch (Line.Cue)
        {
        case EContext::Wet: case EContext::Rain: case EContext::Sun: case EContext::Morning:
        case EContext::Evening: case EContext::Close: case EContext::Return: case EContext::ReplyOnly:
            break;
        default: ++Count;
        }
    return Count;
}
static_assert(AlwaysEligible()>DirectHistory);

void RememberLine(TArray<int32>& History,int32 Line,int32 Limit)
{
    if (History.Num()>=Limit) History.RemoveAt(0,1,EAllowShrinking::No);
    History.Add(Line);
}

#include "IslandArticulation.inl"
static_assert(LinesPerVoice==OriginalPairs+UE_ARRAY_COUNT(Lines));
static_assert(UE_ARRAY_COUNT(LipOffsets)==UE_ARRAY_COUNT(VoiceNames)*LinesPerVoice+1);
static_assert(LipOffsets[UE_ARRAY_COUNT(LipOffsets)-1]==UE_ARRAY_COUNT(LipSamples));

// The audio asset and articulation track must always use the same voice.
int32 VoiceIndex(int32 Role,bool bRespondent)
{
    return (StreetPeople[Role].Frame==1 ? 0 : 1)+(bRespondent ? 2 : 0);
}
}

void USailingMeridianAudio::BeginPlay()
{
    Super::BeginPlay();
    Random.GenerateNewSeed();

}

void USailingMeridianAudio::LoadBank()
{
    if (Bank || bReady) return;
    auto& Registry=FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
    TArray<FAssetData> Assets;
    Registry.GetAssetsByPath(TEXT("/Game/Audio/MegaIsland"),Assets,true);
    TArray<FSoftObjectPath> Paths;
    for (const FAssetData& A : Assets)
        if (A.AssetName.ToString().StartsWith(TEXT("SW_")) || A.AssetName.ToString().StartsWith(TEXT("MS_")) || A.AssetName==TEXT("Mix_Meridian"))
            Paths.Add(A.GetSoftObjectPath());
    if (Paths.IsEmpty()) return;
    UE_LOG(LogTemp,Display,TEXT("Streaming %d Meridian audio assets"),Paths.Num());
    Bank=UAssetManager::GetStreamableManager().RequestAsyncLoad(Paths,FStreamableDelegate::CreateWeakLambda(this,[this,Paths] {
        for (const auto& Path : Paths)
        {
            UObject* Obj=Path.ResolveObject();
            if (auto* M=Cast<USoundMix>(Obj)) { SoundMix=M; continue; }
            auto* S=Cast<USoundBase>(Obj);
            if (!S) continue;
            FString Key=S->GetName();Key.RemoveFromStart(TEXT("SW_"));
            Sounds.Add(*Key,S);
            if (Key.Len()>3 && Key[Key.Len()-3]=='_' && Key.Right(2).IsNumeric())
                Variants.FindOrAdd(*Key.LeftChop(3)).Add(*Key);
        }
        for (auto& V : Variants) V.Value.Sort(FNameLexicalLess());
        bReady=Sounds.Num()==BankSize && SoundMix!=nullptr;
        if (bReady) UE_LOG(LogTemp,Display,TEXT("Meridian audio bank ready (%d sounds)"),Sounds.Num());
        if (!bReady) UE_LOG(LogTemp,Error,TEXT("Meridian audio bank incomplete: %d/%d sounds"),Sounds.Num(),BankSize);
    }));
}

USoundBase* USailingMeridianAudio::Find(const FString& Name) const
{
    const auto* S=Sounds.Find(*Name);return S ? S->Get() : nullptr;
}
bool USailingMeridianAudio::Covers(FVector WorldCm) const
{
    return bReady && bListening && SampleCoast(FVector2D(WorldCm)*.01).Coverage>.5;
}
UAudioComponent* USailingMeridianAudio::Voice(USoundBase* Source,FVector Pos,bool bSpatial,float Gain,bool bUI)
{
    if (!Source) return nullptr;
    auto* A=NewObject<UAudioComponent>(GetOwner());
    A->bAutoActivate=false;A->bAutoDestroy=true;A->bAllowSpatialization=bSpatial;
    A->SetUISound(bUI);A->SetWorldLocation(Pos);A->SetSound(Source);A->SetVolumeMultiplier(Gain);A->RegisterComponent();
    return A;
}

void USailingMeridianAudio::Event(FName Family,FVector Pos,float Gain)
{
    const auto* PC=Cast<ASailingPlayerController>(GetWorld()->GetFirstPlayerController());
    if (!PC || !PC->Sound().ReadyToPlay() || (!bListening && !Family.ToString().StartsWith(TEXT("UI_")))) return;
    if (!bReady) { LoadBank();return; }
    if (Family.ToString().StartsWith(TEXT("UI_"))) Mix(PC->Sound());
    const auto* Variations=Variants.Find(Family);
    if (!Variations || Variations->IsEmpty()) return;
    int32& Last=LastVariant.FindOrAdd(Family,INDEX_NONE);
    int32 I=Random.RandRange(0,Variations->Num()-1-(Last!=INDEX_NONE && Variations->Num()>1));
    if (Last!=INDEX_NONE && Variations->Num()>1 && I>=Last) ++I;
    Last=I;
    const FString Name=(*Variations)[I].ToString();
    const bool bUI=Name.StartsWith(TEXT("UI_"));
    if (auto* C=Voice(Find(bUI ? FString(TEXT("MS_UI_Feedback")) : Name),Pos,!bUI,Gain,bUI))
    {
        if (bUI) C->SetObjectParameter(TEXT("Feedback"),Find(Name));
        C->Play();
    }
}

void USailingMeridianAudio::StopSpeech()
{
    if (auto* C=Speech.Get()) C->FadeOut(.06f,0.f);
    Speech.Reset();
    SpeechTake=INDEX_NONE;
    SpeechProgress=0.f;
    SpeechLevel=0.f;
    Speaker=Reply=INDEX_NONE;
}

float USailingMeridianAudio::JawOpening(int32 Agent) const
{
    const auto* C=Speech.Get();
    if (Agent!=Speaker || !C || !C->IsPlaying()) return 0.f;
    // Compress the upper range so that a stressed syllable doesn't snap
    // the jaw fully open. Leave breaths and pauses below the noise floor.
    const float Level=FMath::Max(0.f,SpeechLevel-.008f);
    return .94f*Level/(Level+.059f);
}

FArticulation USailingMeridianAudio::Articulation(int32 Agent) const
{
    const auto* C=Speech.Get();
    if (Agent!=Speaker || SpeechTake==INDEX_NONE || !C || !C->IsPlaying()) return {};
    const int32 First=LipOffsets[SpeechTake], Last=LipOffsets[SpeechTake+1]-1;
    const float Frame=SpeechProgress*(Last-First);
    // At 30 samples/s the lips anticipate a rounded vowel by about one
    // sample. Keep the seal and the measured jaw on the playback clock.
    // A centred quadratic B-spline makes the velocity continuous across
    // the 4-bit keys. Clamp taps inside this particular recording.
    const auto Sample=[&](int32 Shift,float Lead)
    {
        const float Cursor=Frame+Lead;
        const int32 Centre=FMath::RoundToInt(Cursor);
        const float T=Cursor-Centre;
        const auto Tap=[&](int32 Offset)
        {
            const int32 I=FMath::Clamp(First+Centre+Offset,First,Last);
            return float((LipSamples[I]>>Shift)&15)/15.f;
        };
        return .5f*FMath::Square(.5f-T)*Tap(-1)+(.75f-T*T)*Tap(0)+.5f*FMath::Square(.5f+T)*Tap(1);
    };
    return {JawOpening(Agent),Sample(0,.84f),Sample(4,.46f),Sample(8,0.f),Sample(12,-.97f)};
}

bool USailingMeridianAudio::Speak(ASailingMegaIsland& City,int32 Agent,int32 Line,float Gain)
{
    auto& Person=City.Walkers[Agent];
    const bool bRespondent=Person.Partner!=INDEX_NONE ? Person.bFollower : (Agent&1)!=0;
    const int32 Index=VoiceIndex(Person.Appearance,bRespondent);
    check(Line>=1 && Line<=LinesPerVoice);
    auto* Clip=Find(FString::Printf(TEXT("Talk_%s_%02d"),VoiceNames[Index],Line));
    auto* C=Voice(Clip,At(Person.Position)+FVector(0,0,152),true,Gain);
    if (!C) return false;
    Speech=C;
    Speaker=Agent;
    SpeechLevel=SpeechProgress=0.f;
    SpeechTake=Index*LinesPerVoice+Line-1;
    C->OnAudioPlaybackPercentNative.AddWeakLambda(this,
        [this](const UAudioComponent* Source,const USoundWave*,float Progress)
        {
            if (Speech.Get()==Source) SpeechProgress=FMath::Clamp(Progress,0.f,1.f);
        });
    C->EnvelopeFollowerAttackTime=18;
    C->EnvelopeFollowerReleaseTime=62;
    C->OnAudioSingleEnvelopeValueNative.AddWeakLambda(this,
        [this](const UAudioComponent* Source,const USoundWave*,float Level)
        {
            if (Speech.Get()==Source) SpeechLevel=Level;
        });
    Person.SpeakingUntil=City.CityTime+Clip->GetDuration();
    C->Play();
    return true;
}

FString USailingMeridianAudio::Greet(ASailingMegaIsland& City,int32 Agent,bool bService)
{
    auto& Person=City.Walkers[Agent];
    const bool bReturn=Person.TalkUntil>City.CityTime;
    StopSpeech();
    const auto* PC=Cast<ASailingPlayerController>(GetWorld()->GetFirstPlayerController());
    const auto* Sky=City.Weather.Get();
    const auto* Yacht=PC ? PC->GetPawn<ASailingYachtPawn>() : nullptr;
    const bool Close=Yacht && FVector::DistSquared2D(Yacht->WorldFocus(),At(Person.Position))<FMath::Square(145.);
    const bool Night=Sky && Sky->NightWeight()>.4f;
    const bool Rain=Sky && Sky->Rainfall()>.08f;
    const auto Weight=[&](EContext Cue) -> float
    {
        switch (Cue)
        {
        case EContext::Hello: return bReturn ? .4f : 5.f;
        case EContext::Service: return bService ? 12.f : .55f;
        case EContext::Weather: return Rain ? 6.f : 1.f;
        case EContext::Wet: return Sky && Sky->Wetness()>.15f ? 5.f : 0.f;
        case EContext::Rain: return Rain ? 9.f : 0.f;
        case EContext::Sun: return Sky && Sky->DirectSunlight()>.65f && !Night && !Rain ? 6.f : 0.f;
        case EContext::Morning: return Sky && Sky->MorningLight() ? 7.f : 0.f;
        case EContext::Evening: return Sky && Sky->EveningLight() ? 7.f : 0.f;
        case EContext::Moon: return Night ? 5.f : .6f;
        case EContext::Coast: return bService ? .7f : 2.f;
        case EContext::Plane: return Sky && Sky->AircraftSound() && !Sky->AircraftSound()->bStunt ? 9.f : .25f;
        case EContext::Close: return Close ? 4.f : 0.f;
        case EContext::Return: return bReturn ? 8.f : 0.f;
        case EContext::Secret: return .11f;
        case EContext::ReplyOnly: return 0.f;
        default: return 1.f;
        }
    };
    auto& Memory=History.FindOrAdd(Agent);
    // Roulette without replacement over all eligible recordings. Ambient
    // lines get a separate history so a passing pair cannot evict a greeting.
    float Total=0.f;
    int32 Line=INDEX_NONE;
    for (int32 I=0; I<UE_ARRAY_COUNT(Lines); ++I)
    {
        const int32 Id=OriginalPairs+1+I;
        if (Memory.Direct.Contains(Id)) continue;
        const float W=Weight(Lines[I].Cue)*(Memory.Ambient.Contains(Id) ? .015f : 1.f);
        if (W<=0.f) continue;
        Total+=W;
        if (Random.FRand()*Total<W) Line=Id;
    }
    check(Line!=INDEX_NONE);
    RememberLine(Memory.Direct,Line,DirectHistory);
    if (!bReturn) Person.GreetingUntil=City.CityTime+2.45;
    Person.TalkUntil=City.CityTime+(bService ? 5. : 4.);
    NextChat=City.CityTime+7.;
    if (PC && PC->Sound().ReadyToPlay() && bReady)
        Speak(City,Agent,Line,.47f);
    return Lines[Line-OriginalPairs-1].Text;
}

void USailingMeridianAudio::UpdateSpeech(ASailingMegaIsland& City,FVector Ear,float Depth)
{
    if (Depth>.12f) { StopSpeech(); return; }
    const double Now=City.CityTime;
    const auto InRange=[&](int32 I,double Radius)
    {
        return City.Walkers.IsValidIndex(I) && FVector::DistSquared(Ear,At(City.Walkers[I].Position))<FMath::Square(Radius);
    };
    if (auto* C=Speech.Get(); C && C->IsPlaying())
    {
        if (!InRange(Speaker,1800.)) StopSpeech();
        else C->SetWorldLocation(At(City.Walkers[Speaker].Position)+FVector(0,0,152));
        return;
    }
    if (Reply!=INDEX_NONE)
    {
        if (Now<ReplyAt) return;
        const int32 Listener=Reply;
        Reply=INDEX_NONE;
        if (InRange(Listener,1500.) && InRange(Speaker,1500.) &&
            City.Walkers[Listener].TalkUntil<=Now && City.Walkers[Speaker].TalkUntil<=Now &&
            FVector::DistSquared(City.Walkers[Speaker].Position,City.Walkers[Listener].Position)<FMath::Square(3.5))
            Speak(City,Listener,ReplyLine,.33f);
        return;
    }
    if (Now<NextChat) return;
    for (const auto& R : City.Residents)
    {
        if (!InRange(R.Agent,1100.) || !R.Mesh->IsVisible()) continue;
        const auto& Lead=City.Walkers[R.Agent];
        if (Lead.bFollower || !InRange(Lead.Partner,1200.) || Lead.TalkUntil>Now) continue;
        const auto& Partner=City.Walkers[Lead.Partner];
        if (Partner.TalkUntil>Now || FVector::DistSquared(Lead.Position,Partner.Position)>FMath::Square(3.) ||
            !City.Residents.ContainsByPredicate([&](const auto& Other) {
                return Other.Agent==Lead.Partner && Other.Mesh->IsVisible();
            })) continue;
        History.FindOrAdd(R.Agent);
        auto& OtherMemory=History.FindOrAdd(Lead.Partner);
        auto& Memory=History.FindChecked(R.Agent);
        // Original recordings share an index. New pairs occupy adjacent IDs.
        int32 Question=INDEX_NONE, Count=0;
        for (int32 I=0; I<OriginalPairs+23; ++I)
        {
            const int32 Ask=I<OriginalPairs ? I+1 : 14+2*(I-OriginalPairs);
            const int32 Answer=I<OriginalPairs ? Ask : Ask+1;
            if (Memory.Ambient.Contains(Ask) || OtherMemory.Ambient.Contains(Answer)) continue;
            if (Random.RandRange(1,++Count)==1) { Question=Ask; ReplyLine=Answer; }
        }
        if (Question!=INDEX_NONE && Speak(City,R.Agent,Question,.33f))
        {
            // Reserve both halves together. A dive or a player greeting may
            // interrupt the answer, but the pair must keep the same topic history.
            RememberLine(Memory.Ambient,Question,25);
            RememberLine(OtherMemory.Ambient,ReplyLine,25);
            Reply=Lead.Partner;
            ReplyAt=Lead.SpeakingUntil+Random.FRandRange(.08f,.19f);
            NextChat=Now+Random.FRandRange(18.f,31.f);
        }
        break;
    }
}

bool USailingMeridianAudio::Step(FVector Pos,int32 Surface,float Force)
{
    auto* PC=Cast<ASailingPlayerController>(GetWorld()->GetFirstPlayerController());
    if (!bListening || !PC || !PC->Sound().ReadyToPlay()) return false;
    auto& Sound=PC->Sound();
    const float Gain=.15f*FMath::Clamp(Force,.2f,1.8f)*Sound.Volume(ESailingAudioBus::World)*Sound.Volume(ESailingAudioBus::Effects);
    if (Gain<=0.f) return false;
    auto* C=Voice(Sound.ResidentFootstep(Surface),Pos,true,Gain);
    if (!C) return false;
    FSoundAttenuationSettings Foot;
    Foot.bAttenuate=Foot.bSpatialize=true;
    Foot.AttenuationShapeExtents=FVector(90.,0.,0.);
    Foot.FalloffDistance=1100.f;
    C->AdjustAttenuation(Foot);
    C->SetPitchMultiplier(Random.FRandRange(.965f,1.035f));
    C->Play();
    return true;
}

UAudioComponent* USailingMeridianAudio::Loop(FName Key,const FString& Asset,FVector Pos,float Gain,bool bSpatial)
{
    return Loop(Key,Find(Asset),Pos,Gain,bSpatial);
}

UAudioComponent* USailingMeridianAudio::Loop(FName Key,USoundBase* Recording,FVector Pos,float Gain,bool bSpatial)
{
    if (!Recording || Gain<.001f) return nullptr;
    Wanted.Add(Key);
    FLoop& Item=Loops.FindOrAdd(Key);
    auto* C=Item.Voice.Get();
    if (!C || C->GetSound()!=Recording || !C->IsPlaying())
    {
        if (C) C->FadeOut(.32f,0.f);
        C=Voice(Recording,Pos,bSpatial,Gain);
        if (!C) return nullptr;
        Item.Voice=C;
        const bool bEngine=Recording->GetName().StartsWith(TEXT("SW_Engine_"));
        if (bEngine)
        {
            FSoundAttenuationSettings Road;
            Road.bAttenuate=true;
            Road.bSpatialize=true;
            Road.AttenuationShapeExtents=FVector(500.,0.,0.);
            Road.FalloffDistance=8200.;
            C->AdjustAttenuation(Road);
        }
        C->FadeIn(.35f,bEngine ? 1.f : Gain);
    }
    else { C->SetWorldLocation(Pos); C->SetVolumeMultiplier(Gain); }
    return C;
}

void USailingMeridianAudio::Engine(FName Slot,const FString& Profile,FVector Pos,double Speed,double Max,float Load)
{
    const double Rpm=FMath::Clamp(Speed/FMath::Max(3.,Max)+.19*Load,0.,1.);
    const float High=FMath::SmoothStep(.38,.86,Rpm);
    const float Idle=1.f-FMath::SmoothStep(.025,.34,Rpm);
    const float Gain=.50f+.25f*Load;
    const TCHAR* Bands[]={TEXT("Idle"),TEXT("Low"),TEXT("High")};
    const float Levels[]={Idle,1.f-Idle-High,High};
    for (int32 Index=0; Index<UE_ARRAY_COUNT(Bands); ++Index)
    {
        const FName Key(*FString::Printf(TEXT("%s_%s"),*Slot.ToString(),Bands[Index]));
        const FString Asset=FString::Printf(TEXT("Engine_%s_%s_Loop"),*Profile,Bands[Index]);
        if (auto* C=Loop(Key,Asset,Pos,Gain*FMath::Sqrt(FMath::Max(0.f,Levels[Index]))))
            C->SetPitchMultiplier(FMath::Lerp(.84,1.19,Rpm));
    }
}

void USailingMeridianAudio::Mix(const USailingVoyageSound& Sound)
{
    if (!SoundMix) return;
    const float World=Sound.Volume(ESailingAudioBus::World);
    const TCHAR* Classes[]={TEXT("Ambience"),TEXT("SFX"),TEXT("Vehicles"),TEXT("NPC"),TEXT("UI"),TEXT("Music")};
    const TArray<float> Values={World*Sound.Volume(ESailingAudioBus::Ambience),World*Sound.Volume(ESailingAudioBus::Effects),
        Sound.Volume(ESailingAudioBus::Engine),World*Sound.Volume(ESailingAudioBus::People),Sound.Volume(ESailingAudioBus::Interface),Sound.Volume(ESailingAudioBus::Music)};
    if (Values==PreviousMix && bMixPushed) return;
    for (int32 I=0;I<Values.Num();++I)
        if (auto* Class=LoadObject<USoundClass>(nullptr,*(FString(Root)+TEXT("Routing/SC_")+Classes[I])))
        {
            // The mixer fades after world teardown. Keep the six routing classes
            // alive across travel, without retaining any of the recordings.
            if (!bMixPushed) GetWorld()->GetGameInstance()->RegisterReferencedObject(Class);
            UGameplayStatics::SetSoundMixClassOverride(this,SoundMix,Class,Values[I],1.f,.12f,false);
        }
    if (!bMixPushed) { UGameplayStatics::PushSoundMixModifier(this,SoundMix); bMixPushed=true; }
    PreviousMix=Values;
}

void USailingMeridianAudio::Silence()
{
    StopSpeech();
    for (auto& K : Loops) if (K.Value.Voice.IsValid()) K.Value.Voice->Stop();
    Loops.Reset();
}
void USailingMeridianAudio::EndPlay(EEndPlayReason::Type Reason)
{
    Silence();
    if (bMixPushed && SoundMix) UGameplayStatics::PopSoundMixModifier(this,SoundMix);
    if (Bank) Bank->CancelHandle();
    Super::EndPlay(Reason);
}

void USailingMeridianAudio::SetTraversalAudio(float LineLoad,FVector Anchor,float AirspeedMps,FVector Pilot)
{
    LineTension=FMath::Clamp(LineLoad,0.f,1.f);LineAnchor=Anchor;
    GliderSpeed=FMath::Clamp(AirspeedMps,0.f,50.f);GliderPilot=Pilot;
}

void USailingMeridianAudio::Advance(ASailingMegaIsland& City,ASailingYachtPawn& Yacht,float Dt)
{
    auto* PC=Cast<ASailingPlayerController>(Yacht.GetController());
    if (!PC) return;
    FVector Eye,Front,Right;PC->GetAudioListenerPosition(Eye,Front,Right);
    const FVector2D P=LocalXY(Eye);
    const auto& Cay=Sailing::Islands::NearestPier(P);
    const double Range=FVector2D::Distance(P,Cay.Pier());
    // Original beaches also have residents, sometimes far from a service pier.
    const bool bInRange=PC->Sound().Enabled() && (Range<420. ||
        City.Residents.ContainsByPredicate([&](const auto& R) {
            return R.Agent!=INDEX_NONE && FVector::DistSquared(Eye,R.Mesh->GetComponentLocation())<FMath::Square(3200.);
        }));
    // Give the first visible pier and buildings the front of the I/O queue.
    // The local sea and motor tracks can already play while the port streams.
    if (bInRange && !Bank && !bReady && (PC->Sound().ReadyToPlay() || City.ArrivalSceneryReady())) LoadBank();
    if (!bInRange || !PC->Sound().ReadyToPlay())
    {
        if (bListening) Silence();
        bListening=false;
        LastMode=255;
        return;
    }
    if (!bReady) return;
    bListening=true;
    UntilUpdate-=Dt;
    if (UntilUpdate>0) return;
    const float Elapsed=FMath::Clamp(float(.10-UntilUpdate),.10f,.4f);
    UntilUpdate=.10;
    Mix(PC->Sound());Wanted.Reset();
    const double Depth=Yacht.Explorer().DepthM();
    UpdateSpeech(City,Eye,Depth);
    const float Gain=.39f*(1.f-FMath::SmoothStep(20.,130.,Range))*(1.f-.91f*FMath::SmoothStep(.12,1.90,Depth));
    const FVector Pier=At(Cay.Pier(),.75);
    if (Range<130.)
    {
        const TCHAR* Place=Cay.Service==EMeridianService::Market ? TEXT("Market") : TEXT("Marina");
        const TCHAR* Time=City.LastLightLevel>.5f ? TEXT("Night") : TEXT("Day");
        Loop(TEXT("IslandLanding"),FString::Printf(TEXT("Amb_%s_%s_Loop"),Place,Time),Pier,Gain,false);
        Loop(TEXT("PierRigging"),TEXT("Pos_RiggingWind_Mono_Loop"),Pier,.18f*Gain);
    }
    if (City.LastRain>.025f && Range<36.)
        Loop(TEXT("LocalRain"),TEXT("Pos_RainAwning_Mono_Loop"),Pier,.26f*City.LastRain);
    if (City.Surveying()) Loop(TEXT("ResearchCraft"),City.SubmergedCraft() ? TEXT("Gadget_SubThruster_Loop") : TEXT("Gadget_DroneRotors_Loop"),City.SurveyCraft->GetComponentLocation(),.29f);
    if (LineTension>.02f) Loop(TEXT("Grapple"),TEXT("Gadget_GrappleTaut_Loop"),LineAnchor,.32f*LineTension);
    if (GliderSpeed>1.f) Loop(TEXT("Glider"),TEXT("Gadget_GliderAir_Loop"),GliderPilot,.4f*FMath::Min(GliderSpeed/20.f,1.f));
    if (City.Economy && City.EventLocation() && City.Economy->State.EventIndex!=AnnouncedEvent)
    {
        AnnouncedEvent=City.Economy->State.EventIndex;Event(TEXT("UI_WorldEvent"),{},.40f);
    }
    BrakeCooldown-=Elapsed;
    if (City.bDriving && City.PlayerCar)
    {
        const FString Model=City.PlayerCar->GetStaticMesh()->GetName();
        const FString Profile=Model.Contains(TEXT("Offroad")) ? TEXT("Offroad") : Model.Contains(TEXT("Buggy")) ? TEXT("Buggy") : TEXT("Sport");
        Engine(TEXT("PlayerEngine"),Profile,City.PlayerCar->Bounds.Origin,FMath::Abs(City.CarSpeed),City.CarMaxSpeed,FMath::Abs(City.CarInput.X));
        const float Speed=FMath::Abs(City.CarSpeed);
        if (LastRoadSpeed>3.f && BrakeCooldown<=0)
        {
            if (LastRoadSpeed-Speed>Elapsed*4.f) { Event(TEXT("Veh_Brake"),City.CarPosition,.36f);BrakeCooldown=1.0; }
            else if (Speed>9.f && FMath::Abs(City.CarInput.X)>.84f) { Event(TEXT("Veh_TyreSqueal"),City.CarPosition,.28f);BrakeCooldown=2.5; }
            else if (Speed-LastRoadSpeed>Elapsed*3.2f) { Event(*FString::Printf(TEXT("Engine_%s_Accel"),*Profile),City.CarPosition,.21f);BrakeCooldown=2.1; }
        }
        LastRoadSpeed=Speed;
        if (Profile==TEXT("Buggy") && Speed>1. && (P.Y>255. || P.X>534.))
            Loop(TEXT("TyresDirt"),TEXT("Veh_RollDirt_Loop"),City.CarPosition,.19f);
        if (City.LastRain>.15f && FMath::Abs(City.CarSpeed)>2.)
            Loop(TEXT("Tyres"),TEXT("Veh_RollWet_Loop"),City.CarPosition,.12f*City.LastRain);
    }
    if (City.bLiftingCar && City.OffroadCar) Loop(TEXT("Davit"),TEXT("Veh_DavitWinch_Loop"),City.OffroadCar->GetComponentLocation(),.33f);
    const auto& Explorer=Yacht.Explorer();
    const uint8 Mode=uint8(Explorer.Mode());
    if (LastMode!=255 && LastMode!=Mode && Explorer.Mode()==ESkipperMode::RoadCar) Event(TEXT("Veh_DoorSlam"),Eye,.29f);
    LastMode=Mode;
    for (auto I=Loops.CreateIterator();I;++I)
        if (!Wanted.Contains(I.Key())) { if (auto* C=I.Value().Voice.Get()) C->FadeOut(.40f,0.f); I.RemoveCurrent(); }
}
