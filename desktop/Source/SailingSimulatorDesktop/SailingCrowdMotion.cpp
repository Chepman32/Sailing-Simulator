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
                 float Attention,float Sun,float RangeCm,float YawError,float PitchError,const FArticulation& Voice)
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
    // Encode the two lid weights as the mean and signed difference. A
    // short per-person lag keeps each closure in [0,1] even on a double blink.
    const float Left=BlinkWeight(Elapsed,Agent);
    const float Right=BlinkWeight(Elapsed-(Agent%2 ? .014 : -.011),Agent);
    const float Blink=.5f*(Left+Right);
    const float Open=1.f-FMath::Max(Left,Right);
    const float Breath=.5f+.5f*float(FMath::Sin(Elapsed*(1.34+.055*(Agent%8))+Agent));
    const float Emphasis=Voice.Stress*(.51f+.49f*Voice.Jaw);
    const float Interest=Fixation(1.68+.037*(Agent%8),728,.43f);
    const float Lift=FMath::Max(Interest,0.f);
    const float Focus=FMath::Max(-Interest,0.f);
    const float Glance=Fixation(.92+.045*(Agent%11),311,.086f);
    const float LookUp=Fixation(1.15+.09*(Agent%5),190,.106f);
    // Vertical and horizontal fixations start together. Keep the smaller
    // dart independent and let the lids follow the vertical rotation.
    const float Dart=Fixation(.31+.012*(Agent%6),876,.048f);
    const float EyesX=Glance*(.64f-.51f*Attention)+.052f*Dart;
    const float EyesY=(.21f*LookUp+.12f*Glance)*(1.f-.8f*Attention)-.045f+.023f*Dart;
    const float Vertical=FMath::Clamp(EyesY+PitchError/7.f,-.75f,.75f);
    const float Warmth=.5f+.5f*Fixation(2.84+.04*(Agent%6),138,.61f);
    const float Greeting=.19f+.23f*Warmth+.16f*Lift+.048f*Glance;
    const float Smile=(.026f+.13f*Lift+Attention*Greeting)*(1.f-.52f*Voice.Jaw-.29f*Voice.Round);
    const float Narrow=(.055f*Focus+.082f*Sun+.032f*Smile+.105f*FMath::Max(0.f,-Vertical))*Open;
    // 31 mm half-spacing. The inward shape spans .075 radians per eye.
    const float Near=FMath::Min(1.f,3.1f/(.075f*FMath::Max(1.f,RangeCm)));
    const float Bias=Fixation(2.07+.079*(Agent%9),482,.48f);
    // At large head angles follow the target with the head, keeping a
    // little sclera visible on either side of the moving iris.
    Mesh.SetMorphTarget(TEXT("GazeX"),Weight*FMath::Clamp(EyesX-YawError/7.f,-.87f,.87f));
    Mesh.SetMorphTarget(TEXT("GazeY"),Weight*Vertical);
    Mesh.SetMorphTarget(TEXT("Converge"),Weight*Attention*Near);
    Mesh.SetMorphTarget(TEXT("Blink"),Weight*Blink);
    Mesh.SetMorphTarget(TEXT("LidOffset"),Weight*.5f*(Left-Right));
    Mesh.SetMorphTarget(TEXT("LookUp"),Weight*Open*(.052f+.094f*Attention+.38f*FMath::Max(0.f,Vertical)));
    Mesh.SetMorphTarget(TEXT("Squint"),Weight*Narrow);
    Mesh.SetMorphTarget(TEXT("Brow"),Weight*(.117f*Lift+Attention*.125f+.24f*Emphasis));
    // Expression over the cheeks and around the eyes outlasts the quick
    // opening of the jaw. Keep the two sides from rising in lockstep.
    Mesh.SetMorphTarget(TEXT("BrowSide"),Weight*Bias*(.09f+.23f*Attention+.27f*Emphasis));
    Mesh.SetMorphTarget(TEXT("SmileEye"),Weight*Open*(.31f*Smile+.038f*Lift));
    Mesh.SetMorphTarget(TEXT("LowerLid"),Weight*Open*(.36f*Smile+.17f*Focus+.12f*Sun));
    Mesh.SetMorphTarget(TEXT("Dimple"),Weight*Smile*(.38f+.39f*Warmth));
    const float Lateral=Fixation(.44+.017*(Agent%7),205,.19f);
    const float Release=Voice.Jaw*(1.f-Voice.Seal);
    Mesh.SetMorphTarget(TEXT("JawSide"),Weight*Lateral*Release);
    Mesh.SetMorphTarget(TEXT("LipLower"),Weight*Release*(.53f+.36f*Voice.Spread)*(1.f-.67f*Voice.Round));
    Mesh.SetMorphTarget(TEXT("ChinRaise"),Weight*(.31f*Voice.Seal+.22f*Voice.Round+.13f*Focus));
    Mesh.SetMorphTarget(TEXT("LipRoll"),Weight*(.52f*Voice.Round+.19f*Emphasis)*(1.f-Voice.Seal));
    Mesh.SetMorphTarget(TEXT("InnerBrow"),Weight*(.24f*Lift+.16f*Attention+.17f*Voice.Stress)*(1.f-.54f*Sun));
    Mesh.SetMorphTarget(TEXT("Knit"),Weight*(.23f*Focus+.09f*Sun)*(1.f-.51f*Attention));
    Mesh.SetMorphTarget(TEXT("Cheek"),Weight*(Smile*.72f+.18f*Narrow));
    Mesh.SetMorphTarget(TEXT("Smile"),Weight*Smile);
    Mesh.SetMorphTarget(TEXT("HalfSmile"),Weight*.51f*Smile*Bias);
    Mesh.SetMorphTarget(TEXT("Flare"),Weight*(.15f*Breath+.12f*Voice.Stress+.08f*Smile));
    Mesh.SetMorphTarget(TEXT("Neck"),Weight*(.32f*Voice.Jaw+.12f*Voice.Stress));
    Mesh.SetMorphTarget(TEXT("Speak"),Weight*Voice.Jaw*(1.f-.91f*Voice.Seal)*(1.f-.28f*Voice.Spread));
    Mesh.SetMorphTarget(TEXT("Purse"),Weight*.64f*Voice.Round*(1.f-.81f*Voice.Spread));
    Mesh.SetMorphTarget(TEXT("Seal"),Weight*.78f*Voice.Seal);
    Mesh.SetMorphTarget(TEXT("Stretch"),Weight*.61f*Voice.Spread*(1.f-.64f*Voice.Round));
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
    FTransform Root=FTransform::Identity;
    FVector Anchor[2]={};
    bool Planted[2]={};
    float Weight=0.f,Phase=0.f;

    void CacheBones_AnyThread(const FAnimationCacheBonesContext& Context) override
    {
        FAnimNode_ConvertLocalToComponentSpace::CacheBones_AnyThread(Context);
        Planted[0]=Planted[1]=false;
        Feet[0].BoneName=TEXT("foot_L");
        Feet[1].BoneName=TEXT("foot_R");
        const auto& Bones=Context.AnimInstanceProxy->GetRequiredBones();
        for (auto& Foot : Feet) Foot.Initialize(Bones);
    }

    void EvaluateComponentSpace_AnyThread(FComponentSpacePoseContext& Output) override
    {
        FAnimNode_ConvertLocalToComponentSpace::EvaluateComponentSpace_AnyThread(Output);
        if (Weight<=0.f) { Planted[0]=Planted[1]=false; return; }
        auto& Pose=Output.Pose;
        const auto& Bones=Pose.GetPose().GetBoneContainer();
        if (!Feet[0].IsValidToEvaluate(Bones) || !Feet[1].IsValidToEvaluate(Bones)) return;
        const FCompactPoseBoneIndex Ankles[]={Feet[0].GetCompactPoseIndex(Bones),Feet[1].GetCompactPoseIndex(Bones)};
        const FVector Left=Pose.GetComponentSpaceTransform(Ankles[0]).GetTranslation();
        const FVector Right=Pose.GetComponentSpaceTransform(Ankles[1]).GetTranslation();
        // Shoulder counter-rotation and arm swing are in the individual
        // captures. Only guard foot clearance during montage transitions.
        const double Spread=Weight*FMath::Max(0.,11.-(Left.X-Right.X));
        // Move the swinging foot first. Preserve sole rotation, height and bone lengths.
        const double LeftShare=FMath::SmoothStep(-5.,5.,Left.Z-Right.Z);
        for (int32 Side=0; Side<2; ++Side)
        {
            const auto Ankle=Ankles[Side];
            const auto Knee=Bones.GetParentBoneIndex(Ankle);
            const auto Hip=Bones.GetParentBoneIndex(Knee);
            FVector Offset(Spread*(LeftShare-Side),0.,0.);
            // Hold the sole through mid-stance, including on curves and
            // during a change of take. Free the toe before the heel rises.
            // Never stretch the leg to chase a teleport or a skipped step.
            const double U=FMath::Fmod(double(Phase)+.5*Side,1.);
            const FVector AnklePos=Side ? Right : Left;
            const FVector World=Root.TransformPosition(AnklePos);
            if (Weight>.94f && U>=.066 && U<.44)
            {
                if (!Planted[Side] || FVector::DistSquared(World,Anchor[Side])>144.)
                    Anchor[Side]=World;
                Planted[Side]=true;
                FVector Lock=Root.InverseTransformPosition(Anchor[Side])-AnklePos;
                Lock.Z=0.;
                const double Influence=FMath::SmoothStep(.066,.122,U)*(1.-FMath::SmoothStep(.335,.44,U));
                Offset+=Lock.GetClampedToMaxSize(3.5)*Influence;
                Offset.X=FMath::Clamp(Offset.X,Side ? -7. : 3.75-Left.X,Side ? -3.75-Right.X : 7.);
            }
            else Planted[Side]=false;
            if (Offset.SizeSquared()<.0001) continue;
            FTransform Upper=Pose.GetComponentSpaceTransform(Hip);
            FTransform Lower=Pose.GetComponentSpaceTransform(Knee);
            FTransform End=Pose.GetComponentSpaceTransform(Ankle);
            const FVector Target=End.GetTranslation()+Offset;
            const FVector Pole=Lower.GetTranslation()+Offset*.5+FVector(0.,2.,0.);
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
    FAnimNode_ModifyBone Cervical,Neck,UpperArm,Forearm;
    FAnimNode_ConvertComponentToLocalSpace Output;
public:
    explicit FMeridianPoseProxy(UAnimInstance* Instance) : FAnimInstanceProxy(Instance)
    {
        ComponentPose.LocalPose.SetLinkNode(&Body);
        Cervical.ComponentPose.SetLinkNode(&ComponentPose);
        Cervical.BoneToModify.BoneName=TEXT("neck");
        Cervical.RotationMode=BMM_Additive;
        Cervical.RotationSpace=BCS_ComponentSpace;
        Neck.ComponentPose.SetLinkNode(&Cervical);
        Neck.BoneToModify.BoneName=TEXT("head");
        Neck.RotationMode=BMM_Additive;
        Neck.RotationSpace=BCS_ComponentSpace;
        UpperArm.ComponentPose.SetLinkNode(&Neck);
        UpperArm.BoneToModify.BoneName=TEXT("upperarm_R");
        UpperArm.RotationMode=BMM_Additive;
        UpperArm.RotationSpace=BCS_ComponentSpace;
        Forearm.ComponentPose.SetLinkNode(&UpperArm);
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
        ComponentPose.Root=Instance->GetSkelMeshComponent()->GetComponentTransform();
        ComponentPose.Phase=Motion.SupportPhase();
        Cervical.Rotation=Motion.HeadTurn()*.34;
        Cervical.Alpha=Cervical.Rotation.IsNearlyZero(.01) ? 0.f : 1.f;
        Neck.Rotation=Motion.HeadTurn()*.66;
        Neck.Alpha=Neck.Rotation.IsNearlyZero(.05) ? 0.f : 1.f;
        UpperArm.Rotation=FRotator(0.,0.,-.32*Motion.ArmLift());
        Forearm.Rotation=FRotator(0.,0.,-.68*Motion.ArmLift());
        UpperArm.Alpha=Forearm.Alpha=FMath::Abs(Motion.ArmLift())>.05f ? 1.f : 0.f;
    }
    FAnimNode_Base* GetCustomRootNode() override { return &Output; }
    void GetCustomNodes(TArray<FAnimNode_Base*>& Nodes) override
    {
        Nodes.Append({&Body,&ComponentPose,&Cervical,&Neck,&UpperArm,&Forearm,&Output});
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
    StrideDuration=bWalk ? Cycle : 0.f;
    FAlphaBlendArgs In(Blend),Out(bWalk ? .25f : .36f);
    In.BlendOption=Out.BlendOption=EAlphaBlendOption::HermiteCubic;
    PlaySlotAnimationAsDynamicMontage_WithBlendArgs(&Clip,FAnimSlotGroup::DefaultSlotName,In,Out,Rate,128,-1.f,Cycle*Phase);
}

float USailingCrowdMotion::SupportPhase() const
{
    return StrideDuration>0.f ? FMath::Fmod(Montage_GetPosition(nullptr),StrideDuration)/StrideDuration : 0.f;
}

float USailingCrowdMotion::WalkPhase(const UAnimSequence& Clip) const
{
    const float Cycle=Clip.GetPlayLength()/FMath::Max(.01f,Clip.RateScale);
    return Cycle>0.f ? FMath::Fmod(Montage_GetPosition(nullptr),Cycle)/Cycle : 0.f;
}

void USailingCrowdMotion::Attend(float Yaw,float Nod,float Gesture,float Dt)
{
    // Closed-form critical damping retains velocity when a listener
    // interrupts. Give the hand a little more inertia than the head.
    const auto Track=[Dt](double X,double Goal,double& Speed,double Frequency)
    {
        const double D=X-Goal, B=Speed+Frequency*D;
        const double Decay=FMath::Exp(-Frequency*Dt);
        Speed=(Speed-Frequency*B*Dt)*Decay;
        return Goal+(D+B*Dt)*Decay;
    };
    Head.Yaw=Track(Head.Yaw,FMath::Clamp(Yaw,-27.f,27.f),HeadSpeed,11.8);
    Head.Roll=Track(Head.Roll,Nod*.73,NodSpeed,14.7);
    Head.Pitch=.057*Head.Yaw;
    Hand=float(Track(Hand,Gesture,HandSpeed,9.3));
}
