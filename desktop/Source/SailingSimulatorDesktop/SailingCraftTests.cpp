#if WITH_DEV_AUTOMATION_TESTS
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "InputKeyEventArgs.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "SailingExplorer.h"
#include "SailingMegaIsland.h"
#include "SailingPlayerController.h"
#include "SailingTrial.h"
#include "SailingWallet.h"

using namespace Sailing::Cargo;
using EResult=ESailingCraftResult;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingCraftPlanner,"Sailing.Craft.Planner",
    EAutomationTestFlags::ClientContext|EAutomationTestFlags::EngineFilter)
bool FSailingCraftPlanner::RunTest(const FString&)
{
    auto* Bag=NewObject<USailingWallet>(NewObject<UGameInstance>(GEngine));
    const auto Add=[&](EItem Item,int32 Count=1) { for(int32 I=0; I<Count; ++I) TestTrue(TEXT("Seed item"),Bag->Add(Item)); };
    TArray<FIngredient> Missing;
    TArray<int32> Before,After;
    Add(EItem::Fibre);
    Add(EItem::Sailcloth);
    Bag->ReadSnapshot(Before);
    TestTrue(TEXT("A missing ingredient blocks nested crafting"),Bag->PreviewCraft(EItem::Buoy,&Missing)==EResult::MissingMaterials);
    TestTrue(TEXT("Report missing raw fibre instead of an intermediate line"),Missing.ContainsByPredicate(
        [](const auto& Part){return Part.Item==EItem::Fibre && Part.Units==1;}));
    TestTrue(TEXT("Failed craft does not consume inputs"),Bag->Craft(EItem::Buoy)==EResult::MissingMaterials);
    Bag->ReadSnapshot(After);
    TestTrue(TEXT("Inventory unchanged after missing materials"),Before==After);
    Add(EItem::Fibre); Add(EItem::Driftwood); Add(EItem::Cork); Add(EItem::Resin);
    TestTrue(TEXT("Raw materials make a buoy with one action"),Bag->Craft(EItem::Buoy)==EResult::Crafted);
    TestTrue(TEXT("Buoy is in the hold"),Bag->Find(EItem::Buoy)!=INDEX_NONE);
    TestEqual(TEXT("No temporary line is left"),Bag->Find(EItem::Line),INDEX_NONE);
    TestEqual(TEXT("No temporary float is left"),Bag->Find(EItem::Float),INDEX_NONE);
    TestEqual(TEXT("Buoy used both fibres"),Bag->Find(EItem::Fibre),INDEX_NONE);
    Add(EItem::Line); Add(EItem::Float); Add(EItem::Sailcloth); Add(EItem::Fibre,2);
    TestTrue(TEXT("Use an existing line and float when ready"),Bag->Craft(EItem::Buoy)==EResult::Crafted);
    TestEqual(TEXT("Do not waste raw fibre when a line exists"),Bag->Slot(Bag->Find(EItem::Fibre)).Count,2);
    Add(EItem::ShoreCrab); Add(EItem::SeabedCrab); Add(EItem::Kelp); Add(EItem::Salt);
    TestTrue(TEXT("One seabed crab is an alternative to two shore crabs"),Bag->Craft(EItem::Ration)==EResult::Crafted);
    TestTrue(TEXT("The unneeded shore crab remains"),Bag->Find(EItem::ShoreCrab)!=INDEX_NONE);
    TestEqual(TEXT("The alternate ingredient was spent"),Bag->Find(EItem::SeabedCrab),INDEX_NONE);
    Add(EItem::ShoreCrab); Add(EItem::Kelp); Add(EItem::Salt);
    TestTrue(TEXT("The two-shore-crab path also works"),Bag->Craft(EItem::Ration)==EResult::Crafted);
    TestEqual(TEXT("Both shore crabs were spent"),Bag->Find(EItem::ShoreCrab),INDEX_NONE);

    auto* Packed=NewObject<USailingWallet>(NewObject<UGameInstance>(GEngine));
    Packed->ReadSnapshot(Before);
    for (int32 I=0; I<Before.Num(); I+=2)
    {
        Before[I]=int32(I==0 ? EItem::Fibre : EItem::Salt);
        Before[I+1]=I==0 ? 3 : StackLimit;
    }
    TestTrue(TEXT("Seed full inventory"),Packed->RestoreSnapshot(1000,Before));
    TestTrue(TEXT("No room when ingredients leave a partial stack"),Packed->Craft(EItem::Line)==EResult::NoSpace);
    Packed->ReadSnapshot(After);
    TestTrue(TEXT("No inputs were lost with full inventory"),Before==After);
    Before[1]=2;
    TestTrue(TEXT("Seed inventory with one stack fully consumed by crafting"),Packed->RestoreSnapshot(1000,Before));
    TestTrue(TEXT("Output can use a slot freed by the same craft"),Packed->Craft(EItem::Line)==EResult::Crafted);
    TestTrue(TEXT("Line occupies the freed slot"),Packed->Find(EItem::Line)!=INDEX_NONE);
    TestEqual(TEXT("Crafting alone leaves wallet balance unchanged"),Packed->Balance(),int64(1000));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingCraftEconomy,"Sailing.Craft.NoPurchaseLoop",
    EAutomationTestFlags::ClientContext|EAutomationTestFlags::EngineFilter)
bool FSailingCraftEconomy::RunTest(const FString&)
{
    // Cheapest route from purchasable supplies, including optional pre-made components.
    const auto Cheapest=[&](auto&& Self,EItem Item,int32 Depth) -> int32
    {
        constexpr int32 Unavailable=100000;
        if (Depth>ItemCount) return Unavailable;
        int32 Price=Get(Item).Buy>0 ? Get(Item).Buy : Unavailable;
        if (const auto* R=RecipeFor(Item))
        {
            int32 Materials=0;
            for (const auto& P : R->Ingredients) if (P.Item!=EItem::None)
            {
                int32 Value=P.Units*Self(Self,P.Item,Depth+1);
                if (P.Alternative!=EItem::None)
                    Value=FMath::Min(Value,P.AlternativeUnits*Self(Self,P.Alternative,Depth+1));
                Materials+=Value;
            }
            Price=FMath::Min(Price,Materials);
        }
        return Price;
    };
    for (int32 Id=GearCount; Id<ItemCount; ++Id)
    {
        const auto Item=EItem(Id);
        if (RecipeFor(Item))
            TestTrue(Get(Item).Name,Cheapest(Cheapest,Item,0)>Get(Item).Sell);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingCraftInWorld,"Sailing.Craft.InventoryAction",
    EAutomationTestFlags::ClientContext|EAutomationTestFlags::NonNullRHI|EAutomationTestFlags::EngineFilter)
bool FSailingCraftInWorld::RunTest(const FString&)
{
    if (!FParse::Param(FCommandLine::Get(),TEXT("SailingMeridianVolatile")))
    {
        AddError(TEXT("Use -SailingMeridianVolatile to isolate the live inventory test."));
        return false;
    }
    auto* W=GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
    auto* Player=W ? Cast<ASailingPlayerController>(W->GetFirstPlayerController()) : nullptr;
    auto* Yacht=Player ? Player->GetPawn<ASailingYachtPawn>() : nullptr;
    if (!TestNotNull(TEXT("Playable Coral Pass inventory"),Yacht ? Yacht->Meridian() : nullptr)) return false;
    auto& Wallet=*W->GetGameInstance()->GetSubsystem<USailingWallet>();
    const auto Journal=Yacht->Meridian()->PhoneRows(1,Wallet);
    const int64 Balance=Wallet.Balance();
    const auto Tap=[&](FKey Key)
    {
        Player->InputKey(FInputKeyEventArgs::CreateSimulated(Key,IE_Pressed,1.f));
        Player->InputKey(FInputKeyEventArgs::CreateSimulated(Key,IE_Released,0.f));
    };
    TestFalse(TEXT("Craft test is away from the harbour"),Player->AtHarbour(*Yacht));
    for (const auto Item : {EItem::SeaGlass,EItem::Nacre,EItem::Wire})
        if (!TestTrue(TEXT("Seed materials for two crafts"),Wallet.Add(Item) && Wallet.Add(Item))) return false;
    Tap(EKeys::Tab);
    TestFalse(TEXT("The first inventory visit opens the hold"),Player->InCatalogue());
    Tap(EKeys::Two);
    const int32 GridColumns=Player->InventoryColumns();
    const int32 Target=int32(EItem::Pendant)-GearCount;
    const int32 Current=Player->InventorySelection();
    for (int32 I=0; I<Current%GridColumns; ++I) Tap(EKeys::Left);
    for (int32 I=0; I<Current/GridColumns; ++I) Tap(EKeys::Up);
    for (int32 I=0; I<Target/GridColumns; ++I) Tap(EKeys::Down);
    for (int32 I=0; I<Target%GridColumns; ++I) Tap(EKeys::Right);
    if (!TestTrue(TEXT("Select the necklace recipe in the normal inventory"),Player->SelectedGear()==EItem::Pendant)) return false;
    Tap(EKeys::C);
    const int32 PendantSlot=Wallet.Find(EItem::Pendant);
    if (!TestTrue(TEXT("C crafts the first pendant"),PendantSlot!=INDEX_NONE)) return false;
    Tap(EKeys::Tab);
    Tap(EKeys::Tab);
    TestTrue(TEXT("Tab reopens the selected recipe"),Player->InCatalogue() && Player->SelectedGear()==EItem::Pendant);
    Player->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::C,IE_Repeat,1.f));
    Tap(EKeys::Escape);
    TestEqual(TEXT("Reopening, a held key and cancelling spend no materials"),Wallet.Slot(PendantSlot).Count,1);
    Tap(EKeys::Tab);
    Tap(EKeys::C);
    TestEqual(TEXT("Tab then C makes the second pendant"),Wallet.Slot(PendantSlot).Count,2);
    Tap(EKeys::C);
    TestEqual(TEXT("Empty ingredients cannot craft a third pendant"),Wallet.Slot(PendantSlot).Count,2);
    Tap(EKeys::One);
    Tap(EKeys::Tab);
    Tap(EKeys::Tab);
    TestFalse(TEXT("Selecting the hold is also remembered"),Player->InCatalogue());
    TestEqual(TEXT("No discovery bonus or purchase debit"),Wallet.Balance(),Balance);
    TestTrue(TEXT("Crafted artifacts do not count as discoveries"),Journal==Yacht->Meridian()->PhoneRows(1,Wallet));
    Tap(EKeys::Escape);
    return true;
}
#endif
