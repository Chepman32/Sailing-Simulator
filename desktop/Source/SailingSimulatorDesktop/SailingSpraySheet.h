#pragma once

#include "CoreMinimal.h"

namespace Sailing
{
// The cross-section of a thin sheet changes from slow, dense water at the
// root to fast droplets along the outer edge. All distances are in metres.
struct FSpraySection
{
    FVector Origin = FVector::ZeroVector;
    FVector Outward = FVector::ZeroVector;
    FVector Travel = FVector::ZeroVector;
    FVector Wind = FVector::ZeroVector;
    double Time = 0., Arc = 0., Load = 0.;

    FVector Point(double Age, double Fraction) const
    {
        const double Ripple = FMath::Sin(Arc*5.7+Time*2.7)+.53*FMath::Sin(Arc*13.4-Time*5.2);
        const double Response = .57-.31*Fraction;
        const double Coast = Response*(1.-FMath::Exp(-Age/Response));
        const double Along = .44-.21*Fraction;
        const double Across = (.72+3.45*Load)*(.55+1.34*Fraction)*(1.+.085*Ripple);
        const double Lift = (.87+2.42*Load)*(.22+.89*Fraction+.14*FMath::Sin(UE_PI*Fraction));
        // Horizontal momentum decays into the wind. The heavy sheet falls
        // ballistically until the water depth buffer clips it on re-entry.
        FVector P = Origin+(Along*Travel+Across*Outward)*Coast+Wind*((Age-Coast)*(.09+.16*Fraction));
        P.Z=Origin.Z+Age*(Lift*(1.+.14*Ripple*Fraction)-4.905*Age);
        return P;
    }
};

class FSpraySheet
{
public:
    static constexpr int32 Columns=42, Rows=7, Vertices=Columns*Rows;
    static constexpr double Step=1./60.;

    void Clear() { Count=0; }

    void Record(FSpraySection Source)
    {
        const double Dt=Source.Time-Head.Time;
        if (!Count || Dt<0. || Dt>.16 || FVector::DistSquared(Source.Origin,Head.Origin)>36.)
        {
            Head=Source;
            Samples[0]=Head;
            Count=1;
            Next=1;
            NextTime=Head.Time+Step;
            return;
        }
        if (Dt==0.) return;
        Source.Arc=Head.Arc+FVector::Dist2D(Source.Origin,Head.Origin);
        // Resample between observations. Increasing the frame rate must
        // neither empty the history nor stretch spray spacing.
        while (NextTime<=Source.Time)
        {
            const double T=FMath::Clamp((NextTime-Head.Time)/Dt,0.,1.);
            auto& S=Samples[Next];
            S.Origin=FMath::Lerp(Head.Origin,Source.Origin,T);
            S.Outward=FMath::Lerp(Head.Outward,Source.Outward,T).GetSafeNormal();
            S.Travel=FMath::Lerp(Head.Travel,Source.Travel,T);
            S.Wind=FMath::Lerp(Head.Wind,Source.Wind,T);
            S.Load=FMath::Lerp(Head.Load,Source.Load,T);
            S.Arc=FMath::Lerp(Head.Arc,Source.Arc,T);
            S.Time=NextTime;
            Next=(Next+1)%Columns;
            Count=FMath::Min(Columns,Count+1);
            NextTime+=Step;
        }
        Head=Source;
    }

    bool Write(int32 Start, double Now, float Visibility, TArray<FVector>& Positions,
               TArray<FVector2D>& UVs, TArray<FLinearColor>& Colors) const
    {
        bool Visible=false;
        const FVector Center=Count ? Head.Origin*100. : FVector::ZeroVector;
        for (int32 C=0; C<Columns; ++C)
        {
            const auto& S=C==0 ? Head : Samples[(Next+Columns-C)%Columns];
            const double Age=Now-S.Time;
            const double Life=.31+.34*S.Load;
            const int32 V=Start+C*Rows;
            if (C>Count || Age<0. || Age>=Life || S.Load<.03 || Visibility<=0.f)
            {
                for (int32 R=0; R<Rows; ++R)
                {
                    // Collapse missing rows onto their own location so a
                    // dry chine cannot connect across a leap or teleport.
                    Positions[V+R]=C<=Count && Count ? S.Origin*100. : (C ? Positions[V+R-Rows] : Center);
                    UVs[V+R]={S.Arc, double(R)/(Rows-1)};
                    Colors[V+R]=FLinearColor(.965f,0.f,1.f,0.f);
                }
                continue;
            }
            Visible=true;
            const double Phase=Age/Life;
            const float Alpha=Visibility*S.Load*(1.-FMath::SmoothStep(.18,1.,Phase));
            for (int32 R=0; R<Rows; ++R)
            {
                const double Q=double(R)/(Rows-1);
                Positions[V+R]=S.Point(Age,Q)*100.;
                UVs[V+R]={S.Arc,Q};
                // Reserve the gap between the atlas fans and ballistic drops.
                Colors[V+R]=FLinearColor(.965f,S.Load,Phase,Alpha);
            }
        }
        return Visible;
    }

private:
    FSpraySection Head, Samples[Columns];
    int32 Next=0, Count=0;
    double NextTime=0.;
};
}
