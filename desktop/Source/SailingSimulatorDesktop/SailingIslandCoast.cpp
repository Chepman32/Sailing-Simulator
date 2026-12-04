#include "SailingIslandCoast.h"

#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace Sailing::Meridian
{
TConstArrayView<FFloat16Color> CoastTexels()
{
    static const TArray<FFloat16Color> Stored=[] {
        TArray<uint8> Bytes;
        TArray<FFloat16Color> Field;
        const FString Path = FPaths::ProjectContentDir()/TEXT("MegaIsland/Data/CoastField.rgba16");
        constexpr int32 Count = FieldWidth*FieldWidth;
        if (FFileHelper::LoadFileToArray(Bytes,*Path) && Bytes.Num() == Count*sizeof(FFloat16Color))
        {
            Field.SetNumUninitialized(Count);
            FMemory::Memcpy(Field.GetData(),Bytes.GetData(),Bytes.Num());
        }
        else UE_LOG(LogTemp, Error, TEXT("Meridian Island coastal field is missing or corrupt: %s"),*Path);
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
    const auto InBox = [&](double W, double E, double S, double N)
    {
        return P.X >= W-MarginM && P.X <= E+MarginM && P.Y >= S-MarginM && P.Y <= N+MarginM;
    };
    // Enclose both breakwaters, the pontoons and the independently dredged cargo dock.
    if (InBox(Breakwaters[0].Start.X,Breakwaters[1].End.X,Breakwaters[0].End.Y,QuayV+4.) ||
        InBox(-120.,120.,-553.,-380.)) return true;
    if (InReach(P,{0.,-630.},{0.,-535.},68.)) return true;
    // Only the final buoyed legs are port waters. The route originates offshore.
    return InReach(P,Approach[4],Approach[5],37.) || InReach(P,Approach[5],Approach[6],37.);
}
