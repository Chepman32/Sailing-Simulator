#include "SailingWallet.h"
#include "Misc/ConfigCacheIni.h"

using namespace Sailing::Cargo;
USailingWallet::USailingWallet()
{
    for (int32 I = 0; I < GearCount; ++I) Hold[I] = {EItem(I), 1};
}
void USailingWallet::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    int32 Starting=0;
    GConfig->GetInt(TEXT("Sailing.Testing"), TEXT("StartingCoins"), Starting, GGameIni);
    Coins = FMath::Max(0, Starting);
}
bool USailingWallet::Spend(int32 Price)
{
    if (Price <= 0 || Coins < Price) return false;
    Coins -= Price;
    return true;
}
bool USailingWallet::Credit(int64 Amount)
{
    if (Amount<=0 || Coins>MAX_int64-Amount) return false;
    Coins+=Amount;
    return true;
}

void USailingWallet::ReadSnapshot(TArray<int32>& Cargo) const
{
    Cargo.Reset(2*(SlotCount-GearCount));
    for (int32 I=GearCount; I<SlotCount; ++I) Cargo.Append({int32(Hold[I].Item),Hold[I].Count});
}

bool USailingWallet::RestoreSnapshot(int64 Balance,TConstArrayView<int32> Cargo)
{
    if (Balance<0 || Cargo.Num()!=2*(SlotCount-GearCount)) return false;
    for (int32 I=0; I<Cargo.Num(); I+=2)
    {
        const int32 Count=Cargo[I+1], Item=Cargo[I];
        if (Count<0 || Count>StackLimit || (Count>0 && (Item<GearCount || Item>=int32(EItem::None)))) return false;
    }
    for (int32 I=0; I<Cargo.Num(); I+=2)
        Hold[GearCount+I/2]=Cargo[I+1]>0 ? FStack{EItem(Cargo[I]),Cargo[I+1]} : FStack{};
    Coins=Balance;
    return true;
}
int32 USailingWallet::Occupied() const
{
    int32 Total = 0;
    for (const FStack& Stack : Hold) Total += Stack.Count > 0;
    return Total;
}
int32 USailingWallet::Find(EItem Item) const
{
    for (int32 I = 0; I < SlotCount; ++I)
        if (Hold[I].Item == Item && Hold[I].Count) return I;
    return INDEX_NONE;
}
int32 USailingWallet::RoomFor(EItem Item) const
{
    if (Item >= EItem::None || IsGear(Item)) return INDEX_NONE;
    int32 Empty = INDEX_NONE;
    for (int32 I = GearCount; I < SlotCount; ++I)
    {
        if (Hold[I].Item == Item && Hold[I].Count < StackLimit) return I;
        if (Hold[I].Count == 0 && Empty == INDEX_NONE) Empty = I;
    }
    return Empty;
}
bool USailingWallet::Add(EItem Item)
{
    const int32 I = RoomFor(Item);
    if (I == INDEX_NONE) return false;
    Hold[I] = {Item, Hold[I].Count + 1};
    return true;
}
bool USailingWallet::Take(int32 I)
{
    if (I < GearCount || I >= SlotCount || Hold[I].Count <= 0) return false;
    if (--Hold[I].Count == 0) Hold[I] = {};
    return true;
}
bool USailingWallet::CanSwapCylinder(int32 I) const
{
    if (I < GearCount || I >= SlotCount) return false;
    const FStack& Stack = Hold[I];
    const bool bRefill = Stack.Item == EItem::EmptyFlask;
    if (bRefill ? Coins < RefillPrice : Stack.Item != EItem::FullFlask) return false;
    return Stack.Count == 1 || RoomFor(bRefill ? EItem::FullFlask : EItem::EmptyFlask) != INDEX_NONE;
}
bool USailingWallet::SwapCylinder(int32 I)
{
    if (!CanSwapCylinder(I)) return false;
    const bool bRefill = Hold[I].Item == EItem::EmptyFlask;
    Take(I);
    Add(bRefill ? EItem::FullFlask : EItem::EmptyFlask);
    if (bRefill) Spend(RefillPrice);
    return true;
}
bool USailingWallet::CanBuy(EItem Item) const
{
    if (Item >= EItem::None) return false;
    const int32 Price = Get(Item).Buy;
    return Price > 0 && Coins >= Price && RoomFor(Item) != INDEX_NONE;
}
bool USailingWallet::Buy(EItem Item)
{
    if (!CanBuy(Item)) return false;
    Add(Item);
    return Spend(Get(Item).Buy);
}
int32 USailingWallet::Sell(int32 I, bool bWholeStack)
{
    if (I < GearCount || I >= SlotCount || Hold[I].Count == 0) return 0;
    const int32 Units = bWholeStack ? Hold[I].Count : 1;
    const int32 Value = Units * Get(Hold[I].Item).Sell;
    if (!Credit(Value)) return 0;
    Hold[I].Count -= Units;
    if (Hold[I].Count == 0) Hold[I] = {};
    return Value;
}
bool USailingWallet::CanTravel() const { return Coins >= TravelFare || Find(EItem::Ticket) != INDEX_NONE; }
void USailingWallet::PayFare()
{
    const int32 Ticket = Find(EItem::Ticket);
    if (Ticket != INDEX_NONE) Take(Ticket);
    else Spend(TravelFare);
}
int32 USailingWallet::CrabSaleValue() const
{
    int32 Value = 0;
    for (const auto& Stack : Hold) if (IsCrab(Stack.Item)) Value += Stack.Count * Get(Stack.Item).Sell;
    return Value;
}
int32 USailingWallet::SellCrabs()
{
    int32 Value = 0;
    for (int32 I = GearCount; I < SlotCount; ++I) if (IsCrab(Hold[I].Item)) Value += Sell(I, true);
    return Value;
}
