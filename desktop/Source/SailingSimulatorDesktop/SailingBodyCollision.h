#pragma once

#include "Components/PrimitiveComponent.h"

namespace Sailing
{
// The explorer is a camera on the yacht, so it sweeps Pawn explicitly. These
// shapes need neither rigid-body simulation nor visibility/interaction hits.
inline void SetExplorerObstacle(UPrimitiveComponent& Body, bool bActive = true)
{
    Body.SetCollisionResponseToAllChannels(ECR_Ignore);
    Body.SetCollisionResponseToChannel(ECC_Pawn,ECR_Block);
    Body.SetGenerateOverlapEvents(false);
    Body.SetCanEverAffectNavigation(false);
    Body.SetCollisionEnabled(bActive ? ECollisionEnabled::QueryOnly : ECollisionEnabled::NoCollision);
}
}
