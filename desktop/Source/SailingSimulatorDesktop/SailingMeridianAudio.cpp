#include "SailingMeridianAudio.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Components/AudioComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/AssetManager.h"
#include "Engine/LevelStreamingDynamic.h"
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
#include "Sound/SoundClass.h"
#include "Sound/SoundMix.h"
#include "Sound/SoundWave.h"

using namespace Sailing::Meridian;
namespace
{
const TCHAR* Root=TEXT("/Game/Audio/MegaIsland/");
struct FDistrict { const TCHAR* Name; FVector2D Center; const TCHAR* Accent; };
const FDistrict Districts[]={
    {TEXT("Downtown"),{211,63},TEXT("Pos_BrakeDistant")},{TEXT("CargoPort"),{15,-365},TEXT("Pos_CraneHook")},
    {TEXT("Marina"),{-258,-355},TEXT("Pos_Gull")},{TEXT("Market"),{-178,-125},TEXT("Pos_MarketShutter")},
    {TEXT("NorthHills"),{27,558},TEXT("Pos_CanopyBird")},{TEXT("RockCape"),{-800,-60},TEXT("Pos_RockBreaker")}
};
struct FRoom { const TCHAR* Id; const TCHAR* Tone; const TCHAR* Local; const TCHAR* Action; };
const FRoom Rooms[]={
    {TEXT("harbor-office"),TEXT("HarbourOffice"),nullptr,TEXT("Int_TerminalKey")},
    {TEXT("boat-yard"),TEXT("Shipyard"),TEXT("Int_DockSlosh_Loop"),TEXT("Int_PneumaticTool")},
    {TEXT("meridian-tower"),TEXT("MeridianTower"),nullptr,nullptr},
    {TEXT("passage-gallery"),TEXT("Passage"),TEXT("Music_GalleryLounge_Loop"),TEXT("Int_Till")},
    {TEXT("island-garage"),TEXT("Garage"),TEXT("Int_CarLift_Loop"),TEXT("Int_ImpactWrench")},
    {TEXT("quay-lounge"),TEXT("QuayLounge"),TEXT("Music_QuayBeat_Loop"),TEXT("Int_Glasses")}
};
FVector Ground(FVector2D P,double Offset=1.) { return At(P,SampleCoast(OriginM+P).GroundM+Offset); }
}

void USailingMeridianAudio::BeginPlay()
{
    Super::BeginPlay();
    Random.GenerateNewSeed();
    bool bLoaded=false;
    Level=ULevelStreamingDynamic::LoadLevelInstance(this,TEXT("/Game/Audio/MegaIsland/L_MeridianAcoustics"),FVector::ZeroVector,FRotator::ZeroRotator,bLoaded);
    if (!bLoaded) UE_LOG(LogTemp,Error,TEXT("Meridian acoustic level could not be streamed"));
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
        bReady=Sounds.Num()==402 && SoundMix!=nullptr;
        if (bReady) UE_LOG(LogTemp,Display,TEXT("Meridian audio bank ready (%d sounds)"),Sounds.Num());
        if (!bReady) UE_LOG(LogTemp,Error,TEXT("Meridian audio bank incomplete: %d/402 sounds"),Sounds.Num());
    }));
}

USoundBase* USailingMeridianAudio::Find(const FString& Name) const
{
    const auto* S=Sounds.Find(*Name);return S ? S->Get() : nullptr;
}
bool USailingMeridianAudio::Covers(FVector WorldCm) const
{
    return bReady && bListening && LocalXY(WorldCm).SizeSquared()<FMath::Square(920.);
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

bool USailingMeridianAudio::Step(FVector Pos,int32 Surface,float Force)
{
    if (!Covers(Pos) || Surface<0 || Surface>=6) return false;
    if (auto* C=Voice(Find(TEXT("MS_Footstep_Surface")),Pos,true,.16f*FMath::Clamp(Force,.2f,1.8f)))
    {
        C->SetIntParameter(TEXT("SurfaceType"),Surface);
        C->SetLowPassFilterEnabled(true);
        C->SetLowPassFilterFrequency(2300.f);
        C->Play();
        return true;
    }
    return false;
}

UAudioComponent* USailingMeridianAudio::Loop(FName Key,const FString& Asset,FVector Pos,float Gain,bool bSpatial)
{
    if (Gain<.001f) return nullptr;
    Wanted.Add(Key);
    FLoop& Item=Loops.FindOrAdd(Key);
    auto* C=Item.Voice.Get();
    if (!C || Item.Asset!=FName(*Asset))
    {
        if (C) C->FadeOut(.32f,0.f);
        C=Voice(Find(Asset),Pos,bSpatial,Gain);
        if (!C) return nullptr;
        Item={C,*Asset};
        const bool bEngine=Asset.StartsWith(TEXT("Engine_"));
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

void USailingMeridianAudio::Zones(const FVector2D& P,float Night,float Interior,float Gain,float Dt)
{
    int32 A=INDEX_NONE,B=INDEX_NONE;
    double D0=DBL_MAX,D1=DBL_MAX;
    for (int32 I=0; I<UE_ARRAY_COUNT(Districts); ++I)
    {
        const double D=FVector2D::Distance(P,Districts[I].Center);
        if (D<D0) { B=A;D1=D0;A=I;D0=D; }
        else if (D<D1) { B=I;D1=D; }
    }
    const double W=.5*(1.-FMath::SmoothStep(0.,145.,D1-D0));
    if (A>B) Swap(A,B);
    const float Weight=FVector2D::Distance(P,Districts[B].Center)<FVector2D::Distance(P,Districts[A].Center) ? 1.-W : W;
    if (Pair!=FIntPoint(A,B) || !Zone)
    {
        if (Zone) Zone->FadeOut(2.f,0.f);
        Zone=Voice(Find(TEXT("MS_Zone_Ambience")),FVector::ZeroVector,false,Gain);
        if (!Zone) return;
        Pair=FIntPoint(A,B);
        for (int32 I=0; I<2; ++I)
            for (const TCHAR* Time : {TEXT("Day"),TEXT("Night")})
                Zone->SetObjectParameter(*FString::Printf(TEXT("%s%s"),I?TEXT("B"):TEXT("A"),Time),
                    Find(FString::Printf(TEXT("Amb_%s_%s_Loop"),Districts[I?B:A].Name,Time)));
        TArray<UObject*> Accents;
        const int32 Nearest=Weight<.5 ? A : B;
        if (const auto* BankNames=Variants.Find(Districts[Nearest].Accent))
            for (auto N : *BankNames) Accents.Add(Find(N.ToString()));
        Zone->SetObjectArrayParameter(TEXT("Accents"),Accents);
        Zone->SetFloatParameter(TEXT("AccentPeriod"),Random.FRandRange(35.f,74.f));
        SmoothedBlend=Weight;Zone->SetFloatParameter(TEXT("DistrictBlend"),Weight);
        Zone->SetFloatParameter(TEXT("Night"),Night);Zone->FadeIn(2.f,Gain);
    }
    const float Alpha=1.f-FMath::Exp(-Dt/.75f);
    SmoothedBlend=FMath::Lerp(SmoothedBlend,Weight,Alpha);
    SmoothedInterior=FMath::Lerp(SmoothedInterior,Interior,Alpha);
    Zone->SetFloatParameter(TEXT("Night"),Night);Zone->SetFloatParameter(TEXT("DistrictBlend"),SmoothedBlend);
    Zone->SetLowPassFilterEnabled(SmoothedInterior>.003f);
    Zone->SetLowPassFilterFrequency(FMath::Exp(FMath::Lerp(FMath::Loge(20000.f),FMath::Loge(500.f),SmoothedInterior)));
    Zone->SetVolumeMultiplier(Gain*(1.f-.72f*SmoothedInterior));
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
    if (Zone) { Zone->Stop();Zone=nullptr; }
    for (auto& K : Loops) if (K.Value.Voice.IsValid()) K.Value.Voice->Stop();
    Loops.Reset();Pair={INDEX_NONE,INDEX_NONE};
}
void USailingMeridianAudio::EndPlay(EEndPlayReason::Type Reason)
{
    Silence();
    if (bMixPushed && SoundMix) UGameplayStatics::PopSoundMixModifier(this,SoundMix);
    if (Level) Level->SetIsRequestingUnloadAndRemoval(true);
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
    const double Range=P.Size();
    const bool bHear=PC->Sound().ReadyToPlay() && Range<1100.;
    if (!bHear) { if (bListening) Silence(); bListening=false; LastMode=255;return; }
    if (!bReady) { LoadBank(); return; }
    bListening=true;
    UntilUpdate-=Dt;
    if (UntilUpdate>0) return;
    const float Elapsed=FMath::Clamp(float(.10-UntilUpdate),.10f,.4f);
    UntilUpdate=.10;
    Mix(PC->Sound());Wanted.Reset();
    const double Depth=Yacht.Explorer().DepthM();
    const float Gain=.43f*(1.f-FMath::SmoothStep(730.,1100.,Range))*(1.f-.91f*FMath::SmoothStep(.12,1.90,Depth));
    int32 Room=INDEX_NONE;FVector RoomSource=Eye;float BestRoom=FLT_MAX;
    for (int32 I=0;I<UE_ARRAY_COUNT(Rooms);++I)
        for (const auto& Site : Buildings)
        {
            if (FCString::Strcmp(Rooms[I].Id,Site.Id)) continue;
            const FVector Base=Ground(Site.Center,0.);
            const FVector Offset=(Eye-Base)*.01;
            const double Bottom=FMath::Max(1.05,Base.Z*.01+.03);
            if (FMath::Abs(Offset.X)<Site.Size.X*.5-.16 && FMath::Abs(Offset.Y)<Site.Size.Y*.5-.16 &&
                Eye.Z*.01>Bottom-.1 && Eye.Z*.01<Bottom+Site.Height-.4 && Offset.SizeSquared2D()<BestRoom)
            { Room=I;RoomSource=Ground(Site.Center+FVector2D(1.,2.),1.65);BestRoom=Offset.SizeSquared2D(); }
            break;
        }
    Zones(P,FMath::Clamp(City.LastLightLevel,0.f,1.f),Room!=INDEX_NONE,Gain,Elapsed);
    if (Room!=INDEX_NONE)
    {
        const auto& R=Rooms[Room];
        Loop(TEXT("RoomTone"),FString::Printf(TEXT("Room_%s_Loop"),R.Tone),RoomSource,.22f);
        if (R.Local)
        {
            const bool bMusic=FStringView(R.Local).StartsWith(TEXT("Music_"));
            Loop(TEXT("InsideSource"),R.Local,RoomSource,bMusic ? (PC->Sound().Station()>=0 ? .044f : .21f) : .14f,!bMusic);
        }
        InteriorAccentIn-=Elapsed;
        if (Room!=LastRoom) InteriorAccentIn=Random.FRandRange(3.f,8.f);
        if (InteriorAccentIn<=0)
        {
            if (R.Action) Event(Room==0 && Random.FRand()<.23f ? FName(TEXT("Int_DispatchPA")) : FName(R.Action),RoomSource,.21f);
            InteriorAccentIn=Random.FRandRange(8.f,24.f);
        }
    }
    LastRoom=Room;
    struct FEmitter { const TCHAR* Sound; FVector2D P; float Max,Level; };
    const FEmitter Emitters[]={
        {TEXT("Pos_PortCrane_Mono_Loop"),{8,-336},195,.42f},{TEXT("Pos_HVAC_Mono_Loop"),{185,-65},27,.22f},
        {TEXT("Pos_Transformer_Mono_Loop"),{19,-310},32,.22f},{TEXT("Pos_Fountain_Mono_Loop"),{211,63},29,.25f},
        {TEXT("Pos_Neon_Mono_Loop"),{-61,-120},14,.15f},{TEXT("Pos_Cafe_Mono_Loop"),{-255,-85},28,.23f},
        {TEXT("Pos_Brazier_Mono_Loop"),Braziers[0],16,.32f},{TEXT("Pos_Brazier_Mono_Loop"),Braziers[1],16,.32f},
        {TEXT("Pos_SteamVent_Mono_Loop"),{-344,-210},23,.20f},{TEXT("Pos_RiggingWind_Mono_Loop"),{-260,-366},52,.26f},
        {TEXT("Pos_CliffWind_Mono_Loop"),{-773,-69},88,.37f},{TEXT("NPC_CrowdMarket_01_Loop"),{-178,-125},36,.30f},
        {TEXT("NPC_CrowdQuay_01_Loop"),{-260,-353},27,.21f},{TEXT("NPC_CrowdBar_01_Loop"),{-257,-76},16,.21f}};
    for (int32 I=0;I<UE_ARRAY_COUNT(Emitters);++I)
    {
        const auto& E=Emitters[I];
        double D=FVector2D::Distance(P,E.P);
        if (D<E.Max) Loop(FName(TEXT("MeridianEmitter"),I+1),E.Sound,Ground(E.P),E.Level);
    }
    if (City.LastRain>.025f)
        Loop(TEXT("LocalRain"),Room==INDEX_NONE ? TEXT("Pos_RainStreet_Mono_Loop") : TEXT("Pos_RainAwning_Mono_Loop"),
            Room==INDEX_NONE ? Eye+FVector(110,155,190) : RoomSource+FVector(0,0,280),.32f*City.LastRain);
    if (Room==INDEX_NONE && FVector2D::Distance(P,{183,-51})<24 && Eye.Z>Ground({183,-51}).Z+850)
        Loop(TEXT("SkyDeck"),TEXT("Int_SkyDeckWind_Loop"),Eye+FVector(0,0,100),.35f);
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
    TArray<TPair<double,int32>,TInlineAllocator<16>> AudibleCars;
    for (int32 Index=0; Index<City.Cars.Num(); ++Index)
    {
        const auto& C=City.Cars[Index];
        if (!C.Mesh || !C.Mesh->IsVisible()) continue;
        const double Distance=FVector::DistSquared(Eye,C.Mesh->Bounds.Origin);
        if (Distance<FMath::Square(8000.)) AudibleCars.Emplace(Distance,Index);
    }
    AudibleCars.Sort([](const auto& A,const auto& B){return A.Key<B.Key;});
    for (int32 I=0; I<FMath::Min(3,AudibleCars.Num()); ++I)
    {
        const int32 Index=AudibleCars[I].Value;
        const auto& C=City.Cars[Index];
        const bool bDiesel=C.Size.Z>1.9;
        Engine(FName(TEXT("TrafficEngine"),Index+1),bDiesel ? TEXT("Truck") : TEXT("Sport"),
            C.Mesh->Bounds.Origin,C.Speed,USailingExplorer::SprintSpeedCmS*.021*C.TypePace,.36f);
    }
    if (City.bLiftingCar && City.OffroadCar) Loop(TEXT("Davit"),TEXT("Veh_DavitWinch_Loop"),City.OffroadCar->GetComponentLocation(),.33f);
    if (City.TradeBoats[0] && City.TradeBoats[0]->IsVisible() && FVector::DistSquared(City.TradeBoats[0]->Bounds.Origin,Eye)<FMath::Square(8500.))
        Loop(TEXT("Workboat"),TEXT("Veh_Workboat_Loop"),City.TradeBoats[0]->Bounds.Origin,.29f);
    WeldIn-=Elapsed;
    if (City.HarbourFX && City.HarbourFX->WeldingPower()>.30f && WeldIn<=0 && FVector2D::Distance(P,WeldingBench)<48.)
    { Event(TEXT("Pos_WeldArc"),Ground(WeldingBench,1.35),.32f);WeldIn=Random.FRandRange(.45f,1.2f); }
    AccentIn-=Elapsed;
    if (AccentIn<=0 && Room==INDEX_NONE)
    {
        const FVector2D Lighthouse(-310,-509);
        if (FVector2D::Distance(P,Lighthouse)<220.) Event(TEXT("Pos_LighthouseHorn"),Ground(Lighthouse,12.),.26f);
        else if (FVector2D::Distance(P,{0,-335})<130.) Event(TEXT("Pos_PortSiren"),Ground({0,-335},18.),.22f);
        AccentIn=Random.FRandRange(100.f,225.f);
    }
    const auto& Explorer=Yacht.Explorer();
    const uint8 Mode=uint8(Explorer.Mode());
    if (LastMode!=255 && LastMode!=Mode && Explorer.Mode()==ESkipperMode::RoadCar) Event(TEXT("Veh_DoorSlam"),Eye,.29f);
    if (Explorer.LastWaterEntry().Sequence!=LastEntry)
    {
        if (LastMode!=255) Event(TEXT("Move_WaterEntry"),Explorer.LastWaterEntry().ContactCm,.34f);
        LastEntry=Explorer.LastWaterEntry().Sequence;
    }
    if (Explorer.SwimBreathSequence()!=LastBreath && Explorer.Mode()==ESkipperMode::Swim)
        Event(TEXT("Gadget_ScubaBubbles"),Eye+Front*12.,.22f);
    LastBreath=Explorer.SwimBreathSequence();
    LastMode=Mode;
    for (auto I=Loops.CreateIterator();I;++I)
        if (!Wanted.Contains(I.Key())) { if (auto* C=I.Value().Voice.Get()) C->FadeOut(.40f,0.f); I.RemoveCurrent(); }
}
