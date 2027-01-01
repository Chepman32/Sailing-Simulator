#pragma once

#include "CoreMinimal.h"

class ASailingMegaIsland;
class USailingSandSpray;
class USailingPortSave;
class UWorld;

namespace Sailing::Sand
{
// The wind-up is independent of the surface. Only the loaded part of a
// successful stroke changes pace. All times after contact are in seconds.
struct FStroke
{
    static constexpr double ContactTime = .32;
    static constexpr double Contact = .40;
    double Duration = .8;
    double Damp = 0.;
    double Load = 0.;
    double Side = 1.;
    double Forward = 0.;
    double Twist = 0.;

    double Phase(double Age) const { return Contact + (1.-Contact)*Age/(Duration-ContactTime); }
    double ReleasePhase() const { return .626 + .012*Damp; }
    double Release() const { return (ReleasePhase()-Contact)*(Duration-ContactTime)/(1.-Contact); }
    double Pour() const { return .095+.012*Damp; }
    double OnBlade(double T) const
    {
        return Load*FMath::SmoothStep(.405,.565,T)*(1.-FMath::SmoothStep(ReleasePhase(),Phase(Release()+Pour()),T));
    }
};

// The initial and settled shapes share the refined topology. Keep only the
// columns which actually move, including the neighbours reached by slumping.
struct FColumn
{
    int32 Index;
    double StartZ, StartOffset, RawDelta;
    FVector StartNormal;
    double EndZ, EndOffset;
    FVector EndNormal;
    float Lag;
    bool bHeap;
};

struct FTransfer
{
    FStroke Stroke;
    TArray<FColumn> Columns;
    double PileRadius=0.;
};

// One shovel stroke. Eye is in world centimetres and Aim is a world direction.
// Live input requests a motion. Offline terrain operations apply the same
// settled result synchronously, without spawning any view effects.
bool Dig(UWorld& World, const FVector& Eye, const FVector& Aim, USailingPortSave* Profile = nullptr,
         USailingSandSpray** Motion = nullptr);
void Restore(ASailingMegaIsland& Islands, const USailingPortSave& Profile);
}
