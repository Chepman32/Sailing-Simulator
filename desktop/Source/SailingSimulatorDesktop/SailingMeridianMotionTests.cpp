#if WITH_DEV_AUTOMATION_TESTS
#include "Animation/AnimSequence.h"
#include "Animation/SkeletalMeshActor.h"
#include "Animation/Skeleton.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/SkeletalMeshComponent.h"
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
#include "SailingPlayerController.h"
#include "SailingTrial.h"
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
        TestTrue(TEXT("Street mesh has four LODs and a shadow body"),Body->GetLODNum()==4 && Body->GetShadowPhysicsAsset());
        const FReferenceSkeleton& Ref=Body->GetRefSkeleton();
        const auto* Render=Body->GetResourceForRendering();
        if (!Render || Render->LODRenderData.IsEmpty()) { AddError(TEXT("Missing street render geometry"));return false; }
        TSet<int32> SkinJoints;
        for (const auto& Section : Render->LODRenderData[0].RenderSections)
            for (int32 Joint : Section.BoneMap) SkinJoints.Add(Joint);
        for (const TCHAR* Name : {TEXT("head"),TEXT("forearm_L"),TEXT("forearm_R"),TEXT("calf_L"),TEXT("calf_R")})
            TestTrue(FString::Printf(TEXT("%s skin follows %s"),StreetPeople[Rig],Name),SkinJoints.Contains(Ref.FindBoneIndex(Name)));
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
            TestTrue(FString::Printf(TEXT("%s ankle %s is aligned with the mesh sole (%.1f cm)"),StreetPeople[Rig],Side,Height),
                FMath::IsWithin(Height,0.,23.));
            const double UpperArm=FVector::Dist(Joint(Name(TEXT("upperarm"))),Joint(Name(TEXT("forearm"))));
            const double Shin=FVector::Dist(Joint(Name(TEXT("calf"))),Ankle);
            TestTrue(FString::Printf(TEXT("%s limb %s has valid elbow and knee spacing (%.1f / %.1f cm)"),
                StreetPeople[Rig],Side,UpperArm,Shin),FMath::IsWithin(UpperArm,12.,51.) && FMath::IsWithin(Shin,21.,62.));
        }
    }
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
            if (Rig>=FullPerformanceCast && Family!=EPerformance::Walk && Family!=EPerformance::Wait) continue;
            TSet<uint32> Signatures;
            auto* Body=Bodies[Rig];
            const int32 RigTakes=Rig<FullPerformanceCast ? Takes : 1;
            for (int32 I=0;I<RigTakes;++I)
            {
                UAnimSequence* Seq=Performance(Rig,Family,I);
                if (!Seq || Seq->GetSkeleton()!=Body->GetSkeleton() || Seq->GetPlayLength()<.55f)
                { AddError(FString::Printf(TEXT("Invalid performance %s"),*ResidentClipPath(Rig,Family,I)));return false; }
                if (Action==int32(EPerformance::Walk) && Seq->Notifies.Num()!=2)
                { AddError(TEXT("A stride lost one of its heel contacts"));return false; }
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
    AddInfo(FString::Printf(TEXT("Verified %d native sequences including all recorded gait contacts"),Count));
    return true;
}

namespace
{
class FMeridianMotionPreview final : public IAutomationLatentCommand
{
    FAutomationTestBase& Test;
    FString Folder;
    double Started=FPlatformTime::Seconds(), NextFrame=0.;
    TWeakObjectPtr<ASailingYachtPawn> Yacht;
    TWeakObjectPtr<ACameraActor> Camera;
    TWeakObjectPtr<ASkeletalMeshActor> Players[2];
    TSet<FName> ActiveRigs;
    int32 IslandIndex=0;
    double NextIsland=0.;
    FDelegateHandle Capture;
    FVector Base=FVector::ZeroVector,LastHand=FVector::ZeroVector;
    double HandTravel=0;
    int32 Shot=0,Frame=0,Writes=0;
    bool Pending=false,SceneStarted=false,bLeftHelm=false;
    static constexpr int32 FramesPerShot=72;
public:
    explicit FMeridianMotionPreview(FAutomationTestBase& Owner) : Test(Owner)
    {
        FParse::Value(FCommandLine::Get(),TEXT("MeridianMotionFrames="),Folder);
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
        if (FPlatformTime::Seconds()-Started>240.) { Finish();Test.AddError(TEXT("Timed out sampling resident poses"));return true; }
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
            Camera->GetCameraComponent()->SetFieldOfView(43.f);
            const FVector Eye=Base+FVector(65,495,142);
            Camera->SetActorLocationAndRotation(Eye,(Base+FVector(0,0,91)-Eye).Rotation());
            PC->SetViewTarget(Camera.Get());
            for (int32 I=0;I<2;++I) Players[I]=World->SpawnActor<ASkeletalMeshActor>();
            SceneStarted=true;
        }
        if (Pending || World->GetTimeSeconds()<NextFrame) return false;
        if (Shot==PerformanceCount)
        {
            Test.TestTrue(TEXT("Live skinned hands move through every action"),HandTravel>120.);
            if (!Folder.IsEmpty()) Test.TestEqual(TEXT("All rendered frames saved"),Writes,PerformanceCount*FramesPerShot);
            Finish();return true;
        }
        if (Frame==0)
        {
            for (int32 I=0;I<2;++I)
            {
                const int32 Rig=(Shot+2*I)%FullPerformanceCast;
                auto* S=Players[I]->GetSkeletalMeshComponent();
                S->SetSkeletalMeshAsset(LoadObject<USkeletalMesh>(nullptr,*ResidentMeshPath(Rig)));
                S->SetCollisionEnabled(ECollisionEnabled::NoCollision);
                S->SetAnimInstanceClass(USailingCrowdMotion::StaticClass());
                S->SetWorldLocationAndRotation(Base+FVector(I ? 88. : -88.,I ? -18. : 0.,-S->GetSkeletalMeshAsset()->GetBounds().GetBox().Min.Z),
                    FRotator(0,I ? 10. : -13.,0));
                S->VisibilityBasedAnimTickOption=EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
                // Include the narrow, crossing stride in the rendered walk test.
                const int32 Take=Shot==0 && I==0 ? 6 : (Shot*3+I*9)%TakesFor(EPerformance(Shot));
                auto* Clip=Performance(Rig,EPerformance(Shot),Take);
                if (!Test.TestNotNull(TEXT("Preview uses an authored performance"),Clip)) { Finish();return true; }
                CastChecked<USailingCrowdMotion>(S->GetAnimInstance())->Perform(*Clip,Shot==0,1.15f,.08f,.18f);
            }
            LastHand=Players[0]->GetSkeletalMeshComponent()->GetSocketLocation(TEXT("hand_L"));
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
                FVector Next=Start+S->GetComponentQuat().GetAxisY()*(115.*Frame/30.);
                FHitResult Ground;
                if (World->LineTraceSingleByChannel(Ground,Next+FVector(0,0,70.),Next-FVector(0,0,100.),
                    ECC_Visibility,FCollisionQueryParams(NAME_None,true,Yacht.Get())))
                    Next.Z+=Ground.ImpactPoint.Z-Base.Z;
                S->SetWorldLocation(Next);
            }
            const auto Aim=Base+FVector(0,115.*Frame/30.,91);
            const auto Eye=Aim+(Frame<FramesPerShot/2 ? FVector(65,495,51) : FVector(-410,245,28));
            Camera->SetActorLocationAndRotation(Eye,(Aim-Eye).Rotation());
        }
        else if (Frame==0)
        {
            const auto Eye=Base+FVector(65,495,142);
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
        if (!Folder.IsEmpty()) { Pending=true; FScreenshotRequest::RequestScreenshot(false); }
        ++Frame;
        if (Frame==FramesPerShot) { Frame=0;++Shot; }
        NextFrame=World->GetTimeSeconds()+1./30.-.0001;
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
