#pragma once

#include "CanvasItem.h"
#include "Engine/Canvas.h"
#include "Fonts/FontCache.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/SlateRenderer.h"
#include "SailingLocalization.h"

namespace Sailing
{
inline FShapedGlyphSequenceRef ShapeCanvasText(const FString& Text, const FSlateFontInfo& Font)
{
    const auto Direction = Localization::IsRightToLeft() ? TextBiDi::ETextDirection::RightToLeft :
        TextBiDi::ETextDirection::LeftToRight;
    return FSlateApplication::Get().GetRenderer()->GetFontCache()->ShapeBidirectionalText(
        Text, Font, 1.f, Direction, ETextShapingMethod::Auto);
}

inline void DrawCanvasText(UCanvas& Canvas, const FString& Text, FVector2D At, const FSlateFontInfo& Font,
    FLinearColor Ink, double MaxWidth = 0.)
{
    if (Text.IsEmpty()) return;
    const auto Glyphs = ShapeCanvasText(Text, Font);
    FCanvasShapedTextItem Item(At, Glyphs, Ink);
    if (MaxWidth > 0. && Glyphs->GetMeasuredWidth() > MaxWidth)
    {
        const double Ratio = MaxWidth / Glyphs->GetMeasuredWidth();
        Item.Scale = FVector2D(Ratio);
        Item.Position.Y += Glyphs->GetMaxTextHeight() * (1. - Ratio) * .5;
    }
    Canvas.DrawItem(Item);
}
}
