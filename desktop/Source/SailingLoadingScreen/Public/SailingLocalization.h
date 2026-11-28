#pragma once

#include "CoreMinimal.h"
#include "Fonts/SlateFontInfo.h"

namespace Sailing::Localization
{
struct FLanguage
{
    const TCHAR* Code;
    const TCHAR* Name;
    bool bRightToLeft;
};

SAILINGLOADINGSCREEN_API TConstArrayView<FLanguage> Options();
SAILINGLOADINGSCREEN_API FString ResolveLanguage(const FString& Preference, TConstArrayView<FString> PreferredLanguages);
SAILINGLOADINGSCREEN_API FString Preference();
SAILINGLOADINGSCREEN_API const FLanguage& ActiveLanguage();
SAILINGLOADINGSCREEN_API void SetPreference(const FString& Code);
SAILINGLOADINGSCREEN_API bool IsRightToLeft();
SAILINGLOADINGSCREEN_API FSlateFontInfo Font(FName Typeface, float Size);
SAILINGLOADINGSCREEN_API FString String(const FString& Source);
SAILINGLOADINGSCREEN_API FText Text(const FString& Source);
SAILINGLOADINGSCREEN_API FString Format(const TCHAR* Source, const FStringFormatOrderedArguments& Arguments);
}
