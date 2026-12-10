#include "SailingArchipelago.h"

namespace Sailing::Islands
{
using E = EMeridianService;

static const FCay Survey[] = {
    {TEXT("Skipper Cay"), {-265,-490}, {82,61}, 9, .8, E::Port},
    {TEXT("Tern Key"), {-809,-546}, {58,31}, 4, 2.6, E::None},
    {TEXT("Copper Cay"), {-526,-665}, {71,46}, 14, 4.4, E::Market},
    {TEXT("Shipwright Cay"), {32,-527}, {93,65}, 11, 1.3, E::Yard},
    {TEXT("Pelican Key"), {341,-639}, {71,32}, 5, 3.6, E::None},
    {TEXT("Glass Cay"), {744,-725}, {112,81}, 19, 2.1, E::Gallery, TEXT("Sky_London"), {37,43,137}},
    {TEXT("Lime Key"), {-850,-260}, {73,50}, 12, 4.9, E::None},
    {TEXT("Marigold Cay"), {-559,-303}, {62,77}, 21, 1.7, E::Lounge},
    {TEXT("Sand Dollar"), {-80,-269}, {58,32}, 3, 5.6, E::None},
    {TEXT("Needle Reef"), {207,-325}, {51,68}, 25, .3, E::None},
    {TEXT("Mangrove Key"), {468,-312}, {77,44}, 4, 3.2, E::Market},
    {TEXT("Whitecap Cay"), {838,-225}, {56,81}, 18, 6.0, E::None},
    {TEXT("Juniper Cay"), {-688,-36}, {86,47}, 12, .5, E::None},
    {TEXT("Lantern Cay"), {-389,-103}, {70,72}, 8, 3.8, E::Port},
    {TEXT("Plaza Cay"), {-650,-790}, {109,85}, 11, 5.2, E::Lounge, TEXT("Sky_Meridian_Plaza"), {47,42,57}},
    {TEXT("Heron Bank"), {177,-58}, {52,35}, 3, 2.8, E::None},
    {TEXT("Mango Cay"), {529,-35}, {74,62}, 13, 1.4, E::Garage},
    {TEXT("Kite Cay"), {828,89}, {57,36}, 7, 4.6, E::Gallery},
    {TEXT("Ochre Key"), {-841,218}, {46,84}, 23, 2.3, E::None},
    {TEXT("Conch Cay"), {-544,209}, {87,55}, 10, 4.1, E::Market},
    {TEXT("Driftwood Key"), {-303,269}, {59,36}, 4, 1.1, E::None},
    {TEXT("Saffron Cay"), {42,241}, {66,84}, 17, 5.7, E::None},
    {TEXT("Palmers Key"), {349,204}, {78,48}, 6, 3.5, E::Yard},
    {TEXT("Petrel Cay"), {655,313}, {74,40}, 16, .6, E::None},
    {TEXT("Moon Shell"), {-736,500}, {101,48}, 6, 5.1, E::None},
    {TEXT("Orchid Cay"), {-428,565}, {64,75}, 15, 2.5, E::Gallery},
    {TEXT("Signal Cay"), {-110,570}, {71,53}, 22, 4.8, E::Tower, TEXT("Sky_Pinnacle"), {17,17,178}},
    {TEXT("Pearl Cay"), {258,502}, {72,66}, 9, 1.9, E::Port},
    {TEXT("Shearwater Key"), {792,601}, {61,49}, 13, 3.9, E::None},
    {TEXT("Amber Bank"), {-778,805}, {79,37}, 4, 1.6, E::None},
    {TEXT("Compass Cay"), {-336,816}, {93,57}, 20, 5.5, E::Market},
    {TEXT("Buttonwood Key"), {70,822}, {59,74}, 12, 3.1, E::None},
    {TEXT("Windward Crown"), {493,766}, {103,61}, 26, .9, E::Lounge}
};
static_assert(UE_ARRAY_COUNT(Survey)+7==40); // Six placed cays and the surveyed volcano.

TConstArrayView<FCay> Cays() { return Survey; }

const FCay& FirstStop(E Service)
{
    for (const auto& Cay : Survey) if (Cay.Service==Service) return Cay;
    checkNoEntry();
    return Survey[0];
}

const TCHAR* ServiceTitle(E Service)
{
    static constexpr const TCHAR* Names[]={TEXT("Harbour office"),TEXT("Boatyard"),TEXT("Passage Gallery"),
        TEXT("Quay Lounge"),TEXT("Island Garage"),TEXT("Survey station"),TEXT("Island market")};
    return Service==E::None ? TEXT("") : Names[uint8(Service)];
}

const FCay& NearestPier(FVector2D Local)
{
    const FCay* Nearest=&Survey[0];
    double Best=DBL_MAX;
    for (const auto& Cay : Survey)
    {
        if (!Cay.HasPier()) continue;
        const double D=FVector2D::DistSquared(Local,Cay.Pier());
        if (D<Best) { Nearest=&Cay; Best=D; }
    }
    return *Nearest;
}

FVector2D ExpeditionBerth() { return FirstStop(E::Yard).Pier()+FVector2D(-33.,-10.); }

bool NearPort(FVector2D Local,double Radius)
{
    for (const auto& Cay : Survey)
        if (Cay.Service==E::Port && FVector2D::DistSquared(Local,Cay.Pier())<FMath::Square(Radius)) return true;
    return false;
}

double FCay::ShoreScale(double A) const
{
    return 1.+.16*FMath::Sin(3.*A+Phase)+.095*FMath::Cos(2.*A-Phase)
        +.065*FMath::Sin(5.*A+2.*Phase)+.032*FMath::Cos(9.*A-Phase);
}

FVector2D FCay::Rim(double Angle,double Offshore) const
{
    const double Scale=ShoreScale(Angle)*(1.+Offshore/Radii.GetMin());
    return Centre+Scale*FVector2D(Radii.X*FMath::Cos(Angle),Radii.Y*FMath::Sin(Angle));
}

double FCay::Distance(FVector2D Local) const
{
    const FVector2D UV=(Local-Centre)/Radii;
    return (UV.Size()/ShoreScale(FMath::Atan2(UV.Y,UV.X))-1.)*Radii.GetMin();
}

double FCay::Height(FVector2D Local,double D) const
{
    if (D>=0.) return -FMath::Min(36.,D*(.13+.32*FMath::SmoothStep(1.,30.,D)));
    const FVector2D UV=(Local-Centre)/Radii;
    const double Inland=FMath::Clamp(-D/Radii.GetMin(),0.,1.);
    const double Ridge=.72+.21*FMath::Sin(4.*UV.X+Phase)*FMath::Cos(3.*UV.Y-Phase)
        +.10*FMath::Sin(8.*UV.Y+3.*UV.X);
    return .17*FMath::Min(-D,5.)+Rise*Inland*Inland*Ridge;
}

FVector2D FCay::Pier() const { return Rim(-UE_HALF_PI)-FVector2D(0,24.); }

FVector FCay::Counter() const
{
    const FVector2D Spot=Rim(-UE_HALF_PI)+FVector2D(2.9,12.5);
    return FVector(Spot,Height(Spot,Distance(Spot)));
}

FVector2D FCay::TowerHeights() const
{
    FVector2D Range(DBL_MAX,-DBL_MAX);
    for (double X : {-.5,0.,.5})
        for (double Y : {-.5,0.,.5})
        {
            const FVector2D P=Centre+FVector2D(X*TowerSize.X,Y*TowerSize.Y);
            const double Z=Height(P,Distance(P));
            Range.X=FMath::Min(Range.X,Z);
            Range.Y=FMath::Max(Range.Y,Z);
        }
    return Range;
}
}
