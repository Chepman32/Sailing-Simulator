#pragma once

#include "CoreMinimal.h"

class FViewport;
class SWindow;

namespace Sailing
{
struct FDisplayModes
{
    FString MonitorID;
    int32 MonitorIndex = INDEX_NONE;
    FIntPoint Desktop = FIntPoint::ZeroValue;
    TArray<FIntPoint> Sizes;
};

TArray<FIntPoint> SelectableResolutions(TConstArrayView<FIntPoint> Reported, FIntPoint Native);
float RenderResolutionFraction(FIntPoint Target, FIntPoint Output);
FDisplayModes ReadDisplayModes(const FViewport& Viewport, const SWindow& Window);

enum class EShadingMode : uint8 { Target30, Native, Target60 };

// Controls the primary shading grid. The selected output grid stays fixed.
class FShadingBudget
{
public:
    static bool AppliesTo(FIntPoint Output);
    void Reset(FIntPoint Output, EShadingMode Mode = EShadingMode::Target30);
    float Update(float GpuMs);
    float AllocationFraction() const;
    float TemporalFraction() const { return ResolveLevels[ResolveLevel]; }
private:
    float Fraction = 1.f, ReservedFraction = 1.f;
    float NormalFloor = 1.f, EmergencyFloor = 1.f, PeakMs = 0.f, TargetMs = 22.f;
    int32 Samples = 0, FastWindows = 0, SlowWindows = 0;
    float ResolveLevels[3] = {1.f,1.f,1.f};
    int32 ResolveLevel = 0, ResolvePressure = 0, ResolveHeadroom = 0;
    bool bTarget60 = false;
};
}
