#include "SailingMissionGuide.h"
#include "SailingExplorer.h"
#include "SailingLocalization.h"
#include "SailingMegaIsland.h"
#include "SailingOrderTarget.h"
#include "SailingPlayerController.h"
#include "SailingPortBalance.h"
#include "SailingPortMissions.h"
#include "SailingTrial.h"
#include "SailingWallet.h"

namespace Sailing::Missions
{
namespace Loc=Sailing::Localization;

int32 NearestCache(const ASailingYachtPawn& Yacht)
{
    const auto* City=Yacht.Meridian();
    if (!City || !City->HasSonar()) return INDEX_NONE;
    double Best=DBL_MAX;
    int32 Index=INDEX_NONE;
    for (int32 I=0; I<UE_ARRAY_COUNT(Balance::CacheRewards); ++I)
        if (const auto Site=City->SurveyLocation(I))
        {
            const double D=FVector::DistSquared(*Site,Yacht.WorldFocus());
            if (D<Best) { Best=D; Index=I; }
        }
    return Index;
}

TOptional<FTarget> Target(const ASailingYachtPawn& Yacht,ESailingMission Kind,int32 Index)
{
    const auto* City=Yacht.Meridian();
    if (!City || Index<0) return {};
    const auto& P=City->PhoneAccount();
    if (Kind==ESailingMission::Delivery && P.Active==Index)
    {
        if (P.CanClaim() && AtHarbour(Yacht)) return {};
        if (P.Trip==EPortTrip::ObjectiveMet || P.CanClaim())
            return FTarget{NearestHarbourM(Yacht),Loc::String(TEXT("Return to port"))};
        if (P.Trip==EPortTrip::Accepted && !P.bDepartingFromMarina && !AtHarbour(Yacht))
            return FTarget{NearestHarbourM(Yacht),Loc::String(TEXT("Load at the pier"))};
        if (const auto Site=City->ContractLocation())
            return FTarget{*Site,Loc::Format(TEXT("{0} · Slow down and press E"),{Loc::String(Meridian::Outposts[Index].Name)})};
    }
    if (Kind==ESailingMission::Research && P.SurveyChapter==Index)
    {
        if (const auto Site=City->ResearchLocation()) return FTarget{*Site,SurveyTitle(Index)};
    }
    if (Kind==ESailingMission::Cache)
    {
        if (const auto Site=City->SurveyLocation(Index))
            return FTarget{FVector2D(*Site)*.01,Loc::String(TEXT("Dive to the yellow crate · E")),Site->Z*.01};
    }
    if (Kind==ESailingMission::Order && Index<Phone::ContactCount)
    {
        const auto* PC=Cast<ASailingPlayerController>(Yacht.GetController());
        if (!PC) return {};
        const auto Task=City->PhoneTask(Index,PC->Wallet());
        if (Task.bSent || Task.Found>=Task.Required) return {};
        if (const auto Match=OrderTarget(Yacht,Task.Item))
        {
            const auto Name=Loc::String(Cargo::Get(Task.Item).Name);
            const auto Label=Match->bShop ? Loc::Format(TEXT("Market · Tab → 2 · {0}"),{Name}) :
                Match->bArea ? Loc::String(TEXT("Look for crabs on this beach")) : Loc::Format(TEXT("{0} · Pick up with E"),{Name});
            return FTarget{FVector2D(Match->PositionCm)*.01,Label,Match->PositionCm.Z*.01};
        }
    }
    return {};
}
}

void ASailingPlayerController::UseMission(int32 Index,ASailingYachtPawn& Yacht,USailingWallet& Bag)
{
    using namespace Sailing::Missions;
    using namespace Sailing::Phone;
    auto* Island=Yacht.Meridian();
    if (!Island) return;
    const auto& P=Island->PhoneAccount();
    auto& Practice=Handset.Practice;
    const auto Follow=[&](ESailingMission Kind,int32 Id)
    {
        if (const auto Site=Target(Yacht,Kind,Id))
        {
            Chart.SetMission(Site->PositionM,Site->Title,Yacht,Kind,Id,Site->ElevationM);
            ClosePanel();
            Notice(Site->Title);
        }
    };
    Handset.Feedback.Reset();
    if (Index==0)
    {
        const auto Trial=Practice.Available(P.LocalAwards);
        if (Trial==ETrial::None)
        {
            const auto& Cay=Sailing::Islands::FirstStop(EMeridianService::Garage);
            SelectApp(EApp::Map);
            Chart.SetMission(Sailing::Meridian::OriginM+Cay.Pier(),Loc::String(Cay.Name),Yacht,ESailingMission::Service);
        }
        else if (Trial==Practice.Active && Trial!=ETrial::Photo)
            Practice.Begin(ETrial::None);
        else
        {
            Practice.Begin(Trial);
            if (Trial==ETrial::Photo) SelectApp(EApp::Camera);
            else { ClosePanel(); Notice(Instructions(Trial)); }
        }
        return;
    }
    if (Index==1)
    {
        const bool Claim=P.CanClaim() && AtHarbour(Yacht);
        if (P.Active==INDEX_NONE || Claim)
            Handset.Feedback=Loc::String(Island->ServiceAction(EMeridianService::Port,Claim ? PhoneClaim : PhoneAccept,Yacht,Bag));
        if (Claim || P.Active==INDEX_NONE) return;
        Follow(ESailingMission::Delivery,P.Active);
    }
    else if (Index==2 && P.SurveyChapter<UE_ARRAY_COUNT(Sailing::Balance::ExpeditionRewards))
    {
        const bool NeedsSub=P.SurveyChapter%2!=0;
        if (P.SurveyStage==0 && !(NeedsSub ? P.bSubmersible : P.bDrone))
        {
            const auto& Yard=Sailing::Islands::FirstStop(EMeridianService::Yard);
            SelectApp(EApp::Map);
            Chart.SetMission(Sailing::Meridian::OriginM+Yard.Pier(),Loc::String(Yard.Name),Yacht,ESailingMission::Service);
            return;
        }
        if (P.SurveyStage!=1)
            Handset.Feedback=Loc::String(Island->ServiceAction(EMeridianService::Tower,P.SurveyStage==2 ? PhoneClaim : PhoneAccept,Yacht,Bag));
        if (P.SurveyStage==1) Follow(ESailingMission::Research,P.SurveyChapter);
    }
    else if (Index==3)
    {
        if (!P.bSonar)
        {
            SelectApp(EApp::Store);
            Handset.Focus=FName(TEXT("PhoneAction"),2);
            return;
        }
        Follow(ESailingMission::Cache,NearestCache(Yacht));
    }
}
