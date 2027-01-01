#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "SailingCrowdMotion.generated.h"

class UAnimSequence;

namespace Sailing::Meridian
{
enum class EPerformance : uint8 { Walk, Wait, Converse, Welcome, Workshop, Counter, Dance, Count };
constexpr int32 PerformanceCount=int32(EPerformance::Count);
// The first two meshes own the reference skeletons. All residents use the
// complete repertoire of their frame, including the service-counter actions.
struct FIslandAppearance
{
    const TCHAR* Name;
    int32 Frame;
};
inline constexpr FIslandAppearance StreetPeople[]={
    {TEXT("Teo"),0}, {TEXT("Mara"),1}, {TEXT("Luis"),0}, {TEXT("Hana"),1},
    {TEXT("Noa"),1}, {TEXT("Idris"),0}, {TEXT("Nico"),0}, {TEXT("Mei"),1},
    {TEXT("Ren"),0}, {TEXT("Ada"),1}, {TEXT("Ben"),0}, {TEXT("Pia"),1},
    {TEXT("Kai"),0}, {TEXT("Inez"),1}, {TEXT("Sol"),1}, {TEXT("Elio"),0},
    {TEXT("Lian"),1}, {TEXT("Jules"),0}};
constexpr int32 StreetPersonCount=UE_ARRAY_COUNT(StreetPeople);
constexpr int32 ResidentFrameCount=2;
constexpr int32 WalkAndWaitTakes=16, GestureTakes=8;
constexpr int32 TakesFor(EPerformance Action)
{
    return Action==EPerformance::Walk || Action==EPerformance::Wait ? WalkAndWaitTakes : GestureTakes;
}
const TCHAR* PerformanceName(EPerformance Action);
FString ResidentMeshPath(int32 Person);
FString ResidentClipPath(int32 Person,EPerformance Action,int32 Take);
int32 PerformanceIndex(int32 Role,EPerformance Action,int32 Take);
uint8 NextPerformance(int32 Agent,EPerformance Action,uint16 Ordinal);
struct FArticulation
{
    float Jaw=0.f, Round=0.f, Spread=0.f, Seal=0.f, Stress=0.f;
};
float BlinkWeight(double Elapsed,int32 Agent);
void AnimateFace(USkeletalMeshComponent& Mesh,int32 Agent,double Elapsed,float Weight,
                 float Attention,float Sun,float RangeCm,float YawError,float PitchError,const FArticulation& Voice);
}

UCLASS(Transient)
class USailingCrowdMotion final : public UAnimInstance
{
    GENERATED_BODY()
public:
    void Perform(UAnimSequence& Clip,bool bWalk,float WalkSpeed,float Phase,float Blend);
    float WalkPhase(const UAnimSequence& Clip) const;
    float SupportPhase() const;
    void Attend(float Yaw,float Nod,float Gesture,float Dt);
    FRotator HeadTurn() const { return Head; }
    bool Walking() const { return bWalking; }
    float ArmLift() const { return Hand; }
protected:
    FAnimInstanceProxy* CreateAnimInstanceProxy() override;
    void DestroyAnimInstanceProxy(FAnimInstanceProxy* InProxy) override;
private:
    FRotator Head=FRotator::ZeroRotator;
    bool bWalking=false;
    double HeadSpeed=0.,NodSpeed=0.,HandSpeed=0.;
    float StrideDuration=0.f;
    float Hand=0.f;
};
