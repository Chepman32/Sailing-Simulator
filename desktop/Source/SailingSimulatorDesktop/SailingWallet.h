#pragma once

#include "Subsystems/GameInstanceSubsystem.h"
#include "SailingCargo.h"
#include "SailingCrabs.h"
#include "SailingWallet.generated.h"

UCLASS()
class USailingWallet : public UGameInstanceSubsystem
{
    GENERATED_BODY()
public:
    using EItem = Sailing::Cargo::EItem;
    using FStack = Sailing::Cargo::FStack;
    USailingWallet();
    void Initialize(FSubsystemCollectionBase& Collection) override;
    int32 Balance() const { return Coins; }
    bool Spend(int32 Price);
    const FStack& Slot(int32 Index) const { check(Index >= 0 && Index < Sailing::Cargo::SlotCount); return Hold[Index]; }
    int32 Occupied() const;
    int32 Find(EItem Item) const;
    int32 RoomFor(EItem Item) const;
    bool Add(EItem Item);
    bool Take(int32 Slot);
    bool CanSwapCylinder(int32 Slot) const;
    bool SwapCylinder(int32 Slot);
    bool CanBuy(EItem Item) const;
    bool Buy(EItem Item);
    int32 Sell(int32 Slot, bool bWholeStack);
    bool CanTravel() const;
    void PayFare();
    static EItem CrabItem(ESailingCrab Kind) { return Kind == ESailingCrab::Shore ? EItem::ShoreCrab : EItem::SeabedCrab; }
    static int32 CrabPrice(ESailingCrab Kind) { return Sailing::Cargo::Get(CrabItem(Kind)).Sell; }
    bool AddCrab(ESailingCrab Kind) { return Add(CrabItem(Kind)); }
    int32 CrabSaleValue() const;
    int32 SellCrabs();
private:
    int32 Coins = 0;
    FStack Hold[Sailing::Cargo::SlotCount];
};
