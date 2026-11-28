#pragma once

#include "CoreMinimal.h"

class ASailingPlayerController;
class SWidget;

TSharedRef<SWidget> MakeSailingVoyageOverview(ASailingPlayerController& Player);
TSharedRef<SWidget> MakeSailingSoundPage(ASailingPlayerController& Player, TSharedPtr<SWidget>& LibraryButton);
#if PLATFORM_MAC
TSharedRef<SWidget> MakeSailingMusicPage(ASailingPlayerController& Player);
#endif
