#pragma once

#include "Components/PrimitiveComponent.h"

namespace Sailing::CoastalVisibility
{
// At 40 m the material has already faded to zero. Stream a guard band for the
// object's extent and camera movement between population updates.
constexpr float FadeEndCm = 4000.f;
constexpr float RetireCm = FadeEndCm + 50.f;

inline void SetDetailRange(UPrimitiveComponent& Mesh)
{
    // CoastalDetailRange in the crab and find materials. Zero leaves standalone meshes opaque.
    Mesh.SetCustomPrimitiveDataFloat(12, FadeEndCm);
}
}
