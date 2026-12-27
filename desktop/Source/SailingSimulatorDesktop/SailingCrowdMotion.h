#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "SailingCrowdMotion.generated.h"

class UAnimSequence;

namespace Sailing::Meridian
{
enum class EPerformance : uint8 { Walk, Wait, Converse, Welcome, Workshop, Counter, Dance, Count };
constexpr int32 PerformanceCount=int32(EPerformance::Count);
inline constexpr const TCHAR* StreetPeople[]={TEXT("StreetJoe"),TEXT("StreetStanding"),TEXT("StreetBase"),
    TEXT("StreetMike"),TEXT("StreetJacket"),TEXT("StreetScan"),TEXT("StreetRigify"),
    TEXT("StreetRuffle"),TEXT("StreetPhoneScan"),TEXT("StreetRocketbox"),TEXT("StreetPlaid"),TEXT("StreetLeather"),
    TEXT("StreetJessica"),TEXT("StreetAnkit"),TEXT("StreetNathan"),TEXT("StreetBlueDress"),TEXT("StreetLudovisions"),
    TEXT("StreetBusinessGirl")};
constexpr int32 StreetPersonCount=UE_ARRAY_COUNT(StreetPeople);
constexpr int32 FullPerformanceCast=7;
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
}

UCLASS(Transient)
class USailingCrowdMotion final : public UAnimInstance
{
    GENERATED_BODY()
public:
    void Perform(UAnimSequence& Clip,bool bWalk,float WalkSpeed,float Phase,float Blend);
    float WalkPhase(const UAnimSequence& Clip) const;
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
    float Hand=0.f;
};
