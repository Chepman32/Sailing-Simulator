#pragma once

#include "Components/ActorComponent.h"
#include "SailingCargo.h"
#include "SailingPickup.h"
#include "SailingSeabed.h"
#include "SailingFinds.generated.h"

class ASailingYachtPawn;
class UStaticMesh;
class UStaticMeshComponent;
class USailingWallet;

bool SailingCoastalGround(const AActor& Owner, FVector2D XY, FVector& Point, FVector& Normal,
                         double TraceTopCm = 420., FName* MeshName = nullptr);
bool SailingCaveFloor(const AActor& Owner, FVector2D XY, FVector& Point, FVector& Normal);

UCLASS()
class USailingFinds : public UActorComponent
{
    GENERATED_BODY()
public:
    USailingFinds();
    void Update(const ASailingYachtPawn& Yacht);
    Sailing::FPickupTarget Target(const Sailing::FPickupAim& Aim, bool bShore) const;
    const UStaticMesh* ModelFor(Sailing::Cargo::EItem Item) const;
    Sailing::Cargo::EItem ItemAt(int32 Index) const { return Sites[Index].Item; }
    bool Collect(int32 Index, USailingWallet& Wallet);
private:
    static constexpr int32 Side = 9;
    static constexpr int32 DepositSide = 3;
    static constexpr int32 PatchCount = Side * Side;
    static constexpr int32 SiteCount = PatchCount + DepositSide * DepositSide * Sailing::Seabed::FindSlots;
    struct FSite
    {
        FIntVector Key{MAX_int32, MAX_int32, 0};
        Sailing::Cargo::EItem Item = Sailing::Cargo::EItem::None;
        bool bShore = false;
    };
    UPROPERTY() TArray<TObjectPtr<UStaticMesh>> Models;
    UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> Props;
    FSite Sites[SiteCount];
    TSet<FIntVector> Taken;
    TOptional<FIntPoint> LastCell, LastTile;
    void Place(int32 Index, FIntPoint Cell);
    void PlaceDeposit(int32 Index, FIntPoint Tile, int32 Slot);
    void Show(int32 Index, Sailing::Cargo::EItem Item, FVector Ground, FVector Normal, float Yaw);
};
