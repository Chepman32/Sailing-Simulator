#pragma once

#include "CoreMinimal.h"
#include "SailingJetSkiMotion.h"

namespace Sailing
{
// A starboard turn throws the jet to starboard and loads the port chine.
// Keep the sheet attached to the part of the bow actually touching water.
inline float JetDeflection(const FJetSkiMotion& Drive)
{
    return FMath::Clamp(Drive.YawRate*Drive.SurgeMps()*.09,-1.,1.);
}

inline FVector2f ChineSpray(const FJetSkiMotion& Drive)
{
    const double Speed=FMath::SmoothStep(1.2,9.,Drive.SurgeMps());
    const double Plunge=FMath::SmoothStep(.35,3.8,Drive.BowEntryMps);
    const double Pressure=Speed*(.62+.14*Drive.Planing())+.65*Plunge;
    const float Turn=JetDeflection(Drive);
    return FVector2f(Drive.BowWet.X*FMath::Min(1.,Pressure*(1.+.53*Turn)),
                     Drive.BowWet.Y*FMath::Min(1.,Pressure*(1.-.53*Turn)));
}

// Recover a point on the moving rail at the time the spray was shed.
// The stern sweeps across the track in the opposite direction to the bow.
inline FVector2D SpraySourceM(const FJetSkiMotion& Drive, FVector2D CenterM, FVector2D LocalM, double Age)
{
    const double Heading=Drive.YawRad-Drive.YawRate*Age;
    double Sin,Cos;
    FMath::SinCos(&Sin,&Cos,Heading);
    return CenterM-Drive.VelocityMps*Age+FVector2D(Cos*LocalM.X-Sin*LocalM.Y,Sin*LocalM.X+Cos*LocalM.Y);
}

inline float BowSheet(double SurgeMps, double ClosingMps, double ClearanceM)
{
    // Even on level water, the flare behind the stem redirects part of the
    // forward flow outboard. As the hull lifts clear, that supply cuts off.
    // A falling crest unloads the flare faster than it drains the flow
    // along the waterline. The forward component persists until emergence.
    const double Deflection=.235*SurgeMps+.52*FMath::Max(0.,ClosingMps);
    const double Cut=.73*FMath::SmoothStep(.15,1.42,Deflection);
    const double Plunge=FMath::SmoothStep(.17,1.85,ClosingMps);
    const double Wet=FMath::SmoothStep(-1.05,-.40,ClearanceM)*(1.-FMath::SmoothStep(.08,.39,ClearanceM));
    return FMath::SmoothStep(1.1,3.8,SurgeMps)*FMath::Max(Cut,Plunge)*Wet;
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
            StormThrow=.25f*Gale;
            Suspension=.26f*Gale*Fan;
            OriginM=WaterlineM+Outboard*(.37+.28*Fan)-Bow*(.54*Fan);
            VelocityMps=BoatMps*.43+Outboard*(.78+1.75*Fan+.82*Energy);
            VelocityMps.Z=(.85+2.04*Energy)*(.88+.26*Seed)*(1.+.25*Fan);
            WindMps=Wind*.12;
            Life=.27f+.46f*Energy+.17f*Suspension;
            WidthM=.23f+.25f*Energy;
            HeightM=.075f+.17f*Energy;
            Strength=.32f+.58f*Energy;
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

    // The thin fan leaving a chine keeps part of the hull's velocity. The
    // stern emitter instead ejects water aft relative to the moving nozzle.
    void LaunchFromCraft(const FVector& WaterM, const FVector& Outboard, const FVector& Bow,
                         const FVector& BoatMps, const FVector& Wind, float Time, float Energy,
                         float Fan, bool bNozzle, FRandomStream& Random)
    {
        Seed=Random.FRand();
        Born=Time;
        Sheet=.62f+.32f*Seed;
        StormThrow=Suspension=0;
        OriginM=WaterM;
        const double Spread=(.66+Fan)*(.85+2.9*Energy);
        VelocityMps=bNozzle ? BoatMps-Bow*(5.+11.*Energy)+Outboard*(.39*Spread)
                            : BoatMps*(.48-.24*Fan)+Outboard*Spread;
        // Most of a planing jet's momentum is horizontal. A plunging chine
        // with a high pressure load can throw water over its normal sheet.
        const double Lift=bNozzle ? .55+1.65*Energy : .62+1.73*Energy+1.05*FMath::SmoothStep(.77f,1.f,Energy);
        VelocityMps.Z=Lift*(.79+.41*Seed);
        WindMps=Wind*(.10+.12*Fan);
        Life=FMath::Clamp(.10f+float(VelocityMps.Z)*.20f,.22f,.70f);
        WidthM=(.23f+.34f*Energy)*(.83f+.35f*Seed);
        HeightM=(.068f+.18f*Energy)*(.84f+.32f*Fan);
        Strength=(bNozzle ? .15f : .22f)+.52f*Energy;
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
    float LastAge=0, LastGapM=0;

    void Launch(const FSprayPuff& Fan, FRandomStream& Random)
    {
        Born=Fan.Born+Random.FRandRange(0.f,.042f);
        OriginM=Fan.OriginM;
        LastAge=LastGapM=0;
        RadiusM=.003f+.010f*FMath::Square(Random.FRand());
        Response=.17f+33.f*RadiusM;
        InitialMps=Fan.VelocityMps*Random.FRandRange(.72f,1.27f)+Random.VRand()*.85;
        InitialMps.Z=FMath::Max(.7,InitialMps.Z*1.19);
        TerminalMps=Fan.WindMps*(1.75-75.*RadiusM)-FVector::UpVector*(9.81*Response);
        Strength=Fan.Strength;
    }

    FVector Evaluate(float Age,FVector& Velocity) const
    {
        const float Decay=FMath::Exp(-Age/Response);
        Velocity=TerminalMps+(InitialMps-TerminalMps)*Decay;
        return OriginM+TerminalMps*Age+(InitialMps-TerminalMps)*(Response*(1.-Decay));
    }

    // Interpolate the moving surface crossing between consecutive descending
    // samples. At speed, a frame of overshoot can exceed one wake texel.
    float ContactAge(float Age, float GapM)
    {
        if (GapM<=0)
            return LastGapM>0 ? FMath::Lerp(LastAge,Age,LastGapM/(LastGapM-GapM)) : Age;
        LastAge=Age;
        LastGapM=GapM;
        return -1.f;
    }

    float Aeration(float FallMps) const
    {
        const float Area=FMath::Square(RadiusM/.013f);
        return .58f*Strength*Area*FMath::SmoothStep(.45f,3.3f,FallMps);
    }
};
}
