#pragma once

#include "Brushes/SlateRoundedBoxBrush.h"
#include "SailingLocalization.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Text/STextBlock.h"

namespace Sailing::PanelUI
{
namespace Loc = Sailing::Localization;

inline const FLinearColor Ink(.86f, .95f, .94f);
inline const FLinearColor Quiet(.49f, .64f, .66f);
inline const FLinearColor Seafoam(.34f, .88f, .73f);
inline const FLinearColor Amber(.98f, .65f, .27f);
inline const FLinearColor Night(.009f, .024f, .033f);
inline const FLinearColor PanelFieldColor(.018f, .055f, .065f);
inline const FLinearColor Rule(.070f, .135f, .15f);

inline TAttribute<FText> Localized(const TCHAR* Source)
{
    return TAttribute<FText>::CreateLambda([Source] { return Loc::Text(Source); });
}

inline EFlowDirectionPreference PanelDirection()
{
    return Loc::IsRightToLeft() ? EFlowDirectionPreference::RightToLeft : EFlowDirectionPreference::LeftToRight;
}

inline const FButtonStyle& PanelButtonStyle()
{
    static const FButtonStyle Style = FButtonStyle(FCoreStyle::Get().GetWidgetStyle<FButtonStyle>("Button"))
        .SetNormal(FSlateRoundedBoxBrush(FLinearColor(.84f,.84f,.84f),4.f))
        .SetHovered(FSlateRoundedBoxBrush(FLinearColor::White,4.f,FLinearColor(.80f,.93f,.94f),1.f))
        .SetPressed(FSlateRoundedBoxBrush(FLinearColor(.68f,.68f,.68f),4.f))
        .SetNormalPadding(FMargin(0)).SetPressedPadding(FMargin(0));
    return Style;
}

inline const FSlateBrush* Solid() { return FCoreStyle::Get().GetBrush("WhiteBrush"); }

inline TSharedRef<STextBlock> Type(TAttribute<FText> Text, float Size, FLinearColor Color, bool bBold = false)
{
    return SNew(STextBlock).Text(Text).Font(Loc::Font(bBold ? "Bold" : "Regular", Size))
        .ColorAndOpacity(Color).AutoWrapText(true);
}

inline TSharedRef<SWidget> Divider()
{
    return SNew(SBox).HeightOverride(1)[SNew(SBorder).BorderImage(Solid()).BorderBackgroundColor(Rule).Padding(0)];
}

inline TSharedRef<SButton> Action(TAttribute<FText> Label, TFunction<void()> Run, bool bPrimary = false,
    TAttribute<bool> Enabled = true)
{
    return SNew(SButton).ButtonStyle(&PanelButtonStyle()).IsEnabled(Enabled).HAlign(HAlign_Center)
        .ContentPadding(FMargin(12, 8)).ButtonColorAndOpacity(bPrimary ? Seafoam : PanelFieldColor)
        .OnClicked_Lambda([Run = MoveTemp(Run)] { Run(); return FReply::Handled(); })
        [Type(Label, 13, bPrimary ? Night : Ink, true)];
}
}
