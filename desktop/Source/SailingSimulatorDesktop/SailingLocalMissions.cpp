#include "SailingLocalMissions.h"
#include "SailingLocalization.h"
#include "SailingMegaIsland.h"
#include "SailingPortState.h"
#include "SailingTrial.h"
#include "SailingWallet.h"

namespace Sailing::Missions
{
namespace Loc=Sailing::Localization;

int32 Reward(ETrial Trial)
{
    switch (Trial)
    {
    case ETrial::Photo: return PhotoReward;
    case ETrial::Helm: return HelmReward;
    case ETrial::Dive: return DiveReward;
    default: return 0;
    }
}

FString Title(ETrial Trial)
{
    switch (Trial)
    {
    case ETrial::Photo: return Loc::String(TEXT("Logbook photo"));
    case ETrial::Helm: return Loc::String(TEXT("Sea trial"));
    case ETrial::Dive: return Loc::String(TEXT("Check the regulator"));
    default: return Loc::String(TEXT("Sea trials complete"));
    }
}

FString Instructions(ETrial Trial)
{
    switch (Trial)
    {
    case ETrial::Photo: return Loc::String(TEXT("Take a photo here. Aim with WASD and press Space to save it."));
    case ETrial::Helm: return Loc::String(TEXT("At the wheel, sail 250 m in any direction. W starts the engine."));
    case ETrial::Dive: return Loc::String(TEXT("Swim off the deck (T). Hold C to dive to 3 m, Space to surface."));
    default: return Loc::String(TEXT("All three paid. Visit the garage on Mango Cay for a race."));
    }
}

ETrial FPractice::Available(uint8 Completed,bool Next) const
{
    const int32 Count=int32(ETrial::None);
    for (int32 I=0; I<Count; ++I)
    {
        const auto Trial=ETrial((int32(Choice)+I+int32(Next))%Count);
        if (!(Completed&AwardBit(Trial))) return Trial;
    }
    return ETrial::None;
}

void FPractice::Begin(ETrial Trial)
{
    Active=Trial;
    if (Trial!=ETrial::None) Choice=Trial;
    bSubmerged=false;
    Meters=0.;
    Previous.Reset();
}

bool FPractice::Advance(float Seconds,FVector2D PositionM,bool AtHelm,bool Swimming,float DepthM)
{
    if (Active==ETrial::Dive)
    {
        // Only credit a complete dive and ascent in the water, never a return-to-helm shortcut.
        if (!Swimming) bSubmerged=false;
        else if (DepthM>=TrialDepthM) bSubmerged=true;
        return bSubmerged && DepthM<=0.f;
    }
    if (Active!=ETrial::Helm) return false;
    if (!AtHelm) { Previous.Reset(); return false; }
    if (Previous && Seconds>0.f)
    {
        const double Travel=FVector2D::Distance(PositionM,*Previous);
        // Reject discontinuities and bobbing alongside the pier.
        if (Travel>=Seconds && Travel<=Seconds*30.+.4) Meters+=Travel;
    }
    Previous=PositionM;
    return Meters>=TrialMeters;
}

FString FPractice::Progress() const
{
    if (Active==ETrial::Helm)
        return Loc::Format(TEXT("Sea trial · {0} / 250 m · W at the helm"),{FMath::FloorToInt(Meters)});
    if (Active==ETrial::Dive)
        return Loc::String(bSubmerged ? TEXT("Depth reached · Hold Space to surface") : TEXT("Swim in open water · C to dive to 3 m"));
    return Instructions(Active);
}

FString FPractice::Finish(ASailingYachtPawn& Yacht,USailingWallet& Wallet)
{
    auto* Island=Yacht.Meridian();
    const ETrial Trial=Active;
    Begin(ETrial::None);
    if (!Island || !Island->AwardPractice(Wallet,uint8(Trial)))
        return Loc::String(TEXT("Could not save. Try the mission again."));
    return Loc::Format(TEXT("{0} · Complete · +{1} credits"),{Title(Trial),Reward(Trial)});
}
}

bool ASailingMegaIsland::AwardPractice(USailingWallet& Wallet,uint8 TrialId)
{
    using namespace Sailing::Missions;
    LoadEconomy(Wallet);
    auto& Awards=Economy->State.LocalAwards;
    const auto Trial=ETrial(TrialId);
    const uint8 Bit=AwardBit(Trial);
    const auto Before=Wallet.Checkpoint();
    if (!Bit || (Awards&Bit) || !Wallet.Credit(Reward(Trial),ESailingFlow::Port)) return false;
    Awards|=Bit;
    if (SaveEconomy(Wallet)) return true;
    Awards&=~Bit;
    Wallet.RestoreBalance(Before);
    return false;
}
