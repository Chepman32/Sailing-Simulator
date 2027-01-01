#pragma once

#include "SailingCargo.h"

class ASailingYachtPawn;

namespace Sailing
{
struct FOrderTarget
{
    FVector PositionCm;
    bool bShop = false;
    bool bArea = false;
};

// Query on request or a slow chart refresh. No spawning or inventory changes.
TOptional<FOrderTarget> OrderTarget(const ASailingYachtPawn& Yacht, Cargo::EItem Item);
}
