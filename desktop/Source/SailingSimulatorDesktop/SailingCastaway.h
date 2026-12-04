#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SailingCastaway.generated.h"

class AStaticMeshActor;
class ASailingYachtPawn;
class UAnimSequence;
class USkeletalMeshComponent;

UCLASS()
class ASailingCastaway final : public AActor
{
    GENERATED_BODY()

public:
    ASailingCastaway();
    void BeginPlay() override;
    void Tick(float Dt) override;
    bool CanSpotWreck(const ASailingYachtPawn& Yacht) const;

    UPROPERTY(EditInstanceOnly) TObjectPtr<AStaticMeshActor> Wreck;
    UPROPERTY(VisibleAnywhere) TObjectPtr<USkeletalMeshComponent> Figure;
    UPROPERTY(EditInstanceOnly) TObjectPtr<UAnimSequence> Idle;
    UPROPERTY(EditInstanceOnly) TObjectPtr<UAnimSequence> Greeting;

private:
    bool bVisitorNearby = false;
    double RestYaw = 0.;
    double GreetingEnds = 0.;
};
