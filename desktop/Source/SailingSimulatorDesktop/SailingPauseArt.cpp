#include "SailingPauseArt.h"
#include "SailingPanelStyle.h"
#include "Rendering/DrawElements.h"
#include "Widgets/SLeafWidget.h"

namespace Sailing::PauseArt
{
using namespace Sailing::PanelUI;
namespace
{
class SMenuIcon final : public SLeafWidget
{
public:
    SLATE_BEGIN_ARGS(SMenuIcon) {}
    SLATE_END_ARGS()

    void Construct(const FArguments&, EIcon InSymbol, FLinearColor InColor)
    {
        Symbol = InSymbol;
        Tint = InColor;
        SetVisibility(EVisibility::HitTestInvisible);
    }

    FVector2D ComputeDesiredSize(float) const override { return {24, 24}; }

    int32 OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&, FSlateWindowElementList& Out,
        int32 Layer, const FWidgetStyle& Style, bool) const override
    {
        const auto Paint = Geometry.ToPaintGeometry();
        const auto Line = [&](TArray<FVector2f> Points) {
            FSlateDrawElement::MakeLines(Out, Layer, Paint, MoveTemp(Points), ESlateDrawEffect::None,
                Tint * Style.GetColorAndOpacityTint(), true, 1.7f);
        };
        switch (Symbol)
        {
        case EIcon::Overview:
            Line({{12,2},{21,12},{12,22},{3,12},{12,2}});
            Line({{15,8},{10,11},{9,16},{14,13},{15,8}}); break;
        case EIcon::Display:
            Line({{2,4},{22,4},{22,17},{2,17},{2,4}}); Line({{12,17},{12,21}}); Line({{7,21},{17,21}}); break;
        case EIcon::Sound:
            Line({{3,9},{7,9},{12,5},{12,19},{7,15},{3,15},{3,9}});
            Line({{15,8},{17,10},{17,14},{15,16}}); Line({{18,4},{21,8},{22,12},{21,16},{18,20}}); break;
        case EIcon::Language:
            Line({{12,2},{18,4},{21,8},{22,12},{21,16},{18,20},{12,22},{6,20},{3,16},{2,12},{3,8},{6,4},{12,2}});
            Line({{12,2},{8,7},{7,12},{8,17},{12,22},{16,17},{17,12},{16,7},{12,2}}); Line({{3,12},{21,12}}); break;
        case EIcon::Play: Line({{7,4},{20,12},{7,20},{7,4}}); break;
        case EIcon::Exit:
            Line({{11,3},{4,3},{4,21},{11,21}}); Line({{9,12},{21,12},{16,7}}); Line({{21,12},{16,17}}); break;
        case EIcon::Music:
            Line({{7,17},{7,6},{19,3},{19,15}}); Line({{7,10},{19,7}});
            Line({{7,17},{4,17},{2,19},{3,21},{6,21},{7,19},{7,17}});
            Line({{19,15},{16,15},{14,17},{15,19},{18,19},{19,17},{19,15}}); break;
        case EIcon::Controls:
            Line({{12,2},{7,3},{5,7},{5,16},{8,21},{16,21},{19,16},{19,7},{17,3},{12,2},{12,9}}); break;
        case EIcon::Pause: Line({{8,4},{8,20}}); Line({{16,4},{16,20}}); break;
        }
        return Layer;
    }
private:
    EIcon Symbol = EIcon::Overview;
    FLinearColor Tint = Ink;
};

class SHeadingDial final : public SLeafWidget
{
public:
    SLATE_BEGIN_ARGS(SHeadingDial) {}
    SLATE_END_ARGS()

    void Construct(const FArguments&, float InHeading)
    {
        Heading = FMath::DegreesToRadians(InHeading);
        SetVisibility(EVisibility::HitTestInvisible);
        SetFlowDirectionPreference(EFlowDirectionPreference::LeftToRight);
    }

    FVector2D ComputeDesiredSize(float) const override { return {180, 180}; }

    int32 OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&, FSlateWindowElementList& Out,
        int32 Layer, const FWidgetStyle& Style, bool) const override
    {
        const FVector2f Size(Geometry.GetLocalSize());
        const FVector2f Centre = Size * .5f;
        const float Radius = FMath::Min(Size.X, Size.Y) * .39f;
        const auto Paint = Geometry.ToPaintGeometry();
        const auto Line = [&](TArray<FVector2f> Points, FLinearColor Color, float Width = 1.f) {
            FSlateDrawElement::MakeLines(Out, Layer, Paint, MoveTemp(Points), ESlateDrawEffect::None,
                Color * Style.GetColorAndOpacityTint(), true, Width);
        };
        const auto Direction = [](float Angle) { return FVector2f(FMath::Sin(Angle), -FMath::Cos(Angle)); };
        for (float Fraction : {.72f, 1.f})
        {
            TArray<FVector2f> Ring;
            Ring.Reserve(73);
            for (int32 I = 0; I <= 72; ++I)
                Ring.Add(Centre + Direction(I * UE_TWO_PI / 72.f) * (Radius * Fraction));
            Line(MoveTemp(Ring), Rule);
        }
        for (int32 I = 0; I < 72; ++I)
        {
            const FVector2f D = Direction(I * UE_TWO_PI / 72.f);
            Line({Centre + D * (Radius - (I % 6 ? 3.f : 8.f)), Centre + D * Radius},
                I == 0 ? Amber : I % 6 ? Rule : Quiet, I % 6 ? 1.f : 1.6f);
        }
        const TCHAR* Cardinals[] = {TEXT("N"), TEXT("E"), TEXT("S"), TEXT("W")};
        for (int32 I = 0; I < 4; ++I)
        {
            const FVector2f At = Centre + Direction(I * UE_HALF_PI) * (Radius + 9.f) - FVector2f(4.6f, 7.5f);
            FSlateDrawElement::MakeText(Out, Layer, Geometry.ToPaintGeometry(FVector2f(16,18), FSlateLayoutTransform(At)),
                Cardinals[I], Loc::Font("Bold", 10), ESlateDrawEffect::None, I == 0 ? Amber : Quiet);
        }
        // A compass bearing is clockwise from north in the chart's frame, including in RTL interfaces.
        const FVector2f Bow = Direction(Heading), Beam(-Bow.Y, Bow.X);
        const auto HullPoint = [&](float X, float Y) { return Centre + (Beam * X + Bow * Y) * Radius; };
        Line({HullPoint(0,.48f), HullPoint(0,.98f)}, Amber, 2.f);
        Line({HullPoint(-.065f,.87f), HullPoint(0,.99f), HullPoint(.065f,.87f)}, Amber, 2.f);
        for (float Side : {-1.f, 1.f})
        {
            Line({HullPoint(.16f*Side,.39f), HullPoint(.225f*Side,.18f), HullPoint(.23f*Side,-.36f),
                HullPoint(.095f*Side,-.36f), HullPoint(.10f*Side,.15f), HullPoint(.16f*Side,.39f)}, Seafoam, 1.8f);
        }
        Line({HullPoint(-.15f,.13f),HullPoint(.15f,.13f)}, Seafoam, 2.f);
        Line({HullPoint(-.15f,-.25f),HullPoint(.15f,-.25f)}, Seafoam, 2.f);
        return Layer;
    }
private:
    float Heading = 0;
};
}

TSharedRef<SWidget> Icon(EIcon Symbol, FLinearColor Color) { return SNew(SMenuIcon, Symbol, Color); }
TSharedRef<SWidget> Compass(float HeadingDegrees) { return SNew(SHeadingDial, HeadingDegrees); }
}
