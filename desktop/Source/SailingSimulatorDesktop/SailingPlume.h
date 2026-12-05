#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SailingPlume.generated.h"

class UMaterialInterface;
class UStaticMesh;
class UStaticMeshComponent;

UCLASS()
class USailingPlume final : public UActorComponent
{
    GENERATED_BODY()
public:
    USailingPlume();
    void Emit(FVector Origin,FVector Velocity,float RadiusCm,float Lifetime,float Density,FLinearColor Color);
    void Advance(float Dt);
private:
    struct FPuff
    {
        FVector Origin, Velocity;
        float Radius, Lifetime, Density, Age, Seed;
    };
    UPROPERTY() TObjectPtr<UMaterialInterface> Material;
    UPROPERTY() TObjectPtr<UStaticMesh> Sphere;
    UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Meshes;
    TArray<FPuff> Puffs;
    FRandomStream Random{42959};
};
