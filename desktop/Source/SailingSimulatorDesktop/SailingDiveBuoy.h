#pragma once

#include "GameFramework/Actor.h"
#include "SailingDiveBuoy.generated.h"

class ASailingYachtPawn;
class UStaticMeshComponent;

UCLASS()
class ASailingDiveBuoy : public AActor
{
    GENERATED_BODY()
public:
    ASailingDiveBuoy();
    void Tick(float DeltaSeconds) override;
    const FBoxSphereBounds& MarkerBounds() const;
    FString SiteName;
private:
    UPROPERTY() TObjectPtr<UStaticMeshComponent> Float;
};
