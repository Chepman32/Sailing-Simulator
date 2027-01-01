#pragma once

#include "CoreMinimal.h"
#include "Containers/StaticArray.h"

namespace Sailing
{
struct FFoamPose
{
    FVector2D CenterM, Bow;
    float PortMps, StarboardMps, Thrust;
    bool bWaterJet = false;
    float PortSheet = 0, StarboardSheet = 0;
    FVector2f PropImmersion = FVector2f(1.f,1.f);
    float Rudder = 0;
    FVector2D WaterlineM = FVector2D(2.4,1.);
    FVector2D DriftMps = FVector2D::ZeroVector;
    float HullWet = 1.f;
};

class FFoamField
{
public:
    static constexpr int32 Size = 256;
    static constexpr float CellM = .45f;
    static constexpr float Metres = Size*CellM;
    static constexpr float Interval = .125f;
    static constexpr float PoweredLifetime = 9.f;
    // Keep births in world space even when a swimmer leaves the vessel behind.
    // A discontinuous view change invalidates interpolation, not the hull history.
    bool Record(const FFoamPose& Pose, float Now, TOptional<FVector2D> ObserverM = {});
    void BreakAtBow(FVector2D OriginM, FVector2D Bow, int32 Side, float ClosingMps, FVector2D DriftMps, float Now);
    void ReturnSpray(FVector2D PositionM, FVector2D VelocityMps, FVector2D DriftMps, float Energy, float Now);
    // Always fills the full image and reports whether any channel is nonzero.
    bool Rasterize(TArray<FColor>& Pixels, FIntRect* Occupied=nullptr) const;
    FVector2D Center() const { return FocusM; }
    static int32 Texel(int32 X, int32 Y) { return (Y & (Size-1))*Size + (X & (Size-1)); }
private:
    static constexpr int32 Capacity = 176;
    struct FMark { FFoamPose Pose; float Time; };
    struct FBreak { FVector2D Origin, Bow, Drift; float Side, Energy, Born; };
    // Two bows can each strike once per 1.15 s. Retain all eight seconds of wash.
    TStaticArray<FBreak,16> Breaks{};
    int32 NextBreak = 0;
    // Merge neighbours from each fan. A splash occupies a handful of texels
    // and lasts just over a second even at the highest spray quality.
    struct FSplash { FVector2D Origin, Velocity, Drift; float Energy, Born; };
    TStaticArray<FSplash,128> Splashes{};
    int32 NextSplash = 0;
    FMark History[Capacity]{};
    FMark Head{};
    FVector2D FocusM = FVector2D::ZeroVector;
    int32 Next = 0, Count = 0;
    float NextTime = 0;
};

// Both textures start cleared. A reset selects the newly uploaded map until
// the next publication replaces the stale map. No copy of the reset is needed.
struct FFoamMapPair
{
    int32 Latest = 0;
    bool bPopulated[2]{};
    bool bHoldLatest = true;
    FIntRect Occupied[2] = {FIntRect(0,0,0,0),FIntRect(0,0,0,0)};

    // Each texture still holds the footprint from two publications ago.
    // Include it to erase expired foam, even on reset. Union in unwrapped
    // world cells first, then split at the two texture seams.
    template<class Allocator>
    void UpdateRegions(FIntRect Next,TArray<FIntRect,Allocator>& Out)
    {
        constexpr int32 N=FFoamField::Size;
        FIntRect Dirty=Occupied[Latest];
        Occupied[Latest]=Next;
        if (Dirty.IsEmpty()) Dirty=Next;
        else if (!Next.IsEmpty()) Dirty.Union(Next);
        Out.Reset();
        if (Dirty.IsEmpty()) return;
        const int32 W=FMath::Min(N,Dirty.Width()), H=FMath::Min(N,Dirty.Height());
        const int32 X=W==N ? 0 : (Dirty.Min.X & (N-1));
        const int32 Y=H==N ? 0 : (Dirty.Min.Y & (N-1));
        const int32 X1=FMath::Min(X+W,N), Y1=FMath::Min(Y+H,N);
        const int32 WrapX=X+W-X1, WrapY=Y+H-Y1;
        Out.Emplace(X,Y,X1,Y1);
        if (WrapX) Out.Emplace(0,Y,WrapX,Y1);
        if (WrapY) Out.Emplace(X,0,X1,WrapY);
        if (WrapX && WrapY) Out.Emplace(0,0,WrapX,WrapY);
    }

    bool Publish(bool bHasFoam, bool bReset)
    {
        Latest = 1-Latest;
        bHoldLatest = bReset;
        const bool bUpload = bHasFoam || bPopulated[Latest];
        bPopulated[Latest] = bHasFoam;
        return bUpload;
    }

    FLinearColor View(FVector2D Center, float Fraction) const
    {
        const float Weight = bHoldLatest ? 1.f : FMath::Clamp(Fraction,0.f,1.f);
        const float Blend = Latest ? Weight : 1.f-Weight;
        // A zero scale bypasses local wake sampling in the water shader.
        // The separate marine traffic field remains active.
        if (!(bPopulated[0] && Blend<1.f) && !(bPopulated[1] && Blend>0.f))
            return FLinearColor::Transparent;
        return FLinearColor(Center.X,Center.Y,1.f/FFoamField::Metres,Blend);
    }
};
}
