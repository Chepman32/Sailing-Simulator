#pragma once

#include "Components/ShapeComponent.h"
#include "SailingHullComponent.generated.h"

// One Chaos body. Rounded pontoons leave the water passage open below the deck.
UCLASS()
class USailingHullComponent : public UShapeComponent
{
    GENERATED_BODY()
public:
    USailingHullComponent();
    void UpdateBodySetup() override;
    FBoxSphereBounds CalcBounds(const FTransform& LocalToWorld) const override;
    FCollisionShape GetCollisionShape(float Inflation=0.f) const override;
    FPrimitiveSceneProxy* CreateSceneProxy() override { return nullptr; }
    FVector EnvelopeCm() const;

private:
    UPROPERTY() TObjectPtr<UPhysicalMaterial> Skin;
};
