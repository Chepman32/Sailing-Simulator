#pragma once

#include "CoreMinimal.h"
#include "SailingArchipelago.generated.h"

UENUM()
enum class EMeridianService : uint8 { Port, Yard, Gallery, Lounge, Garage, Tower, Market, None };

namespace Sailing::Islands
{
// Centres and shore geometry are in metres relative to the coastal survey origin.
struct FCay
{
    const TCHAR* Name;
    FVector2D Centre;
    FVector2D Radii;
    double Rise, Phase;
    EMeridianService Service;
    const TCHAR* TowerMesh=nullptr;
    FVector TowerSize=FVector::ZeroVector;

    double ShoreScale(double Angle) const;
    FVector2D Rim(double Angle, double Offshore=0.) const;
    double Distance(FVector2D Local) const;
    double Height(FVector2D Local, double Offshore) const;
    FVector2D Pier() const;
    FVector Counter() const;
    FVector2D TowerHeights() const;
    bool HasPier() const { return Service!=EMeridianService::None; }
};

TConstArrayView<FCay> Cays();
const FCay& FirstStop(EMeridianService Service);
const TCHAR* ServiceTitle(EMeridianService Service);
const FCay& NearestPier(FVector2D Local);
FVector2D ExpeditionBerth();
bool NearPort(FVector2D Local,double Radius);
inline constexpr double PierHalfWidth=1.7;
inline constexpr double PierHalfLength=11.;
inline constexpr double YardPierReach=54.;
inline constexpr double PierThickness=.26;
inline constexpr double LandmarkDrawDistanceM=1100.;
}
