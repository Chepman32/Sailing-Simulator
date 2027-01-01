#if WITH_DEV_AUTOMATION_TESTS
#include "SailingLocalMissions.h"
#include "SailingMegaIsland.h"
#include "SailingMissionGuide.h"
#include "SailingPlayerController.h"
#include "SailingPortMissions.h"
#include "SailingPortState.h"
#include "SailingTrial.h"
#include "SailingWallet.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "InputKeyEventArgs.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingPracticeTest,"Sailing.Phone.Practice",
    EAutomationTestFlags::ClientContext|EAutomationTestFlags::EngineFilter)

bool FSailingPracticeTest::RunTest(const FString&)
{
    using namespace Sailing::Missions;
    FPractice Task;
    const uint8 Paid=AwardBit(ETrial::Photo)|AwardBit(ETrial::Helm);
    TestTrue(TEXT("Skip completed trials, including when cycling past the last one"),
        Task.Available(0)==ETrial::Photo && Task.Available(0,true)==ETrial::Helm &&
        Task.Available(Paid)==ETrial::Dive && Task.Available(Paid|AwardBit(ETrial::Dive),true)==ETrial::None);
    Task.Begin(ETrial::Helm);
    const auto Steer=[&](double X,bool AtHelm=true)
    {
        return Task.Advance(.25f,FVector2D(X,0.),AtHelm,false,0.f);
    };
    Steer(0.);
    Steer(.1);
    Steer(1000.);
    Steer(1005.,false);
    Steer(1010.);
    TestEqual(TEXT("Pier drift, fast travel and returning to the wheel add no distance"),Task.Meters,0.);
    const FString Initial=Task.Progress();
    for (int32 I=1; I<50; ++I)
        if (!TestFalse(TEXT("No payout before 250 m"),Steer(1010.+I*5.))) return false;
    TestTrue(TEXT("Progress changes without opening the handset"),Task.Meters==245. && Initial!=Task.Progress());
    TestTrue(TEXT("The final five metres can be sailed on the opposite heading"),Steer(1250.));
    Task.Begin(ETrial::Dive);
    TestTrue(TEXT("Switching trials resets distance and the last helm fix"),!Task.Previous && Task.Meters==0.);
    const auto Swim=[&](float Depth,bool Swimming=true)
    {
        return Task.Advance(.1f,FVector2D::ZeroVector,!Swimming,Swimming,Depth);
    };
    TestFalse(TEXT("Shallow dips do not qualify"),Swim(2.99f) || Swim(0.f));
    const FString Descend=Task.Progress();
    TestFalse(TEXT("Reaching depth still requires an ascent"),Swim(3.f));
    TestTrue(TEXT("At depth the next instruction is to surface"),Task.bSubmerged && Task.Progress()!=Descend);
    TestFalse(TEXT("Returning to the wheel breaks the dive"),Swim(0.f,false) || Swim(0.f));
    TestTrue(TEXT("A continuous dive and ascent complete at the surface"),
        !Swim(3.1f) && !Swim(.1f) && Swim(0.f));
    Task.Begin(ETrial::None);
    TestFalse(TEXT("Stopping the trial cancels any pending ascent"),Task.bSubmerged || Swim(0.f));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingMissionProbe,"SailingProbe.Missions",
    EAutomationTestFlags::ClientContext|EAutomationTestFlags::EngineFilter)

bool FSailingMissionProbe::RunTest(const FString&)
{
    using namespace Sailing::Missions;
    using Sailing::Phone::EApp;
    if (!TestTrue(TEXT("Use -SailingMeridianVolatile in a fresh process"),
        FParse::Param(FCommandLine::Get(),TEXT("SailingMeridianVolatile")))) return false;
    auto* World=GEngine->GetCurrentPlayWorld();
    auto* Player=World ? Cast<ASailingPlayerController>(World->GetFirstPlayerController()) : nullptr;
    auto* Yacht=Player ? Player->GetPawn<ASailingYachtPawn>() : nullptr;
    auto* City=Yacht ? Yacht->Meridian() : nullptr;
    if (!TestTrue(TEXT("Run on Coral Pass"),City && Yacht->HasCoralCoast())) return false;
    auto& Wallet=*World->GetGameInstance()->GetSubsystem<USailingWallet>();
    City->InitFieldCollection(Wallet);
    const auto& Account=City->PhoneAccount();
    const auto& Chart=Player->ChartView();
    const int64 Start=Wallet.Balance();
    if (!TestTrue(TEXT("No earlier trials, orders or deliveries"),
        Account.LocalAwards==0 && Account.PhoneOrders==0 && Account.Active==INDEX_NONE && Start==1000)) return false;
    const auto Tap=[&](FKey Key)
    {
        Player->InputKey(FInputKeyEventArgs::CreateSimulated(Key,IE_Pressed,1.f));
        Player->InputKey(FInputKeyEventArgs::CreateSimulated(Key,IE_Released,0.f));
    };
    Tap(EKeys::I);
    Tap(EKeys::Seven);
    TestTrue(TEXT("I then 7 opens missions"),Player->Phone().App==EApp::Tasks);
    Tap(EKeys::Eight);
    TestTrue(TEXT("Change trial without starting it"),Player->Phone().Practice.Choice==ETrial::Helm &&
        Player->Phone().Practice.Active==ETrial::None);
    Tap(EKeys::Eight);
    Tap(EKeys::Eight);
    Tap(EKeys::Nine);
    TestTrue(TEXT("Browsing a route neither accepts it nor takes money"),Account.Offer==1 &&
        Account.Active==INDEX_NONE && Wallet.Balance()==Start);
    Tap(EKeys::Four);
    TestTrue(TEXT("The first mission opens the camera without paying for a preview"),
        Player->Phone().App==EApp::Camera && Player->Phone().Practice.Active==ETrial::Photo && Wallet.Balance()==Start);
    Tap(EKeys::I);
    // Exercise the completion callback without creating a real photo in the player's gallery.
    TestTrue(TEXT("A successful photo awards exactly once"),City->AwardPractice(Wallet,uint8(ETrial::Photo)) &&
        !City->AwardPractice(Wallet,uint8(ETrial::Photo)) && Wallet.Balance()==Start+PhotoReward);
    Tap(EKeys::I);
    Tap(EKeys::Seven);
    Tap(EKeys::Four);
    if (!TestTrue(TEXT("The next trial returns directly to sailing"),
        Player->GetPanel()==ESailingPanel::None && Player->Phone().Practice.Active==ETrial::Helm)) return false;
    const FVector Origin=Yacht->GetActorLocation();
    // Synchronous samples exercise the controller's centimetre-to-metre conversion.
    for (int32 I=0; I<=51; ++I)
    {
        Yacht->SetActorLocation(Origin+FVector(500.*I,0.,0.),false,nullptr,ETeleportType::TeleportPhysics);
        Player->PostProcessInput(.25f,false);
    }
    Yacht->SetActorLocation(Origin,false,nullptr,ETeleportType::TeleportPhysics);
    const int64 Earned=PhotoReward+HelmReward;
    TestTrue(TEXT("The helm objective pays on site, appears in Finance and releases the active trial"),
        Wallet.Balance()==Start+Earned && Wallet.Total(ESailingFlow::Port)==Earned &&
        Player->Phone().Practice.Active==ETrial::None && Account.LocalAwards==(AwardBit(ETrial::Photo)|AwardBit(ETrial::Helm)));
    Tap(EKeys::I);
    Tap(EKeys::One);
    Tap(EKeys::Four);
    const auto Crab=Target(*Yacht,ESailingMission::Order,0);
    TestTrue(TEXT("An incomplete order marks the actual nearest target and keeps Messages open"),
        Player->Phone().App==EApp::Messages && Chart.MissionKind()==ESailingMission::Order && Chart.MissionIndex()==0 &&
        Crab && Chart.HasWaypoint() && Chart.WaypointPosition()->Equals(Crab->PositionM));
    Tap(EKeys::Home);
    Tap(EKeys::Seven);
    Tap(EKeys::Seven);
    TestTrue(TEXT("The locked sonar task opens its offer without buying"),Player->Phone().App==EApp::Store &&
        Player->Phone().Focus==FName(TEXT("PhoneAction"),2) && !City->HasSonar());
    Tap(EKeys::Home);
    Tap(EKeys::Seven);
    Tap(EKeys::Six);
    const auto& Yard=Sailing::Islands::FirstStop(EMeridianService::Yard);
    TestTrue(TEXT("The locked survey points to the exact equipment pier without starting research"),
        Player->Phone().App==EApp::Map && Account.SurveyStage==0 && Chart.HasWaypoint() &&
        Chart.WaypointPosition()->Equals(Sailing::Meridian::OriginM+Yard.Pier()));
    Tap(EKeys::Home);
    Tap(EKeys::Seven);
    Tap(EKeys::Five);
    const auto Route=Target(*Yacht,ESailingMission::Delivery,Account.Active);
    TestTrue(TEXT("Accepting a contract replaces the order marker with the current delivery leg"),
        Player->GetPanel()==ESailingPanel::None && Account.Active!=INDEX_NONE && Account.Trip==EPortTrip::Accepted &&
        Chart.MissionKind()==ESailingMission::Delivery && Chart.MissionIndex()==Account.Active &&
        Route && Chart.HasWaypoint() && Chart.WaypointPosition()->Equals(Route->PositionM));
    City->ServiceAction(EMeridianService::Port,PhoneClaim,*Yacht,Wallet);
    TestTrue(TEXT("An early claim neither pays nor cancels"),Wallet.Balance()==Start+Earned && Account.Trip==EPortTrip::Accepted);
    return true;
}
#endif
