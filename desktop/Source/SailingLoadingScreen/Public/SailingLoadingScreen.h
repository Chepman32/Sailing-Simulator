#pragma once

#include "Templates/SharedPointer.h"

class SWidget;

namespace Sailing
{
    SAILINGLOADINGSCREEN_API bool CanShowLoadingScreen();
#if PLATFORM_MAC
    SAILINGLOADINGSCREEN_API void HideLoadingMark();
#endif
    SAILINGLOADINGSCREEN_API TSharedRef<SWidget> MakeLoadingScreen();
}
