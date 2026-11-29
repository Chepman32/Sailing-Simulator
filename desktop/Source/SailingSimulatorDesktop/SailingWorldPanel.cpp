#include "SailingWorldPanel.h"
#include "SailingPanelStyle.h"
#include "SailingLocalization.h"
#include "SailingPlayerController.h"
#include "SailingWeather.h"
#include "SailingVoyageSound.h"
#include "SailingTrial.h"
#include "SailingExplorer.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SUniformGridPanel.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
using namespace Sailing::PanelUI;

FText ResolutionLabel(FIntPoint Size, FIntPoint Desktop)
{
    if (Size == FIntPoint::ZeroValue) return Loc::Text(TEXT("Adaptive"));
    return FText::FromString(FString::Printf(TEXT("%d × %d%s"), Size.X, Size.Y, Size == Desktop ? *Loc::String(TEXT(" · Display")) : TEXT("")));
}

constexpr const TCHAR* Presets[] = {TEXT("Auto"), TEXT("Low"), TEXT("Medium"), TEXT("High"), TEXT("Ultra")};
constexpr const TCHAR* PresetNotes[] = {
    TEXT("Balanced detail for the sea, sky and shadows."),
    TEXT("Simple reflections and shadows reduce GPU load."),
    TEXT("More detailed clouds with reflections from the sky."),
    TEXT("Detailed shadows and screen-space water reflections."),
    TEXT("Detailed lighting and Lumen reflections on the water.")
};
static_assert(UE_ARRAY_COUNT(Presets) == UE_ARRAY_COUNT(PresetNotes));

FText PresetDescription(const ASailingPlayerController& Player,int32 Quality)
{
    const bool bScreenSpaceWater=Quality==4 && Player.WorldChoiceSelected(EWorldSetting::Shading,2);
    return Loc::Text(PresetNotes[bScreenSpaceWater ? 3 : Quality]);
}

TSharedRef<SWidget> ChoiceGrid(TWeakObjectPtr<ASailingPlayerController> Player, EWorldSetting Setting,
    TConstArrayView<const TCHAR*> Labels, int32 Columns, bool bDetailed = false)
{
    auto Grid = SNew(SUniformGridPanel).SlotPadding(FMargin(0, 1, 4, 2));
    for (int32 Index = 0; Index < Labels.Num(); ++Index)
    {
        const auto Selected = [Player, Setting, Index] {
            return Player.IsValid() && (Setting != EWorldSetting::Shading || Player->CanChooseShading()) &&
                Player->WorldChoiceSelected(Setting, Index);
        };
        Grid->AddSlot(Index % Columns, Index / Columns)
        [SNew(SButton).ButtonStyle(&PanelButtonStyle()).HAlign(HAlign_Fill).ContentPadding(FMargin(3, bDetailed ? 10 : 7))
            .ToolTipText_Lambda([Player,Setting,Index] {
                return Setting==EWorldSetting::Graphics && Player.IsValid() ? PresetDescription(*Player,Index) : FText::GetEmpty();
            })
            .ButtonColorAndOpacity_Lambda([Selected] {
                return Selected() ? FLinearColor(.024f, .27f, .21f) : FLinearColor(.028f, .054f, .081f); })
            .OnClicked_Lambda([Player, Setting, Index] {
                if (Player.IsValid()) Player->SetWorldChoice(Setting, Index);
                return FReply::Handled(); })
            [SNew(SVerticalBox)
                + SVerticalBox::Slot().AutoHeight()
                [SNew(STextBlock).Text(Localized(Labels[Index])).Justification(ETextJustify::Center).AutoWrapText(true)
                    .Font(Loc::Font(bDetailed ? "Bold" : "Regular", bDetailed ? 13 : 11)).ColorAndOpacity(Ink)]
                + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0,4,0,0)
                [SNew(SBox).WidthOverride(26).HeightOverride(2).Visibility(bDetailed ? EVisibility::HitTestInvisible : EVisibility::Collapsed)
                    [SNew(SBorder).BorderImage(Solid()).Padding(0).BorderBackgroundColor_Lambda([Selected] {
                        return Selected() ? Seafoam : FLinearColor::Transparent;
                    })]]]];
    }
    return Grid;
}

class SSailingGraphics : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(SSailingGraphics) {}
    SLATE_END_ARGS()

    void Construct(const FArguments&, ASailingPlayerController* InPlayer, bool bPaused)
    {
        Player = InPlayer;
        const TCHAR* ShadingModes[] = {TEXT("Target 30 FPS"), TEXT("Native shading"), TEXT("Target 60 FPS")};
        const auto Selected = RefreshResolutions();
        const auto ResolutionPicker =
            SAssignNew(Combo, SComboBox<TSharedPtr<FIntPoint>>)
                .OptionsSource(&Resolutions).InitiallySelectedItem(Selected)
                .IsEnabled_Lambda([this] { return Player.IsValid() && Player->CanChangeResolution(); })
                .ToolTipText(Localized(ResolutionHint)).MaxListHeight(270)
                .ContentPadding(FMargin(8, bPaused ? 8 : 5))
                .OnComboBoxOpening_Lambda([this] {
                    TGuardValue<bool> Refreshing(bRefreshing, true);
                    const auto Current = RefreshResolutions();
                    Combo->RefreshOptions();
                    Combo->SetSelectedItem(Current);
                })
                .OnGenerateWidget_Lambda([this, bPaused](TSharedPtr<FIntPoint> Size) {
                    return Type(ResolutionLabel(*Size, Desktop), bPaused ? 13 : 11, Ink);
                })
                .OnSelectionChanged_Lambda([this](TSharedPtr<FIntPoint> Size, ESelectInfo::Type) {
                    if (!bRefreshing && Player.IsValid() && Size.IsValid()) Player->SetWorldResolution(*Size);
                })
                [Type(TAttribute<FText>::CreateLambda([this] {
                    return Player.IsValid() ? ResolutionLabel(Player->WorldResolution(), Desktop) : FText::GetEmpty();
                }), bPaused ? 13 : 11, Ink)];
        const auto Rows = SNew(SVerticalBox);
        const auto PresetHeader = SNew(SHorizontalBox);
        PresetHeader->AddSlot().FillWidth(1).VAlign(VAlign_Center)
            [Type(Localized(bPaused ? TEXT("Quality preset") : TEXT("Graphics")), bPaused ? 15 : 11, bPaused ? Ink : Quiet, true)];
        if (bPaused)
            PresetHeader->AddSlot().AutoWidth()[Action(TAttribute<FText>::CreateLambda([] {
                return FText::FromString(Loc::String(TEXT("Preview scene")) + TEXT("   P"));
            }), [this] { if (Player.IsValid()) Player->OpenPausePage(ESailingPausePage::Preview); })];
        Rows->AddSlot().AutoHeight().Padding(0, bPaused ? 0 : 10, 0, 5)
            [PresetHeader];
        Rows->AddSlot().AutoHeight()[ChoiceGrid(Player, EWorldSetting::Graphics, MakeArrayView(Presets), 5, bPaused)];
        if (bPaused)
        {
            Rows->AddSlot().AutoHeight().Padding(0, 8, 0, 15)
                [Type(TAttribute<FText>::CreateLambda([this] {
                    return Player.IsValid() ? PresetDescription(*Player,Player->QualityIndex()) : FText::GetEmpty();
                }), 12, Quiet)];
            Rows->AddSlot().AutoHeight()[Divider()];
        }
        Rows->AddSlot().AutoHeight().Padding(0, bPaused ? 14 : 5, 4, 4)
            [SNew(SHorizontalBox)
                + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
                [Type(Localized(TEXT("Output resolution")), bPaused ? 15 : 11, bPaused ? Ink : Quiet, bPaused)]
                + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[ResolutionPicker]];
        if (bPaused)
        {
            Rows->AddSlot().AutoHeight().Padding(0, 4, 0, 15)
                [Type(TAttribute<FText>::CreateLambda([this] {
                    return Loc::Text(Player.IsValid() && Player->CanChangeResolution() ? ResolutionHint
                        : TEXT("Resolution can be changed in a standalone game window."));
                }), 12, Quiet)];
        }
        const auto Shading = SNew(SVerticalBox);
        if (bPaused)
        {
            Shading->AddSlot().AutoHeight()[Divider()];
            Shading->AddSlot().AutoHeight().Padding(0,12,0,6)[Type(Localized(TEXT("Shading")), 15, Ink, true)];
        }
        Shading->AddSlot().AutoHeight()
            [SNew(SBox).IsEnabled_Lambda([this] { return Player.IsValid() && Player->CanChooseShading(); })
                [ChoiceGrid(Player, EWorldSetting::Shading, MakeArrayView(ShadingModes), 3, bPaused)]];
        if (bPaused)
            Shading->AddSlot().AutoHeight().Padding(0,6,0,0)[Type(TAttribute<FText>::CreateLambda([this] {
                if (Player.IsValid() && Player->CanChooseShading()) return Loc::Text(ShadingHint);
                return FText::FromString(Loc::String(TEXT("Quality preset")) + TEXT(" · ") + Loc::String(TEXT("Ultra")));
            }), 12, Quiet)];
        Rows->AddSlot().AutoHeight().Padding(0,3,0,0)
            [SNew(SBox).Visibility_Lambda([this, bPaused] {
                return (PLATFORM_MAC && bPaused) || (Player.IsValid() && Player->CanChooseShading())
                    ? EVisibility::Visible : EVisibility::Collapsed;
            }).ToolTipText(Localized(ShadingHint))[Shading]];
        ChildSlot[Rows];
    }

private:
    static constexpr const TCHAR* ResolutionHint = TEXT("The scene scales to fill the display. The selected size limits rendering while preserving the display's aspect ratio.");
    static constexpr const TCHAR* ShadingHint = TEXT("Target 30/60 FPS adjusts scene shading and reconstructs the selected output size. Native shading renders every pixel at that size.");
    TSharedPtr<FIntPoint> RefreshResolutions()
    {
        TSharedPtr<FIntPoint> Selected;
        Resolutions.Reset();
        if (!Player.IsValid()) return Selected;
        auto Display = Player->WorldDisplayModes();
        Desktop = Display.Desktop;
        Display.Sizes.Insert(FIntPoint::ZeroValue, 0);
        const FIntPoint Current = Player->WorldResolution();
        for (FIntPoint Size : Display.Sizes)
        {
            const auto Option = MakeShared<FIntPoint>(Size);
            Resolutions.Add(Option);
            if (Size == Current) Selected = Option;
        }
        return Selected;
    }
    TWeakObjectPtr<ASailingPlayerController> Player;
    TSharedPtr<SComboBox<TSharedPtr<FIntPoint>>> Combo;
    TArray<TSharedPtr<FIntPoint>> Resolutions;
    FIntPoint Desktop = FIntPoint::ZeroValue;
    bool bRefreshing = false;
};

class SSailingWorldPanel : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(SSailingWorldPanel) {}
    SLATE_END_ARGS()

    void Construct(const FArguments&, ASailingPlayerController* InPlayer)
    {
        Player=InPlayer;
        SetFlowDirectionPreference(PanelDirection());
        static const FSlateRoundedBoxBrush Card(FLinearColor(.013f,.032f,.052f,.96f),10.f,
            FLinearColor(.23f,.34f,.43f,.86f),1.f);
        TSharedRef<SVerticalBox> Rows=SNew(SVerticalBox);
        const auto Group=[&](const TCHAR* Title,EWorldSetting Setting,std::initializer_list<const TCHAR*> Labels,int32 Columns)
        {
            Rows->AddSlot().AutoHeight().Padding(0,10,0,4)
                [SNew(STextBlock).Text(Localized(Title)).Font(Loc::Font("Bold",11))
                 .ColorAndOpacity(FLinearColor(.69f,.81f,.83f))];
            TArray<const TCHAR*> Choices;
            if (Setting==EWorldSetting::Weather)
                for (int32 I = 0; I <= ASailingWeather::CalmChoice; ++I) Choices.Add(ASailingWeather::WeatherName(I));
            for (const TCHAR* Label : Labels) Choices.Add(Label);
            Rows->AddSlot().AutoHeight()[ChoiceGrid(Player, Setting, Choices, Columns)];
        };
        Group(TEXT("Time of day"),EWorldSetting::Lighting,{TEXT("Day"),TEXT("Golden hour"),TEXT("Night"),TEXT("Auto"),TEXT("Twilight")},5);
        Group(TEXT("Weather"),EWorldSetting::Weather,{},5);
        Group(TEXT("Sound"),EWorldSetting::Audio,{TEXT("Master"),TEXT("Engine"),TEXT("‹ Radio"),TEXT("Radio ›")},4);
        Rows->AddSlot().AutoHeight().Padding(0,2,0,0)
            [SNew(STextBlock).Font(Loc::Font("Regular",10)).ColorAndOpacity(FLinearColor(.65f,.77f,.80f))
             .Text_Lambda([this] {
                 if (!Player.IsValid()) return FText::GetEmpty();
                 const auto& Sound=Player->Sound();
                 return FText::FromString(FString::Printf(TEXT("%s   ·   %s   ·   %s"),
                    *Loc::String(Sound.Enabled() ? TEXT("Sound on") : TEXT("Sound off")),
                    *Loc::String(Sound.EngineAudible() ? TEXT("Engine on") : TEXT("Engine off")), *Sound.StationLabel())); })];
        Rows->AddSlot().AutoHeight()[SNew(SSailingGraphics, InPlayer, false)];
        if (const auto* Yacht=Player->GetPawn<ASailingYachtPawn>(); Yacht && !Yacht->Explorer().Away())
            Group(TEXT("Camera"),EWorldSetting::Camera,{TEXT("Chase"),TEXT("Helm"),TEXT("Orbit"),TEXT("Drone")},4);

        ChildSlot[SNew(SOverlay)
            +SOverlay::Slot()[SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
                .BorderBackgroundColor(FLinearColor(0,.008f,.012f,.28f))
                .OnMouseButtonDown_Lambda([this](const FGeometry&,const FPointerEvent&) { Close(); return FReply::Handled(); })]
            +SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Top).Padding(12)
            [SNew(SBox).WidthOverride(464).MaxDesiredHeight(550)
                [SNew(SBorder).BorderImage(&Card).Padding(16).OnMouseButtonDown_Lambda(
                    [](const FGeometry&,const FPointerEvent&) { return FReply::Handled(); })
                 [SNew(SVerticalBox)
                  +SVerticalBox::Slot().AutoHeight()
                  [SNew(SHorizontalBox)
                   +SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
                   [SNew(STextBlock).Text(Localized(TEXT("World controls"))).Font(Loc::Font("Bold",19))]
                   +SHorizontalBox::Slot().AutoWidth()
                   [SNew(SButton).ButtonStyle(&PanelButtonStyle()).ContentPadding(FMargin(10,5)).ButtonColorAndOpacity(FLinearColor(.028f,.054f,.081f))
                    .Text(Localized(TEXT("Close"))).OnClicked_Lambda([this] { Close(); return FReply::Handled(); })]]
                  +SVerticalBox::Slot().AutoHeight().Padding(0,4,0,2)
                  [SNew(STextBlock).Font(Loc::Font("Regular",11)).ColorAndOpacity(FLinearColor(.49f,.86f,.77f))
                   .Text_Lambda([this] { return Player.IsValid() ? FText::FromString(Player->WorldReadout()) : FText::GetEmpty(); })]
                  +SVerticalBox::Slot().FillHeight(1)[SNew(SScrollBox)+SScrollBox::Slot()[Rows]]]]]];
    }

    bool SupportsKeyboardFocus() const override { return true; }
    FReply OnPreviewKeyDown(const FGeometry& Geometry,const FKeyEvent& Event) override
    {
        if (Event.GetKey()==EKeys::Escape || Event.GetKey()==EKeys::Comma)
        {
            if (!Event.IsRepeat()) Close();
            return FReply::Handled();
        }
        if (Event.GetKey()==EKeys::M)
        {
            if (Player.IsValid() && !Event.IsRepeat()) Player->SetWorldChoice(EWorldSetting::Audio,0);
            return FReply::Handled();
        }
        return SCompoundWidget::OnPreviewKeyDown(Geometry,Event);
    }
private:
    TWeakObjectPtr<ASailingPlayerController> Player;
    void Close() { if (Player.IsValid()) Player->ToggleWorld(); }
};

}

TSharedRef<SWidget> MakeSailingWorldPanel(ASailingPlayerController& Player)
{
    return SNew(SSailingWorldPanel,&Player);
}

TSharedRef<SWidget> MakeSailingGraphicsPage(ASailingPlayerController& Player)
{
    return SNew(SSailingGraphics, &Player, true);
}

TSharedRef<SWidget> MakeSailingPresetChoices(ASailingPlayerController& Player)
{
    return ChoiceGrid(&Player, EWorldSetting::Graphics, MakeArrayView(Presets), 5, true);
}

FText SailingQualityLabel(int32 Index)
{
    return Sailing::Localization::Text(Presets[FMath::Clamp(Index, 0, int32(UE_ARRAY_COUNT(Presets)) - 1)]);
}
