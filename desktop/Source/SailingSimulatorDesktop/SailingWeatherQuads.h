#pragma once

#include "CoreMinimal.h"
#include "Components/MeshComponent.h"
#include "SailingWeatherQuads.generated.h"

struct FSailingQuadFrame;

// Camera-facing spray and aerosol particles have no collision, shadow or
// ray-tracing representation. Their topology and atlas corners never change.
UCLASS()
class USailingWeatherQuads final : public UMeshComponent
{
    GENERATED_BODY()
public:
    USailingWeatherQuads();
    void Initialize(int32 ParticleCount, int32 SheetCount = 0);
    void Submit(TConstArrayView<FVector> Points, TConstArrayView<FLinearColor> Colors);
    int32 GetNumMaterials() const override { return 1; }
    FPrimitiveSceneProxy* CreateSceneProxy() override;
    FBoxSphereBounds CalcBounds(const FTransform& Transform) const override;
    void SendRenderDynamicData_Concurrent() override;

private:
    int32 SheetStart = 0;
    int32 VertexCount = 0;
    FBoxSphereBounds LocalBounds{ForceInit};
    TArray<TSharedPtr<FSailingQuadFrame>> Pool;
    TSharedPtr<FSailingQuadFrame> Current;
};
