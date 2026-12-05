#pragma once

#include "Components/PrimitiveComponent.h"
#include "Components/SphereComponent.h"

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

inline void AddBuoyCollision(USceneComponent& Anchor,FVector RelativeLocation,double RadiusCm)
{
    auto* Float=NewObject<USphereComponent>(Anchor.GetOwner());
    Float->SetupAttachment(&Anchor);
    Float->SetUsingAbsoluteScale(true);
    Float->SetRelativeLocation(RelativeLocation);
    Float->InitSphereRadius(RadiusCm);
    Float->SetCollisionObjectType(ECC_WorldDynamic);
    Float->SetCollisionResponseToAllChannels(ECR_Ignore);
    Float->SetCollisionResponseToChannel(ECC_PhysicsBody,ECR_Block);
    Float->SetCollisionEnabled(ECollisionEnabled::PhysicsOnly);
    Float->SetCanEverAffectNavigation(false);
    Float->SetGenerateOverlapEvents(false);
    Float->RegisterComponent();
}
}
