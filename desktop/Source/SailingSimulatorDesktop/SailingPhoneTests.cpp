#if WITH_DEV_AUTOMATION_TESTS
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "InputKeyEventArgs.h"
#include "Kismet/GameplayStatics.h"
#include "SailingPortState.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "SailingJetSki.h"
#include "SailingCollection.h"
#include "SailingLocalization.h"
#include "SailingSeabed.h"
#include "SailingExplorer.h"
#include "SailingFinds.h"
#include "SailingArchipelago.h"
#include "SailingIslandCoast.h"
#include "Components/StaticMeshComponent.h"
#include "SailingMegaIsland.h"
#include "SailingPlayerController.h"
#include "SailingTrial.h"
#include "SailingWallet.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingPhoneFirstFindTest,"Sailing.Phone.FirstFind",
    EAutomationTestFlags::ClientContext|EAutomationTestFlags::EngineFilter)

bool FSailingPhoneFirstFindTest::RunTest(const FString&)
{
    if (!FParse::Param(FCommandLine::Get(),TEXT("SailingMeridianVolatile")))
    {
        AddError(TEXT("Use -SailingMeridianVolatile to isolate this test from player saves."));
        return false;
    }
    auto* World=GEngine->GetCurrentPlayWorld();
    if (!TestTrue(TEXT("Run on Coral Pass"),World && World->GetMapName().EndsWith(TEXT("CoralPass")))) return false;
    auto* Player=Cast<ASailingPlayerController>(World->GetFirstPlayerController());
    auto* Yacht=Player ? Player->GetPawn<ASailingYachtPawn>() : nullptr;
    auto* Island=Yacht ? Yacht->Meridian() : nullptr;
    if (!TestNotNull(TEXT("Coral Pass player and phone backend"),Island)) return false;
    auto& Wallet=*World->GetGameInstance()->GetSubsystem<USailingWallet>();
    const auto Tap=[&](FKey Key)
    {
        Player->InputKey(FInputKeyEventArgs::CreateSimulated(Key,IE_Pressed,1.f));
        Player->InputKey(FInputKeyEventArgs::CreateSimulated(Key,IE_Released,0.f));
    };
    const auto OrdersNote=[&] { return Island->PhoneRows(0,Wallet).Last(); };
    const auto Coast=[&] { return Island->PhoneRows(1,Wallet)[0]; };
    using Sailing::Localization::String;
    using Sailing::Cargo::EItem;

    if (!TestTrue(TEXT("The profile starts fresh"),Wallet.Balance()==1000 && Coast().Contains(TEXT("0/8")))) return false;
    TestEqual(TEXT("The empty journal suggests a beach pickup"),OrdersNote(),
        String(TEXT("Start the journal · Aim at a beach find and press E")));
    int32 Credits=0;
    if (!TestTrue(TEXT("Pick up driftwood before reading the phone"),
        Island->CollectFieldFind(Wallet,EItem::Driftwood,nullptr,Credits))) return false;
    TestTrue(TEXT("The first pickup leaves the phone closed"),Player->GetPanel()==ESailingPanel::None);
    Tap(EKeys::I);
    TestTrue(TEXT("The phone opens to Orders"),Player->GetPanel()==ESailingPanel::Phone && Player->GetPhonePage()==0);
    TestEqual(TEXT("The first discovery explains credits and points to Collection"),OrdersNote(),
        String(TEXT("First find logged · New types earn credits · Choose 2 Collection")));
    const int64 BeforeNote=Wallet.Balance();
    Tap(EKeys::Seven);
    TestEqual(TEXT("The note explains the set bonus and where the find went"),Player->NoticeText(),
        String(TEXT("Complete collections for bonus credits. Your find stays in the hold.")));
    TestTrue(TEXT("Reading the note changes neither the balance nor the find"),
        Wallet.Balance()==BeforeNote && Wallet.Find(EItem::Driftwood)!=INDEX_NONE);

    Tap(EKeys::Two);
    TestTrue(TEXT("2 opens Collection with the first recorded type"),Player->GetPhonePage()==1 && Coast().Contains(TEXT("1/8")));
    Tap(EKeys::I);
    TestTrue(TEXT("I closes the phone"),Player->GetPanel()==ESailingPanel::None);
    Tap(EKeys::I);
    TestTrue(TEXT("The phone reopens on Collection with the first find still recorded"),
        Player->GetPanel()==ESailingPanel::Phone && Player->GetPhonePage()==1 && Coast().Contains(TEXT("1/8")));
    Tap(EKeys::I);

    if (!TestTrue(TEXT("Pick up another type after reading the note"),
        Island->CollectFieldFind(Wallet,EItem::Fibre,nullptr,Credits))) return false;
    Tap(EKeys::I);
    TestTrue(TEXT("Collection shows both types"),Player->GetPhonePage()==1 && Coast().Contains(TEXT("2/8")));
    Tap(EKeys::One);
    TestEqual(TEXT("Orders returns to the survey information"),OrdersNote(),
        Sailing::Localization::Format(TEXT("Survey Phone · 1 coast + 1 underwater type · {0} credits"),
            {Sailing::Collection::SurveyPairCredit}));

    const FString SendHint=String(TEXT("Ready · Select to send"));
    const auto HasOrderHint=[&]
    {
        return Island->PhoneRows(0,Wallet).ContainsByPredicate([&](const FString& Row) { return Row.EndsWith(SendHint); });
    };
    TestFalse(TEXT("Orders offers no submission hint when the hold has no order items"),HasOrderHint());
    Tap(EKeys::I);
    for (int32 Crab=0; Crab<2; ++Crab)
        if (!TestTrue(TEXT("Collect a shore crab before the order is ready"),
            Island->CollectFieldFind(Wallet,EItem::ShoreCrab,nullptr,Credits))) return false;
    Tap(EKeys::I);
    TestFalse(TEXT("Two of three crabs do not trigger the submission hint"),HasOrderHint());
    const int64 BeforeReady=Wallet.Balance();
    Tap(EKeys::Four);
    TestEqual(TEXT("4 cannot submit a partial order"),Wallet.Balance(),BeforeReady);
    Tap(EKeys::I);

    for (const EItem Item : {EItem::ShoreCrab,EItem::SeaGlass,EItem::SeaGlass})
        if (!TestTrue(TEXT("Collect the rest of the items for both orders"),
            Island->CollectFieldFind(Wallet,Item,nullptr,Credits))) return false;
    Tap(EKeys::I);
    const auto ReadyOrders=Island->PhoneRows(0,Wallet);
    TestTrue(TEXT("The first ready row teaches submission"),ReadyOrders[0].EndsWith(SendHint));
    TestFalse(TEXT("The second ready row does not repeat the tutorial"),ReadyOrders[1].EndsWith(SendHint));
    const int64 BeforeSend=Wallet.Balance();
    Tap(EKeys::Four);
    TestEqual(TEXT("4 sends the crab order at its usual reward"),Wallet.Balance(),BeforeSend+400);
    TestEqual(TEXT("Sending consumes the crabs from the hold"),Wallet.Find(EItem::ShoreCrab),INDEX_NONE);
    TestFalse(TEXT("The hint disappears immediately after submission"),HasOrderHint());

    Tap(EKeys::I);
    Tap(EKeys::I);
    const auto SentOrders=Island->PhoneRows(0,Wallet);
    TestTrue(TEXT("The crab order stays sent and the sea glass order is still ready"),
        SentOrders[0].EndsWith(String(TEXT("Sent"))) && SentOrders[1].Contains(TEXT("2/2")));
    TestFalse(TEXT("The first-order hint does not return on reopening"),HasOrderHint());
    TestEqual(TEXT("An affordable upgrade points to the Store after reopening"),OrdersNote(),
        String(TEXT("Survey Phone available · 3 Store")));
    const int64 BeforeUpgrade=Wallet.Balance();
    Tap(EKeys::Three);
    Tap(EKeys::Four);
    TestEqual(TEXT("3 then 4 buys the existing Survey Phone"),Wallet.Balance(),BeforeUpgrade-3500);
    TestTrue(TEXT("The Store shows the owned handset"),Island->PhoneHeading(2).Contains(Sailing::Localization::String(TEXT("Survey Phone"))));
    Tap(EKeys::One);
    TestFalse(TEXT("Owning an upgrade does not restart the order tutorial"),HasOrderHint());
    Tap(EKeys::I);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingPhoneTest,"Sailing.Phone.CollectionAndStore",
    EAutomationTestFlags::ClientContext|EAutomationTestFlags::EngineFilter)

bool FSailingPhoneTest::RunTest(const FString&)
{
    if (!FParse::Param(FCommandLine::Get(),TEXT("SailingMeridianVolatile")))
    {
        AddError(TEXT("Use -SailingMeridianVolatile to isolate this test from player saves."));
        return false;
    }
    UWorld* World=nullptr;
    for (const auto& C : GEngine->GetWorldContexts())
        if (C.World() && C.World()->GetMapName().EndsWith(TEXT("CoralPass")) && C.World()->GetFirstPlayerController())
        { World=C.World(); break; }
    auto* Player=World ? Cast<ASailingPlayerController>(World->GetFirstPlayerController()) : nullptr;
    auto* Yacht=Player ? Player->GetPawn<ASailingYachtPawn>() : nullptr;
    if (!TestNotNull(TEXT("Coral Pass player and phone backend"), Yacht ? Yacht->Meridian() : nullptr)) return false;
    auto& Island=*Yacht->Meridian();
    auto& Wallet=*World->GetGameInstance()->GetSubsystem<USailingWallet>();
    const auto Tap=[&](FKey Key)
    {
        Player->InputKey(FInputKeyEventArgs::CreateSimulated(Key,IE_Pressed,1.f));
        Player->InputKey(FInputKeyEventArgs::CreateSimulated(Key,IE_Released,0.f));
    };
    const int64 Start=Wallet.Balance();
    TestFalse(TEXT("No old event on the chart"),Island.EventLocation().IsSet());
    TestFalse(TEXT("No old contract on the chart"),Island.ContractLocation().IsSet());
    Tap(EKeys::I);
    if (!TestTrue(TEXT("I opens the phone"),Player->GetPanel()==ESailingPanel::Phone)) return false;
    Tap(EKeys::Four);
    TestEqual(TEXT("Cannot claim before finding items"),Wallet.Balance(),Start);
    using Sailing::Cargo::EItem;
    Tap(EKeys::Three);
    TestEqual(TEXT("Switch to the store"),Player->GetPhonePage(),2);
    Tap(EKeys::Five);
    TestFalse(TEXT("Cannot buy sonar with insufficient balance"),Island.HasSonar());
    int32 Discovery=0;
    TestTrue(TEXT("The test starts with an empty coast journal"),Island.PhoneRows(1,Wallet)[0].Contains(TEXT("0/8")));
    Tap(EKeys::I);
    Tap(EKeys::T);
    auto& Diver=Yacht->Explorer();
    const auto& Cay=Sailing::Islands::FirstStop(EMeridianService::Port);
    const auto PickOnStarterCay=[&](EItem Item)
    {
        const auto* Model=Yacht->Finds().ModelFor(Item);
        const auto& Info=Sailing::Cargo::Get(Item);
        const bool Shore=Info.Source==Sailing::Cargo::ESource::Beach;
        for (int32 I=0; I<16; ++I)
        {
            const FVector Rim=Sailing::Meridian::At(Cay.Rim(UE_TWO_PI*I/16.));
            Diver.Arrive(*Yacht,Rim,Shore);
            Yacht->Finds().Update(*Yacht);
            TInlineComponentArray<UStaticMeshComponent*> Meshes(Yacht);
            for (const auto* Mesh : Meshes)
            {
                if (!Mesh->IsVisible() || Mesh->GetStaticMesh()!=Model) continue;
                const FVector Site=Mesh->Bounds.Origin;
                if (FVector::Dist2D(Site,Rim)>6000. || Site.Z < -1200.) continue;
                Diver.Arrive(*Yacht,Mesh->GetComponentLocation()+FVector(-45.,0.,Shore ? 0. : 45.),Shore);
                Diver.SetWorldRotation((Site-Diver.GetComponentLocation()).Rotation());
                const bool bClick=Item==EItem::Driftwood;
                if (bClick)
                {
                    Tap(EKeys::I);
                    const int64 Initial=Wallet.Balance();
                    Tap(EKeys::LeftMouseButton);
                    TestEqual(TEXT("A click in the phone does not collect the driftwood below it"),Wallet.Balance(),Initial);
                    if (Player->GetPanel()==ESailingPanel::Phone) Tap(EKeys::I);
                }
                Tap(bClick ? EKeys::LeftMouseButton : EKeys::E);
                if (Island.Economy->State.FieldJournal&Sailing::Collection::ItemBit(Item))
                {
                    if (bClick)
                        TestTrue(TEXT("Picking up a beach branch archives its site"),!Island.Economy->State.CollectedArtifactSites.IsEmpty());
                    AddInfo(FString::Printf(TEXT("Skipper Cay: %s collected %s at (%.1f, %.1f, %.1f) m"),
                        bClick ? TEXT("LMB") : TEXT("E"),Info.Name,Site.X*.01,Site.Y*.01,Site.Z*.01));
                    return true;
                }
            }
        }
        AddError(FString::Printf(TEXT("Could not collect %s on the starter coast"),Info.Name));
        return false;
    };
    const int64 BeforeShore=Wallet.Balance();
    for (const auto Item : {EItem::Driftwood,EItem::Fibre,EItem::Sailcloth,EItem::Salt})
        if (!PickOnStarterCay(Item)) return false;
    TestEqual(TEXT("Four different shore finds pay the first set bonus"),Wallet.Balance(),BeforeShore+2720);
    if (!PickOnStarterCay(EItem::Kelp)) return false;
    Tap(EKeys::I);
    const int64 BeforePhone=Wallet.Balance();
    const int64 BeforeHint=Island.Economy->Revision;
    Tap(EKeys::Two);
    TestEqual(TEXT("Base journal waits for a requested hint"),Player->CollectionHint(),
        Sailing::Localization::String(TEXT("Select a collection for a habitat hint.")));
    Tap(EKeys::Four);
    TestEqual(TEXT("4 shows the coast landmark on the base handset"),Player->CollectionHint(),
        Sailing::Localization::String(Sailing::Collection::Sets()[0].Hint));
    Tap(EKeys::Five);
    TestEqual(TEXT("5 shows the reef habitat"),Player->CollectionHint(),
        Sailing::Localization::String(Sailing::Collection::Sets()[1].Hint));
    TestEqual(TEXT("Reading field notes never writes progress"),Island.Economy->Revision,BeforeHint);
    TestEqual(TEXT("Reading field notes is free"),Wallet.Balance(),BeforePhone);
    Tap(EKeys::One);
    Tap(EKeys::Seven);
    TestEqual(TEXT("Base phone cannot submit a survey even with a complete pair"),Wallet.Balance(),BeforePhone);
    Tap(EKeys::Three);
    Tap(EKeys::Four);
    TestTrue(TEXT("Display the upgraded handset"),Island.PhoneHeading(2).Contains(Sailing::Localization::String(TEXT("Survey Phone"))));
    TestEqual(TEXT("Charge for the handset once"),Wallet.Balance(),BeforePhone-3500);
    Tap(EKeys::Four);
    Tap(EKeys::One);
    Tap(EKeys::Seven);
    TestEqual(TEXT("Earlier field records qualify"),Wallet.Balance(),BeforePhone-3500+900);
    TestTrue(TEXT("Duplicate kelp still goes into cargo"),Island.CollectFieldFind(Wallet,EItem::Kelp,nullptr,Discovery));
    TestEqual(TEXT("Duplicate kelp earns no new discovery credit"),Discovery,0);
    Tap(EKeys::Seven);
    TestEqual(TEXT("A duplicate cannot form another pair"),Wallet.Balance(),BeforePhone-3500+900);
    Tap(EKeys::I);
    for (const auto Item : {EItem::Wire,EItem::EmptyFlask})
        if (!PickOnStarterCay(Item)) return false;
    Tap(EKeys::I);
    Tap(EKeys::One);
    const int64 BeforeReport=Wallet.Balance();
    const int64 Revision=Island.Economy->Revision;
    Island.Economy->Revision=MAX_int64;
    Tap(EKeys::Seven);
    TestEqual(TEXT("Failed save reverses the report credit"),Wallet.Balance(),BeforeReport);
    TestEqual(TEXT("Failed save leaves the report available"),Island.Economy->State.PaidSurveyPairs,1);
    Island.Economy->Revision=Revision;
    TArray<int32> BeforeCargo;
    Wallet.ReadSnapshot(BeforeCargo);
    Tap(EKeys::Seven);
    TestEqual(TEXT("Two newly matched pairs pay together"),Wallet.Balance(),BeforeReport+1800);
    TestTrue(TEXT("Reporting keeps the physical finds"),Island.Economy->Cargo==BeforeCargo);
    TestTrue(TEXT("Field route alone can now buy sonar"),Wallet.Balance()>=6000);

    // Leave a manual course and chart view in place before fitting the sonar.
    Tap(EKeys::I);
    Tap(EKeys::Q);
    Tap(EKeys::Right);
    Tap(EKeys::Equals);
    Tap(EKeys::Enter);
    const auto& Chart=Player->ChartView();
    const auto ManualCourse=Chart.WaypointReadout(*Yacht);
    const auto ManualName=Chart.WaypointLabel();
    const auto ManualCenter=Chart.Center;
    const double ManualZoom=Chart.MetersPerPixel;
    TestTrue(TEXT("Manual course set on the panned chart"),Chart.HasWaypoint() && !Chart.bFollowing);
    Tap(EKeys::Q);
    Tap(EKeys::I);
    Tap(EKeys::Three);
    Tap(EKeys::Five);
    TestTrue(TEXT("Sonar purchase activates the coast's existing search sites"),Island.HasSonar());
    TestEqual(TEXT("Coast and reef route accounts for every credit"),Wallet.Balance(),Start+2720+3270+2700-9500);

    // Use a different surveyed cave from the Cargo.Seabed test.
    using namespace Sailing::Seabed;
    const FIntPoint Cave(-4,0);
    const FIntVector Site(Cave.X,Cave.Y,1);
    const auto Pose=TilePose(Cave);
    const FVector2D XY(Pose.TransformPosition(FVector(Deposit(Cave,Kind(Cave),0).Offset,0.)));
    FVector Ground,Normal;
    if (!TestTrue(TEXT("Reach the surveyed cave floor"),SailingCaveFloor(*Yacht,XY,Ground,Normal))) return false;
    const int64 BeforeDive=Wallet.Balance();
    Tap(EKeys::Q);
    TestTrue(TEXT("Open the chart from the sonar purchase receipt"),Player->GetPanel()==ESailingPanel::Chart);
    TestTrue(TEXT("Opening the sonar chart keeps the player's course"),Chart.HasWaypoint() &&
        Chart.WaypointLabel()==ManualName && Chart.WaypointReadout(*Yacht)==ManualCourse);
    TestTrue(TEXT("Opening the sonar chart respects explicit pan and zoom"),!Chart.bFollowing &&
        Chart.Center==ManualCenter && Chart.MetersPerPixel==ManualZoom);
    Tap(EKeys::Q);
    Diver.Arrive(*Yacht,Ground+Pose.TransformVectorNoScale(FVector(-49.,0.,68.)),false);
    Yacht->Finds().Update(*Yacht);
    Diver.SetWorldRotation((Ground+FVector(0.,0.,5.)-Diver.GetComponentLocation()).Rotation());
    Tap(EKeys::E);
    TestTrue(TEXT("E picks up the cave pearl into the player's hold"),Wallet.Find(EItem::Pearl)!=INDEX_NONE);
    TestTrue(TEXT("E records the actual cave site"),Island.IsArtifactSiteTaken(Site));
    TestEqual(TEXT("Real cave pickup credits the journal discovery"),Wallet.Balance(),BeforeDive+1200);
    Tap(EKeys::I);
    Tap(EKeys::One);
    Tap(EKeys::Seven);
    TestEqual(TEXT("The deep find pairs with the remaining shore type"),Wallet.Balance(),BeforeDive+1200+900);
    const int64 BeforeOrder=Wallet.Balance();
    for (int32 I=0; I<3; ++I)
        if (!TestTrue(TEXT("Seed a crab in the real inventory"),Wallet.Add(EItem::ShoreCrab))) return false;
    // Pass far beyond the old event expiry before submitting.
    Island.Advance(*Yacht,1800.f);
    Tap(EKeys::Four);
    TestEqual(TEXT("Credit the full price after waiting"),Wallet.Balance(),BeforeOrder+400);
    TestEqual(TEXT("Consume the real inventory at submission"),Wallet.Find(EItem::ShoreCrab),INDEX_NONE);
    Tap(EKeys::Four);
    TestEqual(TEXT("A sent order pays only once"),Wallet.Balance(),BeforeOrder+400);
    const int64 SavedBalance=Wallet.Balance();
    TArray<uint8> Bytes;
    if (!TestTrue(TEXT("Serialize the live transaction snapshot"),UGameplayStatics::SaveGameToMemory(Island.Economy,Bytes))) return false;
    auto* Reloaded=Cast<USailingPortSave>(UGameplayStatics::LoadGameFromMemory(Bytes));
    if (!TestNotNull(TEXT("Read the saved phone profile"),Reloaded)) return false;
    TestTrue(TEXT("Reloaded state passes the port loader's validation"),Reloaded->State.Valid());
    TestEqual(TEXT("The saved wallet includes the last report"),Reloaded->Balance,SavedBalance);
    TestEqual(TEXT("All four paid pairs and the completed order persist"),Reloaded->State.PaidSurveyPairs,4);
    TestEqual(TEXT("The original order is still paid"),Reloaded->State.PhoneOrders,1);
    Island.Economy=Reloaded;
    if (!TestTrue(TEXT("Restore the saved wallet and inventory"),Wallet.RestoreSnapshot(Reloaded->Balance,Reloaded->Cargo))) return false;
    Tap(EKeys::Two);
    Tap(EKeys::Six);
    TestEqual(TEXT("The deep habitat hint works with the reloaded profile"),Player->CollectionHint(),
        Sailing::Localization::String(Sailing::Collection::Sets()[2].Hint));
    Tap(EKeys::One);
    Tap(EKeys::Seven);
    TestFalse(TEXT("Reloaded artifact cannot be paid twice"),Island.CollectFieldFind(Wallet,EItem::Pearl,&Site,Discovery));
    TestEqual(TEXT("Reopening the saved report cannot pay again"),Wallet.Balance(),SavedBalance);
    const FIntVector OtherSite(4,-1,1);
    TestTrue(TEXT("Another site may yield the same artifact"),Island.CollectFieldFind(Wallet,EItem::Pearl,&OtherSite,Discovery));
    TestEqual(TEXT("A duplicate artifact has no discovery credit"),Discovery,0);
    Tap(EKeys::Seven);
    TestEqual(TEXT("A duplicate artifact has no report credit"),Wallet.Balance(),SavedBalance);
    TestTrue(TEXT("Seed late store purchases"),Wallet.Credit(10000));
    Tap(EKeys::Three);
    Tap(EKeys::Six);
    TestEqual(TEXT("Pay for the launch"),Wallet.Balance(),SavedBalance+500);
    Island.Advance(*Yacht,.1f);
    bool bLaunch=false;
    for (const auto& Boat : Yacht->JetSkis())
        if (Boat && Boat->IsHarbourLaunch()) bLaunch=Boat->HasWaterClearance();
    TestTrue(TEXT("Purchased launch spawns with navigable clearance"),bLaunch);
    Tap(EKeys::Seven);
    TestTrue(TEXT("Reserve cylinder is ready in the hold"),Wallet.Find(EItem::FullFlask)!=INDEX_NONE);
    TestEqual(TEXT("Pay the wallet catalogue price for a refill cylinder"),Wallet.Balance(),SavedBalance+240);
    Tap(EKeys::I);
    TestTrue(TEXT("I closes the phone"),Player->GetPanel()==ESailingPanel::None);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCollectionBalanceTest,"Sailing.Phone.CollectionBalance",
    EAutomationTestFlags::ClientContext|EAutomationTestFlags::EngineFilter)

bool FCollectionBalanceTest::RunTest(const FString&)
{
    using namespace Sailing::Collection;
    using enum Sailing::Cargo::EItem;
    int32 Cheapest[3]={};
    int32 Cases[3]={};
    for (int32 I=0; I<Sets().Num(); ++I)
    {
        const auto Group=EHabitat(I);
        TArray<Sailing::Cargo::EItem> Items;
        for (const auto& E : Catalog()) if (E.Habitat==Group) Items.Add(E.Item);
        Cheapest[I]=MAX_int32;
        for (int32 Subset=1; Subset<(1<<Items.Num()); ++Subset)
        {
            if (FPlatformMath::CountBits(uint32(Subset))!=Sets()[I].Target) continue;
            ++Cases[I];
            uint32 Journal=0;
            int32 Credits=0;
            for (int32 J=0; J<Items.Num(); ++J) if (Subset&(1<<J)) Credits+=Discover(Items[J],Journal);
            Cheapest[I]=FMath::Min(Cheapest[I],Credits);
            TestEqual(TEXT("Correct number of types"),Count(Journal,Group),Sets()[I].Target);
            for (int32 J=0; J<Items.Num(); ++J)
                if (Subset&(1<<J)) TestEqual(TEXT("No payout on repeat"),Discover(Items[J],Journal),0);
        }
    }
    TestEqual(TEXT("16 valid discovery types"),Catalog().Num(),16);
    TestEqual(TEXT("Exhaustive coast, reef, and deep set combinations"),Cases[0]+Cases[1]+Cases[2],83);
    TestTrue(TEXT("Any four coast types fund the handset from a fresh wallet"),1000+Cheapest[0]>=3500);
    TestTrue(TEXT("Any coast and reef set can fund sonar without paid orders"),1000+Cheapest[0]+Cheapest[1]>=6000);
    TestTrue(TEXT("Any three sets can fund the launch without optional orders"),1000+Cheapest[0]+Cheapest[1]+Cheapest[2]>=9500);
    TestTrue(TEXT("Caves carry a deterministic black pearl route"),
        Sailing::Seabed::Deposit({1,1},Sailing::Seabed::EKind::Cave,0).Item==Pearl);
    const int32 CoastAndReef=1000+Cheapest[0]+Cheapest[1];
    TestEqual(TEXT("Sonar-first balance after purchase"),CoastAndReef-6000,820);
    TestEqual(TEXT("Phone-first balance after reports and sonar"),CoastAndReef-3500+3*SurveyPairCredit-6000,20);
    TestEqual(TEXT("Full journal supports eight reports"),SurveyPairs(AllowedMask()),8);
    uint32 Journal=0;
    TestEqual(TEXT("Shop supplies are not collection types"),Discover(FullFlask,Journal),0);
    return true;
}
#endif
