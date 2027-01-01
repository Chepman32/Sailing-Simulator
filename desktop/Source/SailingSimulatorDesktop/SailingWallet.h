#pragma once

#include "Subsystems/GameInstanceSubsystem.h"
#include "SailingCargo.h"
#include "SailingCrabs.h"
#include "SailingWallet.generated.h"

enum class ESailingCraftResult : uint8 { Crafted, MissingMaterials, NoSpace, NotARecipe };

// Per-session turnover excludes starting funds and loading an existing save.
enum class ESailingFlow : uint8 { Finds, Orders, Sales, Port, Passive, Assets, Business, Supplies, Count };

struct FSailingBalance
{
    int64 Coins=0;
    int64 Totals[int32(ESailingFlow::Count)]{};
};

UCLASS()
class USailingWallet : public UGameInstanceSubsystem
{
    GENERATED_BODY()
public:
    using EItem = Sailing::Cargo::EItem;
    using FStack = Sailing::Cargo::FStack;
    USailingWallet();
    void Initialize(FSubsystemCollectionBase& Collection) override;
    void BeginVoyage();
    static bool ValidSnapshot(int64 Balance,TConstArrayView<int32> Cargo);
    int64 Balance() const { return Funds.Coins; }
    int64 Total(ESailingFlow Flow) const { return Funds.Totals[int32(Flow)]; }
    int64 Income() const;
    int64 Expenses() const;
    bool Spend(int32 Price, ESailingFlow Flow=ESailingFlow::Supplies);
    bool Credit(int64 Amount, ESailingFlow Flow=ESailingFlow::Port);
    FSailingBalance Checkpoint() const { return Funds; }
    void RestoreBalance(const FSailingBalance& Before) { Funds=Before; }
    bool RestoreSnapshot(const FSailingBalance& Before, TConstArrayView<int32> Cargo);
    void ReadSnapshot(TArray<int32>& Cargo) const;
    bool RestoreSnapshot(int64 Balance, TConstArrayView<int32> Cargo);
    const FStack& Slot(int32 Index) const { check(Index >= 0 && Index < Sailing::Cargo::SlotCount); return Hold[Index]; }
    int32 Occupied() const;
    int32 Find(EItem Item) const;
    int32 RoomFor(EItem Item) const;
    bool Add(EItem Item);
    ESailingCraftResult PreviewCraft(EItem Item,TArray<Sailing::Cargo::FIngredient>* Missing=nullptr) const;
    ESailingCraftResult Craft(EItem Item);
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
    ESailingCraftResult PlanCraft(EItem Item,FStack* Planned,TArray<Sailing::Cargo::FIngredient>* Missing) const;
    FSailingBalance Funds;
    FStack Hold[Sailing::Cargo::SlotCount];
};
