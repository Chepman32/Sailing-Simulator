#include "SailingLoadingScreen.h"
#include "SailingLocalization.h"

#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateDynamicImageBrush.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Fonts/FontCache.h"
#include "Framework/Application/SlateApplication.h"
#include "Internationalization/BreakIterator.h"
#include "Misc/App.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "MoviePlayer.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/SWindow.h"
#include "Widgets/SLeafWidget.h"

#if PLATFORM_MAC
namespace Sailing { bool PrefersReducedLoadingMotion(); }
#endif

namespace
{
class SSailingLoadingLabel : public SLeafWidget
{
public:
    SLATE_BEGIN_ARGS(SSailingLoadingLabel) {}
    SLATE_END_ARGS()

    void Construct(const FArguments&, const FString& Text, float FontSize, float Width, FColor Tint, bool bRightToLeft)
    {
        // MoviePlayer lays out and paints widgets off the game thread.
        // HarfBuzz accepts shaping calls only on the game thread.
        const auto Cache = FSlateApplication::Get().GetRenderer()->GetFontCache();
        const auto Font = Sailing::Localization::Font(TEXT("Bold"), FontSize);
        const auto Direction = bRightToLeft ? TextBiDi::ETextDirection::RightToLeft : TextBiDi::ETextDirection::LeftToRight;
        Color = FLinearColor::FromSRGBColor(Tint);
        const auto Shape = [&](int32 Start, int32 End) {
            return Cache->ShapeBidirectionalText(Text.Mid(Start, End - Start).TrimStartAndEnd(),
                Font, 1.f, Direction, ETextShapingMethod::Auto);
        };
        const auto Add = [&](const FShapedGlyphSequenceRef& Line) {
            Size.X = FMath::Max(Size.X, double(Line->GetMeasuredWidth()));
            Size.Y += Line->GetMaxTextHeight();
            Lines.Add(Line);
        };

        const auto Breaks = FBreakIterator::CreateLineBreakIterator();
        Breaks->SetStringRef(Text);
        int32 Start = 0;
        int32 Last = Breaks->ResetToBeginning();
        for (int32 End = Breaks->MoveToNext(); End != INDEX_NONE; End = Breaks->MoveToNext())
        {
            if (Last > Start && Shape(Start, End)->GetMeasuredWidth() > Width)
            {
                Add(Shape(Start, Last));
                Start = Last;
            }
            Last = End;
        }
        Add(Shape(Start, Text.Len()));
    }

private:
    FVector2D ComputeDesiredSize(float) const override { return Size; }

    int32 OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&, FSlateWindowElementList& Elements,
        int32 Layer, const FWidgetStyle& Style, bool) const override
    {
        float Y = 0.f;
        for (const auto& Line : Lines)
        {
            const FVector2f Bounds(Line->GetMeasuredWidth(), Line->GetMaxTextHeight());
            const FVector2f Offset((Geometry.GetLocalSize().X - Bounds.X) * .5f, Y);
            FSlateDrawElement::MakeShapedText(Elements, Layer, Geometry.ToPaintGeometry(Bounds, FSlateLayoutTransform(Offset)),
                Line, ESlateDrawEffect::None, Style.GetColorAndOpacityTint() * Color, FLinearColor::Transparent);
            Y += Bounds.Y;
        }
        return Layer;
    }

    TArray<FShapedGlyphSequenceRef> Lines;
    FVector2D Size = FVector2D::ZeroVector;
    FLinearColor Color;
};

class SSailingLoadingScreen : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(SSailingLoadingScreen) {}
    SLATE_END_ARGS()

    void Construct(const FArguments&)
    {
        constexpr float CardWidth = 840.f;
        constexpr float CardPadding = 56.f;
        // MoviePlayer and the game viewport overlap during the handoff. Keep one brush alive for both.
        static TWeakPtr<FSlateDynamicImageBrush> SharedMark;
        Mark = SharedMark.Pin();
        if (!Mark)
        {
            const FString Path = FPaths::ProjectContentDir() / TEXT("Slate/Startup/LoadingMark.png");
            Mark = MakeShared<FSlateDynamicImageBrush>(FName(*Path), FVector2f(128, 128));
            SharedMark = Mark;
        }
#if PLATFORM_MAC
        bAnimateMark = !Sailing::PrefersReducedLoadingMotion();
#endif

        ChildSlot
        [
            SNew(SBorder)
            .BorderImage(&Background)
            .Padding(20)
            [
                SNew(SScaleBox)
                .HAlign(HAlign_Center)
                .VAlign(VAlign_Center)
                .Stretch(EStretch::ScaleToFit)
                .StretchDirection(EStretchDirection::DownOnly)
                [
                    SNew(SBox).WidthOverride(CardWidth)
                    [
                        SNew(SBorder)
                        .BorderImage(&Card)
                        .Padding(CardPadding)
                        [
                            SNew(SVerticalBox)
                            + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0, 0, 0, 32)
                            [
                                SNew(SImage)
                                .Image(Mark.Get())
                                .RenderTransform(this, &SSailingLoadingScreen::MarkRotation)
                                .RenderTransformPivot(FVector2D(0.5, 0.5))
                                .ForceVolatile(bAnimateMark)
                            ]
                            + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 16)
                            [
                                SNew(SSailingLoadingLabel, FString(TEXT("SAILING SIMULATOR PRO")), 20.f,
                                    CardWidth - 2.f * CardPadding, FColor(101, 226, 214), false)
                            ]
                            + SVerticalBox::Slot().AutoHeight()
                            [
                                SNew(SSailingLoadingLabel, Sailing::Localization::String(TEXT("Loading")), 58.f,
                                    CardWidth - 2.f * CardPadding, FColor(239, 253, 255), Sailing::Localization::IsRightToLeft())
                            ]
                        ]
                    ]
                ]
            ]
        ];
    }

private:
    TOptional<FSlateRenderTransform> MarkRotation() const
    {
        if (!bAnimateMark) return {};
        constexpr double SecondsPerTurn = 1.08;
        const double Angle = UE_DOUBLE_TWO_PI * FMath::Fmod(FPlatformTime::Seconds(), SecondsPerTurn) / SecondsPerTurn;
        return FSlateRenderTransform(FQuat2D(static_cast<float>(Angle)));
    }

    FSlateColorBrush Background{FLinearColor::FromSRGBColor(FColor(6, 25, 35))};
    FSlateRoundedBoxBrush Card{FLinearColor::FromSRGBColor(FColor(9, 35, 47)), 44.f,
        FLinearColor::FromSRGBColor(FColor(151, 231, 238, 64)), 2.f};
    TSharedPtr<FSlateDynamicImageBrush> Mark;
    bool bAnimateMark = true;
};

class FSailingLoadingScreenModule : public IModuleInterface
{
    void StartupModule() override
    {
        if (!Sailing::CanShowLoadingScreen()) return;

        FLoadingScreenAttributes Loading;
        Loading.WidgetLoadingScreen = Sailing::MakeLoadingScreen();
        Loading.bMoviesAreSkippable = false;
        GetMoviePlayer()->SetupLoadingScreen(Loading);

        // Unreal draws the new game window once before MoviePlayer takes over.
        FirstWindowTick = FSlateApplication::Get().OnPreTick().AddRaw(this, &FSailingLoadingScreenModule::ShowOnFirstDraw);
    }

    void ShutdownModule() override
    {
        if (FirstWindowTick.IsValid() && FSlateApplication::IsInitialized())
            FSlateApplication::Get().OnPreTick().Remove(FirstWindowTick);
    }

    void ShowOnFirstDraw(float)
    {
        if (!IsInGameThread()) return;
        FSlateApplication& Slate = FSlateApplication::Get();
        for (const TSharedRef<SWindow>& Window : Slate.GetTopLevelWindows())
        {
            if (!Window->IsRegularWindow() || Window->GetContent() != SNullWidget::NullWidget) continue;
            Window->SetContent(Sailing::MakeLoadingScreen());
            Slate.OnPreTick().Remove(FirstWindowTick);
            FirstWindowTick.Reset();
            break;
        }
    }

    FDelegateHandle FirstWindowTick;
};
}

bool Sailing::CanShowLoadingScreen()
{
    return FApp::CanEverRender() && FSlateApplication::IsInitialized() && IsMoviePlayerEnabled();
}

TSharedRef<SWidget> Sailing::MakeLoadingScreen()
{
    // MoviePlayer can inherit a different Retina scale from the first window and viewport.
    // Normalize before the inner ScaleToFit pass, including its first frame.
    return SNew(SScaleBox)
        .Visibility(EVisibility::HitTestInvisible)
        .Stretch(EStretch::UserSpecified)
        .UserSpecifiedScale(1.f)
        .IgnoreInheritedScale(true)
        .HAlign(HAlign_Fill)
        .VAlign(VAlign_Fill)
        [
            SNew(SSailingLoadingScreen).Visibility(EVisibility::HitTestInvisible)
        ];
}

IMPLEMENT_MODULE(FSailingLoadingScreenModule, SailingLoadingScreen)
