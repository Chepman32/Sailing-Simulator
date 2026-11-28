#if WITH_DEV_AUTOMATION_TESTS

#include "SailingLocalization.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingLocalizationPreference, "Sailing.Localization.Preference",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FSailingLocalizationPreference::RunTest(const FString&)
{
    namespace Loc = Sailing::Localization;
    const FString Preferred[] = {TEXT("unsupported"), TEXT("pt_BR"), TEXT("en-US")};
    const FString Legacy[] = {TEXT("iw-IL")};
    TestEqual(TEXT("Web language count"), Loc::Options().Num(), 30);
    TestEqual(TEXT("First supported OS language"), Loc::ResolveLanguage(TEXT(""), Preferred), FString(TEXT("pt")));
    TestEqual(TEXT("Manual selection overrides the OS"), Loc::ResolveLanguage(TEXT("ru"), Preferred), FString(TEXT("ru")));
    TestEqual(TEXT("Invalid preference follows the OS"), Loc::ResolveLanguage(TEXT("invalid"), Preferred), FString(TEXT("pt")));
    TestEqual(TEXT("Legacy language alias"), Loc::ResolveLanguage(TEXT(""), Legacy), FString(TEXT("he")));
    TestEqual(TEXT("English fallback"), Loc::ResolveLanguage(TEXT(""), {}), FString(TEXT("en")));

    // Optional two-process check, using the same setter as the pause menu.
    FString Phase;
    if (!FParse::Value(FCommandLine::Get(), TEXT("SailingLanguageRestartCheck="), Phase)) return true;
    FString UserDir;
    if (!FParse::Value(FCommandLine::Get(), TEXT("UserDir="), UserDir) || UserDir.IsEmpty())
    {
        AddError(TEXT("Use an isolated -UserDir for the restart check"));
        return false;
    }

    if (Phase == TEXT("Save")) Loc::SetPreference(TEXT("de"));
    else if (Phase != TEXT("Restore"))
    {
        AddError(TEXT("Expected Save or Restore"));
        return false;
    }
    TestEqual(TEXT("Selected language"), Loc::Preference(), FString(TEXT("de")));
    TestEqual(TEXT("Pause label"), Loc::String(TEXT("Paused")), FString(TEXT("Pausiert")));
    TestEqual(TEXT("HUD label"), Loc::String(TEXT("Map")), FString(TEXT("Karte")));
    TestEqual(TEXT("Controls label"), Loc::String(TEXT("Ahead / astern throttle")), FString(TEXT("Gashebel · Voraus / Zurück")));
    TestEqual(TEXT("Desktop graphics label"), Loc::String(TEXT("Output resolution")), FString(TEXT("Ausgabeauflösung")));
    TestEqual(TEXT("Desk inventory item"), Loc::String(TEXT("Sea glass")), FString(TEXT("Seeglas")));
    TestEqual(TEXT("Localized number placeholder"), Loc::Format(TEXT("{0} coins"), {27}), FString(TEXT("27 Münzen")));
    return true;
}

#endif
