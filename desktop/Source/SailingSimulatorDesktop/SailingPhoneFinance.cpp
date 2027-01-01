#include "SailingPhoneFinance.h"

#include "SailingCollection.h"
#include "SailingMegaIsland.h"
#include "SailingPortBalance.h"
#include "SailingPortState.h"
#include "SailingWallet.h"

namespace Sailing::Phone
{
FFinancePlan::FFinancePlan(const ASailingMegaIsland& City,const USailingWallet& Wallet)
{
    const auto& P=City.PhoneAccount();
    const auto Ready=[&](int32 Index,int32 Reward)
    {
        if (ReadyOrder.IsNone()) ReadyOrder=FName(TEXT("PhoneAction"),Index+1);
        ReadyCredits+=Reward;
    };
    for (int32 I=0; I<ContactCount; ++I)
    {
        const auto Order=City.PhoneTask(I,Wallet);
        if (!Order.bSent && Order.Found==Order.Required) Ready(I,Order.Reward);
    }
    const int32 Unpaid=Collection::SurveyPairs(P.FieldJournal)-P.PaidSurveyPairs;
    if (P.bSurveyPhone && Unpaid>0) Ready(ContactCount,Unpaid*Collection::SurveyPairCredit);

    struct FRow
    {
        FOffer Offer;
        EApp App;
        FName Key;
        FName Button;
        EMeridianService Service=EMeridianService::None;
        const TCHAR* Requirement=nullptr;
    };
    TArray<FRow,TInlineAllocator<15>> Rows;
    // Save stable item keys, never localised labels, row numbers or EDeal ordinals.
    if (!P.bSurveyPhone) Rows.Add({{TEXT("Survey Phone"),Balance::PhonePrice},EApp::Store,TEXT("SurveyPhone"),FName(TEXT("PhoneAction"),1)});
    if (!P.bSonar) Rows.Add({{TEXT("Sonar"),Balance::SonarPrice},EApp::Store,TEXT("Sonar"),FName(TEXT("PhoneAction"),2)});
    static constexpr struct { EDeal Deal; const TCHAR* Key; } Deals[]={
        {EDeal::Tank,TEXT("Tank")},{EDeal::Car,TEXT("SportsCar")},{EDeal::Buggy,TEXT("Buggy")},
        {EDeal::Offroad,TEXT("Offroad")},{EDeal::Launch,TEXT("Launch")},{EDeal::Stake,TEXT("Stake")},
        {EDeal::Resort,TEXT("Resort")},{EDeal::Penthouse,TEXT("Penthouse")}
    };
    for (const auto& [Deal,Key] : Deals)
    {
        const auto Offer=City.PhoneOffer(Deal);
        const auto App=Deal==EDeal::Tank ? EApp::Market : Deal>=EDeal::Car ? EApp::Transport : EApp::Finance;
        if (!Offer.bSold) Rows.Add({Offer,App,Key,DealButton(Deal)});
    }
    // Include missing prerequisites in a ship goal. The yard still charges
    // each stage separately, so a launch purchase reduces the target too.
    using namespace Sailing::Balance;
    if (!P.bTraversalKit)
        Rows.Add({{TEXT("Grapple & glider"),TraversalPrice},EApp::Map,TEXT("TraversalKit"),NAME_None,EMeridianService::Gallery});
    if (!P.bDrone)
        Rows.Add({{TEXT("Survey drone"),DronePrice,false,false,DroneInfluence},EApp::Map,TEXT("SurveyDrone"),NAME_None,EMeridianService::Yard});
    if (!P.bSubmersible)
        Rows.Add({{TEXT("Research submersible"),SubPrice,false,false,SubInfluence},EApp::Map,TEXT("ResearchSub"),NAME_None,EMeridianService::Yard});
    const int32 Launch=P.bWorkboat ? 0 : LaunchPrice;
    const int32 Vessel=P.ExpeditionTier ? 0 : ShipPrices[0];
    if (P.ExpeditionTier<1)
        Rows.Add({{TEXT("Expedition vessel"),Launch+Vessel,false,false,ShipInfluence[0]},EApp::Map,TEXT("Expedition"),NAME_None,
                  EMeridianService::Yard,Launch ? TEXT("Includes launch") : nullptr});
    if (P.ExpeditionTier<2)
        Rows.Add({{TEXT("Meridian megayacht"),Launch+Vessel+RefitQuote(P),false,false,ShipInfluence[1]},EApp::Map,TEXT("Megayacht"),NAME_None,
                  EMeridianService::Yard,Launch ? TEXT("Includes launch & ship") :
                  Vessel ? TEXT("Includes expedition ship") : TEXT("Dock with deck clear")});
    if (Rows.IsEmpty()) return;
    Rows.Sort([](const FRow& A,const FRow& B){return A.Offer.Price<B.Offer.Price;});
    // A tune replaces its vehicle on the same row. Other purchases may
    // change the order of the list, but should not change a pinned goal.
    const int32 Index=FMath::Max(0,Rows.IndexOfByPredicate([&P](const FRow& Row){return Row.Key==P.SavingsGoal;}));
    Id=Rows[Index].Key;
    Goal=Rows[Index].Offer;
    Destination=Rows[Index].App;
    Focus=Rows[Index].Button;
    Service=Rows[Index].Service;
    Requirement=Rows[Index].Requirement;
    if (Rows.Num()>1)
    {
        Previous=Rows[(Index+Rows.Num()-1)%Rows.Num()].Key;
        Next=Rows[(Index+1)%Rows.Num()].Key;
    }
}
}
