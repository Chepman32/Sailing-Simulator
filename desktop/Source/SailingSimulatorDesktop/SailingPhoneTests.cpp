#if WITH_DEV_AUTOMATION_TESTS
#include "Engine/Engine.h"
#include "UnrealClient.h"
#include "Engine/GameViewportClient.h"
#include "GameFramework/HUDHitBox.h"
#include "Slate/SceneViewport.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "SailingWeather.h"
#include "Engine/GameInstance.h"
#include "InputKeyEventArgs.h"
#include "Kismet/GameplayStatics.h"
#include "SailingPortState.h"
#include "SailingPortBalance.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/ScopeExit.h"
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
#include "SailingPhoneFinance.h"
#include "SailingPhonePhotos.h"
#include "SailingHands.h"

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
    TestTrue(TEXT("The phone opens on the launcher"),Player->GetPanel()==ESailingPanel::Phone &&
        Player->Phone().App==Sailing::Phone::EApp::Home);
    Tap(EKeys::One);
    TestEqual(TEXT("1 opens Messages"),Player->GetPhonePage(),0);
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
    Tap(EKeys::Two);
    TestTrue(TEXT("Reopening Collection keeps the first recorded find"),
        Player->GetPanel()==ESailingPanel::Phone && Player->GetPhonePage()==1 && Coast().Contains(TEXT("1/8")));
    Tap(EKeys::I);

    if (!TestTrue(TEXT("Pick up another type after reading the note"),
        Island->CollectFieldFind(Wallet,EItem::Fibre,nullptr,Credits))) return false;
    Tap(EKeys::I);
    Tap(EKeys::Two);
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
    Tap(EKeys::One);
    TestFalse(TEXT("Two of three crabs do not trigger the submission hint"),HasOrderHint());
    const int64 BeforeReady=Wallet.Balance();
    Tap(EKeys::Four);
    TestEqual(TEXT("4 cannot submit a partial order"),Wallet.Balance(),BeforeReady);
    Tap(EKeys::I);

    for (const EItem Item : {EItem::ShoreCrab,EItem::SeaGlass,EItem::SeaGlass})
        if (!TestTrue(TEXT("Collect the rest of the items for both orders"),
            Island->CollectFieldFind(Wallet,Item,nullptr,Credits))) return false;
    Tap(EKeys::I);
    Tap(EKeys::One);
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
    TestEqual(TEXT("3 then 4 buys the existing Survey Phone"),Wallet.Balance(),BeforeUpgrade-Sailing::Balance::PhonePrice);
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
    const auto OriginalFunds=Wallet.Checkpoint();
    // This test spends and earns credits, and swaps in a deserialized save. Leave the
    // initial volatile wallet and field journal intact for the next automation test.
    Island.InitFieldCollection(Wallet);
    TArray<int32> OriginalCargo;
    Wallet.ReadSnapshot(OriginalCargo);
    const TStrongObjectPtr<USailingPortSave> Original(Island.Economy.Get());
    Island.Economy=DuplicateObject(Original.Get(),&Island);
    ON_SCOPE_EXIT
    {
        Island.Economy=Original.Get();
        TestTrue(TEXT("Restore volatile wallet"),Wallet.RestoreSnapshot(OriginalFunds,OriginalCargo));
    };
    TestFalse(TEXT("No old event on the chart"),Island.EventLocation().IsSet());
    TestFalse(TEXT("No old contract on the chart"),Island.ContractLocation().IsSet());
    Tap(EKeys::I);
    if (!TestTrue(TEXT("I opens the phone"),Player->GetPanel()==ESailingPanel::Phone)) return false;
    Tap(EKeys::One);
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
    TestEqual(TEXT("Four different shore finds pay the first set bonus"),Wallet.Balance(),BeforeShore+2130);
    const FVector ShoreEye=Diver.GetComponentLocation();
    const auto Surface=[&]{ Diver.Arrive(*Yacht,ShoreEye-FVector(0,0,162.),true); };
    if (!PickOnStarterCay(EItem::Kelp)) return false;
    Surface();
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
    TestEqual(TEXT("Charge for the handset once"),Wallet.Balance(),BeforePhone-Sailing::Balance::PhonePrice);
    Tap(EKeys::Four);
    Tap(EKeys::One);
    Tap(EKeys::Seven);
    TestEqual(TEXT("Earlier field records qualify"),Wallet.Balance(),BeforePhone-Sailing::Balance::PhonePrice+Sailing::Collection::SurveyPairCredit);
    TestTrue(TEXT("Duplicate kelp still goes into cargo"),Island.CollectFieldFind(Wallet,EItem::Kelp,nullptr,Discovery));
    TestEqual(TEXT("Duplicate kelp earns no new discovery credit"),Discovery,0);
    Tap(EKeys::Seven);
    TestEqual(TEXT("A duplicate cannot form another pair"),Wallet.Balance(),BeforePhone-Sailing::Balance::PhonePrice+Sailing::Collection::SurveyPairCredit);
    Tap(EKeys::I);
    for (const auto Item : {EItem::Wire,EItem::EmptyFlask})
        if (!PickOnStarterCay(Item)) return false;
    Surface();
    Tap(EKeys::I);
    Tap(EKeys::One);
    const int64 BeforeReport=Wallet.Balance();
    const int64 Revision=Island.Economy->Revision;
    const auto ReportIncome=Wallet.Total(ESailingFlow::Orders);
    Island.Economy->Revision=MAX_int64;
    Tap(EKeys::Seven);
    TestEqual(TEXT("Failed save reverses the report credit"),Wallet.Balance(),BeforeReport);
    TestEqual(TEXT("Failed report does not count towards income"),Wallet.Total(ESailingFlow::Orders),ReportIncome);
    TestEqual(TEXT("Failed save leaves the report available"),Island.Economy->State.PaidSurveyPairs,1);
    Island.Economy->Revision=Revision;
    TArray<int32> BeforeCargo;
    Wallet.ReadSnapshot(BeforeCargo);
    Tap(EKeys::Seven);
    TestEqual(TEXT("Two newly matched pairs pay together"),Wallet.Balance(),BeforeReport+1500);
    TestTrue(TEXT("Reporting keeps the physical finds"),Island.Economy->Cargo==BeforeCargo);
    TestTrue(TEXT("Field route alone can now buy sonar"),Wallet.Balance()>=Sailing::Balance::SonarPrice);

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
    TestEqual(TEXT("Coast and reef route accounts for every credit"),Wallet.Balance(),Start+2130+3218+2250-2800-5200);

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
    TestTrue(TEXT("No phone at the cave floor"),Player->GetPanel()==ESailingPanel::None);
    Surface();
    Tap(EKeys::I);
    Tap(EKeys::One);
    Tap(EKeys::Seven);
    TestEqual(TEXT("The deep find pairs with the remaining shore type"),Wallet.Balance(),BeforeDive+1200+750);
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
    TestEqual(TEXT("Pay the wallet catalogue price for a refill cylinder"),Wallet.Balance(),SavedBalance+265);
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
    // Seven distinct finds always include two trios, at least one with a reef sample.
    const int32 Coast=1000+Cheapest[0]+CoastBatch;
    const int32 CoastAndReef=Coast+Cheapest[1]+ReefBatch;
    TestTrue(TEXT("Any four coast types fund the handset from a fresh wallet"),Coast>=Sailing::Balance::PhonePrice);
    TestTrue(TEXT("Any coast and reef set can fund sonar without paid orders"),CoastAndReef>=Sailing::Balance::SonarPrice);
    TestTrue(TEXT("Any three sets can fund the launch without optional orders"),CoastAndReef+Cheapest[2]>=Sailing::Balance::LaunchPrice);
    TestTrue(TEXT("Caves carry a deterministic black pearl route"),
        Sailing::Seabed::Deposit({1,1},Sailing::Seabed::EKind::Cave,0).Item==Pearl);
    TestEqual(TEXT("Sonar-first minimum balance"),CoastAndReef-Sailing::Balance::SonarPrice,870);
    TestEqual(TEXT("Phone-first minimum after reports and sonar"),
        CoastAndReef-Sailing::Balance::PhonePrice+3*SurveyPairCredit-Sailing::Balance::SonarPrice,320);
    uint32 Batch=0;
    for (auto Item : {ShoreCrab,Fibre,Fibre,FullFlask})
        TestEqual(TEXT("An identical type or store supply cannot complete a trio"),RecordSample(Item,0,Batch),0);
    TestEqual(TEXT("A mixed trio pays for its most challenging habitat"),RecordSample(Kelp,0,Batch),540);
    TestEqual(TEXT("New trios start empty"),Batch,0u);
    for (auto Item : {ShoreCrab,Fibre}) RecordSample(Item,AllowedMask(),Batch);
    TestEqual(TEXT("The complete journal rewards later expeditions"),RecordSample(Token,AllowedMask(),Batch),1200);
    TestEqual(TEXT("Full journal supports eight reports"),SurveyPairs(AllowedMask()),8);
    uint32 Journal=0;
    TestEqual(TEXT("Shop supplies are not collection types"),Discover(FullFlask,Journal),0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingHandReachTest,"Sailing.Phone.HandReach",
    EAutomationTestFlags::ClientContext|EAutomationTestFlags::EngineFilter)
bool FSailingHandReachTest::RunTest(const FString&)
{
    using namespace Sailing::Hands;
    double Error=0.,Jump=0.;
    for (int32 X=-4;X<=4;++X) for (int32 Z=-8;Z<=8;++Z)
    {
        const FVector Target(X*.94,.83,Z);
        FThumbPose Last=PhoneThumb(Target,0.);
        for (int32 I=0;I<=80;++I)
        {
            const auto Pose=PhoneThumb(Target,I/80.);
            for (double Delta : {(Pose.Base-Pose.Knuckle).Size()-4.12,(Pose.Knuckle-Pose.Joint).Size()-3.18,
                                 (Pose.Joint-Pose.Tip).Size()-2.69})
                Error=FMath::Max(Error,FMath::Abs(Delta));
            Jump=FMath::Max3(Jump,(Last.Knuckle-Pose.Knuckle).Size(),(Last.Joint-Pose.Joint).Size());
            Last=Pose;
        }
        if (!Last.Pad.Equals(Target,.001)) return TestTrue(TEXT("Pad meets glass"),false);
    }
    AddInfo(FString::Printf(TEXT("153 reaches: max link error %.6f cm, max joint step %.3f cm"),Error,Jump));
    TestTrue(TEXT("Constant thumb bone lengths"),Error<.001);
    TestTrue(TEXT("No joint flips while flexing"),Jump<1.);
    FSurface Surface;
    int32 Count=0;
    for (double Press : {0.,.5,1.})
    {
        Surface.PhoneGrip({-3.1,.83,6.7},Press);
        if (!Count) Count=Surface.Vertices.Num();
        TestEqual(TEXT("Regripping preserves vertex correspondence"),Surface.Vertices.Num(),Count);
        TSet<uint8> Nails;
        for (int32 I=Surface.Fingers;I<Surface.Vertices.Num();++I)
        {
            if (Surface.Vertices[I].ContainsNaN() || !Surface.Normals[I].IsNormalized() || Surface.UV[I].ContainsNaN())
                return TestTrue(TEXT("Finite finger positions, normals and UVs"),false);
            if (Surface.Colors[I].A>245) Nails.Add(Surface.Colors[I].A);
        }
        TestEqual(TEXT("One integrated nail per digit"),Nails.Num(),5);
    }
    Sailing::Phone::FTouch Touch;
    Touch.Begin({.09,.12},NAME_None);
    Touch.Age=Touch.PressTime()+.08f;
    const auto Before=Touch.AimUV();
    const double Reach=Touch.Pressure();
    Touch.Begin({.9,.87},NAME_None);
    TestTrue(TEXT("Retarget without snapping to rest"),Reach>0. && Touch.AimUV().Equals(Before) &&
             FMath::IsNearlyEqual(Touch.Pressure(),Reach));
    Touch.Age=Touch.ContactTime();
    TestTrue(TEXT("Next press makes contact"),Touch.AimUV().Equals(Touch.UV) && FMath::IsNearlyEqual(Touch.Pressure(),1.));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingPhoneGlassTest,"Sailing.Phone.Reflection",
    EAutomationTestFlags::ClientContext|EAutomationTestFlags::EngineFilter)

bool FSailingPhoneGlassTest::RunTest(const FString&)
{
    using namespace Sailing::Phone;
    for (const double Altitude : {6.,36.})
    {
        int32 Visible=0;
        const FVector Sun=FRotator(Altitude,-23.,0.).Vector();
        for (int I=0; I<360; ++I)
        {
            const FRotator View(0.,I,0.);
            const auto Glint=Highlight(View,Sun,1.f);
            if (Glint.B>.01f) ++Visible;
            if (Highlight(View,Sun,0.f).B!=0.f || Highlight(View,-Sun,1.f).B!=0.f)
                return TestTrue(TEXT("No direct reflection in darkness"),false);
        }
        AddInfo(FString::Printf(TEXT("Sun %.0f degrees: %d of 360 headings catch the sun"),Altitude,Visible));
        TestTrue(TEXT("Direct sun on 5-10 percent of headings"),Visible>=18 && Visible<=36);
    }
    return true;
}

class FPhoneScreenWalk final : public IAutomationLatentCommand
{
    TWeakObjectPtr<ASailingPlayerController> Player;
    FAutomationTestBase& Test;
    TWeakObjectPtr<ACameraActor> Camera;
    int32 Step=0, Frames=0;
    bool bDrawing=false, bStowing=false, bRaised=false;
    int64 Balance;
    FString Folder;

public:
    FPhoneScreenWalk(ASailingPlayerController& P,FAutomationTestBase& T) : Player(&P),Test(T),Balance(P.Coins())
    {
        FParse::Value(FCommandLine::Get(),TEXT("SailingPhoneShots="),Folder);
    }

    bool Update() override
    {
        using namespace Sailing::Phone;
        if (!Player.IsValid() || !Player->GetHUD()) { Test.AddError(TEXT("Missing phone HUD")); return true; }
        const auto Tap=[&](FKey Key)
        {
            Player->InputKey(FInputKeyEventArgs::CreateSimulated(Key,IE_Pressed,1.f));
            Player->InputKey(FInputKeyEventArgs::CreateSimulated(Key,IE_Released,0.f));
        };
        const FKey Apps[]={EKeys::I,EKeys::One,EKeys::Two,EKeys::Three,EKeys::Four,
            EKeys::Five,EKeys::Six,EKeys::Seven,EKeys::Eight};
        const TCHAR* Screens[]={TEXT("Home"),TEXT("Messages"),TEXT("Collection"),TEXT("Store"),
            TEXT("Map"),TEXT("Guide"),TEXT("Dialler"),TEXT("Tasks"),TEXT("Weather"),TEXT("Call"),TEXT("Reflection")};
        const auto* Boat=Player->GetPawn<ASailingYachtPawn>();
        if (!Boat || ++Frames>200) { Test.AddError(TEXT("Phone animation timed out")); return true; }
        const float Lift=Boat->PhoneLift();
        if (Step==UE_ARRAY_COUNT(Screens))
        {
            if (!bStowing && Lift<.7f && Lift>0.f)
            {
                bStowing=true;
                Test.TestNull(TEXT("No input during stow"),Player->GetHUD()->GetHitBoxWithName(TEXT("PhoneBack")));
                if (!Folder.IsEmpty()) FScreenshotRequest::RequestScreenshot(Folder / TEXT("Stowing.png"),false,false);
            }
            if (Lift>0.f || FScreenshotRequest::IsScreenshotRequested()) return false;
            Test.TestTrue(TEXT("Arm returns to pocket"),bStowing && Player->GetPanel()==ESailingPanel::None);
            return true;
        }
        if (Frames==1)
        {
            if (Step>1) Tap(EKeys::Home);
            if (Step==1)
            {
                // Clicking a launcher icon must leave the app and thumb untouched.
                auto* View=Player->GetWorld()->GetGameViewport()->GetGameViewport();
                const FVector2D Pixels(View->GetSizeXY());
                const FVector2D Point(Pixels.X*.5,Pixels.Y*.375);
                const FGeometry Geometry=FGeometry::MakeRoot(Pixels,FSlateLayoutTransform());
                const TSet<FKey> Buttons{EKeys::LeftMouseButton};
                const FPointerEvent Event(0,Point,Point,Buttons,EKeys::LeftMouseButton,0,{});
                View->OnMouseButtonDown(Geometry,Event);
                View->OnMouseButtonUp(Geometry,Event);
                Test.TestTrue(TEXT("Free look hides the cursor and ignores glass clicks"),
                    !Player->bShowMouseCursor && Player->Phone().App==EApp::Home && Player->PhoneTouch().Pending.IsNone());
                Tap(EKeys::One);
            }
            else if (Step<UE_ARRAY_COUNT(Apps)) Tap(Apps[Step]);
            else if (Step==9)
            {
                Tap(EKeys::Six);
                Tap(EKeys::One); Tap(EKeys::Zero); Tap(EKeys::Three); Tap(EKeys::BackSpace);
                Tap(EKeys::Two); Tap(EKeys::Enter);
                Test.TestTrue(TEXT("Dial 102 after correcting a digit"),Player->Phone().bCalling && Player->Phone().Contact()==1);
            }
            else if (!Folder.IsEmpty() && Player->WorldWeather())
            {
                Camera=Player->GetWorld()->SpawnActor<ACameraActor>();
                Camera->GetCameraComponent()->bConstrainAspectRatio=false;
                const auto Sun=Player->WorldWeather()->SunDirection().Rotation();
                Camera->SetActorLocationAndRotation(Player->GetPawn()->GetActorLocation()+FVector(0,0,1700),
                    FRotator(0,Sun.Yaw-180.+2.*Yaw-5.,0));
                Player->SetViewTarget(Camera.Get());
            }
            return false;
        }
        if (Step==0 && Lift<1.f)
        {
            if (Lift>.48f && !bDrawing)
            {
                bDrawing=true;
                Test.TestNull(TEXT("No input during draw"),Player->GetHUD()->GetHitBoxWithName(TEXT("PhoneBack")));
                if (!Folder.IsEmpty()) FScreenshotRequest::RequestScreenshot(Folder / TEXT("Drawing.png"),false,false);
            }
            return false;
        }
        if (Step==0 && !bRaised)
        {
            Test.TestTrue(TEXT("Hand reaches reading pose"),bDrawing);
            Frames=3;
            bRaised=true;
        }
        if (Frames==4 && Player->PhoneTouch().Age<FTouch::Release)
        {
            Frames=3;
            return false;
        }
        if (Frames==4)
        {
            const EApp Expected=Step==0 || Step==10 ? EApp::Home : Step==9 ? EApp::Dialler : EApp(Step-1);
            Test.TestTrue(Screens[Step],Player->GetPanel()==ESailingPanel::Phone && Player->Phone().App==Expected);
            auto* HUD=CastChecked<ASailingTrialHUD>(Player->GetHUD());
            FVector2D UV;
            Test.TestTrue(TEXT("Rendered Back target"),HUD->PhoneTarget(TEXT("PhoneBack"),UV));
            Test.TestNull(TEXT("No pointer hitbox on glass"),HUD->GetHitBoxWithName(TEXT("PhoneBack")));
            if (Step==0)
                for (int32 I=0; I<int32(EApp::Home); ++I) Test.TestTrue(TEXT("Launcher icon"),HUD->PhoneTarget(FName(TEXT("PhonePage"),I+1),UV));
            if (!Folder.IsEmpty())
                FScreenshotRequest::RequestScreenshot(Folder / (FString(Screens[Step])+TEXT(".png")),false,false);
        }
        if (Frames<7 || FScreenshotRequest::IsScreenshotRequested()) return false;
        Frames=0;
        if (Step==9)
        {
            Tap(EKeys::Enter);
            Test.TestFalse(TEXT("Hang up"),Player->Phone().bCalling);
            Tap(EKeys::BackSpace);
            Test.TestTrue(TEXT("Back to launcher"),Player->Phone().App==EApp::Home);
        }
        if (++Step<UE_ARRAY_COUNT(Screens)) return false;
        if (Camera.IsValid())
        {
            Player->SetViewTarget(Player->GetPawn());
            Camera->Destroy();
        }
        Test.TestEqual(TEXT("Browsing and calling are free"),Player->Coins(),Balance);
        Tap(EKeys::I);
        return false;
    }
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingPhoneDisplayTest,"Sailing.Phone.Display",
    EAutomationTestFlags::ClientContext|EAutomationTestFlags::NonNullRHI|EAutomationTestFlags::EngineFilter)
bool FSailingPhoneDisplayTest::RunTest(const FString&)
{
    auto* World=GEngine->GetCurrentPlayWorld();
    auto* Player=World ? Cast<ASailingPlayerController>(World->GetFirstPlayerController()) : nullptr;
    if (!TestTrue(TEXT("Run on volatile Coral Pass"),Player && World->GetMapName().EndsWith(TEXT("CoralPass")) &&
        FParse::Param(FCommandLine::Get(),TEXT("SailingMeridianVolatile")))) return false;
    ADD_LATENT_AUTOMATION_COMMAND(FPhoneScreenWalk(*Player,*this));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingPocketTest,"Sailing.Phone.Pocket",
    EAutomationTestFlags::ClientContext|EAutomationTestFlags::NonNullRHI|EAutomationTestFlags::EngineFilter)
bool FSailingPocketTest::RunTest(const FString&)
{
    auto* World=GEngine->GetCurrentPlayWorld();
    auto* Player=World ? Cast<ASailingPlayerController>(World->GetFirstPlayerController()) : nullptr;
    auto* Boat=Player ? Player->GetPawn<ASailingYachtPawn>() : nullptr;
    if (!TestTrue(TEXT("Run on volatile Coral Pass"),Boat && World->GetMapName().EndsWith(TEXT("CoralPass")) &&
        FParse::Param(FCommandLine::Get(),TEXT("SailingMeridianVolatile")))) return false;
    FString Motion;
    FParse::Value(FCommandLine::Get(),TEXT("SailingPhoneMotion="),Motion);
    const auto View=Boat->CurrentView();
    const auto* Helm=Cast<UCameraComponent>(Boat->GetDefaultSubobjectByName(TEXT("HelmCamera")));
    if (!TestNotNull(TEXT("Helm eye"),Helm)) return false;
    const bool bActive=Helm->IsActive();
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([=,this,Step=0,Frame=0,Tick=0,Previous=0.f]() mutable
    {
        if (++Tick>360) { AddError(TEXT("Pocket transition timed out")); return true; }
        const auto Tap=[&](FKey Key)
        {
            Player->InputKey(FInputKeyEventArgs::CreateSimulated(Key,IE_Pressed,1.f));
            Player->InputKey(FInputKeyEventArgs::CreateSimulated(Key,IE_Released,0.f));
        };
        const float Lift=Boat->PhoneLift();
        if (Step==0) { Tap(EKeys::I); ++Step; }
        else if (Step==1 && Lift>.52f)
        {
            Tap(EKeys::I);
            TestTrue(TEXT("Reversing preserves current pose"),Lift<1.f && Boat->PhoneLift()==Lift);
            ++Step;
        }
        else if (Step==2)
        {
            TestTrue(TEXT("Interrupted draw descends continuously"),Lift<=Previous && Previous-Lift<.2f);
            if (Lift==0.f) ++Step;
        }
        else if (Step>=3)
        {
            if (Frame==12) Tap(EKeys::I);
            if (Step==3 && Lift==1.f)
            {
                if (!Boat->Explorer().Away()) TestTrue(TEXT("At the wheel in first person"),Helm->IsActive());
                TestEqual(TEXT("Home after interrupted draw"),Player->Phone().App,Sailing::Phone::EApp::Home);
                ++Step;
            }
            if (Step==4 && (Motion.IsEmpty() || Frame>=63)) { Tap(EKeys::Four); ++Step; }
            else if (Step==5 && (Motion.IsEmpty() || Frame>=103))
            {
                TestTrue(TEXT("Chart on glass"),Player->Phone().App==Sailing::Phone::EApp::Map);
                Tap(EKeys::Escape);
                ++Step;
            }
            if (Step==6 && Lift==0.f && (Motion.IsEmpty() || Frame>133))
            {
                TestTrue(TEXT("Esc restores view"),Boat->CurrentView()==View && Helm->IsActive()==bActive && Player->GetPanel()==ESailingPanel::None);
                return true;
            }
            if (!Motion.IsEmpty())
                FScreenshotRequest::RequestScreenshot(Motion / FString::Printf(TEXT("%04d.png"),Frame),false,false);
            ++Frame;
        }
        Previous=Lift;
        return false;
    }));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingPhoneBankTest,"Sailing.Phone.Bank",
    EAutomationTestFlags::ClientContext|EAutomationTestFlags::EngineFilter)
bool FSailingPhoneBankTest::RunTest(const FString&)
{
    using namespace Sailing::Phone;
    auto* World=GEngine->GetCurrentPlayWorld();
    auto* PC=World ? Cast<ASailingPlayerController>(World->GetFirstPlayerController()) : nullptr;
    auto* Boat=PC ? PC->GetPawn<ASailingYachtPawn>() : nullptr;
    if (!TestTrue(TEXT("Run on volatile Coral Pass"),Boat && Boat->Meridian() &&
        FParse::Param(FCommandLine::Get(),TEXT("SailingMeridianVolatile")))) return false;
    auto& City=*Boat->Meridian();
    auto& Wallet=*World->GetGameInstance()->GetSubsystem<USailingWallet>();
    City.InitFieldCollection(Wallet);
    const TStrongObjectPtr<USailingPortSave> Profile(City.Economy.Get());
    City.Economy=NewObject<USailingPortSave>(&City);
    const auto Before=Wallet.Checkpoint();
    TArray<int32> Cargo;
    Wallet.ReadSnapshot(Cargo);
    ON_SCOPE_EXIT { City.Economy=Profile.Get(); Wallet.RestoreSnapshot(Before,Cargo); };
    auto& P=City.Economy->State;
    City.Economy->Balance=700;
    City.Economy->Cargo=Cargo;
    City.Economy->Revision=1;
    P.Savings=300;
    P.ContactTransfers={55,0,0};
    const int64 Income=Wallet.Income();
    TestTrue(TEXT("The old account becomes spendable exactly once"),City.Economy->RestoreWallet(Wallet) &&
        City.Economy->RestoreWallet(Wallet) && Wallet.Balance()==1000 && P.Savings==0 &&
        P.ContactTransfers[0]==55 && Wallet.Income()==Income);
    const FFinancePlan First(City,Wallet);
    TestTrue(TEXT("First goal and its store row agree"),First.Focus==DealButton(EDeal::Tank) &&
        First.Destination==EApp::Market && First.Goal.Price==City.PhoneOffer(EDeal::Tank).Price);
    City.TrackSavingsGoal(First.Previous);
    TestTrue(TEXT("Goal navigation wraps around"),FFinancePlan(City,Wallet).Next==First.Id);
    City.TrackSavingsGoal(TEXT("Megayacht"));
    const FFinancePlan YachtGoal(City,Wallet);
    TestTrue(TEXT("Planning a refit includes both missing vessels"),YachtGoal.Service==EMeridianService::Yard &&
        YachtGoal.Goal.Price==Sailing::Balance::ShipPrices[0]+Sailing::Balance::ShipPrices[1]+Sailing::Balance::LaunchPrice);
    P.SurveyChapter=4;
    TestEqual(TEXT("Survey chapters reduce the price shown for the refit"),
        FFinancePlan(City,Wallet).Goal.Price,YachtGoal.Goal.Price-4*Sailing::Balance::ChapterDiscount);
    P.SurveyChapter=0;
    P.ProjectStage=3;
    P.bResort=true;
    TestEqual(TEXT("The total property discount is already included in the purchase quote"),
        City.PhoneOffer(EDeal::Penthouse).Price,60000);
    P.ProjectStage=0;
    P.bResort=false;
    FState S;
    const auto Pay=[&](EDeal Deal)
    {
        S.Pending=Deal;
        City.PhoneTransaction(S,*Boat,Wallet);
    };
    Pay(EDeal::Tank);
    TestFalse(TEXT("No free tank"),P.bExtendedTank);
    Wallet.Credit(2000000);
    Pay(EDeal::Stake);
    TestEqual(TEXT("Influence rules apply remotely"),P.CompanyShares,0);
    const auto Seconds=Boat->Explorer().AirSecondsAtDepth();
    const auto Budget=Wallet.Balance();
    Pay(EDeal::Tank); Pay(EDeal::Tank);
    TestTrue(TEXT("Tank bought once and reserve volume conserved"),P.bExtendedTank && Wallet.Balance()==Budget-Sailing::Balance::TankPrice &&
        FMath::IsNearlyEqual(Boat->Explorer().AirSecondsAtDepth(),Seconds*1.5f,.01f) &&
        FMath::IsNearlyEqual(Boat->Explorer().ReserveFraction()*1.5f,Sailing::Cargo::FlaskAir));
    for (auto Deal : {EDeal::Car,EDeal::Buggy,EDeal::Offroad,EDeal::Launch})
    {
        const auto Price=City.PhoneOffer(Deal).Price;
        const auto Start=Wallet.Balance();
        Pay(Deal); Pay(Deal); Pay(Deal);
        TestTrue(TEXT("Ownership and one engine upgrade"),City.PhoneOffer(Deal).bSold && Wallet.Balance()==Start-Price-Price/5);
    }
    City.TrackSavingsGoal(First.Id);
    TestTrue(TEXT("Completed goals leave the list"),FFinancePlan(City,Wallet).Id!=First.Id);
    City.TrackSavingsGoal(YachtGoal.Id);
    TestTrue(TEXT("The same refit no longer budgets a second launch"),
        FFinancePlan(City,Wallet).Goal.Price==YachtGoal.Goal.Price-Sailing::Balance::LaunchPrice);
    const auto Funds=Wallet.Balance();
    const auto Expenses=Wallet.Expenses();
    City.Economy->Revision=MAX_int64;
    P.Influence=80;
    Pay(EDeal::Stake);
    City.PhoneAction(2,0,Wallet);
    TestTrue(TEXT("A failed save rolls back both the trade and the phone receipt"),
        Wallet.Balance()==Funds && !P.bSurveyPhone && !P.CompanyShares && Wallet.Expenses()==Expenses);
    City.Economy->Revision=20;
    const int32 Investment=Sailing::Balance::StakePrices[0]+Sailing::Balance::ResortPrice+Sailing::Balance::PenthousePrice-Sailing::Balance::ResortDiscount;
    const int64 PreviousInvestment=Wallet.Total(ESailingFlow::Business);
    Pay(EDeal::Stake); Pay(EDeal::Resort); Pay(EDeal::Penthouse);
    TestTrue(TEXT("Tower projects charge the quoted prices to the correct category"),
        P.CompanyShares==1 && P.bResort && P.bPenthouse && Wallet.Balance()==Funds-Investment &&
        Wallet.Total(ESailingFlow::Business)==PreviousInvestment+Investment);
    TArray<uint8> Bytes;
    UGameplayStatics::SaveGameToMemory(City.Economy,Bytes);
    const auto* Saved=Cast<USailingPortSave>(UGameplayStatics::LoadGameFromMemory(Bytes));
    TestTrue(TEXT("Phone upgrades and account survive save/load"),Saved && Saved->State.Valid() && Saved->State.EngineKits==15 &&
        Saved->State.bExtendedTank && Saved->State.Savings==0 && Saved->State.ContactTransfers==P.ContactTransfers);
    TestTrue(TEXT("The tracked goal survives save/load"),Saved && Saved->State.SavingsGoal==TEXT("Megayacht"));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingPhoneAppsTest,"Sailing.Phone.Apps",
    EAutomationTestFlags::ClientContext|EAutomationTestFlags::NonNullRHI|EAutomationTestFlags::EngineFilter)
bool FSailingPhoneAppsTest::RunTest(const FString&)
{
    using namespace Sailing::Phone;
    auto* World=GEngine->GetCurrentPlayWorld();
    auto* PC=World ? Cast<ASailingPlayerController>(World->GetFirstPlayerController()) : nullptr;
    auto* Boat=PC ? PC->GetPawn<ASailingYachtPawn>() : nullptr;
    if (!TestTrue(TEXT("Run on volatile Coral Pass"),Boat && Boat->Meridian() &&
        FParse::Param(FCommandLine::Get(),TEXT("SailingMeridianVolatile")))) return false;
    FString Dir,Motion;
    FParse::Value(FCommandLine::Get(),TEXT("SailingPhoneShots="),Dir);
    FParse::Value(FCommandLine::Get(),TEXT("SailingAppsMotion="),Motion);
    const FName OriginalGoal=Boat->Meridian()->PhoneAccount().SavingsGoal;
    const bool TestPhoto=FParse::Param(FCommandLine::Get(),TEXT("SailingMissionPhoto"));
    const int64 InitialCash=PC->Coins();
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([=,this,Frame=0,Step=0,Wait=0,Shot=false]() mutable
    {
        if (++Frame>900) { AddError(TEXT("Phone apps timed out")); return true; }
        auto* HUD=CastChecked<ASailingTrialHUD>(PC->GetHUD());
        const auto Tap=[&](FKey Key)
        {
            PC->InputKey(FInputKeyEventArgs::CreateSimulated(Key,IE_Pressed,1.f));
            PC->InputKey(FInputKeyEventArgs::CreateSimulated(Key,IE_Released,0.f));
        };
        const auto Select=[&](FName Name,int32 Row=0,int32 Column=0)
        {
            for (int32 I=0;I<=Row;++I) Tap(EKeys::Down);
            for (int32 I=0;I<Column;++I) Tap(EKeys::Right);
            TestTrue(TEXT("Keyboard reaches expected target"),PC->Phone().Focus==Name);
            Tap(EKeys::Enter);
        };
        FVector2D Button;
        if (!Motion.IsEmpty())
            FScreenshotRequest::RequestScreenshot(Motion/FString::Printf(TEXT("%04d.png"),Frame),false,false);
        const auto Capture=[&](const TCHAR* Label)
        {
            if (!Dir.IsEmpty() && Motion.IsEmpty()) FScreenshotRequest::RequestScreenshot(Dir/(FString(Label)+TEXT(".png")),false,false);
        };
        const auto& S=PC->Phone();
        if (Step==0) { Boat->Meridian()->TrackSavingsGoal(NAME_None); Tap(EKeys::I); ++Step; return false; }
        if (Step==25) { Boat->Meridian()->TrackSavingsGoal(OriginalGoal); return Boat->PhoneLift()==0; }
        if (Step==21 && PC->PhoneTouch().Pressure()>.98 && PC->PhoneTouch().Age<PC->PhoneTouch().PressTime())
            Capture(TEXT("FarReach"));
        if (!Shot && Step==2 && PC->PhoneTouch().Pressure()>.97)
        {
            Capture(TEXT("Thumb"));
            Shot=true;
        }
        if (Step==22 && S.bLocalMap && PC->PhoneTouch().Age>PC->PhoneTouch().PressTime()+.03f && PC->PhoneTouch().Age<.47f)
            TestTrue(TEXT("Zoom passes through intermediate scales"),S.MapZoom>0 && S.MapZoom<1);
        if (Boat->PhoneLift()<1.f || PC->PhoneTouch().Age<FTouch::Release) return false;
        // A screenshot request captures the end of the frame. Let it finish before changing apps.
        constexpr const TCHAR* Labels[]={TEXT(""),TEXT("Grid"),TEXT("Camera"),TEXT(""),TEXT("Gallery"),TEXT("Photo"),
            TEXT(""),TEXT("Finance"),TEXT("Activity"),TEXT(""),TEXT("Goal"),TEXT("Investments"),
            TEXT(""),TEXT("GoalStore"),TEXT(""),TEXT("Focus"),TEXT("Market"),
            TEXT(""),TEXT("Transport"),TEXT("Confirm"),TEXT(""),TEXT(""),TEXT("LocalMap"),TEXT(""),TEXT("Recent")};
        if (++Wait==4 && *Labels[Step] && Step!=22) Capture(Labels[Step]);
        if (Step==22 && Wait==20) Capture(TEXT("LocalMap"));
        if (Step==2 && (Wait==1 || Wait==(Motion.IsEmpty() ? 4 : 11)))
            PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::D,Wait==1 ? IE_Pressed : IE_Released,Wait==1 ? 1.f : 0.f));
        if (Wait<(Step==22 || Step==23 ? 25 : Motion.IsEmpty() ? 6 : 17)) return false;
        Wait=0;
        switch (Step++)
        {
        case 1:
        {
            FMinimalViewInfo Before,After;
            Boat->CalcCamera(0.f,Before);
            PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::MouseX,IE_Axis,80.f));
            Boat->CalcCamera(0.f,After);
            TestTrue(TEXT("Mouse turns the view with the phone up"),FMath::Abs(FRotator::NormalizeAxis(After.Rotation.Yaw-Before.Rotation.Yaw))>1.);
            if (TestPhoto) { Tap(EKeys::Seven); Tap(EKeys::Four); }
            else Select(AppButton(EApp::Camera),2);
            break;
        }
        case 2: TestTrue(TEXT("Camera active"),S.App==EApp::Camera && PC->Photos() && HUD->PhoneTarget(TEXT("Shutter"),Button));
            TestTrue(TEXT("WASD rotates the lens"),S.Aim.Yaw>0.);
            PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::MouseWheelAxis,IE_Axis,1.f));
            TestEqual(TEXT("Wheel leaves lens alone"),S.Zoom,1.f);
            Tap(EKeys::Equals);
            TestEqual(TEXT("Keyboard zooms lens"),S.Zoom,2.f);
            Tap(EKeys::SpaceBar); break;
        case 3: TestTrue(TEXT("Photo created"),PC->Photos() && PC->Photos()->Count()>0);
            if (TestPhoto) TestTrue(TEXT("A saved image pays and completes the trial"),
                PC->Coins()==InitialCash+Sailing::Missions::PhotoReward && S.Practice.Active==Sailing::Missions::ETrial::None);
            Tap(EKeys::Down); Tap(EKeys::Left); Tap(EKeys::Enter); break;
        case 4: TestTrue(TEXT("Photo decoded"),S.App==EApp::Gallery && PC->Photos() && PC->Photos()->Image(0));
            Tap(EKeys::Enter); break;
        case 5: TestEqual(TEXT("Open first picture"),S.Photo,0);
            Tap(EKeys::Home); break;
        case 6: Select(AppButton(EApp::Finance),3); break;
        case 7: TestTrue(TEXT("Finance active"),S.App==EApp::Finance);
            Select(TEXT("FinanceActivity")); break;
        case 8: TestTrue(TEXT("Breakdown opens without a transfer keypad"),S.FinancePage==EFinancePage::Activity);
            Select(TEXT("FinanceOverview")); break;
        case 9: Select(TEXT("NextGoal"),1,1); break;
        case 10: TestFalse(TEXT("Tracking a purchase"),Boat->Meridian()->PhoneAccount().SavingsGoal.IsNone());
            Select(TEXT("Investments"),2); break;
        case 11: TestTrue(TEXT("Investments retain confirmation"),S.FinancePage==EFinancePage::Investments && S.Pending==EDeal::None);
            Tap(EKeys::BackSpace); break;
        case 12: Select(TEXT("OpenGoal"),2); break;
        case 13: TestTrue(TEXT("The selected goal opens its row without buying"),
            S.Focus==FFinancePlan(*Boat->Meridian(),PC->Wallet()).Focus && S.Pending==EDeal::None);
            Tap(EKeys::Home); break;
        case 14: Tap(EKeys::Down); Tap(EKeys::Down); Tap(EKeys::Down); Tap(EKeys::Down); Tap(EKeys::Right); break;
        case 15: TestTrue(TEXT("Grid keyboard navigation"),S.Focus==AppButton(EApp::Market));
            Tap(EKeys::Enter); break;
        case 16: TestTrue(TEXT("Market active"),S.App==EApp::Market);
            Tap(EKeys::Home); break;
        case 17: Select(AppButton(EApp::Transport),3,2); break;
        case 18: TestTrue(TEXT("Transport active"),S.App==EApp::Transport);
            Tap(EKeys::Enter); break;
        case 19: TestTrue(TEXT("Confirmation before spending"),S.Pending==EDeal::Car);
            Tap(EKeys::Home); break;
        case 20: TestTrue(TEXT("Leaving cancels the invoice"),S.App==EApp::Home && S.Pending==EDeal::None);
            Select(AppButton(EApp::Map)); break;
        case 21: TestTrue(TEXT("Top-left target"),S.App==EApp::Map);
            PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::MouseWheelAxis,IE_Axis,1.f));
            TestFalse(TEXT("Wheel leaves map alone"),S.bLocalMap);
            Select(TEXT("PhoneZoom")); break;
        case 22: TestTrue(TEXT("Zoomed in"),S.MapZoom==1.f);
            Tap(EKeys::Hyphen); break;
        case 23: TestTrue(TEXT("Zoomed out"),S.MapZoom==0.f);
            Tap(EKeys::End); break;
        case 24: TestTrue(TEXT("Bottom-right target"),S.App==EApp::Recent && !S.Recent.IsEmpty() && S.Recent[0]==EApp::Map);
            Tap(EKeys::I); break;
        }
        return false;
    }));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingWetCameraTest,"Sailing.Phone.Underwater",
    EAutomationTestFlags::ClientContext|EAutomationTestFlags::NonNullRHI|EAutomationTestFlags::EngineFilter)
bool FSailingWetCameraTest::RunTest(const FString&)
{
    auto* World=GEngine->GetCurrentPlayWorld();
    auto* PC=World ? Cast<ASailingPlayerController>(World->GetFirstPlayerController()) : nullptr;
    auto* Boat=PC ? PC->GetPawn<ASailingYachtPawn>() : nullptr;
    if (!TestTrue(TEXT("Run on volatile Coral Pass"),Boat &&
        FParse::Param(FCommandLine::Get(),TEXT("SailingMeridianVolatile")))) return false;
    auto* Previous=PC->GetViewTarget();
    auto* Camera=World->SpawnActor<ACameraActor>();
    Camera->SetActorLocation(FVector(Boat->GetActorLocation().X,Boat->GetActorLocation().Y,-500.));
    PC->SetViewTarget(Camera);
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([=,this,Frame=0]() mutable
    {
        if (++Frame<5) return false;
        FPhonePhotos Photos;
        Sailing::Phone::FState State;
        State.Open(Sailing::Phone::EApp::Camera);
        PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::I,IE_Pressed,1.f));
        PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::I,IE_Released,0.f));
        TestTrue(TEXT("Phone stays in the pocket"),PC->GetPanel()==ESailingPanel::None && Boat->PhoneLift()==0.f);
        Photos.Shoot(*PC,*Boat,State);
        TestTrue(TEXT("Shutter refuses underwater shots"),Photos.Count()==0 && State.Feedback==TEXT("Phone unavailable underwater"));
        Photos.Stop();
        PC->SetViewTarget(Previous);
        Camera->Destroy();
        return true;
    }));
    return true;
}
#endif
