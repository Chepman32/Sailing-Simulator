#include "SailingPausePages.h"
#include "SailingPanelStyle.h"
#include "SailingPauseArt.h"
#include "SailingExplorer.h"
#include "SailingPlayerController.h"
#include "SailingTrial.h"
#include "SailingWeather.h"
#include "SailingVoyageMenu.h"
#include "SailingVoyageSession.h"
#include "Internationalization/Internationalization.h"
#include "Widgets/SBoxPanel.h"

namespace
{
using namespace Sailing::PanelUI;

TSharedRef<SWidget> Instrument(const TCHAR* Label, TAttribute<FText> Reading)
{
    return SNew(SVerticalBox)
        + SVerticalBox::Slot().AutoHeight()[Type(Localized(Label), 13, Quiet)]
        + SVerticalBox::Slot().AutoHeight().Padding(0,4,0,0)[Type(Reading, 23, Ink, true)];
}

TAttribute<FText> Quantity(double Value, const TCHAR* Unit)
{
    return TAttribute<FText>::CreateLambda([Value, Unit] {
        FNumberFormattingOptions Digits;
        Digits.SetMinimumFractionalDigits(1).SetMaximumFractionalDigits(1);
        const auto Culture = FInternationalization::Get().GetCulture(Loc::ActiveLanguage().Code);
        return FText::FromString(Loc::Format(Unit, {FText::AsNumber(Value, &Digits, Culture).ToString()}));
    });
}

const TCHAR* SkipperStatus(const USailingExplorer& Explorer)
{
    switch (Explorer.Mode())
    {
    case ESkipperMode::Deck: return TEXT("On deck");
    case ESkipperMode::Shore: return TEXT("Ashore");
    case ESkipperMode::JetSki: return TEXT("Jet ski");
    case ESkipperMode::Swim: return Explorer.DepthM() > .5f ? TEXT("Diving") : TEXT("Swimming");
    case ESkipperMode::Leap: return TEXT("Over the side");
    default: return TEXT("At the helm");
    }
}
}

TSharedRef<SWidget> MakeSailingVoyageOverview(ASailingPlayerController& Player)
{
    using namespace Sailing::PanelUI;
    const auto* Yacht = Player.GetPawn<ASailingYachtPawn>();
    if (!Yacht) return SNullWidget::NullWidget;
    // The game clock is stopped. Use one coherent reading from the instant the menu opens.
    const auto Sea = Yacht->SeaFrame();
    const auto& Explorer = Yacht->Explorer();
    const float Heading = FRotator::ClampAxis(Yacht->GetActorRotation().Yaw);
    const int32 Degrees = FMath::RoundToInt(Heading) % 360;
    const double Wind = Sailing::TrueWind(Sea.TimeS, Sea.Scale).Size() * Sailing::KnotsPerMps;
    const bool bSwimming = Explorer.Mode() == ESkipperMode::Swim;
    const auto Metrics = SNew(SHorizontalBox);
    if (bSwimming)
    {
        Metrics->AddSlot().FillWidth(1)[Instrument(TEXT("Depth"), Quantity(Explorer.DepthM(), TEXT("{0} m")))];
        Metrics->AddSlot().FillWidth(1)[Instrument(TEXT("Air"), FText::AsPercent(Explorer.AirFraction()))];
    }
    else
    {
        const double Speed = Yacht->GetVelocity().Size2D() * .01 * Sailing::KnotsPerMps;
        Metrics->AddSlot().FillWidth(1)[Instrument(TEXT("Yacht speed"), Quantity(Speed, TEXT("{0} kn")))];
        Metrics->AddSlot().FillWidth(1)[Instrument(TEXT("Wind"), Quantity(Wind, TEXT("{0} kn")))];
    }
    Metrics->AddSlot().FillWidth(1)[Instrument(TEXT("Waves"),
        Quantity(Sailing::SignificantWaveHeight(Sea.Scale), TEXT("{0} m")))];
    const auto* Weather = Player.WorldWeather();
    const TCHAR* Climate = Weather ? Weather->ClimateName() : nullptr;
    auto Commands = SNew(SHorizontalBox);
    if (Sailing::UsesVoyageSlots(Player.GetWorld()))
    {
        const auto Button = [&](const TCHAR* Label, const TCHAR* Key, EVoyageMenu Page)
        {
            Commands->AddSlot().FillWidth(1).Padding(0,0,6,0)
                [Action(FText::FromString(Loc::String(Label)+TEXT("  ·  ")+Key),
                    [Weak=TWeakObjectPtr<ASailingPlayerController>(&Player),Page] {
                        if (Weak.IsValid()) Weak->OpenVoyageMenu(Page);
                    })];
        };
        Button(TEXT("Save game"), TEXT("F5"), EVoyageMenu::Save);
        Button(TEXT("Load game"), TEXT("F9"), EVoyageMenu::Load);
        Button(TEXT("Main menu"), TEXT("F10"), EVoyageMenu::Return);
    }

    return SNew(SVerticalBox)
        + SVerticalBox::Slot().AutoHeight().Padding(0,0,0,12)[Commands]
        + SVerticalBox::Slot().AutoHeight()
        [SNew(SBorder).BorderImage(Solid()).BorderBackgroundColor(PanelFieldColor).Padding(FMargin(16,12))
            [SNew(SHorizontalBox)
                + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(8,0)
                [SNew(SVerticalBox)
                    + SVerticalBox::Slot().AutoHeight()[Type(Localized(TEXT("Yacht heading")), 15, Quiet)]
                    + SVerticalBox::Slot().AutoHeight()
                    [Type(FText::FromString(FString::Printf(TEXT("%03d°"), Degrees)), 46, Ink, true)]
                    + SVerticalBox::Slot().AutoHeight().Padding(0,8,0,0)[Type(Localized(SkipperStatus(Explorer)), 14, Seafoam, true)]]
                + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
                [SNew(SBox).HeightOverride(184)[Sailing::PauseArt::Compass(Heading)]]]]
        + SVerticalBox::Slot().AutoHeight().Padding(0,18,0,14)[Metrics]
        + SVerticalBox::Slot().AutoHeight()[Divider()]
        + SVerticalBox::Slot().AutoHeight().Padding(0,11,0,0)
        [SNew(SHorizontalBox)
            + SHorizontalBox::Slot().FillWidth(1)[Type(Localized(TEXT("Weather")), 14, Quiet)]
            + SHorizontalBox::Slot().AutoWidth()[Type(Climate ? Localized(Climate) : TAttribute<FText>(FText::GetEmpty()), 14, Ink, true)]];
}
