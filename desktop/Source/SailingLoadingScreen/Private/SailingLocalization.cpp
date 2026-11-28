#include "SailingLocalization.h"

#include "HAL/PlatformMisc.h"
#include "GenericPlatform/GenericPlatformFile.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Styling/CoreStyle.h"

namespace Sailing::Localization
{
#if PLATFORM_MAC
TArray<FString> MacPreferredLanguages();
#endif

namespace
{
struct FAlias { const TCHAR* From; const TCHAR* To; };
struct FTranslation { int32 LanguageIndex; const TCHAR* Source; const TCHAR* Value; };
#include "SailingLocalizationData.inl"

FString PreferencePath()
{
    // Unreal invalidates GameUserSettings.ini when its engine version changes.
    return FPaths::ProjectSavedDir() / TEXT("SailingLanguage.txt");
}

void SavePreference(const FString& Code)
{
    const FString Path = PreferencePath();
    const FString Directory = FPaths::GetPath(Path);
    if (!IFileManager::Get().MakeDirectory(*Directory, true)) return;
    const FString Temp = FPaths::CreateTempFilename(*Directory, TEXT("SailingLanguage"));
    const bool bWritten = FFileHelper::SaveStringToFile(Code.IsEmpty() ? TEXT("auto") : *Code, *Temp,
        FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
#if PLATFORM_MAC
    const bool bSaved = bWritten && FPlatformFileManager::Get().GetPlatformFile().MoveFile(*Path, *Temp);
#else
    const bool bSaved = bWritten && IFileManager::Get().Move(*Path, *Temp);
#endif
    if (!bSaved)
    {
        IFileManager::Get().Delete(*Temp);
        UE_LOG(LogTemp, Warning, TEXT("Could not save the sailing language preference."));
    }
}

int32 LanguageIndex(const FString& Code)
{
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(Languages); ++Index)
        if (Code.Equals(Languages[Index].Code, ESearchCase::CaseSensitive)) return Index;
    return INDEX_NONE;
}

TArray<FString> SystemLanguages()
{
#if PLATFORM_MAC
    TArray<FString> Preferred = MacPreferredLanguages();
#else
    TArray<FString> Preferred = FPlatformMisc::GetPreferredLanguages();
#endif
    Preferred.Add(FPlatformMisc::GetDefaultLanguage());
    Preferred.Add(FPlatformMisc::GetDefaultLocale());
    return Preferred;
}

struct FCatalog
{
    FString Preference;
    int32 ActiveIndex = 0;
    TMap<FString, FString> Messages;

    FCatalog()
    {
        if (FPaths::FileExists(PreferencePath())) FFileHelper::LoadFileToString(Preference, *PreferencePath());
        if (LanguageIndex(Preference) == INDEX_NONE) Preference.Reset();
        UpdateLanguage();
    }

    void UpdateLanguage()
    {
        const auto Preferred = Preference.IsEmpty() ? SystemLanguages() : TArray<FString>();
        ActiveIndex = LanguageIndex(ResolveLanguage(Preference, Preferred));
        Messages.Reset();
        for (const FTranslation& Entry : Translations)
            if (Entry.LanguageIndex == ActiveIndex) Messages.Add(Entry.Source, Entry.Value);
    }
};

FCatalog& Catalog()
{
    static FCatalog Instance;
    return Instance;
}
}

TConstArrayView<FLanguage> Options() { return Languages; }

FString ResolveLanguage(const FString& Preference, TConstArrayView<FString> PreferredLanguages)
{
    if (LanguageIndex(Preference) != INDEX_NONE) return Preference;
    for (FString Candidate : PreferredLanguages)
    {
        Candidate.ToLowerInline();
        Candidate.ReplaceInline(TEXT("_"), TEXT("-"));
        int32 Separator;
        if (Candidate.FindChar(TEXT('-'), Separator)) Candidate.LeftInline(Separator);
        for (const FAlias& Alias : Aliases)
            if (Candidate == Alias.From) { Candidate = Alias.To; break; }
        if (LanguageIndex(Candidate) != INDEX_NONE) return Candidate;
    }
    return TEXT("en");
}

FString Preference() { return Catalog().Preference; }

void SetPreference(const FString& Code)
{
    auto& State = Catalog();
    if (Code == State.Preference || (!Code.IsEmpty() && LanguageIndex(Code) == INDEX_NONE)) return;
    State.Preference = Code;
    State.UpdateLanguage();
    SavePreference(Code);
}

const FLanguage& ActiveLanguage() { return Languages[Catalog().ActiveIndex]; }

bool IsRightToLeft() { return ActiveLanguage().bRightToLeft; }

FSlateFontInfo Font(FName Typeface, float Size)
{
#if PLATFORM_MAC
    // Unreal's Roboto composite supplies CJK and Arabic. Add the system
    // faces for the other scripts used in the web catalog and its picker.
    static const TSharedPtr<const FCompositeFont> Composite = [] {
        auto Font = MakeShared<FCompositeFont>(*FCoreStyle::GetDefaultFont());
        const struct { int32 First; int32 Last; const TCHAR* Path; } Fallbacks[] = {
            {0x0590, 0x05ff, TEXT("SFHebrew.ttf")},
            {0x0900, 0x097f, TEXT("Kohinoor.ttc")},
            {0x0980, 0x09ff, TEXT("KohinoorBangla.ttc")},
            {0x0a80, 0x0aff, TEXT("KohinoorGujarati.ttc")},
            {0x0b80, 0x0bff, TEXT("Supplemental/Tamil Sangam MN.ttc")},
            {0x0c00, 0x0c7f, TEXT("KohinoorTelugu.ttc")},
            {0x0e00, 0x0e7f, TEXT("ThonburiUI.ttc")},
        };
        for (const auto& Fallback : Fallbacks)
        {
            FString Path = FString(TEXT("/System/Library/Fonts/")) + Fallback.Path;
            if (!FPaths::FileExists(Path)) continue;
            FCompositeSubFont& Script = Font->SubTypefaces.AddDefaulted_GetRef();
            Script.CharacterRanges.Add(FInt32Range::Inclusive(Fallback.First, Fallback.Last));
            Script.Typeface.AppendFont(TEXT("Regular"), MoveTemp(Path), EFontHinting::Default, EFontLoadingPolicy::LazyLoad);
        }
        return Font;
    }();
    return FSlateFontInfo(Composite, Size, Typeface);
#else
    return FCoreStyle::GetDefaultFontStyle(Typeface, Size);
#endif
}

FString String(const FString& Source)
{
    if (const FString* Translation = Catalog().Messages.Find(Source)) return *Translation;
    return Source;
}

FText Text(const FString& Source) { return FText::FromString(String(Source)); }

FString Format(const TCHAR* Source, const FStringFormatOrderedArguments& Arguments)
{
    return FString::Format(*String(Source), Arguments);
}
}
