#if WITH_DEV_AUTOMATION_TESTS
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Components/BillboardComponent.h"
#include "SailingFinds.h"
#include "SailingExplorer.h"
#include "SailingDiveBuoy.h"
#include "SailingPlayerController.h"
#include "SailingTrial.h"
#include "Engine/GameInstance.h"
#include "Misc/AutomationTest.h"
#include "SailingWallet.h"

using namespace Sailing::Cargo;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingCargoEconomy, "Sailing.Cargo.Economy",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)
bool FSailingCargoEconomy::RunTest(const FString&)
{
    constexpr int32 Prices[][2] = {{40,10},{40,10},{70,20},{50,20},{50,20},{80,30},{70,20},{100,40},{160,60},
        {90,30},{140,50},{0,240},{0,550},{90,30},{210,80},{180,80},{260,100},{0,160},{400,180},{90,30}};
    static_assert(UE_ARRAY_COUNT(Prices) == ItemCount - int32(EItem::Driftwood));
    for (int32 I = 0; I < UE_ARRAY_COUNT(Prices); ++I)
    {
        const auto& Item = Get(EItem(I + int32(EItem::Driftwood)));
        TestEqual(Item.Name, Item.Buy, Prices[I][0]);
        TestEqual(Item.Name, Item.Sell, Prices[I][1]);
    }
    int32 Recipes = 0;
    for (int32 I = 0; I < ItemCount; ++I)
    {
        const auto* Recipe = RecipeFor(EItem(I));
        if (!Recipe) continue;
        ++Recipes;
        int32 MaterialValue = 0;
        for (const auto& Part : Recipe->Ingredients)
        {
            if (Part.Item == EItem::None) continue;
            int32 Value = Get(Part.Item).Sell * Part.Units;
            if (Part.Alternative != EItem::None) Value = FMath::Max(Value, Get(Part.Alternative).Sell * Part.AlternativeUnits);
            MaterialValue += Value;
        }
        TestTrue(TEXT("Finished piece pays for the gathered ingredients"), Get(Recipe->Output).Sell > MaterialValue);
    }
    TestEqual(TEXT("Five documented workshop recipes"), Recipes, 5);
    TestEqual(TEXT("Standard passage"), TravelFare, 100);
    TestEqual(TEXT("Refill service"), RefillPrice, 70);
    auto* Bag = NewObject<USailingWallet>(NewObject<UGameInstance>(GEngine));
    TestFalse(TEXT("Empty purse cannot buy"), Bag->Buy(EItem::Wire));
    Bag->Add(EItem::Pearl);
    TestEqual(TEXT("Selling one pearl funds a voyage"), Bag->Sell(Bag->Find(EItem::Pearl), false), 550);
    TestFalse(TEXT("Sale-only goods cannot be bought"), Bag->Buy(EItem::Pearl));
    TestTrue(TEXT("Buy a wire"), Bag->Buy(EItem::Wire));
    TestEqual(TEXT("Reselling loses the port spread"), Bag->Sell(Bag->Find(EItem::Wire), false), 40);
    TestTrue(TEXT("Buy an empty reserve"), Bag->Buy(EItem::EmptyFlask));
    TestTrue(TEXT("Pay once to refill"), Bag->SwapCylinder(Bag->Find(EItem::EmptyFlask)));
    TestEqual(TEXT("Refill deducted"), Bag->Balance(), 260);
    TestTrue(TEXT("Breathing returns the empty cylinder"), Bag->SwapCylinder(Bag->Find(EItem::FullFlask)));
    TestTrue(TEXT("Buy a passage ticket"), Bag->Buy(EItem::Ticket));
    Bag->PayFare();
    TestEqual(TEXT("Ticket covers one crossing"), Bag->Balance(), 170);
    TestEqual(TEXT("Ticket used once"), Bag->Find(EItem::Ticket), INDEX_NONE);
    Bag->PayFare();
    TestEqual(TEXT("Next crossing uses cash"), Bag->Balance(), 70);
    TestFalse(TEXT("Insufficient balance cannot travel"), Bag->CanTravel());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingCargoCapacity, "Sailing.Cargo.Capacity",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)
bool FSailingCargoCapacity::RunTest(const FString&)
{
    auto* Bag = NewObject<USailingWallet>(NewObject<UGameInstance>(GEngine));
    Bag->Add(EItem::Token);
    Bag->Sell(GearCount, false);
    Bag->Add(EItem::FullFlask);
    Bag->Add(EItem::FullFlask);
    for (int32 I = 0; I < (SlotCount - GearCount - 1) * StackLimit; ++I) Bag->Add(EItem::Fibre);
    TestEqual(TEXT("100 cells filled"), Bag->Occupied(), SlotCount);
    TestFalse(TEXT("Full hold cannot collect a crab"), Bag->AddCrab(ESailingCrab::Shore));
    TestFalse(TEXT("No space for purchase"), Bag->Buy(EItem::Wire));
    TestEqual(TEXT("Failed purchase preserves coins"), Bag->Balance(), 240);
    TestFalse(TEXT("Cannot lose an empty flask when there is no slot for it"), Bag->SwapCylinder(GearCount));
    TestEqual(TEXT("Failed exchange keeps the whole stack"), Bag->Slot(GearCount).Count, 2);
    Bag->Take(GearCount);
    TestTrue(TEXT("Last item can exchange in its own cell"), Bag->SwapCylinder(GearCount));
    TestEqual(TEXT("Occupied count remains stable"), Bag->Occupied(), SlotCount);
    TestFalse(TEXT("Equipment stays in the hold"), Bag->Take(0));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingCargoHabitats, "Sailing.Cargo.Habitats",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)
bool FSailingCargoHabitats::RunTest(const FString&)
{
    int32 Deep[ItemCount]{}, Shallow[ItemCount]{}, Shore[ItemCount]{};
    for (int32 Seed = 0; Seed < 16000; ++Seed)
    {
        FRandomStream R(Seed), Repeat(Seed);
        const EItem Item = RollFind(ESource::Deep, R);
        if (Item != RollFind(ESource::Deep, Repeat)) { AddError(TEXT("Salvage rerolled")); break; }
        ++Deep[int32(Item)];
        ++Shallow[int32(RollFind(ESource::Reef, R))];
        ++Shore[int32(RollFind(ESource::Beach, R))];
    }
    TestTrue(TEXT("Every shallow wreck can yield ordinary wire or a lost cylinder"),
        Shallow[int32(EItem::Wire)] > 0 && Shallow[int32(EItem::EmptyFlask)] > 0);
    TestTrue(TEXT("Deep sites contain both natural and man-made treasures"), Deep[int32(EItem::Pendant)] > 0 &&
        Deep[int32(EItem::Token)] > 0 && Deep[int32(EItem::Pearl)] > 0 && Deep[int32(EItem::Wire)] > 0);
    TestTrue(TEXT("Very rare pearls occur near one in 52 finds"), Deep[int32(EItem::Pearl)] > 230 && Deep[int32(EItem::Pearl)] < 390);
    TestEqual(TEXT("Rare tokens need a deep dive"), Shallow[int32(EItem::Token)], 0);
    TestEqual(TEXT("Wire is recovered underwater"), Shore[int32(EItem::Wire)], 0);
    TestEqual(TEXT("No paid tickets wash ashore"), Shore[int32(EItem::Ticket)], 0);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingCargoDive, "Sailing.Cargo.Dive",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::NonNullRHI | EAutomationTestFlags::EngineFilter)
bool FSailingCargoDive::RunTest(const FString&)
{
    auto* World = GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
    auto* Player = World ? Cast<ASailingPlayerController>(World->GetFirstPlayerController()) : nullptr;
    auto* Yacht = Player ? Player->GetPawn<ASailingYachtPawn>() : nullptr;
    if (!TestNotNull(TEXT("A yacht on the Coral Pass map"), Yacht)) return false;
    auto* Bag = NewObject<USailingWallet>(NewObject<UGameInstance>(GEngine));
    auto& Diver = Yacht->Explorer();
    Yacht->ToggleExplorer();
    Diver.Arrive(*Yacht, FVector(46200., -15400., 288.), true);
    TestTrue(TEXT("Skipper reaches the quay shop on foot"), Player->AtHarbour(*Yacht));
    bool bFound = false;
    FVector Site;
    for (int32 Block = 0; Block < 12 && !bFound; ++Block)
    {
        Diver.Arrive(*Yacht, FVector(1400. + Block * 3600., 1500., -160.), false);
        Yacht->Finds().Update(*Yacht);
        TArray<UBillboardComponent*> Sprites;
        Yacht->GetComponents(Sprites);
        for (const auto* Sprite : Sprites)
        {
            if (!Sprite->IsVisible()) continue;
            Site = Sprite->GetComponentLocation();
            const int32 I = Yacht->Finds().WithinReach(Site, false);
            if (I != INDEX_NONE && Yacht->Finds().ItemAt(I) == EItem::Wire) { bFound = true; break; }
        }
    }
    if (TestTrue(TEXT("Copper wire exists as a visible collectible on the actual sea floor"), bFound))
    {
        Diver.Arrive(*Yacht, Site + FVector(0, 0, 35), false);
        Yacht->Finds().Update(*Yacht);
        TestFalse(TEXT("Underwater salvage prompts an interaction"), Diver.Prompt(*Yacht).IsEmpty());
        Diver.Interact(*Yacht, *Bag);
        TestTrue(TEXT("Interaction moves the wire into a normal cargo slot"), Bag->Find(EItem::Wire) >= GearCount);
        Diver.Arrive(*Yacht, Site + FVector(6000, 0, 35), false);
        Yacht->Finds().Update(*Yacht);
        Diver.Arrive(*Yacht, Site + FVector(0, 0, 35), false);
        Yacht->Finds().Update(*Yacht);
        TestEqual(TEXT("Collected wreckage stays gone on returning"), Yacht->Finds().WithinReach(Site, false), INDEX_NONE);
    }
    Diver.EatRation();
    Diver.Arrive(*Yacht, FVector(1400., 1500., -400.), false);
    Diver.Advance(*Yacht, .1f);
    TestTrue(TEXT("Ration timer counts down in water"), Diver.RationRemaining() < RationSeconds);
    const float Remaining = Diver.RationRemaining();
    Diver.Arrive(*Yacht, FVector(46200., -15400., 288.), true);
    Diver.Advance(*Yacht, .1f);
    TestEqual(TEXT("Ration time is preserved ashore"), Diver.RationRemaining(), Remaining);
    Yacht->ToggleExplorer();
    FSailingChart Chart;
    Chart.SetWaypoint(FVector2D(100., 100.), *Yacht);
    TestTrue(TEXT("A named personal buoy can be deployed"), Chart.DeployBuoy(*Yacht, TEXT("Copper reef")));
    if (auto* Buoy = Chart.NearbyBuoy(*Yacht))
    {
        TestEqual(TEXT("Marker retains its own name"), Buoy->SiteName, FString(TEXT("Copper reef")));
        Chart.RecoverBuoy(*Buoy);
        TestNull(TEXT("Recovered marker is removed"), Chart.NearbyBuoy(*Yacht));
    }
    else AddError(TEXT("Deployed buoy was not alongside the yacht"));
    TestTrue(TEXT("Recovering a buoy preserves the separate navigation waypoint"), Chart.HasWaypoint());
    return true;
}
#endif
