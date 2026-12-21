#pragma once

#include "Components/ActorComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "SailingGroundCover.generated.h"

namespace Sailing { class FShoreMap; }

// Near-field detail, shared by the scanned islands and procedural cays.
// Only the weather actor advances the patch window, using the actual camera.
UCLASS()
class USailingGroundCover : public UActorComponent
{
    GENERATED_BODY()

public:
    USailingGroundCover();
    void Advance(FVector EyeCm, int32 Quality, bool bTarget60);

private:
    enum ELayer { Grass, Fern, Broadleaf, Pebble, Branch, LayerCount };
    struct FPatch { TArray<FPrimitiveInstanceId> Ids[LayerCount]; };
    UPROPERTY() TObjectPtr<UStaticMesh> Models[5];
    UPROPERTY() TObjectPtr<UMaterialInterface> FloorFinish;
    UPROPERTY() TObjectPtr<UMaterialInterface> PalmFinish;
    double NextSurfaceRequest = 0.;
    UPROPERTY(Transient) TObjectPtr<UInstancedStaticMeshComponent> Layers[5];
    TMap<FIntPoint,FPatch> Patches;
    TArray<FIntPoint> Pending;
    TOptional<FIntPoint> Centre;
    int32 Profile = 0;
    void Configure(int32 NewProfile);
    void Plant(FIntPoint Cell, const Sailing::FShoreMap& Coast);
};
