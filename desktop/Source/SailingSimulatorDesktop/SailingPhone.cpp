#include "SailingMegaIsland.h"
#include "SailingCollection.h"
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
};
// Indexes are saved. Append new orders rather than reordering shipped ones.
constexpr FOrder Orders[]={
    {TEXT("Rita"),TEXT("Send 3 shore crabs"),TEXT("Try the dry beach above the surf."),EItem::ShoreCrab,3,400},
    {TEXT("Lev"),TEXT("Send 2 pieces of sea glass"),TEXT("Look for glass on sandy beaches."),EItem::SeaGlass,2,700},
    {TEXT("Ina"),TEXT("Send a piece of nacre"),TEXT("Look for finds among coral and rocks."),EItem::Nacre,1,900}
};
enum { PhonePrice=3500, SonarPrice=6000, LaunchPrice=9500 };

int32 CountItem(const USailingWallet& Wallet,EItem Item)
{
    int32 Count=0;
    for (int32 I=Sailing::Cargo::GearCount; I<Sailing::Cargo::SlotCount; ++I)
        if (Wallet.Slot(I).Item==Item) Count+=Wallet.Slot(I).Count;
    return Count;
}
}

FString ASailingMegaIsland::PhoneHeading(int32 Page) const
{
    const TCHAR* Title=Page==1 ? TEXT("Collection") : Page==2 ? TEXT("Store") : TEXT("Messages");
    return FString::Printf(TEXT("%s · %s"),
        Economy && Economy->State.bSurveyPhone ? TEXT("Survey Phone") : TEXT("Phone"),Title);
}

TArray<FString> ASailingMegaIsland::PhoneRows(int32 Page,const USailingWallet& Wallet) const
{
    const FSailingPortProgress* P=Economy ? &Economy->State : nullptr;
    if (Page==2) return {
        P && P->bSurveyPhone ? TEXT("Survey Phone · Owned") : Loc::Format(TEXT("Survey Phone · {0} · unlock paid field reports"),{PhonePrice}),
        P && P->bSonar ? TEXT("Sonar · Owned · See chart") : TEXT("Fit sonar · 6000"),
        P && P->bWorkboat ? TEXT("Launch · Owned · Shipwright Cay pier") : TEXT("Buy harbour launch · 9500"),
        FString::Printf(TEXT("Buy full reserve cylinder · %d"),Sailing::Cargo::Get(EItem::FullFlask).Buy)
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
            Rows.Add(FString::Printf(TEXT("%s · %d/%d types · %s"),Set.Name,Found,Total,
                Found>=Set.Target ? TEXT("Bonus paid")
                    : *FString::Printf(TEXT("%d credits at %d types"),Set.Credit,Set.Target)));
        }
        return Rows;
    }
    for (int32 I=0; I<UE_ARRAY_COUNT(Orders); ++I)
    {
        const auto& Order=Orders[I];
        const bool bDone=P && (P->PhoneOrders&(1<<I));
        const int32 Count=CountItem(Wallet,Order.Item);
        Rows.Add(FString::Printf(TEXT("%s: %s · %d/%d · %s"),
            Order.Sender,Order.Request,FMath::Min(Count,Order.Count),Order.Count,
            bDone ? TEXT("Sent") : *FString::Printf(TEXT("%d credits"),Order.Reward)));
    }
    const int32 Paid=P ? P->PaidSurveyPairs : 0;
    const uint32 Journal=P ? P->FieldJournal : 0;
    const int32 Ready=Sailing::Collection::SurveyPairs(Journal)-Paid;
    if (!P || !P->bSurveyPhone)
        Rows.Add(Loc::Format(TEXT("Survey Phone · 1 coast + 1 underwater type · {0} credits"),{SurveyPairCredit}));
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
        if (!P.bSurveyPhone) return Loc::String(TEXT("A Survey Phone can send field reports."));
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
        if (CountItem(Wallet,Order.Item)<Order.Count)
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
