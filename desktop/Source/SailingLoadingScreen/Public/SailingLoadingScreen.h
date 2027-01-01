#pragma once

#include "Templates/SharedPointer.h"
#include "Containers/UnrealString.h"

class SWidget;

namespace Sailing
{
    SAILINGLOADINGSCREEN_API bool CanShowLoadingScreen();
    SAILINGLOADINGSCREEN_API bool WantsVoyageMenu();
#if PLATFORM_MAC
    SAILINGLOADINGSCREEN_API void HideLoadingMark();
#if !WITH_EDITOR
    SAILINGLOADINGSCREEN_API FString FirstMenuAction();
    SAILINGLOADINGSCREEN_API void DismissFirstMenu();
#endif
#endif
    SAILINGLOADINGSCREEN_API TSharedRef<SWidget> MakeLoadingScreen();
}
