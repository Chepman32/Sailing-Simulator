#include "SailingIslandCoast.h"

#include "SailingArchipelago.h"

namespace Sailing::Meridian
{
TConstArrayView<FFloat16Color> CoastTexels()
{
    static const TArray<FFloat16Color> Stored=[] {
        TArray<FFloat16Color> Field;
        Field.Init(FFloat16Color(FLinearColor(-36.,1000.,1.,0.)),FieldWidth*FieldWidth);
        for (const auto& Cay : Islands::Cays())
        {
            const FVector2D Head=Cay.Pier();
            const double WalkLength=Cay.Rim(-UE_HALF_PI).Y-Head.Y+9.;
            const double West=&Cay==&Islands::FirstStop(EMeridianService::Yard) ?
                Islands::YardPierReach : Islands::PierHalfLength;
            // Rasterize only the island and its shoaling band into the shared CPU/GPU survey.
            const FVector2D Reach=Cay.Radii*(1.36*(1.+110./Cay.Radii.GetMin()));
            const FVector2D Low=(Cay.Centre-Reach-FVector2D(FieldFirstM))/FieldCellM;
            const FVector2D High=(Cay.Centre+Reach-FVector2D(FieldFirstM))/FieldCellM;
            const int32 MaxX=FMath::Min(FieldWidth-1,FMath::CeilToInt(High.X));
            const int32 MaxY=FMath::Min(FieldWidth-1,FMath::CeilToInt(High.Y));
            for (int32 Y=FMath::Max(0,FMath::FloorToInt(Low.Y)); Y<=MaxY; ++Y)
                for (int32 X=FMath::Max(0,FMath::FloorToInt(Low.X)); X<=MaxX; ++X)
                {
                    const FVector2D Local=FVector2D(FieldFirstM)+FVector2D(X,Y)*FieldCellM;
                    const double Distance=Cay.Distance(Local);
                    auto& Texel=Field[Y*FieldWidth+X];
                    if (Distance>=110. || Distance>=Texel.G.GetFloat()) continue;
                    double Transmission=1.;
                    if (Cay.HasPier())
                    {
                        // Distance to the tee and its shore walk. Include the berth, the
                        // survey's 2 m interpolation margin and the ladder in the calm core.
                        const FVector2D P=Local-Head;
                        const FVector2D Tee(FMath::Clamp(P.X,-West,Islands::PierHalfLength),0.);
                        const FVector2D Walk(0.,FMath::Clamp(P.Y,0.,WalkLength));
                        const double ReachM=FMath::Min((P-Tee).Size(),(P-Walk).Size());
                        Transmission=.5+.5*FMath::SmoothStep(8.,24.,ReachM);
                    }
                    Texel=FFloat16Color(FLinearColor(Cay.Height(Local,Distance),Distance,Transmission,1.));
                }
        }
        return Field;
    }();
    return Stored;
}

FCoastSample SampleCoast(FVector2D WorldM)
{
    const FVector2D Cell=(WorldM-OriginM-FVector2D(FieldFirstM))/FieldCellM;
    if (Cell.X<0 || Cell.Y<0 || Cell.X>=FieldWidth-1 || Cell.Y>=FieldWidth-1) return {};
    const auto Field=CoastTexels();
    if (Field.IsEmpty()) return {};
    const int32 X=int32(Cell.X), Y=int32(Cell.Y);
    const double U=Cell.X-X, V=Cell.Y-Y;
    const auto* Corner=Field.GetData()+Y*FieldWidth+X;
    const FLinearColor A=Corner[0].GetFloats(), B=Corner[1].GetFloats();
    const FLinearColor C=Corner[FieldWidth].GetFloats(), D=Corner[FieldWidth+1].GetFloats();
    const auto Value=[&](float FLinearColor::*Channel) {
        return FMath::Lerp(FMath::Lerp(double(A.*Channel),double(B.*Channel),U),
                           FMath::Lerp(double(C.*Channel),double(D.*Channel),U),V);
    };
    const auto Slope=[&](float FLinearColor::*Channel) {
        return FVector2D(FMath::Lerp(double(B.*Channel-A.*Channel),double(D.*Channel-C.*Channel),V),
                         FMath::Lerp(double(C.*Channel-A.*Channel),double(D.*Channel-B.*Channel),U))/FieldCellM;
    };
    return {Value(&FLinearColor::R),Value(&FLinearColor::G),Slope(&FLinearColor::G),
        Value(&FLinearColor::B),Slope(&FLinearColor::B),Value(&FLinearColor::A)};
}

TArray<FVector2D> BreakwaterRim(const FBreakwater& Part)
{
    const FVector2D D=(Part.End-Part.Start).GetSafeNormal();
    const FVector2D Offset(-D.Y*Part.Width*.5,D.X*Part.Width*.5);
    return {OriginM+Part.Start+Offset,OriginM+Part.Start-Offset,
            OriginM+Part.End-Offset,OriginM+Part.End+Offset};
}

FStreetCrossing StreetCrossing(int32 Index)
{
    const auto& Boulevard=Roads[1];
    const FVector Target(BoulevardCrossings[Index],0.);
    double Nearest=DBL_MAX;
    FStreetCrossing Cross{BoulevardCrossings[Index],{1.,0.}};
    for (int32 I=1; I<Boulevard.Count; ++I)
    {
        const FVector A(FVector2D(Boulevard.Points[I-1]),0.),B(FVector2D(Boulevard.Points[I]),0.);
        const FVector P=FMath::ClosestPointOnSegment(Target,A,B);
        const double D=FVector::DistSquared(Target,P);
        if (D>=Nearest) continue;
        Nearest=D;
        const FVector Dir=(B-A).GetSafeNormal2D();
        Cross={FVector2D(P),{Dir.Y,-Dir.X}};
    }
    return Cross;
}
}

bool Sailing::InPortWater(FVector2D WorldM, double MarginM)
{
    using namespace Meridian;
    const auto InReach = [MarginM](FVector2D P, FVector2D A, FVector2D B, double Width)
    {
        const FVector2D Leg = B-A;
        const double Along = FMath::Clamp(FVector2D::DotProduct(P-A,Leg)/Leg.SizeSquared(),0.,1.);
        return FVector2D::DistSquared(P,A+Leg*Along) <= FMath::Square(Width+MarginM);
    };
    // Coral Pass light station, its tanker berth and the water inside the last buoy pair.
    if (InReach(WorldM,{439.,-240.},{439.,-90.},55.) ||
        InReach(WorldM,{388.,6.},{435.,-104.},47.)) return true;

    const FVector2D P = WorldM-OriginM;
    for (const auto& Cay : Islands::Cays())
        if (Cay.HasPier() && InReach(P,Cay.Pier()-FVector2D(0.,24.),Cay.Pier()+FVector2D(0.,18.),17.)) return true;
    return false;
}
