#pragma once

#include "CoreMinimal.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "SailingTreeCollision.generated.h"

// Query-only wood, independent of the visual LOD and its leaf cards.
UCLASS(Transient)
class USailingTreeCollision final : public UInstancedStaticMeshComponent
{
    GENERATED_BODY()
public:
    void BuildWood(FName Mesh);
    virtual UBodySetup* GetBodySetup() override { return Wood.Get(); }
private:
    UPROPERTY(Transient)
    TObjectPtr<UBodySetup> Wood;
};
