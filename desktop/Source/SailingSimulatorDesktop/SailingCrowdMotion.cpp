#include "SailingCrowdMotion.h"

#include "Animation/AnimInstanceProxy.h"
#include "Animation/AnimNodeSpaceConversions.h"
#include "Animation/AnimSequence.h"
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
class FMeridianPoseProxy final : public FAnimInstanceProxy
{
    FAnimNode_Slot Body;
    FAnimNode_ConvertLocalToComponentSpace ComponentPose;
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
