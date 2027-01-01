#if WITH_DEV_AUTOMATION_TESTS
#include "Animation/AnimSequence.h"
#include "Animation/MorphTarget.h"
#include "Animation/SkeletalMeshActor.h"
#include "Animation/Skeleton.h"
#include "Camera/CameraActor.h"
#include "Camera/PlayerCameraManager.h"
#include "Camera/CameraComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/AudioComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "ImageUtils.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/ScopeExit.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "SailingCrowdMotion.h"
#include "SailingExplorer.h"
#include "SailingMegaIsland.h"
#include "SailingMeridianAudio.h"
#include "SailingPlayerController.h"
#include "SailingTrial.h"
#include "SailingVoyageSound.h"
#include "Sound/SoundWave.h"
#include "UnrealClient.h"

using namespace Sailing::Meridian;
namespace
{
UAnimSequence* Performance(int32 Rig,EPerformance Action,int32 Take)
{
    return LoadObject<UAnimSequence>(nullptr,*ResidentClipPath(Rig,Action,Take));
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMeridianStreetLifeTest,"Sailing.Meridian.StreetLife",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::NonNullRHI | EAutomationTestFlags::EngineFilter)

bool FMeridianStreetLifeTest::RunTest(const FString&)
{
    auto* World=GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
    auto* PC=World ? World->GetFirstPlayerController() : nullptr;
    auto* Yacht=PC ? PC->GetPawn<ASailingYachtPawn>() : nullptr;
    auto* City=Yacht ? Yacht->Meridian() : nullptr;
    if (!TestNotNull(TEXT("Meridian city life"),City)) return false;
    auto& Explorer=Yacht->Explorer();
    if (!Explorer.Away()) Yacht->ToggleExplorer();
    ON_SCOPE_EXIT { if (Explorer.Away()) Yacht->ToggleExplorer(); };
    const auto Port=Sailing::Islands::FirstStop(EMeridianService::Port).Counter();
    Explorer.Arrive(*Yacht,At(Port-FVector(0.,7.,0.)),true);
    TSet<int32> Beaches,Appearances,Clerks,Moving,Looked;
    int32 Pairs=0;
    for (const auto& Person : City->Walkers)
    {
        Appearances.Add(Person.Appearance);
        if (Person.Path!=INDEX_NONE) Beaches.Add(Person.Path);
        if (Person.bFollower) ++Pairs;
    }
    TestEqual(TEXT("The forty inhabited islands have separate beach routes"),Beaches.Num(),40);
    TestEqual(TEXT("Every authored appearance is assigned"),Appearances.Num(),StreetPersonCount);
    TestTrue(TEXT("Companions walk together on island trails"),Pairs>=15);
    for (int32 Step=0; Step<110; ++Step)
    {
        City->Advance(*Yacht,.12f);
        for (const auto& R : City->Residents)
        {
            if (R.Agent==INDEX_NONE || !R.Mesh->IsVisible()) continue;
            const auto& Person=City->Walkers[R.Agent];
            if (Person.Path==INDEX_NONE) Clerks.Add(R.Agent);
            else if (Person.Pace>.5) Moving.Add(R.Agent);
            if (const auto* Motion=Cast<USailingCrowdMotion>(R.Mesh->GetAnimInstance()))
                if (FMath::Abs(Motion->HeadTurn().Yaw)>10.) Looked.Add(R.Agent);
        }
    }
    TestTrue(TEXT("The starting harbour has a visible clerk, walking locals and natural head motion"),
        !Clerks.IsEmpty() && Moving.Num()>=2 && !Looked.IsEmpty());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingResidentSpeechTest,"Sailing.Audio.ResidentSpeech",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::NonNullRHI | EAutomationTestFlags::EngineFilter)

bool FSailingResidentSpeechTest::RunTest(const FString&)
{
    auto* World=GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
    auto* PC=World ? Cast<ASailingPlayerController>(World->GetFirstPlayerController()) : nullptr;
    auto* Yacht=PC ? PC->GetPawn<ASailingYachtPawn>() : nullptr;
    auto* City=Yacht ? Yacht->Meridian() : nullptr;
    if (!TestNotNull(TEXT("Inhabited islands"),City)) return false;
    auto* Audio=City->IslandAudio();
    if (!TestNotNull(TEXT("Island audio component"),Audio)) return false;
    const auto CheckPlayback=[=,this]() -> bool
    {
        const bool bEnabled=PC->Sound().Enabled();
        PC->Sound().SetEnabled(true);
        auto& Explorer=Yacht->Explorer();
        if (!Explorer.Away()) Yacht->ToggleExplorer();
        ON_SCOPE_EXIT {
            Audio->StopSpeech();
            if (Explorer.Away()) Yacht->ToggleExplorer();
            PC->Sound().SetEnabled(bEnabled);
        };
        if (!TestTrue(TEXT("Island recordings have streamed"),Audio->Ready())) return false;
        for (const TCHAR* Actor : {TEXT("June"),TEXT("Miles"),TEXT("Rae"),TEXT("Finn")})
            for (int32 Line=1;Line<=69;++Line)
            {
                const FString Key=FString::Printf(TEXT("Talk_%s_%02d"),Actor,Line);
                auto* Wave=Cast<USoundWave>(Audio->Find(Key));
                TestTrue(Key,Wave && Wave->NumChannels==1 && !Wave->IsLooping() && Wave->GetDuration()>.3f &&
                    Wave->GetSoundClass() && Wave->GetAttenuationSettingsToApply());
            }
        const int32 Lead=City->Walkers.IndexOfByPredicate([](const auto& W){return !W.bFollower && W.Partner!=INDEX_NONE;});
        if (!TestTrue(TEXT("A pair walks together"),Lead!=INDEX_NONE)) return false;
        const auto& A=City->Walkers[Lead];
        Explorer.Arrive(*Yacht,At(A.Position)+FVector(0,200,5),true);
        for (int32 I=0;I<12;++I) City->Advance(*Yacht,.1f);
        const FVector Ear=At(A.Position)+FVector(0,200,160);
        Audio->StopSpeech();
        Audio->NextChat=0.;
        Audio->UpdateSpeech(*City,Ear,0.f);
        if (!TestTrue(TEXT("Lead starts a spatial line near the listener"),Audio->Speaker==Lead &&
            Audio->Speech.IsValid() && Audio->Speech->IsPlaying() && Audio->Speech->bAllowSpatialization)) return false;
        TestEqual(TEXT("Reply belongs to the walking companion"),Audio->Reply,A.Partner);
        auto* Question=Audio->Speech->GetSound();
        const int32 Answer=Audio->ReplyLine;
        Audio->Speech->Stop();
        Audio->ReplyAt=City->CityTime;
        Audio->UpdateSpeech(*City,Ear,0.f);
        if (!TestTrue(TEXT("Different voice answers on the same topic"),Audio->Speaker==A.Partner &&
            Audio->Speech.IsValid() && Audio->Speech->GetSound()!=Question &&
            Audio->Speech->GetSound()->GetName().Right(2)==FString::Printf(TEXT("%02d"),Answer))) return false;
        Audio->UpdateSpeech(*City,Ear,1.f);
        TestFalse(TEXT("Speech stops underwater"),Audio->Speech.IsValid());
        Audio->NextChat=0.;
        Audio->UpdateSpeech(*City,Ear,0.f);
        const FString Greeting=Audio->Greet(*City,Lead,false);
        TestTrue(TEXT("Talking to the player cancels the queued reply"),Audio->Reply==INDEX_NONE);
        TestFalse(TEXT("Conversation has a subtitle"),Greeting.IsEmpty());
        TestTrue(TEXT("The greeting plays at the resident"),Audio->Speech.IsValid() &&
            Audio->Speech->GetSound()->GetName().EndsWith(FString::Printf(TEXT("_%02d"),Audio->History.FindChecked(Lead).Direct.Last())) &&
            FVector::Dist(Audio->Speech->GetComponentLocation(),At(A.Position)+FVector(0,0,152))<1.);
        TSet<FString> Spoken;
        TSet<USoundBase*> Takes;
        Spoken.Add(Greeting);
        for (int32 I=0; I<53; ++I)
        {
            if (I>0) Spoken.Add(Audio->Greet(*City,Lead,false));
            auto* Current=Audio->Speech.Get();
            if (!TestTrue(TEXT("A real spatial recording starts at each interaction"),
                Current && Current->IsPlaying() && Current->bAllowSpatialization && Current->GetSound())) return false;
            Takes.Add(Current->GetSound());
            Current->Stop();
        }
        TestEqual(TEXT("Distinct recordings for the same resident"),Takes.Num(),53);
        TestEqual(TEXT("Distinct spoken subtitles for the same resident"),Spoken.Num(),53);
        AddInfo(FString::Printf(TEXT("Walker %d started %d distinct recordings for %d lines"),Lead,Takes.Num(),Spoken.Num()));
        // Use real agents and the normal interaction path with sound muted for
        // the stress run. Avoid scheduling thousands of voices on the same frame.
        Audio->StopSpeech();
        PC->Sound().SetEnabled(false);
        const auto Original=City->Walkers;
        auto History=Audio->History;
        ON_SCOPE_EXIT { City->Walkers=Original; Audio->History=MoveTemp(History); };
        int32 Minimum=53;
        TSet<int32> Rigs;
        for (int32 I=0; I<City->Walkers.Num(); ++I)
        {
            const auto& Person=City->Walkers[I];
            Rigs.Add(Person.Appearance);
            const bool Service=Person.Job==EPerformance::Counter || Person.Job==EPerformance::Workshop;
            TSet<FString> Unique;
            for (int32 Trigger=0; Trigger<53; ++Trigger)
            {
                const FString Text=Audio->Greet(*City,I,Service);
                if (!Text.IsEmpty()) Unique.Add(Text);
            }
            Minimum=FMath::Min(Minimum,Unique.Num());
            if (Unique.Num()!=53)
            {
                AddError(FString::Printf(TEXT("Walker %d returned only %d unique lines"),I,Unique.Num()));
                return false;
            }
        }
        AddInfo(FString::Printf(TEXT("%d residents, %d rigs, minimum %d unique subtitles in 53 consecutive interactions"),
            City->Walkers.Num(),Rigs.Num(),Minimum));
        // Measure the mixer envelope and the real near-field mesh over the next
        // utterance, after the synchronous stress run has restored the residents.
        FString Frames;
        FParse::Value(FCommandLine::Get(),TEXT("MeridianSpeechFrames="),Frames);
        ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([=,this,Started=0.,Peak=0.f,Pose=0.f,Other=0.f,LOD0=false,
            Progress=0.f,Viseme=0.f,Gaze=0.f,Convergence=0.f,Flare=0.f,Chin=0.f,EyeSmile=0.f,
            Lid=0.f,Dimple=0.f,JawSide=0.f,LipLower=0.f,Shot=0,Warmup=0,Camera=TWeakObjectPtr<ACameraActor>()]() mutable
        {
            if (Warmup==0)
            {
                PC->Sound().SetEnabled(true);
                if (!Yacht->Explorer().Away()) Yacht->ToggleExplorer();
                Yacht->Explorer().Arrive(*Yacht,At(City->Walkers[Lead].Position)+FVector(0,125,5),true);
                if (!Frames.IsEmpty())
                {
                    IFileManager::Get().MakeDirectory(*Frames,true);
                    Camera=World->SpawnActor<ACameraActor>();
                    Camera->GetCameraComponent()->SetFieldOfView(23.f);
                    Camera->GetCameraComponent()->SetConstraintAspectRatio(false);
                    PC->SetViewTarget(Camera.Get());
                    PC->PlayerCameraManager->SetGameCameraCutThisFrame();
                }
            }
            if (Camera.IsValid())
            {
                const FVector Foot=At(City->Walkers[Lead].Position);
                FVector Aim=Foot+FVector(0,0,StreetPeople[City->Walkers[Lead].Appearance].Frame ? 154. : 166.);
                for (const auto& R : City->Residents)
                    if (R.Agent==Lead && R.Mesh->IsVisible())
                    {
                        const FVector Head=R.Mesh->GetSocketLocation(TEXT("head"));
                        Aim.X=Head.X;
                        Aim.Y=Head.Y;
                        break;
                    }
                const FVector Eye=Aim+(Yacht->WorldFocus()-Foot).GetSafeNormal2D()*118.+FVector(0,0,2.);
                Camera->SetActorLocationAndRotation(Eye,(Aim-Eye).Rotation());
            }
            // Streaming and shader compilation after a crossing can stall the
            // game thread for longer than a short line plays on the audio thread.
            if (++Warmup<=24) return false;
            if (!Started)
            {
                Started=FPlatformTime::Seconds();
                Audio->Greet(*City,Lead,false);
                return false;
            }
            Progress=FMath::Max(Progress,Audio->SpeechProgress);
            Peak=FMath::Max(Peak,Audio->JawOpening(Lead));
            Other=FMath::Max(Other,Audio->JawOpening(City->Walkers[Lead].Partner));
            for (const auto& R : City->Residents)
                if (R.Agent==Lead && R.Mesh->IsVisible())
                {
                    LOD0|=R.Mesh->GetForcedLOD()==1;
                    Pose=FMath::Max(Pose,R.Mesh->GetMorphTarget(TEXT("Speak")));
                    Viseme=FMath::Max(Viseme,R.Mesh->GetMorphTarget(TEXT("Purse"))+R.Mesh->GetMorphTarget(TEXT("Stretch")));
                    Gaze=FMath::Max(Gaze,FMath::Abs(R.Mesh->GetMorphTarget(TEXT("GazeX"))));
                    Convergence=FMath::Max(Convergence,R.Mesh->GetMorphTarget(TEXT("Converge")));
                    Flare=FMath::Max(Flare,R.Mesh->GetMorphTarget(TEXT("Flare")));
                    Chin=FMath::Max(Chin,R.Mesh->GetMorphTarget(TEXT("ChinRaise"))+R.Mesh->GetMorphTarget(TEXT("LipRoll")));
                    EyeSmile=FMath::Max(EyeSmile,R.Mesh->GetMorphTarget(TEXT("SmileEye")));
                    Lid=FMath::Max(Lid,R.Mesh->GetMorphTarget(TEXT("LowerLid")));
                    Dimple=FMath::Max(Dimple,R.Mesh->GetMorphTarget(TEXT("Dimple")));
                    JawSide=FMath::Max(JawSide,FMath::Abs(R.Mesh->GetMorphTarget(TEXT("JawSide"))));
                    LipLower=FMath::Max(LipLower,R.Mesh->GetMorphTarget(TEXT("LipLower")));
                    if (Camera.IsValid() && Audio->Speech.IsValid() && Audio->Speech->IsPlaying() && !FScreenshotRequest::IsScreenshotRequested())
                        FScreenshotRequest::RequestScreenshot(FString::Printf(TEXT("%s/%04d.png"),*Frames,Shot++),false,false);
                }
            if (Audio->Speech.IsValid() && Audio->Speech->IsPlaying() && FPlatformTime::Seconds()-Started<6.) return false;
            if (Camera.IsValid())
            {
                PC->SetViewTarget(Yacht);
                Camera->Destroy();
            }
            TestTrue(TEXT("Playback advances the lip track and gaze on the live mesh"),Progress>.4f && Viseme>.03f && Gaze>.01f);
            AddInfo(FString::Printf(TEXT("Playback %.3f, measured lip posture %.3f, gaze %.3f, %d captures"),Progress,Viseme,Gaze,Shot));
            TestTrue(TEXT("Live greeting engages near fixation and breathing"),Convergence>.02f && Flare>.001f);
            TestTrue(TEXT("The visible speaker recruits the cheeks, lower lip and chin"),Chin>.01f && EyeSmile>.01f);
            AddInfo(FString::Printf(TEXT("Lower lip and chin %.3f, cheek recruitment %.3f"),Chin,EyeSmile));
            TestTrue(TEXT("Lids, dimples and mandibular motion reach the speaking mesh"),
                Lid>.01f && Dimple>.01f && JawSide>.001f && LipLower>.003f);
            AddInfo(FString::Printf(TEXT("Lower lid %.3f, dimple %.3f, jaw shift %.3f, lower lip %.3f"),Lid,Dimple,JawSide,LipLower));
            AddInfo(FString::Printf(TEXT("Near fixation %.3f, nostril movement %.3f"),Convergence,Flare));
            TestTrue(TEXT("Recorded speech animates the nearby LOD0 mouth"),LOD0 && Peak>.1f && Pose>.1f);
            TestEqual(TEXT("Only the speaker moves their jaw"),Other,0.f);
            TestEqual(TEXT("The jaw closes after playback"),Audio->JawOpening(Lead),0.f);
            AddInfo(FString::Printf(TEXT("Live voice jaw %.3f, visible Speak morph %.3f, LOD0 %d"),Peak,Pose,LOD0));
            Audio->StopSpeech();
            if (Yacht->Explorer().Away()) Yacht->ToggleExplorer();
            PC->Sound().SetEnabled(bEnabled);
            return true;
        }));
        return true;
    };
    if (Audio->Ready()) return CheckPlayback();
    // An interactive framerate does not imply completion of the independent
    // audio stream. Yield game ticks so the asset manager can run its delegate.
    Audio->LoadBank();
    const TWeakObjectPtr<USailingMeridianAudio> PendingAudio(Audio);
    const TWeakObjectPtr<ASailingYachtPawn> PendingYacht(Yacht);
    const TWeakObjectPtr<ASailingPlayerController> PendingPlayer(PC);
    const TWeakObjectPtr<ASailingMegaIsland> PendingCity(City);
    const double Deadline=FPlatformTime::Seconds()+90.;
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([=,this]()
    {
        if (!PendingAudio.IsValid() || !PendingYacht.IsValid() || !PendingPlayer.IsValid() ||
            !PendingCity.IsValid() || PendingPlayer->GetWorld()!=World)
        {
            AddError(TEXT("Resident speech world unloaded while streaming voices"));
            return true;
        }
        if (!Audio->Ready() && FPlatformTime::Seconds()<Deadline) return false;
        if (TestTrue(TEXT("Island recordings finished streaming within 90 seconds"),Audio->Ready()) &&
            !CheckPlayback()) AddError(TEXT("Resident playback setup failed after streaming"));
        return true;
    }));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMeridianMotionAssets,"Sailing.Meridian.MotionLibrary",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FMeridianMotionAssets::RunTest(const FString&)
{
    auto* Beagle=LoadObject<USkeletalMesh>(nullptr,TEXT("/Game/MegaIsland/People/Fauna/SK_Beagle"));
    auto* Gallop=LoadObject<UAnimSequence>(nullptr,TEXT("/Game/MegaIsland/People/Fauna/A_Beagle_Run"));
    TestTrue(TEXT("The city beagle has a dedicated gallop on its own skeleton"),
        Beagle && Gallop && Gallop->GetSkeleton()==Beagle->GetSkeleton() && Gallop->GetPlayLength()>.35f);
    int32 Count=0;
    USkeletalMesh* Bodies[StreetPersonCount]={};
    for (int32 Rig=0;Rig<StreetPersonCount;++Rig)
    {
        auto* Body=LoadObject<USkeletalMesh>(nullptr,*ResidentMeshPath(Rig));
        if (!Body) { AddError(TEXT("Missing street resident mesh"));return false; }
        Bodies[Rig]=Body;
        const TCHAR* Shapes[]={TEXT("Blink"),TEXT("Speak"),TEXT("Smile"),TEXT("Brow"),TEXT("Neck"),
            TEXT("Purse"),TEXT("Squint"),TEXT("Knit"),TEXT("Seal"),TEXT("Stretch"),TEXT("Cheek"),TEXT("GazeX"),TEXT("GazeY"),
            TEXT("LidOffset"),TEXT("InnerBrow"),TEXT("HalfSmile"),TEXT("LookUp"),TEXT("Converge"),TEXT("Flare"),
            TEXT("BrowSide"),TEXT("LipRoll"),TEXT("ChinRaise"),TEXT("SmileEye"),
            TEXT("LowerLid"),TEXT("Dimple"),TEXT("JawSide"),TEXT("LipLower")};
        for (const TCHAR* Shape : Shapes)
        {
            const auto* Target=Body->FindMorphTarget(Shape);
            TestTrue(FString::Printf(TEXT("%s has LOD0 deltas for %s"),StreetPeople[Rig].Name,Shape),
                Target && Target->GetNumDeltasForLOD(0)>0);
        }
        TestTrue(TEXT("Resident and motion bank have the same skeleton"),
            Body->GetSkeleton()==Bodies[StreetPeople[Rig].Frame]->GetSkeleton());
        TestTrue(TEXT("Street mesh has four LODs and a shadow body"),Body->GetLODNum()==4 && Body->GetShadowPhysicsAsset());
        const FReferenceSkeleton& Ref=Body->GetRefSkeleton();
        const auto* Render=Body->GetResourceForRendering();
        if (!Render || Render->LODRenderData.IsEmpty()) { AddError(TEXT("Missing street render geometry"));return false; }
        const auto& Lods=Render->LODRenderData;
        if (Lods.Num()!=4) { AddError(TEXT("Missing render LOD"));return false; }
        for (int32 Lod=1;Lod<4;++Lod)
            TestTrue(TEXT("Each distance level reduces actual geometry"),
                Lods[Lod].GetNumVertices()>0 && Lods[Lod].GetNumVertices()<Lods[Lod-1].GetNumVertices());
        AddInfo(FString::Printf(TEXT("%s, %d facial shapes, LOD vertices %d/%d/%d/%d"),StreetPeople[Rig].Name,int32(UE_ARRAY_COUNT(Shapes)),
            int32(Lods[0].GetNumVertices()),int32(Lods[1].GetNumVertices()),int32(Lods[2].GetNumVertices()),int32(Lods[3].GetNumVertices())));
        TSet<int32> SkinJoints;
        for (const auto& Section : Render->LODRenderData[0].RenderSections)
            for (int32 Joint : Section.BoneMap) SkinJoints.Add(Joint);
        for (const TCHAR* Name : {TEXT("head"),TEXT("forearm_L"),TEXT("forearm_R"),TEXT("calf_L"),TEXT("calf_R")})
            TestTrue(FString::Printf(TEXT("%s skin follows %s"),StreetPeople[Rig].Name,Name),SkinJoints.Contains(Ref.FindBoneIndex(Name)));
        const auto Joint=[&](FName Name)
        {
            int32 Index=Ref.FindBoneIndex(Name);
            if (Index==INDEX_NONE) { AddError(TEXT("Missing resident joint ")+Name.ToString()); return FVector::ZeroVector; }
            FTransform Pose=Ref.GetRefBonePose()[Index];
            while ((Index=Ref.GetParentIndex(Index))!=INDEX_NONE) Pose*=Ref.GetRefBonePose()[Index];
            return Pose.GetTranslation();
        };
        for (const TCHAR* Side : {TEXT("L"),TEXT("R")})
        {
            const auto Name=[Side](const TCHAR* Base) { return FName(*FString::Printf(TEXT("%s_%s"),Base,Side)); };
            const FVector Ankle=Joint(Name(TEXT("foot")));
            const double Height=Ankle.Z-Body->GetBounds().GetBox().Min.Z;
            TestTrue(FString::Printf(TEXT("%s ankle %s is aligned with the mesh sole (%.1f cm)"),StreetPeople[Rig].Name,Side,Height),
                FMath::IsWithin(Height,0.,23.));
            const double UpperArm=FVector::Dist(Joint(Name(TEXT("upperarm"))),Joint(Name(TEXT("forearm"))));
            const double Shin=FVector::Dist(Joint(Name(TEXT("calf"))),Ankle);
            TestTrue(FString::Printf(TEXT("%s limb %s has valid elbow and knee spacing (%.1f / %.1f cm)"),
                StreetPeople[Rig].Name,Side,UpperArm,Shin),FMath::IsWithin(UpperArm,12.,51.) && FMath::IsWithin(Shin,21.,62.));
        }
    }
    double MaxBend[3]={};
    double MaxSlide=0.,MaxHeadAcceleration=0.;
    int32 CheckedPoses=0;
    for (int32 Action=0;Action<PerformanceCount;++Action)
    {
        const EPerformance Family=EPerformance(Action);
        const int32 Takes=TakesFor(Family);
        for (int32 Agent=0;Agent<24;++Agent)
        {
            int32 Last[WalkAndWaitTakes];for (int32& L : Last) L=-10000;
            for (uint16 N=0;N<256;++N)
            {
                const uint8 Take=NextPerformance(Agent,Family,N);
                if (Take>=Takes || N-Last[Take]<=Takes/2)
                { AddError(TEXT("A resident repeated a recent performance"));return false; }
                Last[Take]=N;
            }
        }
        for (int32 Rig=0;Rig<StreetPersonCount;++Rig)
        {
            TSet<uint32> Signatures;
            auto* Body=Bodies[Rig];
            const int32 RigTakes=Takes;
            for (int32 I=0;I<RigTakes;++I)
            {
                UAnimSequence* Seq=Performance(Rig,Family,I);
                if (!Seq || Seq->GetSkeleton()!=Body->GetSkeleton() || Seq->GetPlayLength()<.55f)
                { AddError(FString::Printf(TEXT("Invalid performance %s"),*ResidentClipPath(Rig,Family,I)));return false; }
                if (Family==EPerformance::Walk)
                {
                    if (Seq->Notifies.Num()!=2)
                    { AddError(TEXT("A stride lost one of its heel contacts"));return false; }
                    // Measure both planted intervals in world space at one metre
                    // per second, including the rate stored on the compressed clip.
                    const auto AnkleAt=[&](FName Name,double Phase)
                    {
                        FTransform Pose=FTransform::Identity;
                        const auto& Bones=Body->GetRefSkeleton();
                        for (int32 J=Bones.FindBoneIndex(Name);J!=INDEX_NONE;J=Bones.GetParentIndex(J))
                        {
                            // GetBoneTransform leaves unkeyed tracks untouched.
                            // The fixed root carries the centimetre scale and axes.
                            FTransform Local=Bones.GetRefBonePose()[J];
                            Seq->GetBoneTransform(Local,FSkeletonPoseBoneIndex(J),FAnimExtractContext(Phase*Seq->GetPlayLength(),false),false);
                            Pose*=Local;
                        }
                        return Pose.GetTranslation()+FVector(0.,100.*Phase*Seq->GetPlayLength()/Seq->RateScale,0.);
                    };
                    for (int32 Side=0;Side<2;++Side)
                    {
                        const FName Foot=Side ? TEXT("foot_R") : TEXT("foot_L");
                        const FVector Plant=AnkleAt(Foot,.13+Side*.5);
                        for (int32 Sample=1;Sample<=14;++Sample)
                        {
                            const FVector Contact=AnkleAt(Foot,.13+.015*Sample+Side*.5);
                            const double Slide=FVector::Dist(Plant,Contact);
                            MaxSlide=FMath::Max(MaxSlide,Slide);
                            if (Slide>1.5)
                            {
                                AddError(FString::Printf(TEXT("Foot slide on %s %s, %s to %s, duration %.3f, rate %.3f"),
                                    *ResidentClipPath(Rig,Family,I),*Foot.ToString(),*Plant.ToString(),*Contact.ToString(),
                                    Seq->GetPlayLength(),Seq->RateScale));
                                return false;
                            }
                        }
                    }
                }
                // Measure the actual compressed tracks, including both sides
                // of the cycle seam. Shared clips still use each mesh's own bind.
                const auto& Ref=Body->GetRefSkeleton();
                const int32 Frames=Seq->GetNumberOfSampledKeys()-1;
                if (Frames<FMath::RoundToInt(Seq->GetPlayLength()*60.f))
                { AddError(FString::Printf(TEXT("Low sample rate on %s"),*Seq->GetName()));return false; }
                TArray<FTransform> WorldJoints;
                WorldJoints.SetNum(Ref.GetNum());
                const int32 HeadIndex=Ref.FindBoneIndex(TEXT("head"));
                if (HeadIndex==INDEX_NONE) { AddError(TEXT("Missing head joint"));return false; }
                FVector PrevHead=FVector::ZeroVector,PrevStep=FVector::ZeroVector;
                for (int32 Frame=0;Frame<=Frames;++Frame)
                {
                    const FAnimExtractContext At(double(Frame)*Seq->GetPlayLength()/Frames,false);
                    for (int32 J=0;J<Ref.GetNum();++J)
                    {
                        WorldJoints[J]=Ref.GetRefBonePose()[J];
                        Seq->GetBoneTransform(WorldJoints[J],FSkeletonPoseBoneIndex(J),At,false);
                        const int32 Parent=Ref.GetParentIndex(J);
                        if (Parent!=INDEX_NONE) WorldJoints[J]*=WorldJoints[Parent];
                        if (WorldJoints[J].ContainsNaN() || !WorldJoints[J].GetRotation().IsNormalized())
                        { AddError(TEXT("Non-finite or invalid resident joint pose"));return false; }
                    }
                    const FVector HeadLocation=WorldJoints[HeadIndex].GetLocation();
                    const FVector Step=HeadLocation-PrevHead;
                    if (Frame>=2)
                        MaxHeadAcceleration=FMath::Max(MaxHeadAcceleration,(Step-PrevStep).Size()*
                            FMath::Square(double(Frames)/Seq->GetPlayLength())*.01);
                    PrevStep=Step;
                    PrevHead=HeadLocation;
                    const auto Check=[&](int32 Channel,FName Tip,double Limit)
                    {
                        const int32 C=Ref.FindBoneIndex(Tip);
                        if (C==INDEX_NONE) return false;
                        const int32 B=Ref.GetParentIndex(C),A=Ref.GetParentIndex(B);
                        const FVector Upper=WorldJoints[B].GetLocation()-WorldJoints[A].GetLocation();
                        const FVector Lower=WorldJoints[C].GetLocation()-WorldJoints[B].GetLocation();
                        if (Upper.IsNearlyZero() || Lower.IsNearlyZero()) return false;
                        const double Degrees=FMath::RadiansToDegrees(FMath::Acos(
                            FVector::DotProduct(Upper.GetSafeNormal(),Lower.GetSafeNormal())));
                        MaxBend[Channel]=FMath::Max(MaxBend[Channel],Degrees);
                        return Degrees<=Limit;
                    };
                    if (!Check(0,TEXT("hand_L"),146.) || !Check(0,TEXT("hand_R"),146.) ||
                        !Check(1,TEXT("middle_01_L"),65.) || !Check(1,TEXT("middle_01_R"),65.) ||
                        !Check(2,TEXT("foot_L"),145.) || !Check(2,TEXT("foot_R"),145.))
                    {
                        AddError(FString::Printf(TEXT("Invalid limb bend on %s frame %d, peaks %.1f / %.1f / %.1f"),
                            *ResidentClipPath(Rig,Family,I),Frame,MaxBend[0],MaxBend[1],MaxBend[2]));
                        return false;
                    }
                    ++CheckedPoses;
                }
                uint32 Signature=0;
                for (const TCHAR* Joint : {TEXT("head"),TEXT("upperarm_L"),TEXT("hand_R"),TEXT("foot_L")})
                {
                    const int32 Index=Body->GetRefSkeleton().FindBoneIndex(Joint);
                    if (Index==INDEX_NONE) { AddError(TEXT("Missing common motion joint"));return false; }
                    for (double Phase : {.08,.27,.49,.72,.93})
                    {
                        FTransform Pose;
                        Seq->GetBoneTransform(Pose,FSkeletonPoseBoneIndex(Index),FAnimExtractContext(Phase*Seq->GetPlayLength(),false),false);
                        if (Pose.ContainsNaN() || !Pose.GetRotation().IsNormalized()) { AddError(TEXT("Invalid joint transform"));return false; }
                        for (const double V : {Pose.GetRotation().X,Pose.GetRotation().Y,Pose.GetRotation().Z})
                            Signature=HashCombineFast(Signature,GetTypeHash(FMath::RoundToInt(V*8192.)));
                    }
                }
                Signatures.Add(Signature);++Count;
            }
            TestEqual(TEXT("All compressed joint trajectories are distinct on this rig"),Signatures.Num(),RigTakes);
        }
    }
    AddInfo(FString::Printf(TEXT("%d compressed poses, max elbow / wrist / knee bend %.1f / %.1f / %.1f degrees"),
        CheckedPoses,MaxBend[0],MaxBend[1],MaxBend[2]));
    AddInfo(FString::Printf(TEXT("Verified %d resident/sequence combinations including all gait contacts"),Count));
    AddInfo(FString::Printf(TEXT("Maximum stance drift %.3f cm, peak head acceleration %.2f m/s^2 at source cadence"),
        MaxSlide,MaxHeadAcceleration));
    return true;
}

namespace
{
class FMeridianMotionPreview final : public IAutomationLatentCommand
{
    FAutomationTestBase& Test;
    FString Folder;
    double Started=FPlatformTime::Seconds(), LastCapture=Started, NextFrame=0.;
    TWeakObjectPtr<ASailingYachtPawn> Yacht;
    TWeakObjectPtr<ACameraActor> Camera;
    TWeakObjectPtr<ASkeletalMeshActor> Players[2];
    TSet<FName> ActiveRigs;
    int32 IslandIndex=0;
    double NextIsland=0.;
    FDelegateHandle Capture;
    FVector Base=FVector::ZeroVector,LastHand=FVector::ZeroVector;
    double HandTravel=0, CameraHeight=0;
    int32 Shot=0,Frame=0,Writes=0;
    bool Pending=false,SceneStarted=false,bLeftHelm=false;
    int32 FramesPerShot=72;
    double CaptureRate=30.;
    int32 WalkFrames=FramesPerShot;
    bool bWalkReel=false,bPortraits=false,bHeadshots=false,bFitting=false,bSculpt=false;
public:
    explicit FMeridianMotionPreview(FAutomationTestBase& Owner) : Test(Owner)
    {
        FParse::Value(FCommandLine::Get(),TEXT("MeridianMotionFrames="),Folder);
        bWalkReel=FParse::Param(FCommandLine::Get(),TEXT("MeridianLongWalk"));
        bHeadshots=FParse::Param(FCommandLine::Get(),TEXT("MeridianHeadshots"));
        bSculpt=FParse::Param(FCommandLine::Get(),TEXT("MeridianSculpt"));
        bFitting=FParse::Param(FCommandLine::Get(),TEXT("MeridianFitting"));
        bPortraits=bSculpt || bFitting || bHeadshots || FParse::Param(FCommandLine::Get(),TEXT("MeridianPortraits"));
        if (bWalkReel) WalkFrames=162;
        if (!bPortraits && FParse::Param(FCommandLine::Get(),TEXT("MeridianMotion60")))
        {
            CaptureRate=60.;
            FramesPerShot*=2;
            WalkFrames*=2;
        }
    }
    void Finish()
    {
        if (Capture.IsValid()) UGameViewportClient::OnScreenshotCaptured().Remove(Capture);
        if (Yacht.IsValid())
        {
            if (bLeftHelm && Yacht->Explorer().Away()) Yacht->ToggleExplorer();
            if (auto* PC=Yacht->GetController<APlayerController>()) PC->SetViewTarget(Yacht.Get());
        }
        for (auto P : Players) if (P.IsValid()) P->Destroy();
        if (Camera.IsValid()) Camera->Destroy();
    }
    bool Update() override
    {
        // A PNG export can run below playback speed. Bound both the time
        // without progress and the complete session. Ordinary automation
        // with no capture directory retains the original four-minute limit.
        const double Now=FPlatformTime::Seconds();
        if (Now-LastCapture>240. || Now-Started>1200.)
        { Finish();Test.AddError(TEXT("Timed out sampling resident poses"));return true; }
        auto* World=GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
        auto* PC=World ? Cast<ASailingPlayerController>(World->GetFirstPlayerController()) : nullptr;
        if (!PC || !PC->GetPawn<ASailingYachtPawn>()) return false;
        if (!Yacht.IsValid())
        {
            Yacht=PC->GetPawn<ASailingYachtPawn>();
            const auto& Port=Sailing::Islands::FirstStop(EMeridianService::Port);
            Base=At(Port.Counter()-FVector(3.,0.,0.));
            bLeftHelm=!Yacht->Explorer().Away();
            if (bLeftHelm) Yacht->ToggleExplorer();
            Yacht->Explorer().Arrive(*Yacht,Base+FVector(350,150,0),true);
            if (!Folder.IsEmpty())
            {
                IFileManager::Get().MakeDirectory(*Folder,true);
                Capture=UGameViewportClient::OnScreenshotCaptured().AddLambda([this](int32 W,int32 H,const TArray<FColor>& Pixels)
                {
                    if (!Pending) return;
                    TArray64<uint8> Png;
                    FImageUtils::PNGCompressImageArray(W,H,Pixels,Png);
                    if (!FFileHelper::SaveArrayToFile(Png,*FString::Printf(TEXT("%s/%04d.png"),*Folder,Writes)))
                        Test.AddError(TEXT("Could not save rendered motion frame"));
                    else LastCapture=FPlatformTime::Seconds();
                    Pending=false;++Writes;
                });
            }
            return false;
        }
        if (!SceneStarted)
        {
            TInlineComponentArray<USkeletalMeshComponent*> People(Yacht->Meridian());
            for (auto* Person : People)
                if (auto* Motion=Cast<USailingCrowdMotion>(Person->GetAnimInstance());Person->IsVisible() && Motion && Motion->GetCurrentActiveMontage())
                    ActiveRigs.Add(Person->GetSkeletalMeshAsset()->GetFName());
            // The island pool only activates nearby people. Exercise every
            // appearance by walking the actual beaches instead of the old plaza.
            if (ActiveRigs.Num()<StreetPersonCount)
            {
                if (World->GetTimeSeconds()>=NextIsland)
                {
                    const auto Cays=Sailing::Islands::Cays();
                    const auto& Site=Cays[IslandIndex++%Cays.Num()];
                    const FVector2D P=Site.Rim(-.85,-8.);
                    Yacht->Explorer().Arrive(*Yacht,At(P,Site.Height(P,Site.Distance(P))),true);
                    NextIsland=World->GetTimeSeconds()+.55;
                }
                return false;
            }
            Test.AddInfo(FString::Printf(TEXT("All %d resident rigs played native montages on the islands"),StreetPersonCount));
            Yacht->Explorer().Arrive(*Yacht,Base+FVector(350,150,0),true);
            Camera=World->SpawnActor<ACameraActor>();
            Camera->GetCameraComponent()->SetFieldOfView(bHeadshots ? 19.5f : 43.f);
            if (bHeadshots || bFitting || bSculpt) Camera->GetCameraComponent()->SetConstraintAspectRatio(false);
            const FVector Eye=Base+FVector(65,495,142);
            Camera->SetActorLocationAndRotation(Eye,(Base+FVector(0,0,91)-Eye).Rotation());
            PC->SetViewTarget(Camera.Get());
            for (int32 I=0;I<2;++I) Players[I]=World->SpawnActor<ASkeletalMeshActor>();
            SceneStarted=true;
        }
        if (Pending || World->GetTimeSeconds()<NextFrame) return false;
        if (bPortraits)
        {
            // Match camera, clip and frame count between asset revisions.
            // Reference order is Teo, Mara, Lian. Repeat the same take in
            // front, three-quarter, profile and attentive views.
            constexpr int32 Study[]={0,1,16};
            constexpr int32 Subjects=UE_ARRAY_COUNT(Study);
            const int32 Count=bSculpt ? Subjects*4 : StreetPersonCount*(bFitting ? 4 : 1);
            if (Shot==Count)
            {
                if (!Folder.IsEmpty()) Test.TestEqual(TEXT("Every resident portrait saved"),Writes,Count);
                Finish();
                return true;
            }
            auto* S=Players[0]->GetSkeletalMeshComponent();
            const int32 Rig=bSculpt ? Study[Shot%Subjects] : Shot%StreetPersonCount;
            const int32 View=Shot/(bSculpt ? Subjects : StreetPersonCount);
            if (Frame==0)
            {
                const bool Walk=bFitting && View==1,Gesture=bFitting && View==2,Close=bSculpt || View==3;
                auto* Body=LoadObject<USkeletalMesh>(nullptr,*ResidentMeshPath(Rig));
                auto* Clip=Performance(Rig,Walk ? EPerformance::Walk : Gesture ? EPerformance::Welcome : EPerformance::Wait,
                                       Rig%(Gesture ? GestureTakes : WalkAndWaitTakes));
                if (!Body || !Clip) { Finish();Test.AddError(TEXT("Missing portrait asset"));return true; }
                S->SetSkeletalMeshAsset(Body);
                S->PrestreamTextures(8.f,false);
                S->SetForcedLOD(1);
                S->SetCollisionEnabled(ECollisionEnabled::NoCollision);
                S->SetCastShadow(true);
                constexpr double Yaw[]={-48.,-84.,-125.,-48.};
                S->SetWorldLocationAndRotation(Base,FRotator(0,bSculpt ? Yaw[View] : Walk ? 19. : Rig%2 ? -40. : -57.,0));
                S->SetAnimInstanceClass(USailingCrowdMotion::StaticClass());
                CastChecked<USailingCrowdMotion>(S->GetAnimInstance())->Perform(*Clip,Walk,1.f,.10f,0.f);
                const bool Female=StreetPeople[Rig].Frame!=0;
                const double Face=(Female ? 149. : 161.)+(bHeadshots || Close ? 5. : 0.);
                const double Height=!bFitting || Close ? Face : Gesture ? (Female ? 120. : 129.) : 90.;
                const FVector Aim=Base+FVector(0,0,Height)+(bSculpt ? FRotator(0,Yaw[View]+90.,0).Vector()*11.3-FVector(0,0,1.9) : FVector::ZeroVector);
                const FVector Eye=Aim+FVector(78,70,4)*(!bFitting ? 1. : Close ? 1.11 : Gesture ? 2.92 : 4.72);
                if (bSculpt) Camera->GetCameraComponent()->SetFieldOfView(22.5f);
                if (bFitting) Camera->GetCameraComponent()->SetFieldOfView(Close ? 22.5f : 41.f);
                Camera->SetActorLocationAndRotation(Eye,(Aim-Eye).Rotation());
                PC->PlayerCameraManager->SetGameCameraCutThisFrame();
            }
            if (bSculpt)
            {
                if (View==3) AnimateFace(*S,Rig,5.73+Frame/30.,1.f,1.f,.26f,110.f,0.f,0.f,FArticulation{});
                else if (Frame==0) S->ClearMorphTargets();
            }
            // Let the first shot finish streaming after the island tour.
            if (++Frame==(Shot==0 ? 56 : 26))
            {
                if (!Folder.IsEmpty()) { Pending=true; FScreenshotRequest::RequestScreenshot(false); }
                Frame=0;
                ++Shot;
            }
            return false;
        }
        if (Shot==PerformanceCount)
        {
            Test.TestTrue(TEXT("Live skinned hands move through every action"),HandTravel>120.);
            if (!Folder.IsEmpty()) Test.TestEqual(TEXT("All rendered frames saved"),Writes,bWalkReel ? WalkFrames : PerformanceCount*FramesPerShot);
            Finish();return true;
        }
        if (Frame==0)
        {
            PC->PlayerCameraManager->SetGameCameraCutThisFrame();
            for (int32 I=0;I<2;++I)
            {
                const int32 Rig=Shot==0 ? 4+I : (Shot*2+I)%StreetPersonCount;
                auto* S=Players[I]->GetSkeletalMeshComponent();
                S->SetSkeletalMeshAsset(LoadObject<USkeletalMesh>(nullptr,*ResidentMeshPath(Rig)));
                S->PrestreamTextures(4.f,false);
                S->SetCollisionEnabled(ECollisionEnabled::NoCollision);
                S->SetCastShadow(true);
                S->SetCastContactShadow(true);
                S->SetForcedLOD(1);
                S->SetAnimInstanceClass(USailingCrowdMotion::StaticClass());
                const FRotator Facing(0,Shot==0 ? 0. : -49.,0);
                const FVector Start(I ? 88. : -88.,I ? -18. : 0.,-S->GetSkeletalMeshAsset()->GetBounds().GetBox().Min.Z);
                S->SetWorldLocationAndRotation(Base+Facing.RotateVector(Start),
                    FRotator(0,Facing.Yaw+(bWalkReel && Shot==0 ? 0. : (I ? 10. : -13.)),0));
                S->VisibilityBasedAnimTickOption=EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
                const int32 Take=Shot==0 && I==0 ? 6 : (Shot*3+I*9)%TakesFor(EPerformance(Shot));
                auto* Clip=Performance(Rig,EPerformance(Shot),Take);
                if (!Test.TestNotNull(TEXT("Preview uses an authored performance"),Clip)) { Finish();return true; }
                auto* Animator=CastChecked<USailingCrowdMotion>(S->GetAnimInstance());
                // Neighbours don't hit the same gesture or heel strike together.
                const float Phase=I==0 ? .04f : Shot==int32(EPerformance::Welcome) ? .18f : .45f;
                Animator->Perform(*Clip,Shot==0,1.15f,Phase,0.f);
                if (Shot==0) Animator->Attend(I ? 19.f : -19.f,2.f,0.f,.3f);
            }
            LastHand=Players[0]->GetSkeletalMeshComponent()->GetSocketLocation(TEXT("hand_L"));
        }
        for (int32 I=0;I<2;++I)
        {
            const int32 Actor=Shot*2+I;
            auto* S=Players[I]->GetSkeletalMeshComponent();
            const double T=Frame/CaptureRate+.367+Actor*1.72;
            const float Attention=Shot==int32(EPerformance::Welcome) || Shot==int32(EPerformance::Converse) ? 1.f : 0.f;
            AnimateFace(*S,Actor,T,1.f,Attention,.38f,510.f,0.f,0.f,FArticulation{});
        }
        if (Shot==int32(EPerformance::Walk))
        {
            for (int32 I=0;I<2;++I)
            {
                auto* S=Players[I]->GetSkeletalMeshComponent();
                if (Frame>12)
                {
                    const auto Left=S->GetSocketTransform(TEXT("foot_L"),RTS_Component).GetLocation();
                    const auto Right=S->GetSocketTransform(TEXT("foot_R"),RTS_Component).GetLocation();
                    Test.TestTrue(TEXT("Walking ankles stay on their own side"),Left.X-Right.X>6.);
                }
                const FVector Start=Base+FVector(I ? 88. : -88.,I ? -18. : 0.,-S->GetSkeletalMeshAsset()->GetBounds().GetBox().Min.Z*S->GetComponentScale().Z);
                FVector Next=Start+S->GetComponentQuat().GetAxisY()*(115.*Frame/CaptureRate);
                FHitResult Ground;
                if (World->LineTraceSingleByChannel(Ground,Next+FVector(0,0,70.),Next-FVector(0,0,100.),
                    ECC_Visibility,FCollisionQueryParams(NAME_None,true,Yacht.Get())))
                    Next.Z+=Ground.ImpactPoint.Z-Base.Z;
                S->SetWorldLocation(Next);
            }
            // Parallel tracks keep the actors apart on the extended walk.
            // Track the current sand height as the beach rises inland.
            FVector Aim=Base+FVector(0,115.*Frame/CaptureRate,91);
            if (bWalkReel)
            {
                double Floor=0.;
                for (auto P : Players)
                    Floor+=.5*P->GetSkeletalMeshComponent()->GetSocketLocation(TEXT("hips")).Z;
                CameraHeight=Frame==0 ? Floor : FMath::Lerp(CameraHeight,Floor,.12);
                Aim.Z=CameraHeight;
            }
            if (Frame==WalkFrames/2) PC->PlayerCameraManager->SetGameCameraCutThisFrame();
            const auto Eye=Aim+(Frame<WalkFrames/2 ? FVector(65,495,51) : bWalkReel ? FVector(335,435,42) : FVector(410,245,28));
            Camera->SetActorLocationAndRotation(Eye,(Aim-Eye).Rotation());
        }
        else if (Frame==0)
        {
            const auto Eye=Base+FVector(380,330,142);
            Camera->SetActorLocationAndRotation(Eye,(Base+FVector(0,0,91)-Eye).Rotation());
        }
        auto* Mesh=Players[0]->GetSkeletalMeshComponent();
        const FVector Hand=Mesh->GetSocketLocation(TEXT("hand_L"));
        if (Frame>2) HandTravel+=FVector::Distance(LastHand,Hand);
        LastHand=Hand;
        if (Frame==18)
        {
            const float H=Mesh->GetSocketLocation(TEXT("head")).Z-Mesh->GetSocketLocation(TEXT("foot_L")).Z;
            Test.TestTrue(TEXT("Recorded pose remains upright at human scale"),H>75 && H<220);
        }
        if (!Folder.IsEmpty() && (!bWalkReel || Shot==0)) { Pending=true; FScreenshotRequest::RequestScreenshot(false); }
        ++Frame;
        if (Frame==(Shot==0 ? WalkFrames : FramesPerShot)) { Frame=0;++Shot; }
        NextFrame=World->GetTimeSeconds()+1./CaptureRate-.0001;
        return false;
    }
};
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMeridianRuntimeMotion,"Sailing.Meridian.MotionActors",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::NonNullRHI | EAutomationTestFlags::EngineFilter)
bool FMeridianRuntimeMotion::RunTest(const FString&)
{
    if (!FParse::Param(FCommandLine::Get(),TEXT("SailingMeridianVolatile"))) { AddInfo(TEXT("Use a volatile Meridian game for the motion tour"));return true; }
    ADD_LATENT_AUTOMATION_COMMAND(FMeridianMotionPreview(*this));
    return true;
}
#endif
