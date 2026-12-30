#include "SailingCrowdMotion.h"

#include "Animation/AnimInstanceProxy.h"
#include "Animation/AnimNodeSpaceConversions.h"
#include "Animation/AnimSequence.h"
#include "TwoBoneIK.h"
#include "Components/SkeletalMeshComponent.h"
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
    return StreetPeople[Role].Frame*BankSize+Offset+Take;
}

FString ResidentMeshPath(int32 Person)
{
    return FString::Printf(TEXT("/Game/MegaIsland/People/Island/SK_%s"),StreetPeople[Person].Name);
}

FString ResidentClipPath(int32 Person,EPerformance Action,int32 Take)
{
    const TCHAR* Family=PerformanceName(Action);
    const FString Name=FString::Printf(TEXT("A_%s_%02d"),Family,Take+1);
    return FString::Printf(TEXT("/Game/MegaIsland/People/Motion/%s/%s/%s.%s"),StreetPeople[StreetPeople[Person].Frame].Name,Family,*Name,*Name);
}

float BlinkWeight(double Elapsed,int32 Agent)
{
    // One irregular onset per window, with an occasional second, softer blink.
    const double Window=3.37+.117*(Agent%11);
    const int32 Index=FMath::FloorToInt(Elapsed/Window);
    FRandomStream Draw(HashCombineFast(uint32(Agent)+107u,uint32(Index)));
    const float T=float(Elapsed-Index*Window)-Draw.FRandRange(.26f,float(Window)-.72f);
    const float Duration=Draw.FRandRange(.17f,.235f);
    const auto Pulse=[&](float Time)
    {
        return FMath::SmoothStep(0.f,.33f*Duration,Time)*(1.f-FMath::SmoothStep(.45f*Duration,Duration,Time));
    };
    return Pulse(T)+(Draw.FRand()<.13f ? .8f*Pulse(T-.32f) : 0.f);
}

void AnimateFace(USkeletalMeshComponent& Mesh,int32 Agent,double Elapsed,float Weight,
                 float Attention,float Sun,float YawError,float PitchError,const FArticulation& Voice)
{
    if (Weight<=0.f)
    {
        if (!Mesh.GetMorphTargetCurves().IsEmpty()) Mesh.ClearMorphTargets();
        return;
    }
    // A held fixation and a short saccade, independent of the slower neck
    // motion. Keep the same seed across pool changes and frame rates.
    const auto Fixation=[Agent,Elapsed](double Period,int32 Salt,float Transition)
    {
        const int32 K=FMath::FloorToInt(Elapsed/Period);
        const auto Value=[Agent,Salt](int32 Index)
        {
            FRandomStream R(HashCombineFast(uint32(Agent+Salt),uint32(Index)));
            return R.FRandRange(-1.f,1.f);
        };
        const float T=FMath::SmoothStep(0.f,Transition,float(Elapsed-K*Period));
        return FMath::Lerp(Value(K-1),Value(K),T);
    };
    const float Blink=BlinkWeight(Elapsed,Agent);
    const float Interest=Fixation(1.68+.037*(Agent%8),728,.43f);
    const float Lift=FMath::Max(Interest,0.f);
    const float Focus=FMath::Max(-Interest,0.f);
    const float Glance=Fixation(.92+.045*(Agent%11),311,.086f);
    const float LookUp=Fixation(1.15+.09*(Agent%5),190,.106f);
    const float EyesX=Glance*(.69f-.5f*Attention)+.052f*Fixation(.32,876,.052f);
    const float EyesY=LookUp*(.28f-.20f*Attention)-.07f;
    const float Smile=(.065f+.12f*Lift+Attention*(.42f+.18f*Lift))*(1.f-.61f*Voice.Jaw);
    const float Narrow=(.13f*Focus+.21f*Sun+.16f*Smile)*(1.f-Blink);
    // Component +Y faces forward. Positive world yaw turns towards -X.
    Mesh.SetMorphTarget(TEXT("GazeX"),Weight*FMath::Clamp(EyesX-YawError/7.f,-1.f,1.f));
    Mesh.SetMorphTarget(TEXT("GazeY"),Weight*FMath::Clamp(EyesY+PitchError/7.f,-.75f,.75f));
    Mesh.SetMorphTarget(TEXT("Blink"),Weight*Blink);
    Mesh.SetMorphTarget(TEXT("Squint"),Weight*Narrow);
    Mesh.SetMorphTarget(TEXT("Brow"),Weight*(.14f*Lift+Attention*.25f+.36f*Voice.Stress));
    Mesh.SetMorphTarget(TEXT("Knit"),Weight*(.23f*Focus+.09f*Sun)*(1.f-.51f*Attention));
    Mesh.SetMorphTarget(TEXT("Cheek"),Weight*(Smile*.72f+.18f*Narrow));
    Mesh.SetMorphTarget(TEXT("Smile"),Weight*Smile);
    Mesh.SetMorphTarget(TEXT("Neck"),Weight*(.32f*Voice.Jaw+.12f*Voice.Stress));
    Mesh.SetMorphTarget(TEXT("Speak"),Weight*Voice.Jaw*(1.f-.91f*Voice.Seal-.28f*Voice.Spread));
    Mesh.SetMorphTarget(TEXT("Purse"),Weight*.74f*Voice.Round);
    Mesh.SetMorphTarget(TEXT("Seal"),Weight*.78f*Voice.Seal);
    Mesh.SetMorphTarget(TEXT("Stretch"),Weight*.61f*Voice.Spread);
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
    FBoneReference Feet[2];
    float Weight=0.f;

    void CacheBones_AnyThread(const FAnimationCacheBonesContext& Context) override
    {
        FAnimNode_ConvertLocalToComponentSpace::CacheBones_AnyThread(Context);
        Feet[0].BoneName=TEXT("foot_L");
        Feet[1].BoneName=TEXT("foot_R");
        const auto& Bones=Context.AnimInstanceProxy->GetRequiredBones();
        for (auto& Foot : Feet) Foot.Initialize(Bones);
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
        // Shoulder counter-rotation and arm swing are in the individual
        // captures. Only guard foot clearance during montage transitions.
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
    Head=FMath::RInterpTo(Head,FRotator(0.,FMath::Clamp(Yaw,-27.f,27.f),Nod*.67f),Dt,4.1f);
    Hand=FMath::FInterpTo(Hand,Gesture,Dt,5.2f);
}
