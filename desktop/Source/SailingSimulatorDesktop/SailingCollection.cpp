#include "SailingCollection.h"

namespace Sailing::Collection
{
namespace
{
using enum Cargo::EItem;
using enum EHabitat;
// Inventory enum values, not row order, are the durable identities.
constexpr FEntry Entries[]={
    {ShoreCrab,Coast,100}, {Driftwood,Coast,120}, {Fibre,Coast,120}, {Sailcloth,Coast,140},
    {Salt,Coast,140}, {Resin,Coast,190}, {Cork,Coast,190}, {SeaGlass,Coast,280},
    {SeabedCrab,Reef,180}, {Kelp,Reef,220}, {Wire,Reef,240}, {EmptyFlask,Reef,310}, {Nacre,Reef,420},
    {Token,Deep,850}, {Pendant,Deep,900}, {Pearl,Deep,1200}
};
constexpr FSet Milestones[]={
    {TEXT("Coast"),4,2200,TEXT("Try the sand above the surf on either side of Skipper Cay pier.")},
    {TEXT("Reef"),3,2500,TEXT("Look along the shallow seabed off the pier or around the western headland.")},
    {TEXT("Deep sea"),2,3900,TEXT("Look for pockets in cave floors and ledges in deep trenches.")}
};
static_assert(Cargo::ItemCount<31);
const FEntry* Entry(Cargo::EItem Item)
{
    for (const auto& E : Entries) if (E.Item==Item) return &E;
    return nullptr;
}
uint32 Bit(Cargo::EItem Item) { return 1u<<uint32(Item); }
}
TConstArrayView<FEntry> Catalog() { return Entries; }
TConstArrayView<FSet> Sets() { return Milestones; }
uint32 ItemBit(Cargo::EItem Item) { return Entry(Item) ? Bit(Item) : 0; }
uint32 AllowedMask()
{
    uint32 Mask=0;
    for (const auto& E : Entries) Mask|=Bit(E.Item);
    return Mask;
}
int32 Count(uint32 Mask,EHabitat Habitat)
{
    int32 Result=0;
    for (const auto& E : Entries) if (E.Habitat==Habitat && (Mask&Bit(E.Item))) ++Result;
    return Result;
}
int32 SurveyPairs(uint32 Journal)
{
    const int32 Underwater=Count(Journal,EHabitat::Reef)+Count(Journal,EHabitat::Deep);
    return FMath::Min(Count(Journal,EHabitat::Coast),Underwater);
}
bool IsArtifact(Cargo::EItem Item)
{
    const auto* E=Entry(Item);
    return E && E->Habitat==EHabitat::Deep;
}
int32 Discover(Cargo::EItem Item,uint32& Mask)
{
    const auto* E=Entry(Item);
    if (!E || (Mask&Bit(Item))) return 0;
    Mask|=Bit(Item);
    const auto& Set=Milestones[int32(E->Habitat)];
    return E->FirstCredit+(Count(Mask,E->Habitat)==Set.Target ? Set.Credit : 0);
}
}
