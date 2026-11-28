#pragma once

#include "CoreMinimal.h"

namespace Sailing::Cargo
{
enum class EItem : uint8
{
    Tank, Torch, RedFlare, GreenFlare, ShoreCrab, SeabedCrab,
    Driftwood, Fibre, Sailcloth, Salt, Kelp, Resin, Cork, Wire, EmptyFlask, SeaGlass, Nacre, Token, Pearl,
    Line, Float, Ration, FullFlask, Pendant, Buoy, Ticket, None
};
enum class ERarity : uint8 { Common, Uncommon, Rare, VeryRare };
enum class ESource : uint8 { Gear, StrandCatch, BottomCatch, Beach, Reef, Deep, Made, Port };
constexpr int32 Columns = 10, SlotCount = Columns * Columns, StackLimit = 100;
constexpr int32 GearCount = int32(EItem::ShoreCrab), ItemCount = int32(EItem::None);
constexpr int32 TravelFare = 100, RefillPrice = 70;
constexpr float FlaskAir = .35f, RationSeconds = 60.f, SwimBonus = .25f;
struct FItem
{
    const TCHAR* Name;
    const TCHAR* Use;
    ERarity Rarity;
    ESource Source;
    int32 Buy, Sell;
};
struct FStack
{
    EItem Item = EItem::None;
    int32 Count = 0;
};
struct FIngredient
{
    EItem Item = EItem::None;
    int32 Units = 1;
    EItem Alternative = EItem::None;
    int32 AlternativeUnits = 1;
};
struct FRecipe
{
    EItem Output;
    FIngredient Ingredients[3];
};
const FRecipe* RecipeFor(EItem Item);
const FItem& Get(EItem Item);
const TCHAR* RarityName(ERarity Rarity);
const TCHAR* SourceName(ESource Source);
EItem RollFind(ESource Habitat, FRandomStream& Random);
bool AtQuay(FVector PositionCm);
inline bool IsGear(EItem Item) { return int32(Item) < GearCount; }
inline bool IsCrab(EItem Item) { return Item == EItem::ShoreCrab || Item == EItem::SeabedCrab; }
}
