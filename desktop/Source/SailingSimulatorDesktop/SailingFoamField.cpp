#include "SailingFoamField.h"
#include "Containers/StaticArray.h"

namespace Sailing
{
namespace
{
struct FStamp { FVector2D Center = FVector2D::ZeroVector; float Radius = 0, Strength = 0; };
using FTracks = TStaticArray<FStamp,6>;

FTracks Tracks(const FFoamPose& P, float Age, float Birth)
{
    FTracks Out;
    const FVector2D Beam(-P.Bow.Y,P.Bow.X);
    const FVector2D Drift=P.DriftMps*Age;
    if (P.bWaterJet)
    {
        const float Power = FMath::Abs(P.Thrust)*P.PropImmersion.X;
        const float Speed = FMath::Abs(P.PortMps);
        const double Length=P.WaterlineM.X, Width=P.WaterlineM.Y;
        const float Fade = 1.f - FMath::SmoothStep(5.f, FFoamField::PoweredLifetime, Age);
        const FVector2D Stern = P.CenterM + Drift - P.Bow*(.48*Length);
        const float Run=(1.65f+5.25f*Power)*(1.f-FMath::Exp(-.84f*Age));
        // Keep the eddy phase with the shed water. The cross-current builds
        // over a fraction of a second and folds the chine sheets into the boil.
        const float Mix=1.f-FMath::Exp(-1.85f*Age);
        const float Spread=FMath::Sqrt(Age);
        const float Phase=4.37f*Birth+.74f*Age+.83f*FMath::Sin(1.71f*Birth);
        const float Swirl=.67f*FMath::Sin(Phase)+.33f*FMath::Sin(11.13f*Birth-.91f*Age);
        const float Walk=Spread*(.12f+.25f*Mix)*Swirl;
        const FVector2D Jet = Stern - P.Bow*(FMath::Sign(P.Thrust)*Run) + Beam*(.48*P.Rudder*Run+Walk);
        const float Boil=.90f*P.HullWet*FMath::SmoothStep(1.f,7.5f,Speed);
        Out[4]={Jet, float(.28+.14*Width)+(.52f+.12f*Swirl)*Spread,
            Power*FMath::Exp(-.46f*Age)*Fade*(1.f-Mix*(.16f+.15f*Swirl))};
        const float Diffusion=(.32f+.56f*Boil)*Spread;
        const float Air=Boil*FMath::Exp(-.39f*Age)*Fade;
        const float SheetFade=FMath::Exp(-.98f*Age)*(1.f-FMath::SmoothStep(2.f,4.5f,Age));
        const float Release=1.f-FMath::Exp(-1.65f*Age);
        for (int32 Side=0; Side<2; ++Side)
        {
            const float Sign=Side ? 1.f : -1.f;
            const float Sheet=(Side ? P.StarboardSheet : P.PortSheet)*P.HullWet;
            const float Roll=.6f*FMath::Sin(Phase+Side*2.7f)+.4f*FMath::Sin(8.27f*Birth+Side*1.6f-Age);
            // The stern initially sheds one patch. Its two recirculating
            // shoulders spread and dilute at different rates as air escapes.
            const float Fold=Mix*(.22f+.58f*Sheet+.30f*Roll);
            const float Radius=float(.23+.42*Width)+Diffusion*(1.f-.24f*Roll);
            Out[Side]={Stern+Beam*(Sign*Fold-Walk)-P.Bow*(.42*Mix*Roll),Radius,
                Air*(1.f-Mix*(.26f-.23f*Roll))};
            // The ejected sheet loses its outward speed, stretches and
            // disperses into irregular rafts at the edge of the stern boil.
            const float Throw=(.65f+2.65f*Sheet)*Release*(1.f+.25f*Mix*Roll);
            const FVector2D Rail=P.CenterM+Drift+P.Bow*(.30*Length-.36*Throw)
                + Beam*(Sign*(.46*Width+Throw)+Walk);
            Out[2+Side]={Rail,.42f+.25f*Sheet+Diffusion*(.67f+.24f*Roll),
                Sheet*SheetFade*(1.f-Mix*(.37f+.35f*Roll))};
        }
        return Out;
    }
    const double Sign = P.PortMps+P.StarboardMps>=0 ? 1. : -1.;
    const FVector2D Forward = P.Bow*Sign;
    const float Tail = 1.f-FMath::SmoothStep(16.f,21.f,Age);
    for (int32 Side=0; Side<2; ++Side)
    {
        const float Speed = FMath::Abs(Side ? P.StarboardMps : P.PortMps);
        const float Travel = FMath::Min(Age*Speed,100.f);
        const float Energy = FMath::SmoothStep(.28f,3.3f,Speed)*Tail;
        const FVector2D Outboard = Beam*(Side ? 1. : -1.);
        const FVector2D Hull = P.CenterM+Outboard*1.93+Drift;
        const float Phase=.82f*Birth+Age*.39f+Side*2.2f;
        const float Eddy = (.09f+.21f*FMath::Sqrt(Age))*(FMath::Sin(Phase)+.42f*FMath::Sin(2.71f*Phase+Side));
        const float Spread=1.f+.16f*FMath::Sin(2.9f*Birth+.63f*Age+Side*1.7f);
        // The two stern boils spread inward as well as outward. A few boat
        // lengths aft their bubble plumes meet and dilute into a single slick.
        Out[Side] = {Hull-Forward*4.7 + Outboard*(.013*Travel+Eddy),
            .65f+Spread*(.18f*FMath::Sqrt(Travel)+.092f*Travel),Energy*FMath::Exp(-.16f*Age)};
        // A stem cutting into a crest sheds a narrow surface ribbon even between
        // hard slams. Each ribbon detaches and drifts in its own emission frame.
        const float Sheet=Side ? P.StarboardSheet : P.PortSheet;
        const float SpreadOut=(.54f+1.08f*Sheet)*(1.f-FMath::Exp(-1.65f*Age));
        Out[2+Side]={Hull+P.Bow*(4.45-.48*SpreadOut)+Outboard*(.35+SpreadOut+.27*Eddy),
            .38f+.35f*Sheet+.28f*Age,Sheet*FMath::Exp(-1.05f*Age)*(1-FMath::SmoothStep(2.f,3.f,Age))};
        // Each screw feeds its own plume. Only the ahead jet passes the
        // rudder. A detached plume keeps its original heading and deflection.
        const float Power = FMath::Abs(P.Thrust)*P.PropImmersion[Side];
        const float Run = FMath::Min(Age*(1.4f+1.8f*Power),14.f);
        const float Deflection = P.Thrust>0 ? .38f*P.Rudder*FMath::Min(Run,5.f) : 0.f;
        const float Roll = FMath::Sin(2.35f*Birth+.57f*Age+Side*2.f+.72f*FMath::Sin(.83f*Birth));
        const float Mix = FMath::Sqrt(Age);
        Out[4+Side] = {Hull-P.Bow*(3.8+FMath::Sign(P.Thrust)*Run)+Beam*(Deflection+.21f*Mix*Roll),
            .52f+Mix*(.47f+.12f*Roll)+.12f*Age,Power*FMath::Exp(-.34f*Age)*Tail};
    }
    return Out;
}

bool Stroke(TArray<FColor>& Pixels, const FStamp& A, const FStamp& B, int32 Track, FIntPoint Corner, FIntRect& Bounds)
{
    if (FMath::Max(A.Strength,B.Strength)<.004f) return false;
    const float Radius = FMath::Max(A.Radius,B.Radius);
    constexpr float Inv = 1.f/FFoamField::CellM;
    const int32 X0 = FMath::Max(Corner.X,FMath::FloorToInt((FMath::Min(A.Center.X,B.Center.X)-Radius)*Inv));
    const int32 Y0 = FMath::Max(Corner.Y,FMath::FloorToInt((FMath::Min(A.Center.Y,B.Center.Y)-Radius)*Inv));
    const int32 X1 = FMath::Min(Corner.X+FFoamField::Size-1,FMath::FloorToInt((FMath::Max(A.Center.X,B.Center.X)+Radius)*Inv));
    const int32 Y1 = FMath::Min(Corner.Y+FFoamField::Size-1,FMath::FloorToInt((FMath::Max(A.Center.Y,B.Center.Y)+Radius)*Inv));
    if (X0>X1 || Y0>Y1) return false;
    uint8 Written=0;
    const FVector2D Line = B.Center-A.Center;
    const double InvLength2 = 1./FMath::Max(.0001,Line.SizeSquared());
    for (int32 Y=Y0; Y<=Y1; ++Y)
    for (int32 X=X0; X<=X1; ++X)
    {
        const FVector2D Delta = FVector2D((X+.5)*FFoamField::CellM,(Y+.5)*FFoamField::CellM)-A.Center;
        const double U = FMath::Clamp(FVector2D::DotProduct(Delta,Line)*InvLength2,0.,1.);
        const double R = FMath::Lerp(A.Radius,B.Radius,U);
        const double Fall = 1.-(Delta-Line*U).SizeSquared()/(R*R);
        if (Fall<=0) continue;
        const uint8 Value = uint8(FMath::RoundToInt(255*Fall*FMath::Lerp(A.Strength,B.Strength,U)));
        FColor& Cell = Pixels[FFoamField::Texel(X,Y)];
        uint8& Channel = Track<2 ? Cell.R : (Track<4 ? Cell.G : (Track<6 ? Cell.B : Cell.A));
        Channel = FMath::Max(Channel,Value);
        Written |= Value;
    }
    if (Written)
    {
        const FIntRect StrokeBounds(X0,Y0,X1+1,Y1+1);
        if (Bounds.IsEmpty()) Bounds=StrokeBounds;
        else Bounds.Union(StrokeBounds);
    }
    return Written!=0;
}
}

bool FFoamField::Record(const FFoamPose& Pose, float Now, TOptional<FVector2D> ObserverM)
{
    // At the helm reserve more space for the wake astern. On foot the
    // bounded texture follows the observer, with no change to the UV origin.
    const FVector2D PreviousFocus=FocusM;
    const double Surge=.5*(Pose.PortMps+Pose.StarboardMps);
    FocusM=ObserverM.IsSet() ? *ObserverM : Pose.CenterM-Pose.Bow*(12.*FMath::Clamp(Surge/3.,-1.,1.));
    const bool Reset = !Count || Now<Head.Time || Now-Head.Time>2 || Pose.bWaterJet != Head.Pose.bWaterJet ||
        !Pose.WaterlineM.Equals(Head.Pose.WaterlineM,.001) ||
        FVector2D::DistSquared(Pose.CenterM,Head.Pose.CenterM)>625;
    if (Reset)
    {
        for (auto& Impact : Breaks) Impact.Energy = 0;
        for (auto& Splash : Splashes) Splash.Energy = 0;
        Count=Next=0;
        NextTime=Now;
        Head={Pose,Now};
    }
    while (NextTime<=Now)
    {
        const float U = FMath::Clamp((NextTime-Head.Time)/FMath::Max(.0001f,Now-Head.Time),0.f,1.f);
        const FFoamPose& Old = Head.Pose;
        History[Next] = {{FMath::Lerp(Old.CenterM,Pose.CenterM,U), FMath::Lerp(Old.Bow,Pose.Bow,U).GetSafeNormal(),
            FMath::Lerp(Old.PortMps,Pose.PortMps,U), FMath::Lerp(Old.StarboardMps,Pose.StarboardMps,U),
            FMath::Lerp(Old.Thrust,Pose.Thrust,U), Pose.bWaterJet,
            FMath::Lerp(Old.PortSheet,Pose.PortSheet,U),FMath::Lerp(Old.StarboardSheet,Pose.StarboardSheet,U),
            FMath::Lerp(Old.PropImmersion,Pose.PropImmersion,U),FMath::Lerp(Old.Rudder,Pose.Rudder,U),
            Pose.WaterlineM,FMath::Lerp(Old.DriftMps,Pose.DriftMps,U),FMath::Lerp(Old.HullWet,Pose.HullWet,U)}, NextTime};
        Next = (Next+1)%Capacity;
        Count = FMath::Min(Count+1,Capacity);
        // At 22 m/s a full interval would skip the whole jet ski. The
        // shorter powered wake still fits in the same fixed history.
        NextTime += Pose.bWaterJet ? .5f*Interval : Interval;
    }
    Head={Pose,Now};
    // A jump wider than the feathered UV margin can expose old wrapped texels.
    return Reset || FVector2D::DistSquared(PreviousFocus,FocusM)>FMath::Square(.05*Metres);
}

void FFoamField::BreakAtBow(FVector2D OriginM, FVector2D Bow, int32 Side, float ClosingMps, FVector2D DriftMps, float Now)
{
    const float Energy = FMath::SmoothStep(.48f, 3.7f, ClosingMps);
    if (Energy <= 0) return;
    Breaks[NextBreak] = {OriginM, Bow, DriftMps, Side ? 1.f : -1.f, Energy, Now};
    NextBreak = (NextBreak+1) % Breaks.Num();
}

void FFoamField::ReturnSpray(FVector2D PositionM,FVector2D VelocityMps,FVector2D DriftMps,float Energy,float Now)
{
    if (!Count || Energy<.012f || FVector2D::DistSquared(PositionM,Center())>FMath::Square(Metres*.5f)) return;
    for (int32 I=1; I<=8; ++I)
    {
        auto& Recent=Splashes[(NextSplash+Splashes.Num()-I)%Splashes.Num()];
        if (Recent.Energy<=0 || Now-Recent.Born>Interval) break;
        if (FVector2D::DistSquared(PositionM,Recent.Origin)>FMath::Square(.39)) continue;
        const float Weight=Energy/(Recent.Energy+Energy);
        Recent.Origin=FMath::Lerp(Recent.Origin,PositionM,Weight);
        Recent.Velocity=FMath::Lerp(Recent.Velocity,VelocityMps,Weight);
        Recent.Energy+=Energy*(1.f-Recent.Energy);
        return;
    }
    Splashes[NextSplash]={PositionM,VelocityMps,DriftMps,Energy,Now};
    NextSplash=(NextSplash+1)%Splashes.Num();
}

bool FFoamField::Rasterize(TArray<FColor>& Pixels,FIntRect* Occupied) const
{
    FIntRect Bounds(0,0,0,0);
    if (Occupied) *Occupied=Bounds;
    Pixels.SetNumUninitialized(Size*Size);
    FMemory::Memzero(Pixels.GetData(),Pixels.Num()*sizeof(FColor));
    if (!Count) return false;
    bool bHasFoam=false;
    const FVector2D Middle = Center()/CellM;
    const FIntPoint Corner(FMath::FloorToInt(Middle.X)-Size/2,FMath::FloorToInt(Middle.Y)-Size/2);
    FTracks Newer = Tracks(Head.Pose,0,Head.Time);
    for (int32 I=0; I<Count; ++I)
    {
        const FMark& Mark = History[(Next+Capacity-1-I)%Capacity];
        const float Age = Head.Time-Mark.Time;
        if (Age>(Head.Pose.bWaterJet ? PoweredLifetime : 21.f)) break;
        const FTracks Older = Tracks(Mark.Pose,Age,Mark.Time);
        for (int32 J=0; J<Newer.Num(); ++J) bHasFoam |= Stroke(Pixels,Newer[J],Older[J],J,Corner,Bounds);
        Newer=Older;
    }
    for (const auto& Impact : Breaks)
    {
        const float Age = Head.Time-Impact.Born;
        if (Impact.Energy <= 0 || Age < 0 || Age >= 8) continue;
        // The initial fan of aerated water travels out and aft. Its momentum
        // decays while the underlying current and wind carry the foam on.
        const float Spread = (1-FMath::Exp(-.78f*Age))*(1.6f+4.2f*Impact.Energy);
        const float Strength = Impact.Energy*FMath::Exp(-.28f*Age)*(1-FMath::SmoothStep(6.f,8.f,Age));
        const FVector2D Beam = FVector2D(-Impact.Bow.Y,Impact.Bow.X)*Impact.Side;
        const FVector2D Center = Impact.Origin+Impact.Drift*Age;
        const float Rad = .55f+.60f*Impact.Energy+.26f*Age;
        const FStamp Root{Center+Beam*(.25*Spread), Rad, .90f*Strength};
        const FStamp Shoulder{Center+Beam*(.82*Spread)-Impact.Bow*(.48*Spread), 1.32f*Rad, Strength};
        const FStamp End{Center+Beam*Spread-Impact.Bow*(1.40*Spread), Rad, .48f*Strength};
        bHasFoam |= Stroke(Pixels,Root,Shoulder,6,Corner,Bounds);
        bHasFoam |= Stroke(Pixels,Shoulder,End,6,Corner,Bounds);
    }
    for (const auto& Splash : Splashes)
    {
        const float Age=Head.Time-Splash.Born;
        if (Splash.Energy<=0 || Age<0 || Age>=1.35f) continue;
        const float Strength=Splash.Energy*(1.f-FMath::SmoothStep(0.f,1.35f,Age));
        const FVector2D Start=Splash.Origin+Splash.Drift*Age;
        const FVector2D Offset=Splash.Velocity*(.14*(1.-FMath::Exp(-4.f*Age)));
        const float Radius=.33f+.19f*Splash.Energy+.29f*Age;
        const float Core=Strength*(1.f-.42f*FMath::SmoothStep(0.f,.48f,Age));
        bHasFoam |= Stroke(Pixels,{Start+.23*Offset,Radius,Core},{Start+Offset,Radius,Strength},6,Corner,Bounds);
    }
    if (Occupied) *Occupied=Bounds;
    return bHasFoam;
}
}
