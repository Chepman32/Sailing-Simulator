#include "SailingLoadingScreen.h"
#include "SailingLocalization.h"

#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateDynamicImageBrush.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Fonts/FontCache.h"
#include "Framework/Application/SlateApplication.h"
#include "Internationalization/BreakIterator.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "MoviePlayer.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "GenericPlatform/GenericWindow.h"
#include "Misc/FileHelper.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/SWindow.h"
#include "Widgets/SLeafWidget.h"

#if PLATFORM_MAC
namespace Sailing
{
    bool PrefersReducedLoadingMotion();
    void ShowLoadingMark(void* Handle, FVector2D Centre, FVector2D Size, const TArray<uint8>& Png, double Period);
}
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

class SSailingLoadingMark : public SLeafWidget
{
public:
    SLATE_BEGIN_ARGS(SSailingLoadingMark) {}
    SLATE_END_ARGS()

    void Construct(const FArguments&, const FSlateBrush* Image, const FString& Path)
    {
        Brush = Image;
#if PLATFORM_MAC
        bAnimate = !Sailing::PrefersReducedLoadingMotion();
        if (bAnimate && !FSlateApplication::Get().IsRenderingOffScreen())
            FFileHelper::LoadFileToArray(Png, *Path);
#endif
        ForceVolatile(bAnimate);
    }

private:
    FVector2D ComputeDesiredSize(float) const override { return {128.,128.}; }

    int32 OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&, FSlateWindowElementList& Elements,
        int32 Layer, const FWidgetStyle&, bool) const override
    {
        constexpr double Period = 1.08;
#if PLATFORM_MAC
        // MoviePlayer paints a virtual window into the real game window. Use the
        // latter for all three loading stages and let Core Animation keep time.
        SWindow* Window = Elements.GetRenderWindow();
        if (Window && !Png.IsEmpty())
        {
            const auto Native = Window->GetNativeWindow();
            void* Handle = Native ? Native->GetOSWindowHandle() : nullptr;
            const FVector2D View = Window->GetClientSizeInScreen();
            if (Handle && View.X > 0 && View.Y > 0)
            {
                const FVector2D Centre = FVector2D(Geometry.GetAbsolutePositionAtCoordinates(FVector2f(.5f,.5f))) / View;
                const FVector2D Size = FVector2D(Geometry.GetAbsoluteSize()) / View;
                if (Handle != LastHandle || Centre != LastCentre || Size != LastSize)
                {
                    Sailing::ShowLoadingMark(Handle, Centre, Size, Png, Period);
                    LastHandle = Handle;
                    LastCentre = Centre;
                    LastSize = Size;
                }
                return Layer;
            }
        }
#endif
        const double Angle = bAnimate ? UE_DOUBLE_TWO_PI * FMath::Fmod(FPlatformTime::Seconds(), Period) / Period : 0.;
        FSlateDrawElement::MakeRotatedBox(Elements, Layer, Geometry.ToPaintGeometry(), Brush, ESlateDrawEffect::None, float(Angle));
        return Layer;
    }

    const FSlateBrush* Brush = nullptr;
    bool bAnimate = true;
#if PLATFORM_MAC
    TArray<uint8> Png;
    mutable void* LastHandle = nullptr;
    mutable FVector2D LastCentre = FVector2D::ZeroVector, LastSize = FVector2D::ZeroVector;
#endif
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
        const FString Path = FPaths::ProjectContentDir() / TEXT("Slate/Startup/LoadingMark.png");
        Mark = SharedMark.Pin();
        if (!Mark)
        {
            Mark = MakeShared<FSlateDynamicImageBrush>(FName(*Path), FVector2f(128, 128));
            SharedMark = Mark;
        }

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
                                SNew(SSailingLoadingMark, Mark.Get(), Path)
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
    FSlateColorBrush Background{FLinearColor::FromSRGBColor(FColor(6, 25, 35))};
    FSlateRoundedBoxBrush Card{FLinearColor::FromSRGBColor(FColor(9, 35, 47)), 44.f,
        FLinearColor::FromSRGBColor(FColor(151, 231, 238, 64)), 2.f};
    TSharedPtr<FSlateDynamicImageBrush> Mark;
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
#if PLATFORM_MAC
        Sailing::HideLoadingMark();
#endif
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

bool Sailing::WantsVoyageMenu()
{
    const TCHAR* Args = FCommandLine::Get();
    // Existing capture, benchmark and automation entry points start directly on the water.
    if (FParse::Param(Args, TEXT("SailingMenuTest"))) return true;
    return !FParse::Param(Args, TEXT("SailingMeridianVolatile")) && !FParse::Param(Args, TEXT("SailingHideHUD")) &&
        !FParse::Param(Args, TEXT("NullRHI")) && !FParse::Param(Args, TEXT("SailingSkipMenu")) &&
        !FCString::Strifind(Args, TEXT("Automation RunTests")) &&
        !FCString::Strifind(Args, TEXT("SailingWaterView=")) && !FCString::Strifind(Args, TEXT("SailingWaterFrames=")) && !FCString::Strifind(Args, TEXT("SailingBenchmark=")) &&
        !FCString::Strifind(Args, TEXT("SailingHarbourRoute=")) && !FCString::Strifind(Args, TEXT("SailingCapture="));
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
