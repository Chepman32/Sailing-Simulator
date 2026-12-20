#pragma once

#include "CoreMinimal.h"

namespace Sailing
{
inline float BowSheet(double SurgeMps, double ClosingMps, double ClearanceM)
{
    // Even on level water, the flare behind the stem redirects part of the
    // forward flow outboard. As the hull lifts clear, that supply cuts off.
    const double Deflection=.18*SurgeMps+.60*ClosingMps;
    const double Cut=.68*FMath::SmoothStep(.14,1.48,Deflection);
    const double Plunge=FMath::SmoothStep(.17,1.85,ClosingMps);
    const double Wet=FMath::SmoothStep(-1.05,-.40,ClearanceM)*(1.-FMath::SmoothStep(.08,.39,ClearanceM));
    return FMath::SmoothStep(1.1,4.5,SurgeMps)*FMath::Max(Cut,Plunge)*Wet;
}

struct FSprayPuff
{
    FVector OriginM = FVector::ZeroVector, VelocityMps = FVector::ZeroVector, WindMps = FVector::ZeroVector;
    float Born = -10, Life = 1, WidthM = 1, HeightM = 1, Strength = 0;
    float Seed = 0, Sheet = 0, StormThrow = 0, Suspension = 0;

    void LaunchFromBow(const FVector& WaterlineM, const FVector& Outboard, const FVector& Bow,
                       const FVector& BoatMps, const FVector& Wind, float Time, float Energy,
                       float Gale, float Fan, bool FineMist, FRandomStream& Random, bool bStrike=true)
    {
        if (!bStrike)
        {
            // Low attached spray at cruising speed has a much shorter flight
            // than a re-entry plume. The outer edge is shed farther aft.
            Seed=Random.FRand();
            Born=Time;
            Sheet=.66f+.26f*Seed;
            StormThrow=Suspension=0;
            OriginM=WaterlineM+Outboard*(.37+.28*Fan)-Bow*(.54*Fan);
            VelocityMps=BoatMps*.43+Outboard*(.78+1.75*Fan+.82*Energy);
            VelocityMps.Z=(.85+2.04*Energy)*(.88+.26*Seed);
            WindMps=Wind*.12;
            Life=.23f+.43f*Energy;
            WidthM=.23f+.25f*Energy;
            HeightM=.075f+.17f*Energy;
            Strength=.32f+.47f*Energy;
            return;
        }
        Sheet = FineMist ? .16f : Random.FRandRange(.58f,.94f);
        StormThrow = Gale*FMath::Lerp(.42f,1.f,Energy);
        Suspension = FineMist ? StormThrow : 0;
        Born = Time;
        OriginM = WaterlineM + Outboard*(.16+.34*Fan) - Bow*(.98*Fan);
        const float OutwardMps = (.95f+3.1f*Fan)*(1.f+.7f*Energy)*(1.f+.95f*StormThrow);
        VelocityMps = Outboard*OutwardMps + Bow*Random.FRandRange(-1.7f,1.f) + BoatMps*.4;
        VelocityMps.Z = (1.2f+3.9f*Energy)*(1.f+.36f*StormThrow)*Random.FRandRange(.70f,1.38f);
        WindMps = Wind*FMath::Lerp(.16f+.21f*(1.f-Sheet), FineMist ? .28f : .16f, StormThrow);
        Life = (.78f+Energy*.58f)*(1.f+.54f*StormThrow+1.10f*Suspension)*Random.FRandRange(.74f,1.15f);
        WidthM = (.32f+.49f*Energy)*(1.f+.45f*StormThrow)*Random.FRandRange(.74f,1.30f);
        HeightM = (.23f+.54f*Energy)*(1.f+.36f*StormThrow)*Random.FRandRange(.84f,1.27f);
        Strength = .28f+.72f*FMath::Sqrt(Energy);
        Seed = Random.FRand();
    }

    FVector PositionM(float Age) const
    {
        const float DragTime = (.32f+.52f*Sheet)*(1.f+.95f*StormThrow);
        const double Coast = DragTime*(1.-FMath::Exp(-Age/DragTime));
        FVector Offset = VelocityMps*Coast + WindMps*(Age-Coast);
        const float Fall = FMath::Lerp(.8f+3.9f*Sheet,4.905f,StormThrow);
        Offset.Z = Age*(VelocityMps.Z-Fall*Age);
        if (Suspension>0)
        {
            // Once the sheet atomizes the light drops lose their upward speed
            // to drag and settle slowly while the crosswind carries them away.
            const float Response = .81f+.30f*Seed;
            const float SettlingMps = 1.42f-.46f*Seed;
            const double MistZ = (VelocityMps.Z+SettlingMps)*Response*(1.-FMath::Exp(-Age/Response))-SettlingMps*Age;
            const float Detached = FMath::Min(1.f,1.7f*Suspension);
            Offset.Z = FMath::Lerp(Offset.Z,MistZ,Detached);
        }
        return OriginM+Offset;
    }

    float Opacity(float Phase) const
    {
        const float FadeFrom = .29f+.14f*StormThrow+.06f*Suspension;
        return Strength*FMath::SmoothStep(0.f,FMath::Lerp(.12f,.055f,StormThrow),Phase)
            *(1.f-FMath::SmoothStep(FadeFrom,1.f,Phase));
    }
};

// Dense drops leave the sheet with its momentum. Linear drag gives a continuous
// velocity for streak orientation and makes small drops follow the wind sooner.
struct FSprayDrop
{
    FVector OriginM, InitialMps, TerminalMps;
    float Born=-10, Response=.3f, RadiusM=0, Strength=0;

    void Launch(const FSprayPuff& Fan, FRandomStream& Random)
    {
        Born=Fan.Born+Random.FRandRange(0.f,.042f);
        OriginM=Fan.OriginM;
        RadiusM=Random.FRandRange(.003f,.013f);
        Response=.17f+33.f*RadiusM;
        InitialMps=Fan.VelocityMps*Random.FRandRange(.72f,1.27f)+Random.VRand()*.85;
        InitialMps.Z=FMath::Max(.7,InitialMps.Z*1.19);
        TerminalMps=Fan.WindMps-FVector::UpVector*(9.81*Response);
        Strength=Fan.Strength;
    }

    FVector Evaluate(float Age,FVector& Velocity) const
    {
        const float Decay=FMath::Exp(-Age/Response);
        Velocity=TerminalMps+(InitialMps-TerminalMps)*Decay;
        return OriginM+TerminalMps*Age+(InitialMps-TerminalMps)*(Response*(1.-Decay));
    }
};
}
