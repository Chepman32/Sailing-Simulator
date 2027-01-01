#include "SailingDisplay.h"

#include "Framework/Application/SlateApplication.h"
#include "GenericPlatform/GenericApplication.h"
#include "Kismet/KismetSystemLibrary.h"
#include "UnrealClient.h"
#include "Widgets/SWindow.h"
#if PLATFORM_MAC
#include "Mac/MacSystemIncludes.h"
#include <IOKit/graphics/IOGraphicsTypes.h>
#elif PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif

namespace Sailing
{
TArray<FIntPoint> SelectableResolutions(TConstArrayView<FIntPoint> Reported, FIntPoint Native)
{
    constexpr int32 Heights[] = {720, 1080, 1440, 2160};
    FIntPoint Tiers[] = {{0,0}, {0,0}, {0,0}, {0,0}};
    for (const FIntPoint Size : Reported)
    {
        const int32 Long = Size.GetMax(), Short = Size.GetMin();
        if (Long >= 1280 && Short >= 720 && Long <= 3840 && Short <= 2160 &&
            Size.X <= Native.X && Size.Y <= Native.Y)
        {
            const int32 Tier = Short < 900 ? 0 : Short < 1260 ? 1 : Short < 1800 ? 2 : 3;
            FIntPoint& Pick = Tiers[Tier];
            // Pick one mode near each standard height, keeping the wider mode on a tie.
            const int32 Target = Heights[Tier];
            const int32 Error = FMath::Abs(Short - Target);
            const int32 OldError = FMath::Abs(Pick.GetMin() - Target);
            if (Error < OldError || (Error == OldError && Size.GetMax() > Pick.GetMax())) Pick = Size;
        }
    }
    TArray<FIntPoint> Sizes;
    for (FIntPoint Size : Tiers)
        if (Size.GetMin() > 0) Sizes.Add(Size);
    return Sizes;
}

float RenderResolutionFraction(FIntPoint Target, FIntPoint Output)
{
    if (Target.GetMin() <= 0 || Output.GetMin() <= 0) return 1.f;
    // Keep the fullscreen projection and constrain both render dimensions on a differently shaped display.
    return FMath::Min3(1.f, float(Target.X) / Output.X, float(Target.Y) / Output.Y);
}

bool FShadingBudget::AppliesTo(FIntPoint Output)
{
    return Output.GetMin() > 0 && int64(Output.X) * Output.Y >= 2560 * 1440;
}

void FShadingBudget::Reset(FIntPoint Output, EShadingMode Mode)
{
    bTarget60 = Mode == EShadingMode::Target60;
    TargetMs = bTarget60 ? 13.2f : 22.f;
    const double Pixels = FMath::Max(1., double(Output.X) * Output.Y);
    const auto FractionFor=[Pixels](double Minimum, double ReferencePixels) {
        return float(FMath::Clamp(FMath::Sqrt(ReferencePixels/Pixels),Minimum,1.));
    };
    // Cap the spatial enlargement after temporal AA. A full 4K TSR pass
    // alone can exhaust the frame budget on an integrated GPU.
    ResolveLevels[1]=bTarget60 ? FractionFor(0.,2560.*1440.) : FractionFor(5./6.,3200.*1800.);
    ResolveLevels[2]=bTarget60 ? FractionFor(0.,1920.*1080.) : FractionFor(2./3.,2560.*1440.);
    ResolveLevel=ResolvePressure=ResolveHeadroom=0;
    // Target 30 keeps at least one shading sample per 2x2 TSR pixels.
    NormalFloor = bTarget60 ? FractionFor(.375,960.*540.) : FractionFor(.5625,1440.*810.);
    EmergencyFloor = bTarget60 ? FractionFor(1./3.,832.*468.) : FractionFor(.5,1280.*720.);
    Fraction = bTarget60 ? FractionFor(.4375,1280.*720.) : FractionFor(2./3.,1920.*1080.);
    ReservedFraction = Fraction;
    Samples = FastWindows = SlowWindows = 0;
    PeakMs = 0.f;
}

float FShadingBudget::Update(float GpuMs)
{
    if (!FMath::IsFinite(GpuMs) || GpuMs <= 0.f) return Fraction;
    PeakMs = FMath::Max(PeakMs, GpuMs);
    // Leave room for presentation, new visible surfaces and GPU timing latency.
    // Six frames also allow in-flight work at the old size to drain.
    if (++Samples < 6) return Fraction;
    // Only reduce the post-processing grid when primary shading has already
    // bottomed out. The display pass and Slate keep the chosen output size.
    if (ResolveLevels[2]<1.f)
    {
        const float OverloadMs=bTarget60 ? 15.5f : 36.f;
        const float Floor=NormalFloor*(bTarget60 ? 1.f : TemporalFraction());
        ResolvePressure = Fraction<=Floor+.001f && PeakMs>OverloadMs ? ResolvePressure+1 : 0;
        ResolveHeadroom = PeakMs<TargetMs*.84f && Fraction>.72f*TemporalFraction() ? ResolveHeadroom+1 : 0;
        if (ResolvePressure>=5 && ResolveLevel<2)
        {
            ++ResolveLevel;
            ResolvePressure=0;
            // Scene textures and Lumen scratch buffers use the upper bound. Reclaim
            // unused space when the reconstruction grid is resizing anyway.
            ReservedFraction = NormalFloor * (bTarget60 ? 1.f : TemporalFraction());
        }
        if (ResolveHeadroom>=24 && ResolveLevel>0) { --ResolveLevel; ResolveHeadroom=0; }
    }
    // Stay above the normal floor for isolated stalls. A sustained costly view
    // can use the emergency range before its frames start missing 30 Hz.
    SlowWindows = PeakMs > TargetMs * 1.18f ? FMath::Min(SlowWindows + 1, 2) : 0;
    if (PeakMs > TargetMs * 1.12f)
    {
        const float Scale=bTarget60 ? 1.f : TemporalFraction();
        const float Floor = SlowWindows == 2 ? EmergencyFloor*Scale : FMath::Min(Fraction,NormalFloor*Scale);
        Fraction = FMath::Max(Floor, FMath::FloorToFloat(64.f * Fraction *
            FMath::Clamp(FMath::Sqrt(TargetMs / PeakMs), .72f, .98f)) / 64.f);
        FastWindows = 0;
    }
    else if (PeakMs < TargetMs * .86f)
    {
        if (++FastWindows >= 5)
        {
            Fraction = FMath::Min(TemporalFraction(), Fraction + 1.f / 64.f);
            FastWindows = 0;
        }
    }
    else FastWindows = 0;
    // Let recovery grow the pool. Brief changes of shading scale reuse it.
    ReservedFraction = FMath::Max(ReservedFraction, Fraction);
    Samples = 0;
    PeakMs = 0.f;
    return Fraction;
}

float FShadingBudget::AllocationFraction() const
{
    return FMath::CeilToFloat(8.f * ReservedFraction) / 8.f;
}

FDisplayModes ReadDisplayModes(const FViewport& Viewport, const SWindow& Window)
{
    FDisplayModes Display;
    const auto& Monitors = FSlateApplication::Get().GetCachedDisplayMetricsByRef().MonitorInfo;
    FSlateRect ScreenRect = Window.GetFullScreenInfo();
    const bool HasScreenRect = ScreenRect.Right > ScreenRect.Left && ScreenRect.Bottom > ScreenRect.Top;
    Display.MonitorIndex = Viewport.GetCurrentMonitorIndex();
    if (!HasScreenRect && !Monitors.IsValidIndex(Display.MonitorIndex))
        Display.MonitorIndex = Monitors.IndexOfByPredicate([](const FMonitorInfo& Monitor) { return Monitor.bIsPrimary; });
    if (!Monitors.IsValidIndex(Display.MonitorIndex))
    {
        // The OS has already chosen the screen for a straddling window. A notch
        // can offset the cached monitor origin from that screen's actual origin.
        double BestDistance = TNumericLimits<double>::Max();
        for (int32 Index=0; Index<Monitors.Num(); ++Index)
        {
            const auto& R = Monitors[Index].DisplayRect;
            const double Distance = FMath::Square(ScreenRect.Left-R.Left) + FMath::Square(ScreenRect.Top-R.Top);
            if (Distance < BestDistance)
            {
                BestDistance = Distance;
                Display.MonitorIndex = Index;
            }
        }
    }
    if (!Monitors.IsValidIndex(Display.MonitorIndex)) return Display;
    const auto& Monitor = Monitors[Display.MonitorIndex];
    Display.MonitorID = Monitor.ID;
    if (!HasScreenRect)
    {
        // Offscreen or transitioning windows can have no backing screen for a frame.
        const auto& R = Monitor.DisplayRect;
#if PLATFORM_MAC
        // In UE's macOS monitor cache the last two fields hold extents.
        ScreenRect = FSlateRect(R.Left,R.Top,R.Left+R.Right,R.Top+R.Bottom);
#else
        ScreenRect = FSlateRect(R.Left,R.Top,R.Right,R.Bottom);
#endif
    }
    Display.Desktop = {FMath::RoundToInt(ScreenRect.Right-ScreenRect.Left),FMath::RoundToInt(ScreenRect.Bottom-ScreenRect.Top)};
    FIntPoint Native(Monitor.NativeWidth,Monitor.NativeHeight);
    TArray<FIntPoint> Modes;
#if PLATFORM_MAC
    // Metal's general enumeration always queries the primary screen and returns scaled points.
    // Quartz takes the ID of this particular display and exposes the framebuffer pixels of HiDPI modes.
    const CGDirectDisplayID Screen = FCString::Strtoui64(*Monitor.ID,nullptr,10);
    const void* Keys[] = {kCGDisplayShowDuplicateLowResolutionModes};
    const void* Values[] = {kCFBooleanTrue};
    CFDictionaryRef Options = CFDictionaryCreate(nullptr,Keys,Values,1,&kCFTypeDictionaryKeyCallBacks,&kCFTypeDictionaryValueCallBacks);
    CFArrayRef All = CGDisplayCopyAllDisplayModes(Screen,Options);
    CFRelease(Options);
    if (All)
    {
        for (CFIndex Index=0; Index<CFArrayGetCount(All); ++Index)
        {
            const auto Mode = (CGDisplayModeRef)CFArrayGetValueAtIndex(All,Index);
            if (!CGDisplayModeIsUsableForDesktopGUI(Mode)) continue;
            FIntPoint Pixels(CGDisplayModeGetPixelWidth(Mode),CGDisplayModeGetPixelHeight(Mode));
            if ((Display.Desktop.X < Display.Desktop.Y) != (Pixels.X < Pixels.Y)) Swap(Pixels.X,Pixels.Y);
            Modes.Add(Pixels);
            if (CGDisplayModeGetIOFlags(Mode) & kDisplayModeNativeFlag) Native = Pixels;
        }
        CFRelease(All);
    }
#elif PLATFORM_WINDOWS
    // EDID gives the panel's native orientation even when Windows rotates the desktop.
    if ((Native.X < Native.Y) != (Display.Desktop.X < Display.Desktop.Y)) Swap(Native.X,Native.Y);
    MONITORINFOEXW Info{};
    Info.cbSize = sizeof(Info);
    if (GetMonitorInfoW(static_cast<HMONITOR>(Monitor.NativeHandle),&Info))
    {
        DEVMODEW Mode{};
        Mode.dmSize = sizeof(Mode);
        for (DWORD Index=0; EnumDisplaySettingsW(Info.szDevice,Index,&Mode); ++Index)
            Modes.Emplace(Mode.dmPelsWidth,Mode.dmPelsHeight);
    }
#else
    UKismetSystemLibrary::GetSupportedFullscreenResolutions(Modes);
#endif
    if (Native.GetMin() <= 0) Native = Display.Desktop;
    Display.Sizes = SelectableResolutions(Modes, {FMath::Min(Native.X, Display.Desktop.X), FMath::Min(Native.Y, Display.Desktop.Y)});
    if (Display.Desktop.GetMin() > 0)
    {
        Display.Sizes.Remove(Display.Desktop);
        if (Display.Sizes.Num() > 3) Display.Sizes.RemoveAt(0);
        Display.Sizes.Add(Display.Desktop);
    }
    return Display;
}
}
