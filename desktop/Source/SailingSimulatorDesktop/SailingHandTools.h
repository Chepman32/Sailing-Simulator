#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SailingSand.h"
#include "SailingHandTools.generated.h"

class UMaterialInterface;
class UProceduralMeshComponent;
struct FMinimalViewInfo;
enum class ESailingTool : uint8 { None, Binoculars, Flare, Shovel };

// View-only objects. Placement and ballistic queries use centimetres before
// the renderer's first-person depth compression.
UCLASS()
class USailingHandTools : public UActorComponent
{
    GENERATED_BODY()
public:
    USailingHandTools();
    void Pose(FMinimalViewInfo& View, ESailingTool Tool, float Lift, float Stroke,
              const Sailing::Sand::FStroke& Scoop = {},float ShovelDraw=1.f);
    static FTransform SpadePose(double T,const Sailing::Sand::FStroke& Scoop);
    static constexpr float ToolFOV = 83.f;
    static FTransform Muzzle(const FVector& Eye, const FRotator& View);

private:
    void BeginPlay() override;
    UProceduralMeshComponent* Build(ESailingTool Tool, int32 Side);
    void PoseLoad(double T,const Sailing::Sand::FStroke& Scoop);
    TArray<FVector> LoadVertices,LoadNormals;

    UPROPERTY() TArray<TObjectPtr<UMaterialInterface>> Finishes;
    UPROPERTY(Transient) TObjectPtr<UProceduralMeshComponent> LeftBarrel;
    UPROPERTY(Transient) TObjectPtr<UProceduralMeshComponent> RightBarrel;
    UPROPERTY(Transient) TObjectPtr<UProceduralMeshComponent> Launcher;
    UPROPERTY(Transient) TObjectPtr<UProceduralMeshComponent> Spade;
};
