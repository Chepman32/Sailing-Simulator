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
    BeginVoyage();
}

void USailingWallet::BeginVoyage()
{
    Funds={};
    for (int32 I=GearCount; I<SlotCount; ++I) Hold[I]={};
    int32 Starting=0;
    GConfig->GetInt(TEXT("Sailing.Testing"), TEXT("StartingCoins"), Starting, GGameIni);
    Funds.Coins = FMath::Max(0, Starting);
}
namespace
{
int64 AddTurnover(int64 Value,int64 Amount)
{
    return Value+FMath::Min(Amount,MAX_int64-Value);
}
}

int64 USailingWallet::Income() const
{
    int64 Sum=0;
    for (int32 I=0; I<int32(ESailingFlow::Assets); ++I) Sum=AddTurnover(Sum,Funds.Totals[I]);
    return Sum;
}

int64 USailingWallet::Expenses() const
{
    int64 Sum=0;
    for (int32 I=int32(ESailingFlow::Assets); I<int32(ESailingFlow::Count); ++I) Sum=AddTurnover(Sum,Funds.Totals[I]);
    return Sum;
}

bool USailingWallet::Spend(int32 Price,ESailingFlow Flow)
{
    if (Price<=0 || Funds.Coins<Price || Flow<ESailingFlow::Assets || Flow>=ESailingFlow::Count) return false;
    Funds.Coins-=Price;
    Funds.Totals[int32(Flow)]=AddTurnover(Total(Flow),Price);
    return true;
}
bool USailingWallet::Credit(int64 Amount,ESailingFlow Flow)
{
    if (Amount<=0 || Funds.Coins>MAX_int64-Amount || Flow>=ESailingFlow::Assets) return false;
    Funds.Coins+=Amount;
    Funds.Totals[int32(Flow)]=AddTurnover(Total(Flow),Amount);
    return true;
}

void USailingWallet::ReadSnapshot(TArray<int32>& Cargo) const
{
    Cargo.Reset(2*(SlotCount-GearCount));
    for (int32 I=GearCount; I<SlotCount; ++I) Cargo.Append({int32(Hold[I].Item),Hold[I].Count});
}

bool USailingWallet::ValidSnapshot(int64 Balance,TConstArrayView<int32> Cargo)
{
    if (Balance<0 || Cargo.Num()!=2*(SlotCount-GearCount)) return false;
    for (int32 I=0; I<Cargo.Num(); I+=2)
    {
        const int32 Count=Cargo[I+1], Item=Cargo[I];
        if (Count<0 || Count>StackLimit || (Count>0 && (Item<GearCount || Item>=int32(EItem::None)))) return false;
    }
    return true;
}

bool USailingWallet::RestoreSnapshot(int64 Balance,TConstArrayView<int32> Cargo)
{
    if (!ValidSnapshot(Balance,Cargo)) return false;
    for (int32 I=0; I<Cargo.Num(); I+=2)
        Hold[GearCount+I/2]=Cargo[I+1]>0 ? FStack{EItem(Cargo[I]),Cargo[I+1]} : FStack{};
    Funds.Coins=Balance;
    return true;
}

bool USailingWallet::RestoreSnapshot(const FSailingBalance& Before,TConstArrayView<int32> Cargo)
{
    if (!RestoreSnapshot(Before.Coins,Cargo)) return false;
    RestoreBalance(Before);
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
namespace
{
int32 CountForCraft(const FStack* Slots,EItem Item)
{
    int32 Count=0;
    for (int32 I=GearCount; I<SlotCount; ++I)
        if (Slots[I].Item==Item) Count+=Slots[I].Count;
    return Count;
}

void UseForCraft(FStack* Slots,EItem Item,int32 Need)
{
    for (int32 I=GearCount; I<SlotCount && Need>0; ++I)
    {
        auto& Slot=Slots[I];
        if (Slot.Item!=Item) continue;
        const int32 Used=FMath::Min(Need,Slot.Count);
        Need-=Used;
        Slot.Count-=Used;
        if (!Slot.Count) Slot={};
    }
}

// Resolve subrecipes in scratch slots; a subcomponent never needs a temporary inventory slot.
bool ReserveCraftPart(FStack* Slots,const FIngredient& Part,int32 Depth,TArray<FIngredient>* Missing)
{
    const int32 Have=CountForCraft(Slots,Part.Item);
    if (Have>=Part.Units)
    {
        UseForCraft(Slots,Part.Item,Part.Units);
        return true;
    }
    if (Part.Alternative!=EItem::None)
    {
        const int32 Alternative=CountForCraft(Slots,Part.Alternative);
        if (Alternative>=Part.AlternativeUnits)
        {
            UseForCraft(Slots,Part.Alternative,Part.AlternativeUnits);
            return true;
        }
        if (Missing) Missing->Add({Part.Item,Part.Units-Have,Part.Alternative,Part.AlternativeUnits-Alternative});
        return false;
    }
    UseForCraft(Slots,Part.Item,Have);
    const int32 Units=Part.Units-Have;
    if (const auto* Recipe=Depth<ItemCount ? RecipeFor(Part.Item) : nullptr)
    {
        bool bReady=true;
        for (int32 Unit=0; Unit<Units; ++Unit)
            for (const auto& Input : Recipe->Ingredients)
                if (Input.Item!=EItem::None && !ReserveCraftPart(Slots,Input,Depth+1,Missing)) bReady=false;
        return bReady;
    }
    if (Missing) Missing->Add({Part.Item,Units});
    return false;
}
}

ESailingCraftResult USailingWallet::PlanCraft(EItem Item,FStack* Planned,TArray<FIngredient>* Missing) const
{
    if (Missing) Missing->Reset();
    const auto* Recipe=RecipeFor(Item);
    if (!Recipe) return ESailingCraftResult::NotARecipe;
    for (int32 I=GearCount; I<SlotCount; ++I) Planned[I]=Hold[I];
    bool bReady=true;
    for (const auto& Input : Recipe->Ingredients)
        if (Input.Item!=EItem::None && !ReserveCraftPart(Planned,Input,0,Missing)) bReady=false;
    if (!bReady) return ESailingCraftResult::MissingMaterials;
    int32 Empty=INDEX_NONE, Target=INDEX_NONE;
    for (int32 I=GearCount; I<SlotCount; ++I)
    {
        if (Planned[I].Item==Item && Planned[I].Count<StackLimit) { Target=I; break; }
        if (Empty==INDEX_NONE && Planned[I].Count==0) Empty=I;
    }
    if (Target==INDEX_NONE) Target=Empty;
    if (Target==INDEX_NONE) return ESailingCraftResult::NoSpace;
    Planned[Target]={Item,Planned[Target].Count+1};
    return ESailingCraftResult::Crafted;
}

ESailingCraftResult USailingWallet::PreviewCraft(EItem Item,TArray<FIngredient>* Missing) const
{
    FStack Planned[SlotCount];
    return PlanCraft(Item,Planned,Missing);
}

ESailingCraftResult USailingWallet::Craft(EItem Item)
{
    FStack Planned[SlotCount];
    const auto Result=PlanCraft(Item,Planned,nullptr);
    if (Result==ESailingCraftResult::Crafted)
        for (int32 I=GearCount; I<SlotCount; ++I) Hold[I]=Planned[I];
    return Result;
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
    if (bRefill ? Balance() < RefillPrice : Stack.Item != EItem::FullFlask) return false;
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
    return Price > 0 && Balance() >= Price && RoomFor(Item) != INDEX_NONE;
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
    if (!Credit(Value,ESailingFlow::Sales)) return 0;
    Hold[I].Count -= Units;
    if (Hold[I].Count == 0) Hold[I] = {};
    return Value;
}
bool USailingWallet::CanTravel() const { return Balance() >= TravelFare || Find(EItem::Ticket) != INDEX_NONE; }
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
