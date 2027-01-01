#pragma once

#include "Components/ActorComponent.h"
#include "InstanceDataTypes.h"
#include "SailingPickup.h"
#include "SailingCrabs.generated.h"

class ASailingYachtPawn;
class UInstancedStaticMeshComponent;

enum class ESailingCrab : uint8 { Shore, Seabed };

UCLASS()
class USailingCrabs : public UActorComponent
{
    GENERATED_BODY()
public:
    USailingCrabs();
    void Populate();
    void Advance(const ASailingYachtPawn& Yacht, float Dt);
    bool Nearest(bool Underwater, FVector From, FVector& Found) const;
    TOptional<FVector> OrderCrab(FVector From, FVector Beach) const;
    Sailing::FPickupTarget Target(const Sailing::FPickupAim& Aim, ESailingCrab& Kind) const;
    bool Collect(int32 Index);
private:
    static constexpr int32 Side=19;
    struct FCrab
    {
        FIntPoint Cell{MAX_int32,MAX_int32};
        FVector Home=FVector::ZeroVector, Position=FVector::ZeroVector, Normal=FVector::UpVector;
        float Heading=0, Course=0, Width=0, Speed=0, Phase=0, Decision=0, Gait=0;
        float StrideSpeed=0, Effort=0, Blocked=0;
        int32 Species=INDEX_NONE;
        bool bMoving=false, bVisible=false, bAnimated=false;
    };
    void Place(FCrab& Crab,FIntPoint Cell);
    void Scuttle(FCrab& Crab, FVector Eye, float Step);
    UPROPERTY() TObjectPtr<UStaticMesh> Models[2];
    UPROPERTY(Transient) TObjectPtr<class USailingSeabed> HabitatBed;
    UPROPERTY(Transient) TObjectPtr<UInstancedStaticMeshComponent> Meshes[2];
    FPrimitiveInstanceId InstanceIds[2][Side*Side];
    FCrab Animals[Side*Side];
    TSet<FIntPoint> CollectedCells;
    float Elapsed=0;
};
