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
    RecentDamage=FMath::Min(Health,Fraction);
    Health-=RecentDamage;
    SinceInjury=0.f;
}

float USailingExplorer::DamageVignette() const
{
    if (RecentDamage<=0.f) return 0.f;
    const float Impact=FMath::Clamp(RecentDamage*1.9f+(1.f-Health)*.42f,0.f,1.f);
    const float Duration=FMath::Lerp(.32f,1.35f,Impact);
    return FMath::Lerp(.08f,.66f,Impact)*(1.f-FMath::SmoothStep(0.f,Duration,SinceInjury));
}

void USailingExplorer::HitByTraffic(float SpeedMps)
{
    if (Incapacitated() || State!=ESkipperMode::Shore) return;
    Injure(FMath::Clamp(SpeedMps*.05f,.12f,.65f));
    if (Health<=0.f) return;
    bTrafficFall=true;
    State=ESkipperMode::Incapacitated;
    RecoveryTime=0.f;
    CollapseEye=GetComponentLocation();
    CollapsedEye=Feet+FVector(0,0,24.);
    CollapseView=GetComponentRotation();
    Velocity=FVector::ZeroVector;
    ClearInput();
}

float USailingExplorer::RecoveryFade() const
{
    if (State!=ESkipperMode::Incapacitated || bTrafficFall) return 0.f;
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
    if (bTrafficFall)
    {
        const double Stand=FMath::SmoothStep(double(DeckArrival),double(BackOnFeet),double(RecoveryTime));
        SetWorldLocation(FMath::Lerp(CollapsedEye,CollapseEye,Stand));
        SetWorldRotation(FRotator(CollapseView.Pitch+15.*(1.-Stand),Yaw+12.*(1.-Stand),-62.*(1.-Stand)));
        if (RecoveryTime>=BackOnFeet)
        {
            State=ESkipperMode::Shore;
            bTrafficFall=false;
        }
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

void USailingExplorer::BeginPlay()
{
    Super::BeginPlay();
    // Keep the original rig and its clips resident from world load. Loading
    // them on the first step ashore used to flush streaming while rendering
    // and introduce a new hit group after Metal had linked the RT pipeline.
    // Only register the shadow caster when the skipper actually needs it.
    SkipperShadowMesh=LoadObject<USkeletalMesh>(nullptr,TEXT("/Game/MegaIsland/People/Street/SK_StreetBase"));
    ShadowWalk=LoadObject<UAnimSequence>(nullptr,TEXT("/Game/MegaIsland/People/Motion/StreetBase/Walk/A_Walk_01"));
    ShadowIdle=LoadObject<UAnimSequence>(nullptr,TEXT("/Game/MegaIsland/People/Motion/StreetBase/Wait/A_Wait_01"));
    FallAnimation=LoadObject<UAnimSequence>(nullptr,TEXT("/Game/MegaIsland/People/Skipper/A_Collapse"));
    StandAnimation=LoadObject<UAnimSequence>(nullptr,TEXT("/Game/MegaIsland/People/Skipper/A_Stand"));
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
        if (!SkipperShadowMesh) return;
        SkipperBody=NewObject<USkeletalMeshComponent>(GetOwner());
        SkipperBody->SetSkeletalMeshAsset(SkipperShadowMesh);
        SkipperBody->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        SkipperBody->SetCanEverAffectNavigation(false);
        SkipperBody->SetOwnerNoSee(true);
        SkipperBody->SetCastShadow(true);
        SkipperBody->SetCastHiddenShadow(true);
        SkipperBody->VisibilityBasedAnimTickOption=EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
        SkipperBody->RegisterComponent();
    }
    SkipperBody->SetVisibility(true);
    const bool bStandingUp=bRecovering && RecoveryTime>=DeckArrival;
    const bool bDeck=State==ESkipperMode::Deck || (bStandingUp && !bTrafficFall);
    const FVector FootPosition=bDeck ? Yacht.GetActorTransform().TransformPosition(Feet) :
        bRecovering ? CollapsedEye-FVector(0.,0.,24.) : Feet;
    SkipperBody->SetWorldLocationAndRotation(FootPosition,FRotator(0.,Yaw-90.,0.));
    const double Speed=Velocity.Size2D();
    UAnimSequence* Animation=bGrounded && Speed>24. ? ShadowWalk.Get() : ShadowIdle.Get();
    if (bRecovering) Animation=(bStandingUp ? StandAnimation : FallAnimation).Get();
    auto* Player=SkipperBody->GetSingleNodeInstance();
    if (Animation && (!Player || Player->GetCurrentAsset()!=Animation))
        SkipperBody->PlayAnimation(Animation,!bRecovering);
    if (auto* Instance=SkipperBody->GetSingleNodeInstance())
    {
        if (bRecovering && Animation)
        {
            const float Progress=bStandingUp ? (RecoveryTime-DeckArrival)/(BackOnFeet-DeckArrival) : RecoveryTime/.84f;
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
