#pragma once

#include "Components/ActorComponent.h"
#include "SailingCargo.h"
#include "SailingSeabed.generated.h"

class UStaticMesh;
class UMaterialInterface;
class UStaticMeshComponent;
class UInstancedStaticMeshComponent;

bool SailingCoastalGround(const AActor& Owner, FVector2D XY, FVector& Point, FVector& Normal,
                         double TraceTopCm = 420., FName* MeshName = nullptr);

namespace Sailing::Seabed
{
constexpr double TileCm = 16000.;
constexpr double TraceFloorCm = -5200.;
// Depth at which world_surfaces.seabed_sediment selects 100% sediment.
constexpr double FullSedimentZCm = -115.;
constexpr int32 Extent = 21;
constexpr int32 FindSlots = 2;

enum class EKind : uint8 { Shelf, Plain, Hollow, Trench, Cave, Count };
EKind Kind(FIntPoint Tile);
FTransform TilePose(FIntPoint Tile);
FIntPoint TileAt(FVector WorldPosition);
FName MeshName(EKind Kind);
bool IsTerrain(FName Name);
bool NaturalSurface(const FHitResult& Hit, FName& Name);
bool HabitatGround(const AActor& Owner, FVector2D XY, FVector& Point, FVector& Normal);
bool ClearSwimVolume(const AActor& Yacht, const UStaticMeshComponent& Body, FVector StrokeRoomCm);

struct FDeposit
{
    FVector2D Offset = FVector2D::ZeroVector;
    Cargo::EItem Item = Cargo::EItem::None;
};

FDeposit Deposit(FIntPoint Tile, EKind Kind, int32 Slot);
}

UCLASS()
class USailingSeabed : public UActorComponent
{
    GENERATED_BODY()

public:
    USailingSeabed();
    void Populate(bool bCoralPass);
    void Advance(FVector Eye);
    bool OverlapsReef(FVector FootCm, double RadiusCm) const;
    void EndPlay(const EEndPlayReason::Type Reason) override;

private:
    enum class EGrowth : uint8 { Fronds, Grass, Coral, Reef, Urchin, Count };
    struct FPatch
    {
        TArray<FTransform,TInlineAllocator<2>> Poses;
        TArray<EGrowth,TInlineAllocator<2>> Kinds;
        void Add(EGrowth Kind, const FTransform& Pose) { Kinds.Add(Kind); Poses.Add(Pose); }
    };
    FPatch Plant(FIntPoint Cell) const;
    UPROPERTY() TArray<TObjectPtr<UStaticMesh>> Models;
    UPROPERTY() TObjectPtr<UMaterialInterface> OffshoreSediment;
    UPROPERTY(Transient) TObjectPtr<AActor> Terrain;
    UPROPERTY() TObjectPtr<UStaticMesh> GrowthModels[5];
    UPROPERTY(Transient) TObjectPtr<UInstancedStaticMeshComponent> Growth[5];
    TMap<FIntPoint,FPatch> Patches;
    TOptional<FIntPoint> LastBlock;
    float LastGrowthScale=-1.f;
};
