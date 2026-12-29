#include "SailingMeridianAudio.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Components/AudioComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "SailingExplorer.h"
#include "SailingHarbourFX.h"
#include "SailingMegaIsland.h"
#include "SailingPlayerController.h"
#include "SailingPortState.h"
#include "SailingTrial.h"
#include "SailingVoyageSound.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundClass.h"
#include "Sound/SoundMix.h"
#include "Sound/SoundWave.h"

using namespace Sailing::Meridian;
namespace
{
const TCHAR* Root=TEXT("/Game/Audio/MegaIsland/");
constexpr int32 TopicCount=6;
const TCHAR* const Greetings[]={
    TEXT("Hey there!"), TEXT("How's it going?"), TEXT("How's the weather out there?"),
    TEXT("Good to see you."), TEXT("Hey, need a hand?"), TEXT("Take care."), TEXT("See you around.")
};
constexpr int32 BankSize=402+4*(TopicCount+UE_ARRAY_COUNT(Greetings));

// Each pair has a lead and a respondent, including when both use similar rigs.
FString SpeechKey(int32 Role, bool bRespondent, int32 Line)
{
    const bool bFemale=StreetPeople[Role].Frame==1;
    const TCHAR* Actor=bFemale ? (bRespondent ? TEXT("Rae") : TEXT("June")) :
                                (bRespondent ? TEXT("Finn") : TEXT("Miles"));
    return FString::Printf(TEXT("Talk_%s_%02d"),Actor,Line);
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
    return .94f*Level/(Level+.092f);
}

bool USailingMeridianAudio::Speak(ASailingMegaIsland& City,int32 Agent,int32 Line,float Gain)
{
    auto& Person=City.Walkers[Agent];
    const bool bRespondent=Person.Partner!=INDEX_NONE ? Person.bFollower : (Agent&1)!=0;
    auto* Clip=Find(SpeechKey(Person.Appearance,bRespondent,Line));
    auto* C=Voice(Clip,At(Person.Position)+FVector(0,0,152),true,Gain);
    if (!C) return false;
    Speech=C;
    Speaker=Agent;
    SpeechLevel=0.f;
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
    if (bReturn && Speaker==Agent && Speech.IsValid() && Speech->IsPlaying()) return {};
    StopSpeech();
    // Keep the text and voice on the same line, even with sound disabled.
    const int32 First=bService ? 3 : bReturn ? 5 : 0;
    const int32 Count=bService || bReturn ? 2 : 4;
    int32 Index=First+Random.RandRange(0,Count-1);
    if (Index==LastGreeting) Index=First+(Index-First+1)%Count;
    LastGreeting=Index;
    if (!bReturn) Person.GreetingUntil=City.CityTime+2.45;
    Person.TalkUntil=City.CityTime+(bService ? 5. : 4.);
    NextChat=City.CityTime+7.;
    const auto* PC=Cast<ASailingPlayerController>(GetWorld()->GetFirstPlayerController());
    if (PC && PC->Sound().ReadyToPlay() && bReady)
        Speak(City,Agent,TopicCount+1+Index,.47f);
    return Greetings[Index];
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
            Speak(City,Listener,Topic,.33f);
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
        Topic=Topic==0 ? Random.RandRange(1,TopicCount) : (Topic-1+Random.RandRange(1,TopicCount-1))%TopicCount+1;
        if (Speak(City,R.Agent,Topic,.33f))
        {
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
            UGameplayStatics::SetSoundMixClassOverride(this,SoundMix,Class,Values[I],1.f,.12f,false);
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
    const bool bHear=PC->Sound().ReadyToPlay() && (Range<420. ||
        City.Residents.ContainsByPredicate([&](const auto& R) {
            return R.Agent!=INDEX_NONE && FVector::DistSquared(Eye,R.Mesh->GetComponentLocation())<FMath::Square(3200.);
        }));
    if (!bHear) { if (bListening) Silence(); bListening=false; LastMode=255;return; }
    if (!bReady) { LoadBank(); return; }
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
