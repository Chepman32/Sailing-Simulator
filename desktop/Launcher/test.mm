// Exercise the real Cocoa controls with a temporary profile. --fullscreen
// also presents the actual startup screen briefly on the current display.
#include "SailingTitle.h"
#include <cassert>

static void Key(SSPTitleView* view, unsigned short code)
{
    [view keyDown:[NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint modifierFlags:0
        timestamp:0 windowNumber:0 context:nil characters:@"" charactersIgnoringModifiers:@"" isARepeat:NO keyCode:code]];
}

int main(int argc, const char* argv[])
{
    @autoreleasepool
    {
        CFTimeInterval started = CACurrentMediaTime();
        const bool fullscreen = argc==3 && !strcmp(argv[2],"--fullscreen");
        if (argc != 2 && !fullscreen) return 1;
        [NSApplication sharedApplication];
        if (fullscreen) [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
        [NSApp finishLaunching];
        NSString* folder = [NSTemporaryDirectory() stringByAppendingPathComponent:NSUUID.UUID.UUIDString];
        NSFileManager* fm = NSFileManager.defaultManager;
        NSString* voyages = [folder stringByAppendingPathComponent:@"SaveGames/Voyages"];
        [fm createDirectoryAtPath:voyages withIntermediateDirectories:YES attributes:nil error:nil];
        [@"ru" writeToFile:[folder stringByAppendingPathComponent:@"SailingLanguage.txt"] atomically:YES encoding:NSUTF8StringEncoding error:nil];
        NSString* ini = [folder stringByAppendingPathComponent:@"settings.ini"];
        NSScreen* screen = NSScreen.mainScreen;
        NSString* config = [NSString stringWithFormat:@"[/Script/Engine.GameUserSettings]\nDisplayIndex=999\nDisplayID=%@\n[Sailing.Sound]\nEnabled=False\n",
            screen.deviceDescription[@"NSScreenNumber"]];
        [config writeToFile:ini atomically:YES encoding:NSUTF8StringEncoding error:nil];
        NSMutableDictionary* settings = [NSMutableDictionary dictionary];
        SailingTitle::ReadOptions(settings,ini);
        assert(SailingTitle::GameScreen(settings)==screen);
        assert(SailingTitle::GameScreen(@{@"DisplayID":@(-1),@"DisplayIndex":@0})==NSScreen.screens.firstObject);
        assert(!SailingTitle::HasVoyage(folder));
        [fm createFileAtPath:[voyages stringByAppendingPathComponent:@"Voyage00.sav.bak"] contents:nil attributes:nil];
        assert(SailingTitle::HasVoyage(folder));
        if (fullscreen)
        {
            const auto previous = NSApp.presentationOptions;
            __block bool passed = true;
            auto checkScreen = ^{
                auto* scene = SailingTitle::Scene;
                NSWindow* host = scene.window;
                const bool focused = host.firstResponder==scene.controls && host.acceptsMouseMovedEvents;
                NSNumber* display = host.screen.deviceDescription[@"NSScreenNumber"];
                fprintf(stderr,"Fullscreen %d, visible %d, active %d, key %d, focused %d, options %lu, display %ld, frame %s, screen %s\n",
                    scene.isInFullScreenMode,host.visible,NSApp.active,host.keyWindow,focused,
                    (unsigned long)NSApp.currentSystemPresentationOptions,(long)[display integerValue],
                    NSStringFromRect(host.frame).UTF8String,NSStringFromRect(screen.frame).UTF8String);
                passed &= scene.isInFullScreenMode && host.visible && host.keyWindow && focused;
                passed &= [display isEqual:screen.deviceDescription[@"NSScreenNumber"]];
                passed &= NSEqualRects(host.frame,screen.frame) && NSEqualSizes(scene.frame.size,screen.frame.size);
                passed &= (NSApp.currentSystemPresentationOptions & SailingTitle::Presentation)==SailingTitle::Presentation;
            };
            NSTimer* choose = [NSTimer timerWithTimeInterval:.45 repeats:NO block:^(NSTimer*) {
                checkScreen();
                SSPTitleView* controls = SailingTitle::Scene.controls;
                NSPoint p = [controls convertPoint:NSMakePoint(320,578) toView:nil];
                NSEvent* click = [NSEvent mouseEventWithType:NSEventTypeLeftMouseDown location:p modifierFlags:0
                    timestamp:0 windowNumber:controls.window.windowNumber context:nil eventNumber:1 clickCount:1 pressure:1];
                [controls.window sendEvent:click];
            }];
            NSTimer* timeout = [NSTimer timerWithTimeInterval:3. repeats:NO block:^(NSTimer*) { [NSApp abortModal]; }];
            [NSRunLoop.mainRunLoop addTimer:timeout forMode:NSModalPanelRunLoopMode];
            [NSRunLoop.mainRunLoop addTimer:choose forMode:NSModalPanelRunLoopMode];
            const NSInteger action = SailingTitle::Run(@(argv[1]),folder,ini);
            [timeout invalidate];
            assert(action==SailingTitle::Load);
            [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.15]];
            checkScreen();
            SailingTitle::Dismiss();
            assert(!SailingTitle::Scene && !SailingTitle::Window && NSApp.presentationOptions==previous);
            return passed ? 0 : 1;
        }
        SSPTitleView* view = SailingTitle::Create(NSMakeRect(0,0,1440,900),@(argv[1]),folder,settings);
        NSView* root = SailingTitle::Window.contentView;
        [root layoutSubtreeIfNeeded];
        [root display];
        fprintf(stderr,"Title first draw %.3f s\n",CACurrentMediaTime()-started);
        assert([[view local:@"Continue"] isEqual:@"Продолжить"]);
        auto snapshot = ^(NSString* file) {
            NSBitmapImageRep* rep = [root bitmapImageRepForCachingDisplayInRect:root.bounds];
            [root cacheDisplayInRect:root.bounds toBitmapImageRep:rep];
            [[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:[folder stringByAppendingPathComponent:file] atomically:YES];
        };
        snapshot(@"title.png");
        assert([view hit:NSMakePoint(320,414)]==0);
        assert([view hit:NSMakePoint(320,578)]==2);
        Key(view,125); Key(view,125); Key(view,125); Key(view,36);
        assert([view hit:NSMakePoint(820,243)]==0);
        Key(view,124);
        assert([[view value:0] isEqual:[view local:@"Low"]]);
        snapshot(@"settings.png");
        Key(view,53);
        assert([fm fileExistsAtPath:[folder stringByAppendingPathComponent:@"SailingMenu.ini"]]);
        Key(view,53);
        assert([view hit:NSMakePoint(420,535)]==0);
        Key(view,53);
        assert([view hit:NSMakePoint(320,414)]==0);
        for (int i=0;i<3;++i)
        {
            Key(view,115);
            for (int j=0;j<i;++j) Key(view,125);
            // Keep the modal test off the user's screen.
            [SailingTitle::Window setAlphaValue:0];
            NSTimer* enter = [NSTimer timerWithTimeInterval:.01 repeats:NO block:^(NSTimer*) {
                Key(view,36);
            }];
            [NSRunLoop.mainRunLoop addTimer:enter forMode:NSModalPanelRunLoopMode];
            NSInteger action = [NSApp runModalForWindow:SailingTitle::Window];
            assert(action==SailingTitle::Continue+i);
            [view show:SailingTitle::Title];
        }
        SailingTitle::Dismiss();
        puts(folder.fileSystemRepresentation);
    }
    return 0;
}
