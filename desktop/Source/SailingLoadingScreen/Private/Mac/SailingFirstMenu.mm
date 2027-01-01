#include "SailingLoadingScreen.h"

#if !WITH_EDITOR
#include "CoreMinimal.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/DelayedAutoRegister.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Mac/MacSystemIncludes.h"
#include "../../../../Launcher/SailingTitle.h"

namespace Sailing
{
static FString FirstAction;
FString FirstMenuAction() { return FirstAction; }

void DismissFirstMenu()
{
    if (!FirstAction.IsEmpty())
        dispatch_async(dispatch_get_main_queue(), ^{ SailingTitle::Dismiss(); });
}

// In a monolithic Mac player this hook runs before the renderer, default
// objects and asset registry. Cocoa already has its own running main loop.
static FDelayedAutoRegisterHelper FirstMenu(EDelayedRegisterRunPhase::IniSystemReady, []()
{
    const TCHAR* Args = FCommandLine::Get();
    if (!WantsVoyageMenu() || FApp::IsUnattended() || IsRunningCommandlet() || IsRunningDedicatedServer() ||
        FParse::Param(Args,TEXT("RenderOffscreen")) || FParse::Param(Args,TEXT("SailingMenuTest")) ||
        FCString::Strifind(Args,TEXT("SailingLaunch="))) return;

    const FString Root = FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir()/TEXT("Menu"));
    const FString Saved = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir());
    const FString Config = FPaths::ConvertRelativePathToFull(GGameUserSettingsIni);
    __block NSInteger Action = 0;
    dispatch_sync(dispatch_get_main_queue(), ^{
        Action = SailingTitle::Run(@(TCHAR_TO_UTF8(*Root)), @(TCHAR_TO_UTF8(*Saved)), @(TCHAR_TO_UTF8(*Config)));
    });
    FirstAction = UTF8_TO_TCHAR(SailingTitle::Name(Action));
    if (FirstAction.IsEmpty()) _Exit(0);
    // This precedes PreloadResolutionSettings and the MoviePlayer window.
    FCommandLine::Append(TEXT(" -NoSplash -fullscreen"));
});
}
#endif
