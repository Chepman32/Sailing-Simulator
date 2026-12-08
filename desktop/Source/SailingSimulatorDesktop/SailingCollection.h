#pragma once

#include "SailingCargo.h"

namespace Sailing::Collection
{
enum class EHabitat : uint8 { Coast, Reef, Deep };
struct FEntry { Cargo::EItem Item; EHabitat Habitat; int32 FirstCredit; };
struct FSet { const TCHAR* Name; int32 Target; int32 Credit; const TCHAR* Hint; };

TConstArrayView<FEntry> Catalog();
TConstArrayView<FSet> Sets();
uint32 ItemBit(Cargo::EItem Item);
uint32 AllowedMask();
int32 Count(uint32 Mask, EHabitat Habitat);
constexpr int32 SurveyPairCredit=900;
int32 SurveyPairs(uint32 Journal);
bool IsArtifact(Cargo::EItem Item);
int32 Discover(Cargo::EItem Item, uint32& Mask);
}
