#pragma once

#include "CoreMinimal.h"

namespace Sailing
{
struct FJetSkiMotion
{
    FVector2D VelocityMps = FVector2D::ZeroVector;
    double YawRad = 0;
    double YawRate = 0;
    double BankDegrees = 0;
    double Jet = 0;
    double IntakeWet = 1.;
    double HullWet = 1.;
    FVector2D BowWet{1.,1.}; // port, starboard
    double BowEntryMps = 0.;

    FVector2D Bow() const { return {FMath::Cos(YawRad), FMath::Sin(YawRad)}; }
    double SpeedMps() const { return VelocityMps.Size(); }
    double SurgeMps() const { return FVector2D::DotProduct(VelocityMps, Bow()); }
    double Planing() const { return FMath::SmoothStep(4., 13., SurgeMps()); }

    void SampleContact(FVector2D ForeM, FVector2D AftM, FVector2D SpanM, FVector Pose, double DraftM, double Dt)
    {
        const double Pitch=FMath::DegreesToRadians(Pose.Y), Roll=FMath::DegreesToRadians(Pose.Z);
        const double Along=.5*SpanM.X*FMath::Sin(Pitch);
        const double Across=.5*SpanM.Y*FMath::Sin(Roll)*FMath::Cos(Pitch);
        const double KeelZ=Pose.X-DraftM*FMath::Cos(Pitch)*FMath::Cos(Roll);
        const FVector2D Keel(KeelZ+Across,KeelZ-Across);
        const FVector2D Front=ForeM-Keel-FVector2D(Along,Along);
        const FVector2D Rear=AftM-Keel+FVector2D(Along,Along);
        const auto Wet=[DraftM](double Depth){ return FMath::SmoothStep(0.,.54*DraftM,Depth); };
        BowWet={Wet(Front.X),Wet(Front.Y)};
        // A centreline intake can ventilate while the bows still support
        // the craft. Conversely a clean planing run rests on the aft half.
        IntakeWet=Wet(.5*(Rear.X+Rear.Y));
        HullWet=FMath::Min(1.,.5*(BowWet.X+BowWet.Y+Wet(Rear.X)+Wet(Rear.Y)));
        // Differencing at the moving chines includes the passing wake and
        // the hull's own pitch and roll, without additional sea queries.
        const FVector2D Entry=Front-PreviousImmersion;
        BowEntryMps=Dt>0. ? FMath::Clamp(FMath::Max(Entry.X*BowWet.X,Entry.Y*BowWet.Y)/Dt,0.,6.) : 0.;
        PreviousImmersion=Front;
    }

    double EntryDragMps2() const
    {
        return .075*FMath::Square(FMath::Max(0.,BowEntryMps-.85))*FMath::SmoothStep(1.,6.,SurgeMps());
    }

    void Advance(double Throttle, double Steering, double Dt, double Thrust=1.)
    {
        Jet = FMath::FInterpTo(Jet, Throttle, Dt, 7.);
        const double PlaningLoad = Planing();
        const double OffPower = .16 * FMath::SmoothStep(0., 6., SpeedMps());
        const double Reverse = Jet < 0 && SurgeMps() < .2 ? -1. : 1.;
        const double Turn = Steering * Reverse * (OffPower + 1.90 * FMath::Abs(Jet)*IntakeWet) * FMath::Lerp(1., .57, PlaningLoad);
        YawRate = FMath::FInterpTo(YawRate, Turn, Dt*HullWet, 9.);
        YawRad = FMath::UnwindRadians(YawRad + YawRate * Dt);
        if (HullWet<=0.) return;

        const FVector2D Ahead = Bow();
        const FVector2D Beam(-Ahead.Y, Ahead.X);
        const double Surge = FVector2D::DotProduct(VelocityMps, Ahead);
        const double Sway = FVector2D::DotProduct(VelocityMps, Beam);
        // The reverse bucket first slows forward motion and then backs up at low speed.
        const double Acceleration = Jet * IntakeWet * (Jet >= 0 ? 8.4*Thrust : Surge > .8 ? 11. : 3.6) - EntryDragMps2();
        const double Drag = HullWet*(.16 + .014 * FMath::Abs(Surge) + .13 * (1. - FMath::Abs(Jet)));
        const double Forward = FMath::Clamp(Surge * FMath::Exp(-Drag * Dt) + Acceleration * Dt, -2.9, 22.);
        const double Across = Sway * FMath::Exp(-FMath::Lerp(5., 3.4, PlaningLoad) * Dt*HullWet);
        VelocityMps = Ahead * Forward + Beam * Across;
        BankDegrees = FMath::FInterpTo(BankDegrees, FMath::Clamp(YawRate * Forward * 1.15, -24., 24.), Dt, 6.);
    }

private:
    FVector2D PreviousImmersion = FVector2D::ZeroVector;
};
}
