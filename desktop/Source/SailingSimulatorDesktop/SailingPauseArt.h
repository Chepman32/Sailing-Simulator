#pragma once

#include "CoreMinimal.h"

class SWidget;

namespace Sailing::PauseArt
{
enum class EIcon : uint8 { Overview, Display, Sound, Language, Play, Exit, Music, Pause, Controls };

TSharedRef<SWidget> Icon(EIcon Symbol, FLinearColor Color);
TSharedRef<SWidget> Compass(float HeadingDegrees);
}
