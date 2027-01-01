#if WITH_DEV_AUTOMATION_TESTS
#include "Components/PrimitiveComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Framework/Application/SlateApplication.h"
#include "InputKeyEventArgs.h"
#include "Slate/SceneViewport.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "UnrealClient.h"
#include "Misc/AutomationTest.h"
#include "Misc/ConfigCacheIni.h"
#include "SailingArchipelago.h"
#include "SailingIslandCoast.h"
#include "SailingPlayerController.h"
#include "SailingSaveLibrary.h"
#include "SailingTrial.h"
#include "SailingVoyageMenu.h"
#include "SailingVoyageSession.h"
#include "SailingViewportClient.h"
#include "SailingWallet.h"
#include "SailingWeather.h"
#include "UObject/UObjectGlobals.h"

namespace
{
// The first invocation creates two deliberately different voyages. Run again
// with the same profile and -SailingMenuResume to test cold-start Continue.
class FMenuTestBase : public FAutomationTestBase
{
public:
    using FAutomationTestBase::FAutomationTestBase;
    bool CanRunInEnvironment(const FString&, FString* Reason, bool*) const override
    {
        const TCHAR* Args = FCommandLine::Get();
        FString Profile;
        bool Valid = FParse::Param(Args, TEXT("SailingMenuTest")) && FParse::Param(Args, TEXT("SailingMeridianVolatile")) &&
            FParse::Value(Args, TEXT("SailingSaveProfile="), Profile) && !Profile.IsEmpty() && Profile.Len() <= 64;
        for (TCHAR C : Profile) Valid &= FChar::IsAlnum(C);
        if (Valid) return true;
        if (Reason) *Reason = TEXT("Requires -SailingMenuTest -SailingMeridianVolatile -SailingSaveProfile=<alphanumeric ID>");
        return false;
    }
};

struct FTestVoyage
{
    bool bAuto;
    FVector Position() const
    {
        const FVector2D Pier = Sailing::Islands::FirstStop(EMeridianService::Port).Pier();
        return Sailing::Meridian::At(Pier - (bAuto ? FVector2D(63, 76) : FVector2D(55, 80)), .14);
    }
    double Heading() const { return bAuto ? 42. : 68.; }
    FVector Velocity() const { return FRotator(0., Heading(), 0.).Vector() * (bAuto ? 210. : 170.); }
    double Rudder() const { return bAuto ? -.32 : .17; }
    double Throttle() const { return bAuto ? .29 : .51; }
    int32 Lighting() const { return bAuto ? 2 : 1; }
    int32 Weather() const { return bAuto ? 4 : 2; }

    void Set(ASailingYachtPawn& Yacht, USailingVoyageSession& Session) const
    {
        Yacht.SetActorLocationAndRotation(Position(), FRotator(0., Heading(), 0.), false, nullptr, ETeleportType::TeleportPhysics);
        CastChecked<UPrimitiveComponent>(Yacht.GetRootComponent())->SetPhysicsLinearVelocity(Velocity());
        Yacht.SetEngineRunning(true);
        Yacht.SetThrottle(Throttle());
        Yacht.SetRudder(Rudder());
        Yacht.DriveHelm(4.f, 0, 0, bAuto ? 1 : -1);
        if (TActorIterator<ASailingWeather> Sky(Yacht.GetWorld()); Sky)
        {
            Sky->SelectLighting(Lighting());
            Sky->SelectWeather(Weather());
        }
        auto* Wallet = Yacht.GetGameInstance()->GetSubsystem<USailingWallet>();
        Wallet->Credit(bAuto ? 19 : 17);
        Wallet->Add(bAuto ? ESailingGear::Pearl : ESailingGear::Ticket);
        Session.Advance(100.);
    }

    void Verify(FAutomationTestBase& Test, ASailingPlayerController& Player) const
    {
        const auto* Yacht = Player.GetPawn<ASailingYachtPawn>();
        if (!Test.TestNotNull(TEXT("Loaded yacht"), Yacht)) return;
        Test.TestTrue(TEXT("Ship's position"), Yacht->GetActorLocation().Equals(Position(), .5));
        Test.TestTrue(TEXT("Course"), FMath::IsNearlyEqual(Yacht->GetActorRotation().Yaw, Heading(), .01));
        Test.TestTrue(TEXT("Velocity"), Yacht->GetVelocity().Equals(Velocity(), .5));
        const auto& Helm = Yacht->ReadHelm();
        Test.TestTrue(TEXT("Engine, gear and rudder"), Helm.bEngineOn &&
            FMath::IsNearlyEqual(Helm.Throttle, Throttle()) && FMath::IsNearlyEqual(Helm.Rudder, Rudder()));
        Test.TestTrue(TEXT("Manual sail trim"), !Helm.bAutoTrim && Helm.SheetEase == (bAuto ? 1. : 0.));
        const ASailingWeather* Sky = Player.WorldWeather();
        Test.TestTrue(TEXT("Time of day and weather"), Sky && Sky->LightingChoice() == Lighting() && Sky->WeatherChoice() == Weather());
        int32 Initial = 0;
        GConfig->GetInt(TEXT("Sailing.Testing"), TEXT("StartingCoins"), Initial, GGameIni);
        Test.TestTrue(TEXT("Wallet and hold"), Player.Wallet().Balance() == Initial + (bAuto ? 36 : 17) &&
            Player.Wallet().Find(ESailingGear::Ticket) >= 0 && (Player.Wallet().Find(ESailingGear::Pearl) >= 0) == bAuto);
    }
};

class FMenuFlow final : public IAutomationLatentCommand
{
    enum class EStep { Title, NewGame, Create, Written, ConfirmReturn, Returned, Loaded, FiveMinutes, AutoWritten, Capacity, FullList, Replaced };
    EStep Step = EStep::Title;
    FAutomationTestBase& Test;
    const bool bResume = FParse::Param(FCommandLine::Get(), TEXT("SailingMenuResume"));
    double Deadline = FPlatformTime::Seconds() + 900.;
    double SavedSeconds = 0.;
    bool bCheckedLoad = false;
    bool bCheckedLaunch = false;
    int32 SailingFrames = 0;
    FDateTime Checkpoint;
    TArray<uint8> Seed;
    int32 NextSlot = 2;
    FDelegateHandle Loaded;

    static void Press(FKey Key)
    {
        const FKeyEvent Event(Key, {}, 0, false, 0, 0);
        FSlateApplication::Get().ProcessKeyDownEvent(Event);
        FSlateApplication::Get().ProcessKeyUpEvent(Event);
    }

    static bool Click(USailingVoyageMenu& Menu, FVector2D Reference)
    {
        // A generated focus path has no virtual pointer entries in offscreen mode.
        // Dispatch to the live SObjectWidget with the viewport's absolute geometry.
        const auto Widget = Menu.TakeWidget();
        const auto& Geometry = Menu.GetCachedGeometry();
        const FVector2D Point = Geometry.LocalToAbsolute(Reference * (Geometry.GetLocalSize().Y/1080.));
        const TSet<FKey> None;
        const FPointerEvent Move(0, Point, Point-FVector2D(0.,20.), None, EKeys::Invalid, 0.f, {});
        if (!Widget->OnMouseMove(Geometry,Move).IsEventHandled() || Menu.SelectedRow()!=1) return false;
        const TSet<FKey> Buttons{EKeys::LeftMouseButton};
        const FPointerEvent Down(0, Point, Point, Buttons, EKeys::LeftMouseButton, 0.f, {});
        const bool bHandled = Widget->OnMouseButtonDown(Geometry, Down).IsEventHandled();
        const FPointerEvent Up(0, Point, Point, None, EKeys::LeftMouseButton, 0.f, {});
        Widget->OnMouseButtonUp(Geometry, Up);
        return bHandled;
    }

    bool CheckCard(const FSailingSlot& Card, int32 Index)
    {
        const auto& Image = Card.Thumbnail;
        return Test.TestTrue(TEXT("Usable card with location, date and elapsed time"), Card.Index == Index &&
            !Card.bDamaged && !Card.Location.IsEmpty() && Card.SavedUtc.GetTicks() > 0 && Card.PlaySeconds >= (Index ? 100. : 200.)) &&
            Test.TestTrue(TEXT("A real scene was captured during pause"),
                Image.Num() == USailingSaveLibrary::ThumbnailWidth * USailingSaveLibrary::ThumbnailHeight &&
                Image.ContainsByPredicate([&Image](FColor Pixel) { return Pixel != Image[0]; }));
    }

    // Sample after BeginPlay but before the first Chaos step changes the ship.
    void CheckLoad(UWorld* World)
    {
        auto* Player = World ? Cast<ASailingPlayerController>(World->GetFirstPlayerController()) : nullptr;
        if (!Test.TestNotNull(TEXT("New world controller"), Player)) return;
        auto* Session = World->GetGameInstance()->GetSubsystem<USailingVoyageSession>();
        Test.TestTrue(TEXT("Loaded session leaves title"), !Session->IsTitle() && !Player->VoyageMenu());
        Test.TestTrue(TEXT("Voyage duration restored"), FMath::IsNearlyEqual(Session->Played(), SavedSeconds));
        FTestVoyage{bResume}.Verify(Test, *Player);
        bCheckedLoad = true;
    }

public:
    explicit FMenuFlow(FAutomationTestBase& InTest) : Test(InTest) {}
    ~FMenuFlow() override { FCoreUObjectDelegates::PostLoadMapWithWorld.Remove(Loaded); }

    bool Update() override
    {
        if (FPlatformTime::Seconds() >= Deadline)
        {
            Test.AddError(FString::Printf(TEXT("Timeout at menu step %d"), int32(Step)));
            return true;
        }
        auto* World = GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
        auto* Player = World ? Cast<ASailingPlayerController>(World->GetFirstPlayerController()) : nullptr;
        if (!Player) return false;
        auto* Session = Player->GetGameInstance()->GetSubsystem<USailingVoyageSession>();
        auto* Library = Player->GetGameInstance()->GetSubsystem<USailingSaveLibrary>();
        if (Session->IsBusy()) return false;
        const auto& Cards = Library->Slots();
        const auto* Menu = Player->VoyageMenu();
        const auto Page = [Player](EVoyageMenu Expected)
        {
            return Player->VoyageMenu() && Player->VoyageMenu()->CurrentPage() == Expected;
        };
        switch (Step)
        {
        case EStep::Title:
        {
            FString Launch;
            if (!bCheckedLaunch && FParse::Value(FCommandLine::Get(),TEXT("SailingLaunch="),Launch))
            {
                if (Launch == TEXT("Load"))
                {
                    if (!Test.TestTrue(TEXT("Load opens the browser without the island world"),
                        Page(EVoyageMenu::Load) && Sailing::IsTitleWorld(World) && !Player->GetPawn())) return true;
                    Press(EKeys::Escape);
                    Press(EKeys::Home);
                    bCheckedLaunch = true;
                    return false; // allow Slate to rebuild the hit targets
                }
                else
                {
                    if (Session->IsTitle() || !Player->GetPawn()) return false;
                    if (Launch == TEXT("Continue"))
                    {
                        if (!Test.TestTrue(TEXT("Native Continue restores the newer voyage"), bResume && Cards.Num()==2 &&
                            Session->Played()>=Cards[0].PlaySeconds && Player->Wallet().Find(ESailingGear::Pearl)!=INDEX_NONE))
                            return true;
                        SavedSeconds = Cards[0].PlaySeconds;
                        bCheckedLoad = true;
                        Step = EStep::Loaded;
                    }
                    else
                    {
                        Test.TestTrue(TEXT("Native New opens Coral Pass once"), Launch==TEXT("New") && !Menu && Cards.IsEmpty());
                        Step = EStep::NewGame;
                    }
                    break;
                }
            }
            if (!Player->IsPaused() || !Menu) return false;
            if (!Test.TestTrue(TEXT("Title starts on its first action"), Page(EVoyageMenu::Title) && Menu->SelectedRow()==0)) return true;
            if (Sailing::IsTitleWorld(World))
            {
                auto* Viewport = CastChecked<USailingViewportClient>(World->GetGameViewport());
                Test.TestTrue(TEXT("No scene, yacht or HUD while browsing"), Viewport->bDisableWorldRendering &&
                    !Viewport->IsStartupLoading() && !Player->GetPawn() && !Player->GetHUD());
                Test.TestFalse(TEXT("OS pointer on title"), Viewport->GetIsUsingSoftwareCursorWidgets());
            }
            if (bResume) { Step = EStep::Returned; break; }
            if (!Test.TestTrue(TEXT("Fresh profile has no saves"), Cards.IsEmpty() && Library->LatestIndex() == INDEX_NONE)) return true;
            if (!Test.TestTrue(TEXT("Mouse click on Load"), Click(*Player->VoyageMenu(), {245., 496.}))) return true;
            if (!Test.TestTrue(TEXT("Load follows New Game, Continue is hidden"), Page(EVoyageMenu::Load))) return true;
            Press(EKeys::Escape);
            Press(EKeys::Gamepad_DPad_Down);
            Press(EKeys::Gamepad_FaceButton_Bottom);
            if (!Test.TestTrue(TEXT("D-pad and A open Settings"), Page(EVoyageMenu::Settings))) return true;
            {
                const float Original = Player->MouseSensitivity();
                Press(EKeys::End);
                Press(Original < 1.f ? EKeys::Right : EKeys::Left);
                Test.TestTrue(TEXT("The control slider responds to arrow keys"), Player->MouseSensitivity() != Original);
                Player->SetMouseSensitivity(Original);
            }
            Press(EKeys::Gamepad_FaceButton_Right);
            if (!Test.TestTrue(TEXT("B restores Settings focus"), Page(EVoyageMenu::Title) && Menu->SelectedRow()==2)) return true;
            Press(EKeys::Down);
            Press(EKeys::Enter);
            if (!Test.TestTrue(TEXT("Exit defaults to Cancel"), Page(EVoyageMenu::Exit) && Menu->SelectedRow()==0)) return true;
            Press(EKeys::Escape);
            if (!Test.TestTrue(TEXT("Esc cancels exit"), Page(EVoyageMenu::Title) && Menu->SelectedRow()==3)) return true;
            for (int32 I=0; I<3; ++I) Press(EKeys::Up);
            Press(EKeys::Enter);
            Step = EStep::NewGame;
            break;
        }
        case EStep::NewGame:
            if (Session->IsTitle() || Session->Played()<.5 || ++SailingFrames < 18) return false;
            if (!Test.TestTrue(TEXT("New Game enters a fresh voyage"), !Menu && !Player->IsPaused() &&
                Player->Wallet().Find(ESailingGear::Ticket)==INDEX_NONE)) return true;
            Test.TestTrue(TEXT("World and gameplay cursor restored"), !World->GetGameViewport()->bDisableWorldRendering &&
                World->GetGameViewport()->GetIsUsingSoftwareCursorWidgets());
            Player->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::Escape, IE_Pressed, 1));
            Player->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::Escape, IE_Released, 0));
            Step = EStep::Create;
            break;
        case EStep::Create:
        {
            if (!Test.TestTrue(TEXT("Pause overview"), Player->IsPaused() && Player->GetPanel()==ESailingPanel::Pause)) return true;
            auto* Yacht = Player->GetPawn<ASailingYachtPawn>();
            if (!Test.TestNotNull(TEXT("New yacht"), Yacht)) return true;
            Yacht->SetActorRotation(FRotator(0., 0., 170.), ETeleportType::TeleportPhysics);
            Test.TestFalse(TEXT("Refuse to save a capsized yacht"), Session->CanSave());
            FTestVoyage{false}.Set(*Yacht, *Session);
            if (!Test.TestTrue(TEXT("Safe voyage can be saved"), Session->CanSave())) return true;
            Press(EKeys::F5);
            if (!Test.TestTrue(TEXT("F5 opens manual save"), Page(EVoyageMenu::Save))) return true;
            Press(EKeys::Enter);
            Step = EStep::Written;
            break;
        }
        case EStep::Written:
            if (!Test.TestTrue(TEXT("Manual save received focus"), Page(EVoyageMenu::Save) && Menu->SelectedSlot()==1 &&
                !Cards.IsEmpty()) || !CheckCard(Cards.Last(), 1)) return true;
            Press(EKeys::Enter);
            if (!Test.TestTrue(TEXT("Overwrite requires confirmation"), Page(EVoyageMenu::Overwrite) && Menu->SelectedRow()==0)) return true;
            Press(EKeys::Escape);
            Press(EKeys::Delete);
            if (!Test.TestTrue(TEXT("Delete requires confirmation"), Page(EVoyageMenu::Delete) && Menu->SelectedRow()==0)) return true;
            Press(EKeys::Gamepad_FaceButton_Right);
            if (!Test.TestTrue(TEXT("Cancel preserves data and focus"), Page(EVoyageMenu::Save) && Menu->SelectedSlot()==1)) return true;
            Press(EKeys::Escape);
            if (!Test.TestTrue(TEXT("Esc restores paused overview"), !Player->VoyageMenu() && Player->IsPaused())) return true;
            Press(EKeys::F9);
            if (!Test.TestTrue(TEXT("F9 lists the manual save from pause"), Page(EVoyageMenu::Load))) return true;
            Press(EKeys::Escape);
            FTestVoyage{true}.Set(*Player->GetPawn<ASailingYachtPawn>(), *Session);
            Press(EKeys::F10);
            if (!Test.TestTrue(TEXT("Return to title asks first"), Page(EVoyageMenu::Return))) return true;
            Step = EStep::ConfirmReturn;
            break;
        case EStep::ConfirmReturn:
            Press(EKeys::Down);
            Press(EKeys::Enter);
            Step = EStep::Returned;
            break;
        case EStep::Returned:
            if (!Session->IsTitle() || !Menu || !Player->IsPaused()) return false;
            if (!bResume) Test.TestTrue(TEXT("Return unloads Coral Pass"), Sailing::IsTitleWorld(World) && !Player->GetPawn());
            if (!Test.TestTrue(TEXT("Continue selects the latest autosave"), Menu->SelectedRow()==0 && Cards.Num()==2 &&
                Library->LatestIndex()==0) || !CheckCard(Cards[0],0) || !CheckCard(Cards[1],1)) return true;
            if (!bResume)
            {
                Press(EKeys::Down);
                Press(EKeys::Down);
                Press(EKeys::Enter);
                if (!Test.TestTrue(TEXT("Autosave is pinned"), Page(EVoyageMenu::Load) && Menu->SelectedSlot()==0)) return true;
                Press(EKeys::Delete);
                if (!Test.TestTrue(TEXT("The autosave cannot be deleted"), Page(EVoyageMenu::Load))) return true;
                Press(EKeys::Gamepad_DPad_Down);
                if (!Test.TestTrue(TEXT("Manual save is reachable"), Menu->SelectedSlot()==1)) return true;
            }
            SavedSeconds = Cards[bResume ? 0 : 1].PlaySeconds;
            Loaded = FCoreUObjectDelegates::PostLoadMapWithWorld.AddRaw(this, &FMenuFlow::CheckLoad);
            Press(bResume ? EKeys::Enter : EKeys::Gamepad_FaceButton_Bottom);
            Step = EStep::Loaded;
            break;
        case EStep::Loaded:
            if (!bCheckedLoad || !bResume) return bCheckedLoad;
            if (++SailingFrames < 24) return false;
            Session->Advance(301.);
            Step = EStep::FiveMinutes;
            break;
        case EStep::FiveMinutes:
            if (Cards.IsEmpty() || Cards[0].PlaySeconds < SavedSeconds + 300.) return false;
            Test.TestTrue(TEXT("Five-minute checkpoint replaces only auto"), Cards.Num()==2 && Cards[0].Index==0 &&
                Cards[1].Index==1 && Cards[1].PlaySeconds < SavedSeconds);
            Checkpoint = Cards[0].SavedUtc;
            SailingFrames = 0;
            Step = EStep::AutoWritten;
            break;
        case EStep::AutoWritten:
            if (++SailingFrames < 12) return false;
            Test.TestTrue(TEXT("One timer deadline creates one revision"), Cards[0].SavedUtc==Checkpoint);
            if (!FParse::Param(FCommandLine::Get(),TEXT("SailingMenuCapacity"))) return true;
            if (!Test.TestTrue(TEXT("Copy a real manual voyage for the capacity test"), Library->Read(1,Seed))) return true;
            Player->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::Escape, IE_Pressed, 1));
            Player->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::Escape, IE_Released, 0));
            Step = EStep::Capacity;
            break;
        case EStep::Capacity:
            if (NextSlot <= 50)
            {
                auto Card = Cards.Last();
                Card.SavedUtc = FDateTime::UtcNow();
                if (!Test.TestTrue(TEXT("Fill unused slot"),Library->WriteManual(NextSlot++,false,MoveTemp(Card),TArray<uint8>(Seed)))) return true;
                return false;
            }
            if (!Test.TestTrue(TEXT("50 manual and one protected auto"), Cards.Num()==51 && Library->FreeIndex()==INDEX_NONE)) return true;
            Press(EKeys::F5);
            if (!Test.TestTrue(TEXT("Full menu offers the newest manual slot first"),
                Page(EVoyageMenu::Save) && Player->VoyageMenu()->SelectedSlot()==50)) return true;
            Press(EKeys::End);
            Test.TestTrue(TEXT("Last manual slot reachable"), Player->VoyageMenu()->SelectedSlot()==1);
            Step = EStep::FullList;
            SailingFrames = 0;
            break;
        case EStep::FullList:
            if (++SailingFrames < 15) return false;
            Press(EKeys::Home);
            Press(EKeys::Enter);
            if (!Test.TestTrue(TEXT("Overwrite confirmation at capacity"),Page(EVoyageMenu::Overwrite))) return true;
            Press(EKeys::Down);
            Press(EKeys::Enter);
            Step = EStep::Replaced;
            break;
        case EStep::Replaced:
            if (!Test.TestTrue(TEXT("Overwrite keeps 50 cards and the new capture"),
                Page(EVoyageMenu::Save) && Menu->SelectedSlot()==50 && Cards.Num()==51 && Cards[1].PlaySeconds>SavedSeconds)) return true;
            Press(EKeys::Delete);
            if (!Test.TestTrue(TEXT("Delete confirmation at capacity"),Page(EVoyageMenu::Delete))) return true;
            Press(EKeys::Down);
            Press(EKeys::Enter);
            Test.TestTrue(TEXT("Delete exposes Create and protects auto"), Page(EVoyageMenu::Save) &&
                Menu->SelectedSlot()==INDEX_NONE && Library->FreeIndex()==50 && Cards[0].SavedUtc==Checkpoint);
            return true;
        }
        Deadline = FPlatformTime::Seconds() + 900.;
        return false;
    }
};
}

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FSailingMenuFlow, FMenuTestBase, "Sailing.Menu.Flow",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::NonNullRHI | EAutomationTestFlags::EngineFilter)

bool FSailingMenuFlow::RunTest(const FString& Parameters)
{
    if (!CanRunInEnvironment(Parameters, nullptr, nullptr)) return false;
    ADD_LATENT_AUTOMATION_COMMAND(FMenuFlow(*this));
    return true;
}
namespace
{
class FMenuScreens final : public IAutomationLatentCommand
{
    FAutomationTestBase& Test;
    FString Directory;
    int32 Step = 0;
    int32 Stable = 0;
    int32 SizeIndex = 0;
    TArray<FIntPoint> Sizes;
    FString Output;
    double Deadline = FPlatformTime::Seconds() + 900.;
    static void Press(FKey Key)
    {
        const FKeyEvent Event(Key, {}, 0, false, 0, 0);
        FSlateApplication::Get().ProcessKeyDownEvent(Event);
        FSlateApplication::Get().ProcessKeyUpEvent(Event);
    }
public:
    FMenuScreens(FAutomationTestBase& InTest, const FString& Path) : Test(InTest), Directory(Path)
    {
        if (FParse::Param(FCommandLine::Get(),TEXT("SailingMenuSizes")) && FSlateApplication::Get().IsRenderingOffScreen())
            Sizes = {{1280,720}, {1920,1080}, {2520,1080}, {2560,1440}, {3840,2160}};
    }
    bool Update() override
    {
        if (FPlatformTime::Seconds() > Deadline) { Test.AddError(TEXT("Menu screen timeout")); return true; }
        auto* World = GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
        auto* Player = World ? Cast<ASailingPlayerController>(World->GetFirstPlayerController()) : nullptr;
        if (!Player || !Player->IsPaused() || !Player->VoyageMenu() || FScreenshotRequest::IsScreenshotRequested()) return false;
        if (Output.IsEmpty())
        {
            Output = Directory;
            if (Sizes.IsValidIndex(SizeIndex))
            {
                const auto Size = Sizes[SizeIndex];
                Output /= FString::Printf(TEXT("%dx%d"),Size.X,Size.Y);
                IFileManager::Get().MakeDirectory(*Output,true);
                GEngine->GameViewport->GetGameViewport()->ResizeFrame(Size.X,Size.Y,EWindowMode::Windowed);
            }
            return false;
        }
        if (++Stable < 12) return false;
        Stable = 0;
        const auto* Menu = Player->VoyageMenu();
        if (Step == 0 || Step == 2 || Step == 4)
        {
            const EVoyageMenu Expected = Step==0 ? EVoyageMenu::Title : Step==2 ? EVoyageMenu::Load : EVoyageMenu::Settings;
            if (!Test.TestTrue(TEXT("Displayed requested screen"), Menu->CurrentPage()==Expected)) return true;
            const TCHAR* File = Step==0 ? TEXT("title.png") : Step==2 ? TEXT("load.png") : TEXT("settings.png");
            FScreenshotRequest::RequestScreenshot(Output / File, true, false, false, FIntRect(), true);
        }
        else if (Step == 1)
        {
            if (Menu->SelectedSlot()!=INDEX_NONE) Press(EKeys::Down);
            Press(EKeys::Down);
            Press(EKeys::Enter);
        }
        else if (Step == 3)
        {
            Press(EKeys::Escape);
            Press(EKeys::Down);
            Press(EKeys::Enter);
        }
        else
        {
            for (const TCHAR* File : {TEXT("title.png"), TEXT("load.png"), TEXT("settings.png")})
                Test.TestTrue(File,IFileManager::Get().FileSize(*(Output/File))>0);
            if (!Sizes.IsValidIndex(SizeIndex)) return true;
            Test.TestTrue(TEXT("Viewport matches requested size"),GEngine->GameViewport->Viewport->GetSizeXY()==Sizes[SizeIndex]);
            if (++SizeIndex >= Sizes.Num()) return true;
            Press(EKeys::Escape);
            Press(EKeys::Home);
            Step = 0;
            Output.Reset();
            Deadline = FPlatformTime::Seconds() + 900.;
            return false;
        }
        ++Step;
        return false;
    }
};
}

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FSailingMenuViews, FMenuTestBase, "Sailing.Menu.Views",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::NonNullRHI | EAutomationTestFlags::EngineFilter)

bool FSailingMenuViews::RunTest(const FString& Parameters)
{
    if (!CanRunInEnvironment(Parameters, nullptr, nullptr)) return false;
    FString Path;
    if (!TestTrue(TEXT("Specify -SailingMenuShots=<directory>"),
        FParse::Value(FCommandLine::Get(), TEXT("SailingMenuShots="), Path) && !Path.IsEmpty())) return false;
    IFileManager::Get().MakeDirectory(*Path,true);
    ADD_LATENT_AUTOMATION_COMMAND(FMenuScreens(*this,Path));
    return true;
}
#endif
