#include "SailingCastaway.h"

#include "Animation/AnimSequence.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMeshActor.h"
#include "GameFramework/PlayerController.h"
#include "SailingBodyCollision.h"
#include "SailingCrowdMotion.h"
#include "SailingExplorer.h"
#include "SailingTrial.h"

ASailingCastaway::ASailingCastaway()
{
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.TickInterval = .12f;
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("BeachFooting")));
    auto* Body = CreateDefaultSubobject<UCapsuleComponent>(TEXT("Body"));
    Body->SetupAttachment(GetRootComponent());
    Body->InitCapsuleSize(29., 86.);
    Body->SetRelativeLocation(FVector(0, 0, 86.));
    Sailing::SetExplorerObstacle(*Body);
    Figure = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("Castaway"));
    Figure->SetupAttachment(GetRootComponent());
    Figure->SetRelativeRotation(FRotator(0, -90., 0));
    Figure->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Figure->SetCanEverAffectNavigation(false);
    Figure->SetCastContactShadow(true);
    Figure->SetAnimInstanceClass(USailingCrowdMotion::StaticClass());
    Figure->bEnableUpdateRateOptimizations = true;
    Figure->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;
}

void ASailingCastaway::BeginPlay()
{
    Super::BeginPlay();
    RestYaw = GetActorRotation().Yaw;
    const FVector Feet = GetActorLocation();
    FHitResult Beach;
    if (GetWorld()->LineTraceSingleByChannel(Beach, Feet + FVector(0, 0, 80.), Feet - FVector(0, 0, 80.),
            ECC_Visibility, FCollisionQueryParams(SCENE_QUERY_STAT(CastawayBeach), true, this)))
        SetActorLocation(Beach.ImpactPoint);
    if (const auto* Mesh = Figure->GetSkeletalMeshAsset())
        Figure->SetRelativeLocation(FVector(0, 0, -Mesh->GetBounds().GetBox().Min.Z));
    if (auto* Motion = Cast<USailingCrowdMotion>(Figure->GetAnimInstance()); Motion && Idle)
        Motion->Perform(*Idle, false, 1.f, 0.f, 0.f);
}

void ASailingCastaway::Tick(float Dt)
{
    Super::Tick(Dt);
    const auto* Player = GetWorld()->GetFirstPlayerController();
    const auto* Yacht = Player ? Player->GetPawn<ASailingYachtPawn>() : nullptr;
    auto* Motion = Cast<USailingCrowdMotion>(Figure->GetAnimInstance());
    if (!Yacht || !Motion || !Idle || !Greeting) return;
    const FVector ToVisitor = Yacht->WorldFocus() - GetActorLocation();
    const bool bNear = ToVisitor.SizeSquared() < FMath::Square(bVisitorNearby ? 1150. : 820.);
    const double Now = GetWorld()->GetTimeSeconds();
    if (bNear && !bVisitorNearby)
    {
        Motion->Perform(*Greeting, false, 1.f, 0.f, .30f);
        GreetingEnds = Now + Greeting->GetPlayLength() / Greeting->RateScale;
    }
    else if ((GreetingEnds > 0. && Now >= GreetingEnds) || !Motion->IsAnyMontagePlaying())
    {
        Motion->Perform(*Idle, false, 1.f, 0.f, .36f);
        GreetingEnds = 0.;
    }
    const double TargetYaw = bNear ? ToVisitor.Rotation().Yaw : RestYaw;
    const double Turn = FMath::FindDeltaAngleDegrees(GetActorRotation().Yaw, TargetYaw);
    if (FMath::Abs(Turn) > .2)
        SetActorRotation(FRotator(0., GetActorRotation().Yaw + FMath::Clamp(Turn, -55.*Dt, 55.*Dt), 0.));
    Motion->Attend(bNear ? FMath::Clamp(Turn, -42., 42.) : 0., 0., 0., Dt);
    bVisitorNearby = bNear;
}

bool ASailingCastaway::CanSpotWreck(const ASailingYachtPawn& Yacht) const
{
    if (!Wreck) return false;
    FVector Eye = Yacht.WorldFocus();
    if (!Yacht.Explorer().Away()) Eye.Z += 210.;
    const FVector Hull = Wreck->GetActorLocation();
    if (FVector::DistSquared(Eye, Hull) > FMath::Square(12000.) || Eye.Z < -30.) return false;
    FHitResult Hit;
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(SpotPirateWreck), true, &Yacht);
    // The rig is visible from the water even while its lower hull is behind the reef.
    return !GetWorld()->LineTraceSingleByChannel(Hit, Eye, Hull + FVector(0, 0, 1250.), ECC_Visibility, Query)
        || Hit.GetActor() == Wreck;
}
