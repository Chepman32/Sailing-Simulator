#include "SailingExplorer.h"

#include "Animation/AnimSequence.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "SailingCrowdMotion.h"
#include "SailingJetSki.h"
#include "SailingMegaIsland.h"
#include "SailingTrial.h"

namespace
{
constexpr float DeckArrival=2.15f, BackOnFeet=3.65f;
}

void USailingExplorer::Injure(float Fraction)
{
    if (Fraction<=0.f || Incapacitated()) return;
    Health=FMath::Max(0.f, Health-Fraction);
    SinceInjury=0.f;
}

float USailingExplorer::RecoveryFade() const
{
    if (State!=ESkipperMode::Incapacitated) return 0.f;
    return FMath::SmoothStep(.48f,1.03f,RecoveryTime)*(1.f-FMath::SmoothStep(DeckArrival,2.65f,RecoveryTime));
}

void USailingExplorer::AdvanceRecovery(ASailingYachtPawn& Yacht,float Dt)
{
    if (State!=ESkipperMode::Incapacitated)
    {
        if (auto* City=Yacht.Meridian())
        {
            City->RecallSurvey(Yacht);
            City->StopDriving();
        }
        if (auto* Ski=Ride.Get()) Ski->SetRidden(false);
        Ride.Reset();
        CollapseEye=GetComponentLocation();
        CollapseView=GetComponentRotation();
        const double Lowest=State==ESkipperMode::Swim ? CollapseEye.Z-42. : GroundAt(CollapseEye,CollapseEye.Z)+24.;
        CollapsedEye=CollapseEye;
        CollapsedEye.Z=FMath::Clamp(Lowest,CollapseEye.Z-148.,CollapseEye.Z-10.);
        ClearInput();
        FoldClimbingArms();
        GroundSupport.Reset();
        State=ESkipperMode::Incapacitated;
        RecoveryTime=0.f;
    }
    const float Before=RecoveryTime;
    RecoveryTime+=Dt;
    if (RecoveryTime<DeckArrival)
    {
        const double Buckle=FMath::SmoothStep(0.,.33,double(RecoveryTime));
        const double Drop=FMath::SmoothStep(.20,.81,double(RecoveryTime));
        SetWorldLocation(FMath::Lerp(CollapseEye,CollapsedEye,.24*Buckle+.76*Drop));
        SetWorldRotation(FRotator(CollapseView.Pitch-24.*Buckle+39.*Drop,
            CollapseView.Yaw+12.*Drop,CollapseView.Roll-62.*Drop));
        return;
    }
    if (Before<DeckArrival)
    {
        BoardAtHelm(Yacht);
        State=ESkipperMode::Incapacitated;
        Air=1.f;
        Velocity=FVector::ZeroVector;
    }
    const double Elapsed=RecoveryTime-DeckArrival;
    const double Brace=FMath::SmoothStep(.16,.68,Elapsed);
    const double Stand=FMath::SmoothStep(.64,double(BackOnFeet-DeckArrival),Elapsed);
    const FVector Eye=Feet+FVector(20.*(Brace-Stand),0.,30.+63.*Brace+69.*Stand);
    SetWorldLocation(Yacht.GetActorTransform().TransformPosition(Eye));
    SetWorldRotation(FRotator(17.-36.*Brace+19.*Stand,Yacht.GetActorRotation().Yaw,-24.*(1.-Brace)));
    if (RecoveryTime>=BackOnFeet)
    {
        EyeHeightCm=162.;
        State=ESkipperMode::Deck;
        Health=.35f;
        SinceInjury=2.2f;
    }
}

void USailingExplorer::UpdateSkipperBody(const ASailingYachtPawn& Yacht)
{
    const bool bRecovering=State==ESkipperMode::Incapacitated;
    const bool bShow=State==ESkipperMode::Shore || State==ESkipperMode::Deck || bRecovering;
    if (!bShow)
    {
        if (SkipperBody) SkipperBody->SetVisibility(false);
        return;
    }
    if (!SkipperBody)
    {
        using namespace Sailing::Meridian;
        constexpr int32 Role=2;
        auto* Mesh=LoadObject<USkeletalMesh>(nullptr,*ResidentMeshPath(Role));
        if (!Mesh) return;
        ShadowWalk=LoadObject<UAnimSequence>(nullptr,*ResidentClipPath(Role,EPerformance::Walk,0));
        ShadowIdle=LoadObject<UAnimSequence>(nullptr,*ResidentClipPath(Role,EPerformance::Wait,0));
        FallAnimation=LoadObject<UAnimSequence>(nullptr,TEXT("/Game/MegaIsland/People/Skipper/A_Collapse"));
        StandAnimation=LoadObject<UAnimSequence>(nullptr,TEXT("/Game/MegaIsland/People/Skipper/A_Stand"));
        SkipperBody=NewObject<USkeletalMeshComponent>(GetOwner());
        SkipperBody->SetSkeletalMeshAsset(Mesh);
        SkipperBody->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        SkipperBody->SetCanEverAffectNavigation(false);
        SkipperBody->SetOwnerNoSee(true);
        SkipperBody->SetCastShadow(true);
        SkipperBody->SetCastHiddenShadow(true);
        SkipperBody->VisibilityBasedAnimTickOption=EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
        SkipperBody->RegisterComponent();
    }
    SkipperBody->SetVisibility(true);
    const bool bDeck=State==ESkipperMode::Deck || (bRecovering && RecoveryTime>=DeckArrival);
    const FVector FootPosition=bDeck ? Yacht.GetActorTransform().TransformPosition(Feet) :
        bRecovering ? CollapsedEye-FVector(0.,0.,24.) : Feet;
    SkipperBody->SetWorldLocationAndRotation(FootPosition,FRotator(0.,Yaw-90.,0.));
    const double Speed=Velocity.Size2D();
    UAnimSequence* Animation=bGrounded && Speed>24. ? ShadowWalk.Get() : ShadowIdle.Get();
    if (bRecovering) Animation=(bDeck ? StandAnimation : FallAnimation).Get();
    auto* Player=SkipperBody->GetSingleNodeInstance();
    if (Animation && (!Player || Player->GetCurrentAsset()!=Animation))
        SkipperBody->PlayAnimation(Animation,!bRecovering);
    if (auto* Instance=SkipperBody->GetSingleNodeInstance())
    {
        if (bRecovering && Animation)
        {
            const float Progress=bDeck ? (RecoveryTime-DeckArrival)/(BackOnFeet-DeckArrival) : RecoveryTime/.84f;
            Instance->SetPosition(Animation->GetPlayLength()*FMath::Clamp(Progress,0.f,1.f),false);
            Instance->SetPlaying(false);
        }
        else
        {
            Instance->SetPlaying(true);
            Instance->SetPlayRate(Animation==ShadowWalk ? FMath::Clamp(Speed/145.,.22,3.6) : 1.);
        }
    }
}
