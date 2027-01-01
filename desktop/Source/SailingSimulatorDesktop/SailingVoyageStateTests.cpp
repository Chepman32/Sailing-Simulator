#if WITH_DEV_AUTOMATION_TESTS
#include "SailingVoyageState.h"
#include "SailingExplorer.h"
#include "SailingMegaIsland.h"
#include "SailingPlayerController.h"
#include "SailingSaveLibrary.h"
#include "SailingTrial.h"
#include "SailingWallet.h"
#include "SailingWeather.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

// Run on CoralPass with -SailingMeridianVolatile. For an actual restart use a
// new -SailingSaveProfile=<alphanumeric ID> and add -SailingVoyageReadback on run two.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingVoyageStateTest,"Sailing.Saves.VoyageState",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FSailingVoyageStateTest::RunTest(const FString&)
{
    const TCHAR* Args=FCommandLine::Get();
    if (!TestTrue(TEXT("Isolated profile"),FParse::Param(Args,TEXT("SailingMeridianVolatile")))) return false;
    const bool bReadback=FParse::Param(Args,TEXT("SailingVoyageReadback"));
    // A previous weather test can leave the wave spectrum partway through
    // a transition. Compare the actual pre-save wind, including on cold start.
    FString Profile;
    FParse::Value(Args,TEXT("SailingSaveProfile="),Profile);
    if (Profile.Len()>64) return false;
    for (TCHAR C : Profile) if (!FChar::IsAlnum(C)) return false;
    const FString Reference=FPaths::ProjectSavedDir()/TEXT("Automation")/(TEXT("VoyageWind-")+Profile+TEXT(".txt"));
    FVector ExpectedWind=FVector::ZeroVector;
    if (bReadback)
    {
        FString Value;
        if (!TestTrue(TEXT("Independent wind reference from first launch"), !Profile.IsEmpty() &&
            FFileHelper::LoadFileToString(Value,*Reference) && ExpectedWind.InitFromString(Value))) return false;
    }
    auto* World=GEngine->GetCurrentPlayWorld();
    auto* Player=World ? Cast<ASailingPlayerController>(World->GetFirstPlayerController()) : nullptr;
    auto* Yacht=Player ? Player->GetPawn<ASailingYachtPawn>() : nullptr;
    auto* City=Yacht ? Yacht->Meridian() : nullptr;
    if (!TestNotNull(TEXT("Playable Coral Pass"),City)) return false;
    auto& Wallet=*World->GetGameInstance()->GetSubsystem<USailingWallet>();
    auto& Library=*World->GetGameInstance()->GetSubsystem<USailingSaveLibrary>();
    auto* Hull=CastChecked<UPrimitiveComponent>(Yacht->GetRootComponent());
    TActorIterator<ASailingWeather> Weather(World);
    if (!TestTrue(TEXT("Weather actor"),bool(Weather))) return false;
    const auto Pier=Sailing::Islands::FirstStop(EMeridianService::Port).Pier();
    const auto Position=Sailing::Meridian::At(Pier-FVector2D(53.,69.),.14);
    const auto Heading=FRotator(-3.,75.,8.).Quaternion();
    const FVector Speed(220.,120.,5.),Spin(.02,-.04,.16);
    const auto Item=Sailing::Cargo::EItem::Pearl;
    const auto ReturnTo=[&](FVector Point,FQuat Rotation)
    {
        Yacht->SetActorLocationAndRotation(Point,Rotation,false,nullptr,ETeleportType::TeleportPhysics);
    };
    if (!bReadback)
    {
        if (!TestTrue(TEXT("Use a fresh save profile"),Library.Slots().IsEmpty())) return false;
        ReturnTo(Position,FRotator(0.,0.,112.).Quaternion());
        TArray<uint8> Unsafe;
        FString Place;
        TestFalse(TEXT("Capsized vessel cannot replace a save"),Sailing::CaptureVoyage(World,Unsafe,Place));
        ReturnTo(Position-FVector(0,0,1250.),Heading);
        TestFalse(TEXT("Submerged hull cannot replace a save"),Sailing::CanSaveVoyage(World));
        ReturnTo(Position,Heading);
        TestTrue(TEXT("Travel queues one voyage checkpoint"),Yacht->TravelTo(Position) &&
            Sailing::ConsumeVoyageEvent(World) && !Sailing::ConsumeVoyageEvent(World));
        ReturnTo(Position,Heading);
        Hull->SetPhysicsLinearVelocity(Speed);
        Hull->SetPhysicsAngularVelocityInRadians(Spin);
        Yacht->SetEngineRunning(true);
        Yacht->SetThrottle(.63);
        Yacht->SetRudder(-.42);
        Yacht->DriveHelm(4.f,0,0,1);
        Yacht->SelectView(EYachtView::Helm);
        Weather->SelectLighting(2);
        Weather->SelectWeather(5);
        City->InitFieldCollection(Wallet);
        if (!TestTrue(TEXT("Earn progress and add cargo"),Wallet.Add(Item) &&
            City->AwardPractice(Wallet,uint8(Sailing::Missions::ETrial::Photo)))) return false;
        const auto Frame=Yacht->SeaFrame();
        ExpectedWind=Sailing::TrueWind(Frame.TimeS,Frame.Scale);
        if (!Profile.IsEmpty() && !TestTrue(TEXT("Record wind independently of the save"), FFileHelper::SaveStringToFile(
            FString::Printf(TEXT("X=%.10f Y=%.10f Z=%.10f"),ExpectedWind.X,ExpectedWind.Y,ExpectedWind.Z),*Reference))) return false;
        FSailingSlot Meta;
        Meta.PlaySeconds=Frame.TimeS;
        TArray<uint8> Bytes;
        if (!TestTrue(TEXT("Capture healthy voyage"),Sailing::CaptureVoyage(World,Bytes,Meta.Location))) return false;
        TestTrue(TEXT("Location and payload"),!Meta.Location.IsEmpty() && Sailing::ValidateVoyage(Bytes));
        if (!TestTrue(TEXT("Start asynchronous write"),Library.WriteManual(1,false,MoveTemp(Meta),MoveTemp(Bytes)))) return false;
        const double Deadline=FPlatformTime::Seconds()+10.;
        while (Library.IsBusy() && FPlatformTime::Seconds()<Deadline) FPlatformProcess::Sleep(.001f);
        if (!TestTrue(TEXT("Manual snapshot committed"),Library.LastWriteSucceeded())) return false;
        Library.Refresh();
        Wallet.BeginVoyage();
        TestTrue(TEXT("New voyage resets cash, cargo and earnings"),Wallet.Balance()==1000 &&
            Wallet.Find(Item)==INDEX_NONE && Wallet.Income()==0);
        Weather->SelectCondition(0);
        Yacht->SetThrottle(0.);
        Yacht->SetRudder(0.);
        Yacht->ResumeAutoTrim();
        Yacht->SetEngineRunning(false);
        Yacht->SelectView(EYachtView::Chase);
        ReturnTo(Position+FVector(-320.,400.,0.),FQuat::Identity);
        Hull->SetPhysicsLinearVelocity(FVector::ZeroVector);
        Hull->SetPhysicsAngularVelocityInRadians(FVector::ZeroVector);
    }
    TArray<uint8> Data;
    if (!TestTrue(TEXT("Read persisted voyage"),Library.LatestIndex()==1 && Library.Read(1,Data) && Data.Num()>4)) return false;
    Data[0]^=1;
    TestFalse(TEXT("Reject damaged world bytes before deserialization"),Sailing::RestoreVoyage(World,Data));
    Data[0]^=1;
    if (!TestTrue(TEXT("Apply intact state"),Sailing::RestoreVoyage(World,Data))) return false;
    TestTrue(TEXT("Position and course"),Yacht->GetActorLocation().Equals(Position,.01) && Yacht->GetActorQuat().Equals(Heading,.0001));
    TestTrue(TEXT("Linear and angular vessel velocities"),Hull->GetPhysicsLinearVelocity().Equals(Speed,.01) &&
        Hull->GetPhysicsAngularVelocityInRadians().Equals(Spin,.001));
    const auto& Helm=Yacht->ReadHelm();
    TestTrue(TEXT("Propulsion, trim, rudder and viewpoint"),Helm.bEngineOn && Helm.Throttle==.63 &&
        Helm.Rudder==-.42 && !Helm.bAutoTrim && Helm.SheetEase==1. && Yacht->CurrentView()==EYachtView::Helm);
    const auto Sea=Yacht->SeaFrame();
    const auto Clock=Library.Slots()[0].PlaySeconds;
    TestTrue(TEXT("Day and weather"),Weather->LightingChoice()==2 && Weather->WeatherChoice()==5);
    TestEqual(TEXT("Wave clock"),double(Sea.TimeS),Clock);
    TestTrue(TEXT("Restored wind matches the original vector"),Sailing::TrueWind(Sea.TimeS,Sea.Scale).Equals(ExpectedWind,.001));
    TestTrue(TEXT("Cargo, quest, balance and turnover"),Wallet.Find(Item)!=INDEX_NONE &&
        (City->PhoneAccount().LocalAwards&1)!=0 && Wallet.Balance()==1300 && Wallet.Income()==300);
    TestTrue(TEXT("New games and readback do not modify the existing manual save"),Library.Slots().Num()==1);
    return true;
}
#endif
