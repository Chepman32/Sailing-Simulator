#if WITH_DEV_AUTOMATION_TESTS
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "InputKeyEventArgs.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "SailingPlayerController.h"
#include "UnrealClient.h"

namespace
{
using EPage = ESailingPausePage;

class FCheckPauseNavigation final : public IAutomationLatentCommand
{
public:
    FCheckPauseNavigation(ASailingPlayerController& Owner, FAutomationTestBase& InTest)
        : Player(&Owner), Test(InTest)
    {
        FParse::Value(FCommandLine::Get(), TEXT("SailingDeckShots="), Shots);
    }

    bool Update() override
    {
        if (!Player.IsValid()) return true;
        const double Now = FPlatformTime::Seconds();
        if (Now < Next) return false;
        Next = Now + .42;
        switch (Step++)
        {
        case 0:
            Player->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::Escape, IE_Pressed, 1));
            Check(TEXT("Pause starts on the voyage overview"), EPage::Menu);
            Test.TestTrue(TEXT("The pointer is available on the pause screen"),Player->ShouldShowMouseCursor());
            break;
        case 1:
            Key(EKeys::Enter);
            Test.TestTrue(TEXT("Resume has the initial keyboard focus"), Player->GetPanel() == ESailingPanel::None);
            if (!Player->IsPaused())
                Player->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::Escape, IE_Pressed, 1));
            break;
        case 2:
            Key(EKeys::Down);
            Key(EKeys::Down);
            Key(EKeys::Enter);
            Check(TEXT("Arrow navigation opens graphics from Resume"), EPage::Graphics);
            if (Player->PausePage() != EPage::Graphics) Player->OpenPausePage(EPage::Graphics);
            break;
        case 3:
            Key(EKeys::P);
            Check(TEXT("P previews the frozen scene"), EPage::Preview);
            break;
        case 4:
            Photo(TEXT("preview.png"));
            break;
        case 5:
            CheckPresetControls();
            Key(EKeys::Tab);
            Check(TEXT("Tab leaves the pause preview open"), EPage::Preview);
            Key(EKeys::Escape);
            Check(TEXT("Escape returns to graphics before the overview"), EPage::Graphics);
            break;
        case 6:
            Key(EKeys::Escape);
            Check(TEXT("Graphics returns to the overview"), EPage::Menu);
            Key(EKeys::Enter);
            Check(TEXT("Returning to the overview remembers the section button"), EPage::Graphics);
            Player->OpenPausePage(EPage::Language);
            Check(TEXT("Language is a pause page"), EPage::Language);
            break;
        case 7:
            Photo(TEXT("language.png"));
            Key(EKeys::Tab);
            Test.TestTrue(TEXT("Language focus routes Tab to the paused hold"),
                Player->GetPanel()==ESailingPanel::Gear && Player->IsPaused());
            Key(EKeys::Tab);
            Check(TEXT("Tab restores Language"), EPage::Language);
            break;
        case 8:
            Key(EKeys::Enter);
            Check(TEXT("Selecting a language stays on the same page"), EPage::Language);
            Key(EKeys::Escape);
            Player->OpenPausePage(EPage::Controls);
            Check(TEXT("Mouse sensitivity is in the Controls page"), EPage::Controls);
            break;
        case 9:
        {
            const float Original=Player->MouseSensitivity();
            Player->SetMouseSensitivity(1.f);
            Key(EKeys::Right);
            Test.TestTrue(TEXT("The sensitivity slider responds to keyboard input"), Player->MouseSensitivity()>1.f);
            Photo(TEXT("controls.png"));
            Player->SetMouseSensitivity(Original);
            break;
        }
        case 10:
            Key(EKeys::H);
            Test.TestTrue(TEXT("Controls opens help without resuming"),Player->GetPanel()==ESailingPanel::Controls && Player->IsPaused());
            break;
        case 11:
            Photo(TEXT("help.png"));
            break;
        case 12:
            Key(EKeys::H);
            Check(TEXT("Help returns to Controls"),EPage::Controls);
            Key(EKeys::Escape);
            Player->OpenPausePage(EPage::Exit);
            break;
        case 13:
            Photo(TEXT("exit.png"));
            break;
        case 14:
            Key(EKeys::Enter);
            Check(TEXT("The initial exit action returns to the voyage"), EPage::Menu);
            Player->ResumeFromPause();
            Test.TestFalse(TEXT("The simulation resumes"), Player->IsPaused());
            return true;
        }
        return false;
    }
private:
    void CheckPresetControls()
    {
        const int32 Original = Player->QualityIndex();
        int32 Saved = 0;
        const bool HadSaved = GConfig->GetInt(TEXT("Sailing.World"), TEXT("Graphics"), Saved, GGameUserSettingsIni);
        Key(EKeys::Down);
        Key(EKeys::Enter);
        const int32 First = Player->QualityIndex();
        Key(EKeys::Left);
        Key(EKeys::Enter);
        if (Player->QualityIndex() == First)
        {
            Key(EKeys::Right);
            Key(EKeys::Enter);
        }
        Test.TestTrue(TEXT("The preview applies different presets through its own keyboard controls"),
            Player->PausePage() == EPage::Preview && Player->QualityIndex() != First);
        Player->SetWorldChoice(EWorldSetting::Graphics, Original);
        if (HadSaved) GConfig->SetInt(TEXT("Sailing.World"), TEXT("Graphics"), Saved, GGameUserSettingsIni);
        else GConfig->RemoveKey(TEXT("Sailing.World"), TEXT("Graphics"), GGameUserSettingsIni);
        GConfig->Flush(false, GGameUserSettingsIni);
    }

    void Check(const TCHAR* Label, EPage Page)
    {
        Test.TestTrue(Label, Player->IsPaused() && Player->GetPanel() == ESailingPanel::Pause && Player->PausePage() == Page);
    }
    void Key(FKey Which) const
    {
        const FKeyEvent Event(Which, {}, 0, false, 0, 0);
        FSlateApplication::Get().ProcessKeyDownEvent(Event);
        FSlateApplication::Get().ProcessKeyUpEvent(Event);
    }
    void Photo(const TCHAR* Name) const
    {
        if (!Shots.IsEmpty()) FScreenshotRequest::RequestScreenshot(FPaths::Combine(Shots, Name), true, false);
    }
    TWeakObjectPtr<ASailingPlayerController> Player;
    FAutomationTestBase& Test;
    FString Shots;
    int32 Step = 0;
    double Next = 0;
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingPauseNavigationTest, "Sailing.Controls.PauseNavigation",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::NonNullRHI | EAutomationTestFlags::EngineFilter)

bool FSailingPauseNavigationTest::RunTest(const FString&)
{
    auto* World = GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
    auto* Owner = World ? Cast<ASailingPlayerController>(World->GetFirstPlayerController()) : nullptr;
    if (!TestNotNull(TEXT("A playable voyage"), Owner)) return false;
    ADD_LATENT_AUTOMATION_COMMAND(FCheckPauseNavigation(*Owner, *this));
    return true;
}
#endif
