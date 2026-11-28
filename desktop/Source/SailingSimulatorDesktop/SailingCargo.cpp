#include "SailingCargo.h"

namespace Sailing::Cargo
{
namespace
{
using enum ERarity;
using enum ESource;
constexpr FItem Items[] = {
    {TEXT("Air tank"), TEXT("Refills when you reach the surface."), Common, Gear, 0, 0},
    {TEXT("Dive torch"), TEXT("Lights the reef and seabed."), Common, Gear, 0, 0},
    {TEXT("Red flare"), TEXT("Red parachute signal for distress."), Common, Gear, 0, 0},
    {TEXT("Green flare"), TEXT("Green signal to mark your position."), Common, Gear, 0, 0},
    {TEXT("Shore crab"), TEXT("Two shore crabs replace one seabed crab in a ration."), Common, StrandCatch, 0, 10},
    {TEXT("Seabed crab"), TEXT("One seabed crab makes a ration with salt and kelp."), Common, BottomCatch, 0, 30},
    {TEXT("Driftwood"), TEXT("The wooden core of a cork float."), Common, Beach, 40, 10},
    {TEXT("Coconut fibre"), TEXT("Two fibres make one braided line."), Common, Beach, 40, 10},
    {TEXT("Sailcloth scrap"), TEXT("Makes the flag on a marker buoy."), Common, Beach, 70, 20},
    {TEXT("Sea salt"), TEXT("Preserves the crab in a dive ration."), Common, Beach, 50, 20},
    {TEXT("Kelp"), TEXT("The edible wrapping for a crab ration."), Common, Reef, 50, 20},
    {TEXT("Tree resin"), TEXT("Binds cork to a float's wooden core."), Uncommon, Beach, 80, 30},
    {TEXT("Cork piece"), TEXT("Gives a cork float its buoyancy."), Uncommon, Beach, 70, 20},
    {TEXT("Copper wire"), TEXT("Salvaged rigging wire for a pendant setting."), Uncommon, Reef, 100, 40},
    {TEXT("Empty reserve cylinder"), TEXT("Refill at the harbour compressor and reuse on your next dive."), Uncommon, Reef, 160, 60},
    {TEXT("Sea glass"), TEXT("A coloured insert for a shell pendant."), Uncommon, Beach, 90, 30},
    {TEXT("Mother-of-pearl"), TEXT("The shell inlay in a pendant."), Uncommon, Reef, 140, 50},
    {TEXT("Silver trade token"), TEXT("An old harbour token. Sell it to a collector."), Rare, Deep, 0, 240},
    {TEXT("Black pearl"), TEXT("A deep-water jewel for sale to a collector."), VeryRare, Deep, 0, 550},
    {TEXT("Braided line"), TEXT("Anchors a marker buoy at a dive site."), Common, Made, 90, 30},
    {TEXT("Cork float"), TEXT("The buoyant core of a marker buoy."), Uncommon, Made, 210, 80},
    {TEXT("Crab ration"), TEXT("Swim 25% faster for 60 seconds in the water."), Common, Made, 180, 80},
    {TEXT("Full reserve cylinder"), TEXT("Adds 35% of a full tank underwater. The empty cylinder stays with you."), Uncommon, Port, 260, 100},
    {TEXT("Shell pendant"), TEXT("Sell the finished jewellery. Lost pendants also lie on the deep seabed."), Rare, Made, 0, 160},
    {TEXT("Marker buoy"), TEXT("Mark a dive site on the chart, then recover the buoy there."), Uncommon, Made, 400, 180},
    {TEXT("Passage ticket"), TEXT("Pays for one fast-travel crossing on arrival."), Common, Port, 90, 30},
};
static_assert(UE_ARRAY_COUNT(Items) == ItemCount);
int32 Weight(const FItem& Item, ESource Habitat)
{
    if (Item.Source != Habitat && !(Habitat == Deep && Item.Source == Reef)) return 0;
    constexpr int32 Weights[] = {24, 8, 3, 1};
    return Weights[int32(Item.Rarity)];
}
}
const FRecipe* RecipeFor(EItem Item)
{
    static constexpr FRecipe Recipes[] = {
        {EItem::Line, {{EItem::Fibre, 2}}},
        {EItem::Float, {{EItem::Driftwood}, {EItem::Cork}, {EItem::Resin}}},
        {EItem::Ration, {{EItem::ShoreCrab, 2, EItem::SeabedCrab, 1}, {EItem::Salt}, {EItem::Kelp}}},
        {EItem::Pendant, {{EItem::SeaGlass}, {EItem::Nacre}, {EItem::Wire}}},
        {EItem::Buoy, {{EItem::Float}, {EItem::Line}, {EItem::Sailcloth}}},
    };
    for (const auto& Recipe : Recipes) if (Recipe.Output == Item) return &Recipe;
    return nullptr;
}
const FItem& Get(EItem Item) { check(Item < EItem::None); return Items[int32(Item)]; }
const TCHAR* RarityName(ERarity Value)
{
    constexpr const TCHAR* Names[] = {TEXT("Common"), TEXT("Uncommon"), TEXT("Rare"), TEXT("Very rare")};
    return Names[int32(Value)];
}
const TCHAR* SourceName(ESource Value)
{
    constexpr const TCHAR* Names[] = {TEXT("Equipment"), TEXT("Shore catch"), TEXT("Seabed catch"), TEXT("Beach"),
        TEXT("Reef and seabed"), TEXT("Seabed from 12 m"), TEXT("Workshop"), TEXT("Harbour")};
    return Names[int32(Value)];
}
EItem RollFind(ESource Habitat, FRandomStream& Random)
{
    if (Habitat != Beach && Habitat != Reef && Habitat != Deep) return EItem::None;
    int32 Total = 0;
    for (const auto& Item : Items) Total += Weight(Item, Habitat);
    int32 Roll = Random.RandRange(0, Total - 1);
    for (int32 I = 0; I < ItemCount; ++I)
    {
        Roll -= Weight(Items[I], Habitat);
        if (Roll < 0)
        {
            // A lost pendant shares the deep salvage tier with old trade tokens.
            if (EItem(I) == EItem::Token && Random.RandRange(0, 2) == 0) return EItem::Pendant;
            return EItem(I);
        }
    }
    return EItem::None;
}
bool AtQuay(FVector PositionCm)
{
    // Coral Pass quay (create_coral_pass.py), including boats alongside its west face.
    return FBox2D({42900., -22300.}, {49100., -8800.}).IsInside(FVector2D(PositionCm)) &&
        PositionCm.Z >= -150. && PositionCm.Z < 1800.;
}
}
