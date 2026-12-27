#include "SailingCrowdMotion.h"

#include "Animation/AnimInstanceProxy.h"
#include "Animation/AnimNodeSpaceConversions.h"
#include "Animation/AnimSequence.h"
#include "TwoBoneIK.h"
#include "Animation/Skeleton.h"
#include "AnimNodes/AnimNode_Slot.h"
#include "BoneControllers/AnimNode_ModifyBone.h"

namespace Sailing::Meridian
{
const TCHAR* PerformanceName(EPerformance Action)
{
    static const TCHAR* Names[]={TEXT("Walk"),TEXT("Wait"),TEXT("Converse"),TEXT("Welcome"),
        TEXT("Workshop"),TEXT("Counter"),TEXT("Dance")};
    static_assert(UE_ARRAY_COUNT(Names)==PerformanceCount);
    return Names[int32(Action)];
}
int32 PerformanceIndex(int32 Role,EPerformance Action,int32 Take)
{
    constexpr int32 BankSize=2*WalkAndWaitTakes+(PerformanceCount-2)*GestureTakes;
    const int32 A=int32(Action);
    const int32 Offset=A<2 ? A*WalkAndWaitTakes : 2*WalkAndWaitTakes+(A-2)*GestureTakes;
    return Role*BankSize+Offset+Take;
}

FString ResidentMeshPath(int32 Person)
{
    return FString::Printf(TEXT("/Game/MegaIsland/People/Street/SK_%s"),StreetPeople[Person]);
}

FString ResidentClipPath(int32 Person,EPerformance Action,int32 Take)
{
    const TCHAR* Family=PerformanceName(Action);
    const FString Name=FString::Printf(TEXT("A_%s_%02d"),Family,Take+1);
    return FString::Printf(TEXT("/Game/MegaIsland/People/Motion/%s/%s/%s.%s"),StreetPeople[Person],Family,*Name,*Name);
}

uint8 NextPerformance(int32 Agent,EPerformance Action,uint16 Ordinal)
{
    // Two independently reshuffled halves prevent a cycle boundary from replaying
    // any of the last half of the bank. Each resident keeps their own order.
    const int32 Count=TakesFor(Action);
    uint8 Order[WalkAndWaitTakes];
    for (int32 I=0;I<Count;++I) Order[I]=uint8(I);
    const uint32 Seed=HashCombineFast(GetTypeHash(Agent+1),GetTypeHash(int32(Action)+317));
    FRandomStream Identity(Seed);
    for (int32 I=Count-1;I>0;--I) Swap(Order[I],Order[Identity.RandRange(0,I)]);
    const int32 Half=Count/2;
    const int32 Start=(Ordinal/Half%2)*Half;
    FRandomStream Cycle(HashCombineFast(Seed,uint32(Ordinal/Half)+19));
    for (int32 I=Half-1;I>0;--I) Swap(Order[Start+I],Order[Start+Cycle.RandRange(0,I)]);
    return Order[Start+Ordinal%Half];
}
}

namespace
{
// The residents face component +Y. Some retargeted walk cycles swing a
// foot across the planted leg. Correct the blended pose, so transitions
// between takes obey the same constraint as an individual stride.
struct FWalkingPose final : FAnimNode_ConvertLocalToComponentSpace
{
    FBoneReference Feet[2], Chest, Arms[2];
    float Weight=0.f;

    void CacheBones_AnyThread(const FAnimationCacheBonesContext& Context) override
    {
        FAnimNode_ConvertLocalToComponentSpace::CacheBones_AnyThread(Context);
        Feet[0].BoneName=TEXT("foot_L");
        Feet[1].BoneName=TEXT("foot_R");
        Chest.BoneName=TEXT("chest");
        Arms[0].BoneName=TEXT("upperarm_L");
        Arms[1].BoneName=TEXT("upperarm_R");
        const auto& Bones=Context.AnimInstanceProxy->GetRequiredBones();
        Chest.Initialize(Bones);
        for (auto& Foot : Feet) Foot.Initialize(Bones);
        for (auto& Arm : Arms) Arm.Initialize(Bones);
    }

    void EvaluateComponentSpace_AnyThread(FComponentSpacePoseContext& Output) override
    {
        FAnimNode_ConvertLocalToComponentSpace::EvaluateComponentSpace_AnyThread(Output);
        if (Weight<=0.f) return;
        auto& Pose=Output.Pose;
        const auto& Bones=Pose.GetPose().GetBoneContainer();
        if (!Feet[0].IsValidToEvaluate(Bones) || !Feet[1].IsValidToEvaluate(Bones)) return;
        const FCompactPoseBoneIndex Ankles[]={Feet[0].GetCompactPoseIndex(Bones),Feet[1].GetCompactPoseIndex(Bones)};
        const FVector Left=Pose.GetComponentSpaceTransform(Ankles[0]).GetTranslation();
        const FVector Right=Pose.GetComponentSpaceTransform(Ankles[1]).GetTranslation();
        // The opposite arm leads each step. Use the blended stride itself,
        // so a speed change or a transition cannot put the swing out of phase.
        const double Stride=Weight*FMath::Clamp((Left.Y-Right.Y)/55.,-1.,1.);
        const auto Turn=[&](const FBoneReference& Bone,FVector Axis,double Degrees)
        {
            if (!Bone.IsValidToEvaluate(Bones)) return;
            const auto Index=Bone.GetCompactPoseIndex(Bones);
            auto Joint=Pose.GetComponentSpaceTransform(Index);
            Joint.SetRotation(FQuat(Axis,FMath::DegreesToRadians(Degrees))*Joint.GetRotation());
            Pose.SetComponentSpaceTransform(Index,Joint);
        };
        Turn(Chest,FVector::UpVector,-3.*Stride);
        Turn(Arms[0],FVector::ForwardVector,-5.*Stride);
        Turn(Arms[1],FVector::ForwardVector,5.*Stride);
        const double Spread=Weight*FMath::Max(0.,11.-(Left.X-Right.X));
        if (Spread<.01) return;
        // Move the swinging foot first. Preserve sole rotation, height and bone lengths.
        const double LeftShare=FMath::SmoothStep(-5.,5.,Left.Z-Right.Z);
        for (int32 Side=0; Side<2; ++Side)
        {
            const auto Ankle=Ankles[Side];
            const auto Knee=Bones.GetParentBoneIndex(Ankle);
            const auto Hip=Bones.GetParentBoneIndex(Knee);
            const double Offset=Spread*(LeftShare-Side);
            if (FMath::Abs(Offset)<.01) continue;
            FTransform Upper=Pose.GetComponentSpaceTransform(Hip);
            FTransform Lower=Pose.GetComponentSpaceTransform(Knee);
            FTransform End=Pose.GetComponentSpaceTransform(Ankle);
            const FVector Target=End.GetTranslation()+FVector(Offset,0.,0.);
            const FVector Pole=Lower.GetTranslation()+FVector(.5*Offset,12.,0.);
            AnimationCore::SolveTwoBoneIK(Upper,Lower,End,Pole,Target,false,1.,1.);
            Pose.SetComponentSpaceTransform(Hip,Upper);
            Pose.SetComponentSpaceTransform(Knee,Lower);
            Pose.SetComponentSpaceTransform(Ankle,End);
        }
    }
};

class FMeridianPoseProxy final : public FAnimInstanceProxy
{
    FAnimNode_Slot Body;
    FWalkingPose ComponentPose;
    FAnimNode_ModifyBone Neck, Forearm;
    FAnimNode_ConvertComponentToLocalSpace Output;
public:
    explicit FMeridianPoseProxy(UAnimInstance* Instance) : FAnimInstanceProxy(Instance)
    {
        ComponentPose.LocalPose.SetLinkNode(&Body);
        Neck.ComponentPose.SetLinkNode(&ComponentPose);
        Neck.BoneToModify.BoneName=TEXT("head");
        Neck.RotationMode=BMM_Additive;
        Neck.RotationSpace=BCS_ComponentSpace;
        Forearm.ComponentPose.SetLinkNode(&Neck);
        Forearm.BoneToModify.BoneName=TEXT("forearm_R");
        Forearm.RotationMode=BMM_Additive;
        Forearm.RotationSpace=BCS_ComponentSpace;
        Output.ComponentPose.SetLinkNode(&Forearm);
    }
    void PreUpdate(UAnimInstance* Instance,float Dt) override
    {
        FAnimInstanceProxy::PreUpdate(Instance,Dt);
        const auto& Motion=*CastChecked<USailingCrowdMotion>(Instance);
        ComponentPose.Weight=FMath::FInterpConstantTo(ComponentPose.Weight,Motion.Walking() ? 1.f : 0.f,Dt,5.f);
        Neck.Rotation=Motion.HeadTurn();
        Neck.Alpha=Neck.Rotation.IsNearlyZero(.05) ? 0.f : 1.f;
        Forearm.Rotation=FRotator(0.,0.,-Motion.ArmLift());
        Forearm.Alpha=FMath::Abs(Motion.ArmLift())>.05f ? 1.f : 0.f;
    }
    FAnimNode_Base* GetCustomRootNode() override { return &Output; }
    void GetCustomNodes(TArray<FAnimNode_Base*>& Nodes) override
    {
        Nodes.Append({&Body,&ComponentPose,&Neck,&Forearm,&Output});
    }
};
}

FAnimInstanceProxy* USailingCrowdMotion::CreateAnimInstanceProxy() { return new FMeridianPoseProxy(this); }
void USailingCrowdMotion::DestroyAnimInstanceProxy(FAnimInstanceProxy* Proxy) { delete static_cast<FMeridianPoseProxy*>(Proxy); }

void USailingCrowdMotion::Perform(UAnimSequence& Clip,bool bWalk,float WalkSpeed,float Phase,float Blend)
{
    bWalking=bWalk;
    const float Rate=bWalk ? WalkSpeed : 1.f;
    const float Cycle=Clip.GetPlayLength()/FMath::Max(.01f,Clip.RateScale);
    FAlphaBlendArgs In(Blend),Out(bWalk ? .25f : .36f);
    In.BlendOption=Out.BlendOption=EAlphaBlendOption::HermiteCubic;
    PlaySlotAnimationAsDynamicMontage_WithBlendArgs(&Clip,FAnimSlotGroup::DefaultSlotName,In,Out,Rate,128,-1.f,Cycle*Phase);
}

float USailingCrowdMotion::WalkPhase(const UAnimSequence& Clip) const
{
    const float Cycle=Clip.GetPlayLength()/FMath::Max(.01f,Clip.RateScale);
    return Cycle>0.f ? FMath::Fmod(Montage_GetPosition(nullptr),Cycle)/Cycle : 0.f;
}

void USailingCrowdMotion::Attend(float Yaw,float Nod,float Gesture,float Dt)
{
    Head=FMath::RInterpTo(Head,FRotator(0.,Yaw,Nod),Dt,4.1f);
    Hand=FMath::FInterpTo(Hand,Gesture,Dt,5.2f);
}
