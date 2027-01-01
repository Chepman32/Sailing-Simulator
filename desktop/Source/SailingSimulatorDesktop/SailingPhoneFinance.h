#pragma once

#include "SailingHandset.h"
#include "SailingArchipelago.h"

class ASailingMegaIsland;
class USailingWallet;

namespace Sailing::Phone
{
// The carousel links to the existing store rows. Selecting a goal reserves
// nothing and opening its row never issues a purchase command.
struct FFinancePlan
{
    FOffer Goal{TEXT(""),0};
    EApp Destination=EApp::Store;
    FName Id, Previous, Next;
    FName Focus;
    EMeridianService Service=EMeridianService::None;
    const TCHAR* Requirement=nullptr;
    int32 ReadyCredits=0;
    FName ReadyOrder;

    FFinancePlan(const ASailingMegaIsland& City,const USailingWallet& Wallet);
};
}
