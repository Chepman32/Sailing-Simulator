#pragma once

#include "Components/ActorComponent.h"
#include "SailingCargo.h"
#include "SailingFinds.generated.h"

class ASailingYachtPawn;
class UBillboardComponent;
class USailingWallet;

bool SailingCoastalGround(const AActor& Owner, FVector2D XY, FVector& Point, FVector& Normal);

UCLASS()
class USailingFinds : public UActorComponent
{
    GENERATED_BODY()
public:
    USailingFinds();
    void Update(const ASailingYachtPawn& Yacht);
    int32 WithinReach(FVector From, bool bShore) const;
    Sailing::Cargo::EItem ItemAt(int32 Index) const { return Sites[Index].Item; }
    bool Collect(int32 Index, USailingWallet& Wallet);
private:
    static constexpr int32 Side = 3;
    struct FSite
    {
        FIntPoint Cell{MAX_int32, MAX_int32};
        FVector Position = FVector::ZeroVector;
        Sailing::Cargo::EItem Item = Sailing::Cargo::EItem::None;
        bool bShore = false;
    };
    UPROPERTY() TObjectPtr<UTexture2D> Atlas;
    UPROPERTY(Transient) TArray<TObjectPtr<UBillboardComponent>> Sprites;
    FSite Sites[Side * Side];
    TSet<FIntPoint> Taken;
    TOptional<FIntPoint> LastCell;
    void Place(int32 Index, FIntPoint Cell);
};
