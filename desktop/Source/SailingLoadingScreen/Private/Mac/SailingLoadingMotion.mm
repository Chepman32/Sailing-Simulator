#include "CoreMinimal.h"
#include "SailingLoadingScreen.h"

#include "Mac/MacSystemIncludes.h"
#include "Mac/CocoaThread.h"
#import <QuartzCore/QuartzCore.h>

namespace Sailing
{
// Owned and modified only on the Cocoa thread. The same layer survives
// MoviePlayer handing the window back to the game viewport.
static CALayer* LoadingMark = nil;

void ShowLoadingMark(void* Handle, FVector2D Centre, FVector2D Size, const TArray<uint8>& Png, double Period)
{
    NSWindow* Window = (NSWindow*)Handle;
    NSData* Data = [NSData dataWithBytes:Png.GetData() length:Png.Num()];
    MainThreadCall(^{
        CALayer* Parent = Window.contentView.layer;
        if (!Parent) return;
        [CATransaction begin];
        [CATransaction setDisableActions:YES];
        if (!LoadingMark)
        {
            NSImage* Image = [[NSImage alloc] initWithData:Data];
            LoadingMark = [[CALayer alloc] init];
            LoadingMark.contents = (id)[Image CGImageForProposedRect:nullptr context:nil hints:nil];
            [Image release];
            CABasicAnimation* Spin = [CABasicAnimation animationWithKeyPath:@"transform.rotation.z"];
            Spin.fromValue = @0.;
            Spin.toValue = @(-UE_DOUBLE_TWO_PI);
            Spin.duration = Period;
            Spin.repeatCount = HUGE_VALF;
            Spin.timingFunction = [CAMediaTimingFunction functionWithName:kCAMediaTimingFunctionLinear];
            [LoadingMark addAnimation:Spin forKey:@"spin"];
        }
        const CGSize View = Parent.bounds.size;
        LoadingMark.bounds = CGRectMake(0, 0, Size.X * View.width, Size.Y * View.height);
        LoadingMark.position = CGPointMake(Centre.X * View.width,
            (Parent.geometryFlipped ? Centre.Y : 1. - Centre.Y) * View.height);
        if (LoadingMark.superlayer != Parent) [Parent addSublayer:LoadingMark];
        [CATransaction commit];
    }, false);
}

void HideLoadingMark()
{
    MainThreadCall(^{
        [LoadingMark removeFromSuperlayer];
        [LoadingMark release];
        LoadingMark = nil;
    }, false);
}

bool PrefersReducedLoadingMotion()
{
    return [[NSWorkspace sharedWorkspace] accessibilityDisplayShouldReduceMotion];
}
}

namespace Sailing::Localization
{
TArray<FString> MacPreferredLanguages()
{
    TArray<FString> Languages;
    for (NSString* Language in [NSLocale preferredLanguages])
        Languages.Emplace(Language);
    return Languages;
}
}
