#include "SailingMegaIsland.h"
#include "SailingCollection.h"
#include "SailingHandset.h"
#include "SailingLocalization.h"
#include "SailingPortState.h"
#include "SailingWallet.h"

namespace
{
using Sailing::Cargo::EItem;
namespace Loc=Sailing::Localization;
using Sailing::Collection::SurveyPairCredit;
struct FOrder
{
    const TCHAR* Sender;
    const TCHAR* Request;
    const TCHAR* Hint;
    EItem Item;
    int32 Count;
    int32 Reward;
    bool HasItems(int32 InHold) const { return InHold>=Count; }
};
// Indexes are saved. Append new orders rather than reordering shipped ones.
constexpr FOrder Orders[]={
    {TEXT("Rita"),TEXT("Send 3 shore crabs"),TEXT("Try the dry beach above the surf."),EItem::ShoreCrab,3,400},
    {TEXT("Lev"),TEXT("Send 2 pieces of sea glass"),TEXT("Look for glass on sandy beaches."),EItem::SeaGlass,2,700},
    {TEXT("Ina"),TEXT("Send a piece of nacre"),TEXT("Look for finds among coral and rocks."),EItem::Nacre,1,900}
};
enum { PhonePrice=3500, SonarPrice=6000, LaunchPrice=Sailing::Phone::LaunchPrice };

struct FPhoneNote
{
    const TCHAR* Row;
    const TCHAR* Detail;
};

const FPhoneNote* BasePhoneNote(const FSailingPortProgress* Progress,int64 Balance)
{
    static constexpr FPhoneNote FirstFind[]={
        {TEXT("Start the journal · Aim at a beach find and press E"),
         TEXT("Try the sand above the surf on either side of Skipper Cay pier.")},
        {TEXT("First find logged · New types earn credits · Choose 2 Collection"),
         TEXT("Complete collections for bonus credits. Your find stays in the hold.")}
    };
    static constexpr FPhoneNote Sonar{
        TEXT("Sonar available · 3 Store"),
        TEXT("Sonar adds yellow dive contacts to Q Chart.")
    };
    static constexpr FPhoneNote Handset{
        TEXT("Survey Phone available · 3 Store"),
        TEXT("The Survey Phone pays for pairs of one recorded coast type and one underwater type.")
    };
    static constexpr FPhoneNote MoreFinds{
        TEXT("Set bonuses help fund upgrades · 2 Collection"),
        TEXT("Collect different types for set bonuses. Optional upgrades are in 3 Store.")
    };
    const bool bHasSonar=Progress && Progress->bSonar;
    if (!bHasSonar && Balance>=SonarPrice) return &Sonar;
    if (Balance>=PhonePrice) return &Handset;
    const uint32 Journal=Progress ? Progress->FieldJournal : 0;
    if (Progress && Progress->PhoneOrders)
        return !bHasSonar && Journal!=Sailing::Collection::AllowedMask() ? &MoreFinds : nullptr;
    if (bHasSonar || (Progress && Progress->bWorkboat)) return nullptr;
    const int32 Found=FPlatformMath::CountBits(Journal);
    return Found<UE_ARRAY_COUNT(FirstFind) ? &FirstFind[Found] : nullptr;
}

int32 CountItem(const USailingWallet& Wallet,EItem Item)
{
    int32 Count=0;
    for (int32 I=Sailing::Cargo::GearCount; I<Sailing::Cargo::SlotCount; ++I)
        if (Wallet.Slot(I).Item==Item) Count+=Wallet.Slot(I).Count;
    return Count;
}
}

static_assert(UE_ARRAY_COUNT(Orders)==Sailing::Phone::ContactCount);

Sailing::Phone::FTask ASailingMegaIsland::PhoneTask(int32 Index,const USailingWallet& Wallet) const
{
    check(Index>=0 && Index<UE_ARRAY_COUNT(Orders));
    const auto& Order=Orders[Index];
    const bool bDone=Economy && (Economy->State.PhoneOrders & (1<<Index));
    const int32 Found=bDone ? Order.Count : FMath::Min(CountItem(Wallet,Order.Item),Order.Count);
    return {Order.Item,Found,Order.Count,Order.Reward,bDone};
}

FString ASailingMegaIsland::PhoneContact(int32 Index) const
{
    return Index>=0 && Index<UE_ARRAY_COUNT(Orders) ? Loc::String(Orders[Index].Sender) : FString();
}

FString ASailingMegaIsland::PhoneReply(int32 Index,const USailingWallet& Wallet) const
{
    if (Index<0 || Index>=UE_ARRAY_COUNT(Orders)) return Loc::String(TEXT("Number unavailable"));
    if (Economy && (Economy->State.PhoneOrders & (1<<Index)))
        return Loc::String(TEXT("Thanks, I received your parcel!"));
    const auto& Order=Orders[Index];
    return Loc::String(Order.Request)+TEXT(". ")+Loc::String(Order.HasItems(CountItem(Wallet,Order.Item)) ?
        TEXT("You have everything. Send it in Messages.") : Order.Hint);
}

FString ASailingMegaIsland::PhoneHeading(int32 Page) const
{
    const TCHAR* Title=Page==1 ? TEXT("Collection") : Page==2 ? TEXT("Store") : TEXT("Messages");
    return Loc::String(Economy && Economy->State.bSurveyPhone ? TEXT("Survey Phone") : TEXT("Phone")) +
        TEXT(" · ") + Loc::String(Title);
}

TArray<FString> ASailingMegaIsland::PhoneRows(int32 Page,const USailingWallet& Wallet,bool bIncludeSender) const
{
    const FSailingPortProgress* P=Economy ? &Economy->State : nullptr;
    if (Page==2) return {
        P && P->bSurveyPhone ? Loc::String(TEXT("Survey Phone · Owned")) : Loc::Format(TEXT("Survey Phone · {0} · unlock paid field reports"),{PhonePrice}),
        P && P->bSonar ? Loc::String(TEXT("Sonar · Owned · Q Chart")) : Loc::String(TEXT("Fit sonar · 6000")),
        P && P->bWorkboat ? Loc::String(TEXT("Launch · Owned · Shipwright Cay pier")) : Loc::String(TEXT("Buy harbour launch · 9500")),
        Loc::Format(TEXT("Buy full reserve cylinder · {0}"),{Sailing::Cargo::Get(EItem::FullFlask).Buy})
    };
    TArray<FString> Rows;
    if (Page==1)
    {
        using namespace Sailing::Collection;
        const uint32 Mask=P ? P->FieldJournal : 0;
        for (int32 I=0; I<Sets().Num(); ++I)
        {
            const auto& Set=Sets()[I];
            const auto Habitat=EHabitat(I);
            int32 Total=0;
            for (const auto& E : Catalog()) if (E.Habitat==Habitat) ++Total;
            const int32 Found=Count(Mask,Habitat);
            const FString Bonus=Found>=Set.Target ? Loc::String(TEXT("Bonus paid")) :
                Loc::Format(TEXT("{0} credits at {1} types"),{Set.Credit,Set.Target});
            Rows.Add(Loc::Format(TEXT("{0} · {1}/{2} types · {3}"),{Loc::String(Set.Name),Found,Total,Bonus}));
        }
        return Rows;
    }
    const uint32 Journal=P ? P->FieldJournal : 0;
    bool bGuideFirstOrder=!P || P->PhoneOrders==0;
    for (int32 I=0; I<UE_ARRAY_COUNT(Orders); ++I)
    {
        const auto& Order=Orders[I];
        const auto Job=PhoneTask(I,Wallet);
        FString Label=bIncludeSender ? PhoneContact(I)+TEXT(": ") : FString();
        Label+=FString::Printf(TEXT("%s · %d/%d · %s"),
            *Loc::String(Order.Request),Job.Found,Job.Required,
            Job.bSent ? *Loc::String(TEXT("Sent")) : *Loc::Format(TEXT("One-time reward · {0} credits"),{Job.Reward}));
        if (!Job.bSent && bGuideFirstOrder && Order.HasItems(Job.Found))
        {
            Label+=TEXT(" · ")+Loc::String(TEXT("Ready · Select to send"));
            bGuideFirstOrder=false;
        }
        Rows.Add(MoveTemp(Label));
    }
    const int32 Paid=P ? P->PaidSurveyPairs : 0;
    const int32 Ready=Sailing::Collection::SurveyPairs(Journal)-Paid;
    if (!P || !P->bSurveyPhone)
    {
        if (const auto* Note=BasePhoneNote(P,Wallet.Balance())) Rows.Add(Loc::String(Note->Row));
        else Rows.Add(Loc::Format(TEXT("Survey Phone · 1 coast + 1 underwater type · {0} credits"),{SurveyPairCredit}));
    }
    else if (Ready>0)
        Rows.Add(Loc::Format(TEXT("Send field report · Pairs: {0} · {1} credits"),{Ready,Ready*SurveyPairCredit}));
    else
    {
        using namespace Sailing::Collection;
        const int32 Coast=Count(Journal,EHabitat::Coast)-Paid;
        const int32 Sea=Count(Journal,EHabitat::Reef)+Count(Journal,EHabitat::Deep)-Paid;
        Rows.Add(Journal==AllowedMask() ? Loc::String(TEXT("Field reports complete")) :
            Loc::Format(TEXT("Next pair · Unreported types: {0} coast, {1} underwater"),{Coast,Sea}));
    }
    return Rows;
}

FString ASailingMegaIsland::PhoneAction(int32 Page,int32 Index,USailingWallet& Wallet)
{
    LoadEconomy(Wallet);
    auto& P=Economy->State;
    const auto Before=P;
    const int64 Balance=Wallet.Balance();
    TArray<int32> Cargo;
    Wallet.ReadSnapshot(Cargo);
    const auto rollback=[&]
    {
        P=Before;
        Wallet.RestoreSnapshot(Balance,Cargo);
    };
    const auto commit=[&](const TCHAR* Message) -> FString
    {
        if (SaveEconomy(Wallet)) return Message;
        rollback();
        return TEXT("Could not save. Nothing was spent or taken.");
    };
    if (Page==0 && Index==UE_ARRAY_COUNT(Orders))
    {
        if (!P.bSurveyPhone)
        {
            if (const auto* Note=BasePhoneNote(&P,Wallet.Balance())) return Loc::String(Note->Detail);
            return Loc::String(TEXT("A Survey Phone can send field reports."));
        }
        const int32 Pairs=Sailing::Collection::SurveyPairs(P.FieldJournal);
        const int32 Credit=(Pairs-P.PaidSurveyPairs)*SurveyPairCredit;
        if (Credit<=0) return Loc::String(P.FieldJournal==Sailing::Collection::AllowedMask() ?
            TEXT("Field reports complete") : TEXT("Pair a new coast type with a new reef or deep type."));
        if (!Wallet.Credit(Credit)) return TEXT("Wallet limit reached.");
        P.PaidSurveyPairs=Pairs;
        return commit(*Loc::Format(TEXT("Field report sent · +{0} credits"),{Credit}));
    }
    if (Page==0 && Index>=0 && Index<UE_ARRAY_COUNT(Orders))
    {
        const auto& Order=Orders[Index];
        const int32 Bit=1<<Index;
        if (P.PhoneOrders&Bit) return TEXT("This order has already been paid.");
        if (!Order.HasItems(CountItem(Wallet,Order.Item)))
            return P.bSurveyPhone ? Order.Hint : TEXT("Not enough items to send yet.");
        for (int32 Sent=0; Sent<Order.Count; ++Sent)
        {
            if (!Wallet.Take(Wallet.Find(Order.Item))) { rollback(); return TEXT("Items were not sent."); }
        }
        if (!Wallet.Credit(Order.Reward)) { rollback(); return TEXT("Wallet limit reached."); }
        P.PhoneOrders|=Bit;
        return commit(TEXT("Order sent. Credits added."));
    }
    if (Page!=2 || Index<0 || Index>3) return {};
    if (Index==3)
    {
        if (!Wallet.Buy(EItem::FullFlask)) return TEXT("Not enough credits or inventory space.");
        return commit(TEXT("Full reserve cylinder added to inventory."));
    }
    bool& Owned=Index==0 ? P.bSurveyPhone : Index==1 ? P.bSonar : P.bWorkboat;
    if (Owned) return TEXT("Already owned.");
    const int32 Prices[]={PhonePrice,SonarPrice,LaunchPrice};
    if (!Wallet.Spend(Prices[Index])) return TEXT("Not enough credits.");
    Owned=true;
    return commit(Index==0 ? *Loc::String(TEXT("Survey Phone ready. Send field reports in Orders.")) :
                  Index==1 ? *Loc::String(TEXT("Sonar fitted. Open Q and dive at a yellow sonar contact.")) :
                  TEXT("Launch ready. Pick it up at the Shipwright Cay pier."));
}

FString ASailingMegaIsland::PhoneTransaction(const Sailing::Phone::FState& Order,ASailingYachtPawn& Yacht,USailingWallet& Wallet)
{
    using namespace Sailing::Phone;
    LoadEconomy(Wallet);
    auto& P=Economy->State;
    const auto Deal=Order.Pending;
    const auto Offer=PhoneOffer(Deal);
    if (Offer.bSold) return TEXT("Already owned.");
    // The tower has its own influence checks, project construction and save rollback.
    if (Deal>=EDeal::Stake && Deal<=EDeal::Penthouse)
        return ServiceAction(EMeridianService::Tower,3+int32(Deal)-int32(EDeal::Stake),Yacht,Wallet);
    if (Deal==EDeal::Launch && !Offer.bUpgrade) return PhoneAction(2,2,Wallet);
    const auto Before=P;
    const int32 Amount=Deal<=EDeal::Send ? Order.Amount : Offer.Price;
    if (Amount<=0) return TEXT("Enter an amount");
    const bool bWithdraw=Deal==EDeal::Withdraw;
    if (bWithdraw)
    {
        if (P.Savings<Amount) return TEXT("Not enough credits.");
        if (!Wallet.Credit(Amount)) return TEXT("Wallet limit reached.");
        P.Savings-=Amount;
    }
    else
    {
        if (Deal==EDeal::Send && (Order.Recipient<0 || Order.Recipient>=ContactCount)) return {};
        if ((Deal==EDeal::Deposit && P.Savings>MAX_int64-Amount) ||
            (Deal==EDeal::Send && P.ContactTransfers.IsValidIndex(Order.Recipient) &&
             P.ContactTransfers[Order.Recipient]>MAX_int64-Amount)) return TEXT("Wallet limit reached.");
        if (!Wallet.Spend(Amount)) return TEXT("Not enough credits.");
        if (Deal==EDeal::Deposit) P.Savings+=Amount;
        else if (Deal==EDeal::Send)
        {
            P.ContactTransfers.SetNumZeroed(ContactCount);
            P.ContactTransfers[Order.Recipient]+=Amount;
        }
        else if (Deal==EDeal::Tank) P.bExtendedTank=true;
        else if (Offer.bUpgrade) P.EngineKits|=1<<(int32(Deal)-int32(EDeal::Car));
        else if (Deal==EDeal::Car) P.bCar=true;
        else if (Deal==EDeal::Buggy) P.bBuggy=true;
        else if (Deal==EDeal::Offroad) P.bOffroad=true;
    }
    if (!SaveEconomy(Wallet))
    {
        P=Before;
        if (bWithdraw) Wallet.Spend(Amount);
        else Wallet.Credit(Amount);
        return TEXT("Could not save. Nothing was spent or taken.");
    }
    if (Deal<=EDeal::Send) return TEXT("Transfer complete");
    if (Deal==EDeal::Tank) return TEXT("Tank fitted · 50% more air");
    return Offer.bUpgrade ? TEXT("Engine tuned · +15%") : TEXT("Registered · Collect at the garage");
}
