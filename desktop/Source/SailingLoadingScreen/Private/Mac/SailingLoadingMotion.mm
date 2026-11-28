#include "CoreMinimal.h"

#include "Mac/MacSystemIncludes.h"

namespace Sailing
{
bool PrefersReducedLoadingMotion()
{
    return [[NSWorkspace sharedWorkspace] accessibilityDisplayShouldReduceMotion];
}
}

namespace Sailing::Localization
{
TArray<FString> MacPreferredLanguages()
{
    TArray<FString> Languages;
    for (NSString* Language in [NSLocale preferredLanguages])
        Languages.Emplace(Language);
    return Languages;
}
}
