#pragma once

#include "Components/ActorComponent.h"
#include "SailingCargo.h"
#include "SailingSeabed.generated.h"

class UStaticMesh;

namespace Sailing::Seabed
{
constexpr double TileCm = 16000.;
constexpr double TraceFloorCm = -5200.;
constexpr int32 Extent = 21;
constexpr int32 FindSlots = 2;

enum class EKind : uint8 { Shelf, Plain, Hollow, Trench, Cave, Count };
EKind Kind(FIntPoint Tile);
FTransform TilePose(FIntPoint Tile);
FIntPoint TileAt(FVector WorldPosition);
FName MeshName(EKind Kind);
bool IsTerrain(FName Name);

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
    void Populate();
    void EndPlay(const EEndPlayReason::Type Reason) override;

private:
    UPROPERTY() TArray<TObjectPtr<UStaticMesh>> Models;
    UPROPERTY(Transient) TObjectPtr<AActor> Terrain;
};
