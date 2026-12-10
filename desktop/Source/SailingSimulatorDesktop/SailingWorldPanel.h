#pragma once
#include "Templates/SharedPointer.h"

class ASailingPlayerController;
class SWidget;
class FText;
TSharedRef<SWidget> MakeSailingWorldPanel(ASailingPlayerController& Player);
TSharedRef<SWidget> MakeSailingPausePanel(ASailingPlayerController& Player);
TSharedRef<SWidget> MakeSailingCursor();
TSharedRef<SWidget> MakeSailingGraphicsPage(ASailingPlayerController& Player);
TSharedRef<SWidget> MakeSailingPresetChoices(ASailingPlayerController& Player);
FText SailingQualityLabel(int32 Index);
