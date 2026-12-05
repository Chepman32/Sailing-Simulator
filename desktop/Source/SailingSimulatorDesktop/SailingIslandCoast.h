#pragma once

#include "CoreMinimal.h"
#include "Math/Float16Color.h"

namespace Sailing::Meridian
{
struct FBreakwater { FVector2D Start, End; double Width; };
struct FRoad { const TCHAR* Name; const FVector* Points; int32 Count; double Width; bool bWalk, bLoop; };
struct FBuilding { const TCHAR* Id; FVector2D Center, Size; double Height; int32 Floors; const TCHAR* SkylineMesh = nullptr; };
struct FPlaza { FVector2D Center, Size; double Height; };
struct FPlace { const TCHAR* Name; FVector2D Position; };

#include "MegaIslandLayout.inl"

inline FVector2D ChannelBuoy(int32 Row, double Side)
{
    return {-258. - Row*1.8 + Side*25., -544. - Row*21.};
}

inline const FVector2D BoulevardCrossings[]={{123.,-86.},{115.,38.}};
inline bool PedestrianGreen(int32 Crossing,double Time) { return FMath::Fmod(Time+Crossing*11.,26.)<8.; }
struct FStreetCrossing { FVector2D Centre, Across; };
FStreetCrossing StreetCrossing(int32 Index);

struct FCoastSample
{
    double GroundM = -25.;
    double DistanceM = 1000.;
    FVector2D CoastSlope = FVector2D::ZeroVector;
    double Transmission = 1.;
    FVector2D TransmissionSlope = FVector2D::ZeroVector;
    double Coverage = 0.;
};

TConstArrayView<FFloat16Color> CoastTexels();
FCoastSample SampleCoast(FVector2D WorldM);
TArray<FVector2D> BreakwaterRim(const FBreakwater& Part);

inline FVector At(FVector2D Local, double Height = 0) { return FVector(OriginM + Local,Height)*100.; }
inline FVector At(const FVector& Local) { return At(FVector2D(Local),Local.Z); }
inline FVector2D LocalXY(FVector WorldCm) { return FVector2D(WorldCm)*.01-OriginM; }
}

namespace Sailing
{
// Port basins and their final navigable approaches, in world metres.
bool InPortWater(FVector2D WorldM, double MarginM = 0.);
}
