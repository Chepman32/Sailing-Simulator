#pragma once

#include "CoreMinimal.h"
#include "SailingPortState.h"

namespace Sailing::Balance
{
// Phone, garage and yard must quote and charge the same amount.
inline constexpr int32 PhonePrice=2800;
inline constexpr int32 SonarPrice=5200;
inline constexpr int32 LaunchPrice=9500;
inline constexpr int32 TankPrice=2200;
inline constexpr int32 CarPrice=5500;
inline constexpr int32 BuggyPrice=10500;
inline constexpr int32 OffroadPrice=19000;
inline constexpr int32 TraversalPrice=4800;
inline constexpr int32 DronePrice=14500;
inline constexpr int32 SubPrice=29500;
inline constexpr int32 DroneInfluence=8;
inline constexpr int32 SubInfluence=16;
inline constexpr int32 ShipPrices[]={65000,90000};
inline constexpr int32 ShipInfluence[]={30,60};
inline constexpr int32 AuctionPrice=320;

// Outpost order: Long Cay, Cloud Head, East Cay, Outer Cay. Cloud Head
// is further from the starting harbour than East Cay.
inline constexpr int32 DeliveryRewards[]={3200,5400,4400,6800};
inline constexpr int32 DeliveryParSeconds[]={260,460,370,580};
inline constexpr int32 FirstDeliveryBonus=750;
inline constexpr int32 CacheRewards[]={2200,2900,2600,3300};
inline constexpr int32 GalleryReward=5500;
inline constexpr int32 ExpeditionRewards[]={6000,9500,13500,20000};
inline constexpr int32 RaceFirst=1250;
inline constexpr int32 RaceRecord=700;
inline constexpr int32 RaceFinish=400;

inline int32 DeliveryPay(int32 Route,bool bFirst,double Elapsed)
{
    const double Par=DeliveryParSeconds[Route];
    const double Bonus=.20*(1.-FMath::SmoothStep(Par,Par*2.,Elapsed));
    return FMath::RoundToInt(DeliveryRewards[Route]*(1.+Bonus))+(bFirst ? FirstDeliveryBonus : 0);
}

// A licence pays for its own route. Properties and research pay once per
// portfolio interval, even before the player starts their first trade line.
inline constexpr int32 PayoutSeconds=360;
inline constexpr int32 CaptainPrice=1500;
inline constexpr int32 CrewPrices[]={3100,3700,4300};
inline constexpr int32 LicencePrices[]={2900,3900,3400,4400};
inline constexpr int32 RouteIncome[]={260,330,290,340};
inline constexpr int32 ProjectPrices[]={2400,3300,4000};
inline constexpr int32 ProjectInfluence[]={12,35,60};
inline constexpr int32 ProjectIncome[]={60,90,110};
inline constexpr int32 StakePrices[]={4400,4900,5200,5500};
inline constexpr int32 StakeIncome[]={120,120,150,150};
inline constexpr int32 StakeInfluence=35;
inline constexpr int32 ResortPrice=12500;
inline constexpr int32 ResortInfluence=55;
inline constexpr int32 ResortIncome=380;
inline constexpr int32 PenthousePrice=100000;
inline constexpr int32 PenthouseInfluence=80;

// Reduce the quote at the point of sale. These are permanent milestones,
// not cash rewards, so reloading and switching goals cannot mint credits.
inline constexpr int32 ChapterDiscount=6000;
inline constexpr int32 ProjectDiscount=10000;
inline constexpr int32 ResortDiscount=10000;
inline int32 RefitQuote(const FSailingPortProgress& P)
{
    return ShipPrices[1]-P.SurveyChapter*ChapterDiscount;
}

inline int32 HomeQuote(const FSailingPortProgress& P)
{
    return PenthousePrice-P.ProjectStage*ProjectDiscount-(P.bResort ? ResortDiscount : 0);
}

inline int32 InvestmentIncome(const FSailingPortProgress& P)
{
    int32 Income=P.bResort ? ResortIncome : 0;
    for (int32 I=0; I<P.CompanyShares; ++I) Income+=StakeIncome[I];
    for (int32 I=0; I<P.ProjectStage; ++I) Income+=ProjectIncome[I];
    return Income;
}

inline int32 PassiveIncome(const FSailingPortProgress& P)
{
    int32 Income=InvestmentIncome(P);
    if (P.Route!=INDEX_NONE) Income+=RouteIncome[P.Route];
    for (const auto& Line : P.AdditionalLines) Income+=RouteIncome[Line.Destination];
    return Income;
}

inline double NextPaymentIn(const FSailingPortProgress& P)
{
    double Due=P.NextInvestmentPayout>0. ? P.NextInvestmentPayout : DBL_MAX;
    if (P.Route!=INDEX_NONE) Due=FMath::Min(Due,P.NextRoutePayout);
    for (const auto& Line : P.AdditionalLines) Due=FMath::Min(Due,Line.Due);
    return Due==DBL_MAX ? 0. : FMath::Max(0.,Due-P.Clock);
}
}
