// Shared by the macOS player before Unreal starts and the npm preview before
// compilation. The save browser and all save validation stay in the game.
#pragma once
#import <AppKit/AppKit.h>
#import <AVFoundation/AVFoundation.h>
#import <GameController/GameController.h>
#import <QuartzCore/QuartzCore.h>

namespace SailingTitle
{
struct FLanguage { const char* Code; const char* Name; bool RTL; };
struct FAlias { const char* From; const char* To; };
struct FTranslation { int Language; const char* Key; const char* Value; };
#pragma push_macro("TEXT")
#undef TEXT
#define TEXT(x) x
#include "../Source/SailingLoadingScreen/Private/SailingLocalizationData.inl"
#pragma pop_macro("TEXT")

static NSDictionary* Catalog(NSString* saved)
{
    NSString* choice = [NSString stringWithContentsOfFile:[saved stringByAppendingPathComponent:@"SailingLanguage.txt"]
                                                encoding:NSUTF8StringEncoding error:nil];
    NSArray* candidates = (choice.length && ![choice isEqual:@"auto"]) ? @[choice] : NSLocale.preferredLanguages;
    for (NSString* language in candidates)
    {
        NSString* code = [NSLocale componentsFromLocaleIdentifier:language][NSLocaleLanguageCode];
        for (const auto& alias : Aliases) if ([code isEqual:@(alias.From)]) code = @(alias.To);
        for (int i=0; i<int(sizeof(Languages)/sizeof(FLanguage)); ++i)
        {
            if (![code isEqual:@(Languages[i].Code)]) continue;
            NSMutableDictionary* entries = [NSMutableDictionary dictionary];
            for (const auto& row : Translations) if (row.Language == i) entries[@(row.Key)] = @(row.Value);
            return entries;
        }
    }
    return @{};
}

static bool HasVoyage(NSString* saved)
{
    NSString* root = [saved stringByAppendingPathComponent:@"SaveGames"];
    NSFileManager* files = NSFileManager.defaultManager;
    for (NSString* file in [files contentsOfDirectoryAtPath:[root stringByAppendingPathComponent:@"Voyages"] error:nil])
        if ([file hasPrefix:@"Voyage"] && ([file hasSuffix:@".sav"] || [file hasSuffix:@".sav.bak"])) return true;
    return [files fileExistsAtPath:[root stringByAppendingPathComponent:@"Meridian-0.sav"]] ||
           [files fileExistsAtPath:[root stringByAppendingPathComponent:@"Meridian-1.sav"]];
}

static NSArray* Keys()
{
    return @[@"Graphics",@"FrameLimit",@"Enabled",@"Master",@"Music",@"World",@"Engine",@"MouseSensitivity"];
}

static NSString* Section(NSString* key)
{
    if ([key isEqual:@"Graphics"] || [key isEqual:@"FrameLimit"]) return @"Sailing.World";
    return [key isEqual:@"MouseSensitivity"] ? @"Sailing.Controls" : @"Sailing.Sound";
}

static void ReadOptions(NSMutableDictionary* values, NSString* path)
{
    NSString* ini = [NSString stringWithContentsOfFile:path encoding:NSUTF8StringEncoding error:nil];
    __block NSString* section = nil;
    [ini enumerateLinesUsingBlock:^(NSString* line, BOOL*) {
        if ([line hasPrefix:@"["] && [line hasSuffix:@"]"])
            section = [line substringWithRange:NSMakeRange(1,line.length-2)];
        else
        {
            NSRange eq = [line rangeOfString:@"="];
            if (eq.location == NSNotFound) return;
            NSString* key = [line substringToIndex:eq.location];
            NSString* value = [line substringFromIndex:eq.location+1];
            if ([section isEqual:@"/Script/Engine.GameUserSettings"] &&
                ([key isEqual:@"DisplayID"] || [key isEqual:@"DisplayIndex"]))
            {
                values[key] = @(value.integerValue);
                return;
            }
            if (![section isEqual:Section(key)] || (![Keys() containsObject:key] && ![key isEqual:@"Interface"])) return;
            values[key] = [key isEqual:@"Enabled"] ? @(value.boolValue) : @(value.doubleValue);
        }
    }];
}

static NSScreen* GameScreen(NSDictionary* values)
{
    // Unreal stores the Core Graphics display ID. Indices can change on reconnect.
    NSArray<NSScreen*>* screens = NSScreen.screens;
    for (NSScreen* screen in screens)
        if ([screen.deviceDescription[@"NSScreenNumber"] isEqual:values[@"DisplayID"]]) return screen;
    NSNumber* index = values[@"DisplayIndex"];
    if (index && index.unsignedIntegerValue < screens.count) return screens[index.unsignedIntegerValue];
    return NSScreen.mainScreen;
}

static NSColor* Color(unsigned rgb, CGFloat alpha=1)
{
    return [NSColor colorWithSRGBRed:((rgb>>16)&255)/255. green:((rgb>>8)&255)/255.
                               blue:(rgb&255)/255. alpha:alpha];
}
enum Page { Title, Options, Quit, Loading };
enum Action { None, Continue, New, Load, Settings, Exit };
}

@interface SSPTitleWindow : NSWindow
@end
@implementation SSPTitleWindow
- (BOOL)canBecomeKeyWindow { return YES; }
- (BOOL)canBecomeMainWindow { return YES; }
@end

@interface SSPTitleView : NSView
{
    NSDictionary* strings;
    NSMutableDictionary* options;
    NSString* pendingPath;
    NSArray* sounds;
    NSArray* rows;
    NSInteger focus;
    NSInteger titleFocus;
    NSInteger first;
    SailingTitle::Page page;
    NSTimeInterval nextHover;
    NSTimeInterval nextStick;
    unsigned previousButtons;
    BOOL changed;
}
- (id)initWithFrame:(NSRect)frame menu:(NSString*)menu saved:(NSString*)saved settings:(NSDictionary*)settings;
- (void)pollPad:(NSTimer*)timer;
@end

@implementation SSPTitleView
using namespace SailingTitle;
- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstResponder { return YES; }
- (NSString*)local:(NSString*)key { return strings[key] ?: key; }

- (void)show:(Page)next
{
    [rows release];
    page = next;
    focus = 0;
    switch (page)
    {
        case Title:
            rows = @[@"Continue",@"New game",@"Load game",@"Settings",@"Quit game"];
            if (first) rows = [rows subarrayWithRange:NSMakeRange(1,4)];
            focus = titleFocus;
            break;
        case Options:
            rows = @[@"Quality preset",@"Frame rate limit",@"Sound",@"Master volume",@"Music",@"Environment",@"Engine",@"Mouse sensitivity"];
            break;
        case Quit: rows = @[@"Cancel",@"Quit game"]; break;
        case Loading: rows = @[]; break;
    }
    [rows retain];
    [self setNeedsDisplay:YES];
}

- (id)initWithFrame:(NSRect)frame menu:(NSString*)menu saved:(NSString*)saved settings:(NSDictionary*)settings
{
    if (!(self = [super initWithFrame:frame])) return nil;
    strings = [Catalog(saved) retain];
    options = [@{@"Graphics":@0,@"FrameLimit":@60,@"Enabled":@YES,@"Master":@1,@"Music":@1,@"World":@1,
                 @"Engine":@1,@"MouseSensitivity":@1,@"Interface":@1} mutableCopy];
    pendingPath = [[saved stringByAppendingPathComponent:@"SailingMenu.ini"] copy];
    [options addEntriesFromDictionary:settings];
    ReadOptions(options,pendingPath);
    first = HasVoyage(saved) ? 0 : 1;
    [self setWantsLayer:YES];
    [self addTrackingArea:[[[NSTrackingArea alloc] initWithRect:NSZeroRect
        options:NSTrackingActiveInKeyWindow | NSTrackingMouseMoved | NSTrackingInVisibleRect owner:self userInfo:nil] autorelease]];
    NSMutableArray* clips = [NSMutableArray array];
    for (NSString* file in @[@"Hover.wav",@"Select.wav",@"Back.wav"])
    {
        NSURL* url = [NSURL fileURLWithPath:[menu stringByAppendingPathComponent:file]];
        AVAudioPlayer* clip = [[[AVAudioPlayer alloc] initWithContentsOfURL:url error:nil] autorelease];
        [clips addObject:clip ?: (id)NSNull.null];
    }
    sounds = [clips copy];
    [self show:Title];
    return self;
}

- (void)dealloc
{
    [strings release];
    [options release];
    [pendingPath release];
    [sounds release];
    [rows release];
    [super dealloc];
}

- (void)sound:(int)index
{
    if (![options[@"Enabled"] boolValue] || sounds[index] == NSNull.null) return;
    CFTimeInterval now = CACurrentMediaTime();
    if (!index && now < nextHover) return;
    nextHover = now + (index ? .11 : .07);
    AVAudioPlayer* player = sounds[index];
    player.volume = [options[@"Master"] floatValue] * [options[@"Interface"] floatValue];
    player.currentTime = 0;
    [player play];
}

- (void)saveOptions
{
    if (!changed) return;
    // The game imports only these keys into its own settings after startup.
    NSMutableString* ini = [NSMutableString string];
    NSString* previous = nil;
    for (NSString* key in Keys())
    {
        NSString* section = Section(key);
        if (![section isEqual:previous]) [ini appendFormat:@"[%@]\n",section];
        previous = section;
        [ini appendFormat:@"%@=%@\n",key,options[key]];
    }
    [NSFileManager.defaultManager createDirectoryAtPath:pendingPath.stringByDeletingLastPathComponent
                          withIntermediateDirectories:YES attributes:nil error:nil];
    if ([ini writeToFile:pendingPath atomically:YES encoding:NSUTF8StringEncoding error:nil]) changed = NO;
}

- (void)change:(int)direction
{
    NSString* key = Keys()[focus];
    double v = [options[key] doubleValue];
    if (focus == 0) v = (int(v)+5+direction)%5;
    else if (focus == 1)
    {
        int index = v == 30 ? 0 : v == 60 ? 1 : 2;
        v = [(@[@30,@60,@0])[(index+3+direction)%3] intValue];
    }
    else if (focus == 2) v = !v;
    else v = MAX(focus == 7 ? .25 : 0., MIN(focus == 7 ? 2.5 : 1., v + .05*direction));
    options[key] = @(v);
    changed = YES;
    [self setNeedsDisplay:YES];
}

- (NSString*)value:(NSInteger)i
{
    NSNumber* v = options[Keys()[i]];
    if (i == 0) return [self local:(@[@"Auto",@"Low",@"Medium",@"High",@"Ultra"])[MIN(4,MAX(0,v.intValue))]];
    if (i == 1) return v.intValue == 0 ? [self local:@"Unlimited"] : v.stringValue;
    if (i == 2) return [self local:v.boolValue ? @"On" : @"Off"];
    return [NSString stringWithFormat:@"%.0f%%",v.doubleValue*100];
}

- (void)back
{
    if (page == Loading) return;
    [self sound:2];
    [self saveOptions];
    [self show:page == Title ? Quit : Title];
}

- (void)select:(NSInteger)i
{
    if (i == focus || !rows.count) return;
    [self setNeedsDisplayInRect:NSInsetRect([self rect:focus],-52,-2)];
    focus = (i + NSInteger(rows.count)) % NSInteger(rows.count);
    if (page == Title) titleFocus = focus;
    [self sound:0];
    [self setNeedsDisplayInRect:NSInsetRect([self rect:focus],-52,-2)];
}

- (void)activate:(int)direction
{
    if (page == Loading) return;
    if (page == Quit && !focus) { [self back]; return; }
    if (page == Options) { [self change:direction]; [self sound:1]; return; }
    [self sound:1];
    NSInteger action = page == Quit ? None : Continue+first+focus;
    if (action == Settings) { [self show:Options]; return; }
    if (action == Exit) { [self show:Quit]; return; }
    [self saveOptions];
    if (action) [self show:Loading];
    [NSApp stopModalWithCode:action];
}

- (NSRect)rect:(NSInteger)i
{
    if (page == Options) return NSMakeRect(136,208+i*76+(i>=2?31:0)+(i>=7?31:0),852,70);
    if (page == Quit) return NSMakeRect(121,493+i*88,852,84);
    return NSMakeRect(102,376+i*82+(i+1==NSInteger(rows.count)?50:0),560,76);
}
- (NSInteger)hit:(NSPoint)p
{
    for (NSInteger i=0; i<NSInteger(rows.count); ++i) if (NSPointInRect(p,[self rect:i])) return i;
    return -1;
}
- (void)mouseMoved:(NSEvent*)e
{
    NSInteger i = [self hit:[self convertPoint:e.locationInWindow fromView:nil]];
    if (i >= 0) [self select:i];
}
- (void)mouseDown:(NSEvent*)e
{
    NSPoint p = [self convertPoint:e.locationInWindow fromView:nil];
    if (NSPointInRect(p,NSMakeRect(130,965,200,70))) { [self activate:1]; return; }
    if (NSPointInRect(p,NSMakeRect(340,965,300,70))) { [self back]; return; }
    NSInteger i = [self hit:p];
    if (i < 0) return;
    focus = i;
    if (page == Title) titleFocus = focus;
    [self activate:page==Options && p.x<682 ? -1 : 1];
}
- (void)rightMouseDown:(NSEvent*)e { [self back]; }
- (void)keyDown:(NSEvent*)e
{
    if (page == Loading) return;
    switch (e.keyCode)
    {
        case 126: case 13: [self select:focus-1]; break;
        case 125: case 1: [self select:focus+1]; break;
        case 115: [self select:0]; break;
        case 119: [self select:rows.count-1]; break;
        case 123: case 124: if (page == Options) [self activate:e.keyCode==123 ? -1 : 1]; break;
        case 53: if (!e.isARepeat) [self back]; break;
        case 36: case 76: case 49: if (!e.isARepeat) [self activate:1]; break;
    }
}
- (BOOL)performKeyEquivalent:(NSEvent*)e
{
    if (e.keyCode==12 && (e.modifierFlags & NSEventModifierFlagCommand))
    {
        if (page != Loading) [self show:Quit];
        return YES;
    }
    return [super performKeyEquivalent:e];
}
- (void)pollPad:(NSTimer*)timer
{
    GCExtendedGamepad* pad = GCController.controllers.firstObject.extendedGamepad;
    if (!pad || page == Loading) return;
    unsigned buttons = pad.buttonA.pressed | (pad.buttonB.pressed<<1);
    unsigned pressed = buttons & ~previousButtons;
    previousButtons = buttons;
    if (pressed & 2) { [self back]; return; }
    if (pressed & 1) { [self activate:1]; return; }
    float y = pad.dpad.yAxis.value ?: pad.leftThumbstick.yAxis.value;
    float x = pad.dpad.xAxis.value ?: pad.leftThumbstick.xAxis.value;
    CFTimeInterval now = CACurrentMediaTime();
    if (fabs(y)<.55 && fabs(x)<.55) { nextStick=0; return; }
    if (now < nextStick) return;
    nextStick=now+.18;
    if (fabs(y)>=.55) [self select:focus+(y>0 ? -1 : 1)];
    else if (page==Options) [self activate:x>0 ? 1 : -1];
}


- (void)label:(NSString*)key x:(CGFloat)x y:(CGFloat)y size:(CGFloat)size color:(NSColor*)color width:(CGFloat)width
{
    NSString* text = [self local:key];
    NSDictionary* attrs = @{NSFontAttributeName:[NSFont systemFontOfSize:size weight:NSFontWeightRegular],
                            NSForegroundColorAttributeName:color};
    NSSize extent = [text sizeWithAttributes:attrs];
    if (extent.width>width)
    {
        attrs = @{NSFontAttributeName:[NSFont systemFontOfSize:MAX(18,size*width/extent.width)],
                  NSForegroundColorAttributeName:color};
        extent = [text sizeWithAttributes:attrs];
    }
    [text drawWithRect:NSMakeRect(x,y-extent.height/2,width,extent.height+1)
               options:NSStringDrawingTruncatesLastVisibleLine | NSStringDrawingUsesLineFragmentOrigin attributes:attrs];
}

- (void)drawRect:(NSRect)dirty
{
    NSColor* white = Color(0xf6fdfc);
    NSColor* mint = Color(0xa6fbe3);
    NSColor* pale = Color(0xd5e9ed);
    CGFloat edge = page == Title ? 620 : 1020;
    NSColor* dark = Color(0x051924,.91);
    NSGradient* fade = [[[NSGradient alloc] initWithColorsAndLocations:dark,0.,dark,edge/(edge+630.),
        Color(0x051924,0),1.,nil] autorelease];
    [fade drawInRect:NSMakeRect(0,self.bounds.origin.y,edge+630,self.bounds.size.height) angle:0];
    if (page == Loading)
    {
        [self label:@"Loading" x:136 y:530 size:50 color:white width:845];
        return;
    }
    if (page == Title)
    {
        const NSPoint logo[] = {{136,209},{182,134},{182,207},{136,209},
                                {194,151},{225,206},{194,206},{194,151},
                                {135,222},{163,227},{197,218},{227,222}};
        for (int j=0; j<12; j+=4)
        {
            NSBezierPath* p = NSBezierPath.bezierPath;
            p.lineWidth=3.2;
            [(j==4 ? white : mint) setStroke];
            [p moveToPoint:logo[j]];
            for (int k=1; k<4; ++k) [p lineToPoint:logo[j+k]];
            [p stroke];
        }
        [self label:@"SAILING" x:258 y:160 size:63 color:white width:485];
        [self label:@"S I M U L A T O R  P R O" x:262 y:216 size:21 color:mint width:480];
    }
    else if (page == Quit)
        [self label:@"Quit the game?" x:136 y:329 size:46 color:white width:900];
    else
        [self label:@"Settings" x:136 y:114 size:49 color:white width:840];
    for (NSInteger i=0; i<NSInteger(rows.count); ++i)
    {
        NSRect rect = [self rect:i];
        CGFloat y = NSMidY(rect);
        BOOL active = i==focus;
        if (page==Title && i+1==NSInteger(rows.count))
        {
            [Color(0x97cece,.55) setFill];
            NSRectFill(NSMakeRect(182,y-71,122,1.5));
        }
        if (active)
        {
            NSGradient* highlight = [[[NSGradient alloc] initWithStartingColor:Color(0x55c6ac,.27)
                endingColor:Color(0x55c6ac,0)] autorelease];
            [highlight drawInRect:rect angle:0];
            CGFloat x = page==Options ? 120 : 150;
            NSBezierPath* marker = NSBezierPath.bezierPath;
            marker.lineWidth=2.7;
            [marker moveToPoint:NSMakePoint(x-31,y)];
            [marker lineToPoint:NSMakePoint(x-7,y)];
            [marker lineToPoint:NSMakePoint(x,y-7)];
            [marker lineToPoint:NSMakePoint(x+7,y)];
            [marker lineToPoint:NSMakePoint(x,y+7)];
            [marker lineToPoint:NSMakePoint(x-7,y)];
            [mint setStroke]; [marker stroke];
        }
        if (page == Options)
        {
            [self label:rows[i] x:156 y:y size:31 color:active?white:pale width:454];
            [self label:@"‹" x:632 y:y size:40 color:mint width:44];
            [self label:[self value:i] x:712 y:y size:30 color:white width:208];
            [self label:@"›" x:939 y:y size:40 color:mint width:44];
        }
        else [self label:rows[i] x:active?194:182 y:y size:active?42:37 color:active?white:pale width:500];
    }
    [self label:@"Enter" x:136 y:1001 size:22 color:mint width:62];
    [self label:page==Options?@"Change":@"Select" x:205 y:1001 size:22 color:white width:130];
    [self label:@"Esc" x:355 y:1001 size:22 color:mint width:48];
    [self label:page==Title?@"Quit game":@"Back" x:403 y:1001 size:22 color:white width:228];
}
@end

// The photo, controls and loading indicator move into fullscreen together.
// Keep the same 1080-unit hit coordinates when the display changes size.
@interface SSPTitleScene : NSView
@property(nonatomic, assign) NSImageView* sea;
@property(nonatomic, assign) SSPTitleView* controls;
@end

@implementation SSPTitleScene
- (void)layout
{
    [super layout];
    const NSSize size = self.bounds.size;
    const CGFloat scale = MIN(size.width/1350., size.height/1080.);
    if (scale<=0) return;
    const CGFloat width = MAX(size.width,2*size.height);
    self.sea.frame = NSMakeRect((size.width-width)*.69,(size.height-width/2)*.5,width,width/2);
    self.controls.frame = self.bounds;
    self.controls.bounds = NSMakeRect(0,(1080-size.height/scale)/2,size.width/scale,size.height/scale);
}
@end

namespace SailingTitle
{
static NSWindow* Window;
static SSPTitleScene* Scene;
static NSApplicationPresentationOptions PreviousPresentation;
static constexpr NSApplicationPresentationOptions Presentation =
    NSApplicationPresentationHideDock | NSApplicationPresentationHideMenuBar;

static SSPTitleView* Create(NSRect frame, NSString* menu, NSString* saved, NSDictionary* settings)
{
    PreviousPresentation = NSApp.presentationOptions;
    Window = [[SSPTitleWindow alloc] initWithContentRect:frame styleMask:NSWindowStyleMaskBorderless
                                                backing:NSBackingStoreBuffered defer:NO];
    Window.releasedWhenClosed = NO;
    Window.animationBehavior = NSWindowAnimationBehaviorNone;
    Window.hasShadow = NO;
    Window.movable = NO;
    Window.restorable = NO;
    Window.backgroundColor = Color(0x061923);
    Scene = [[SSPTitleScene alloc] initWithFrame:Window.contentView.bounds];
    Scene.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    [Window.contentView addSubview:Scene];
    NSImage* image = [[[NSImage alloc] initWithContentsOfFile:[menu stringByAppendingPathComponent:@"CoralPass.jpg"]] autorelease];
    Scene.sea = [NSImageView imageViewWithImage:image];
    Scene.sea.imageScaling = NSImageScaleAxesIndependently;
    [Scene addSubview:Scene.sea];
    Scene.controls = [[[SSPTitleView alloc] initWithFrame:Scene.bounds menu:menu saved:saved settings:settings] autorelease];
    [Scene addSubview:Scene.controls];
    [Scene setNeedsLayout:YES];
    [Scene layoutSubtreeIfNeeded];
    return Scene.controls;
}

static void Dismiss()
{
    if (!Window) return;
    if (Scene.isInFullScreenMode) [Scene exitFullScreenModeWithOptions:nil];
    [Window orderOut:nil];
    if (NSApp.presentationOptions == Presentation) NSApp.presentationOptions = PreviousPresentation;
    [Scene release];
    Scene = nil;
    [Window release];
    Window = nil;
}

inline NSInteger Run(NSString* menu, NSString* saved, NSString* config)
{
    NSMutableDictionary* settings = [NSMutableDictionary dictionary];
    ReadOptions(settings,config);
    NSScreen* screen = GameScreen(settings);
    SSPTitleView* view = Create(screen.frame,menu,saved,settings);
    // AppKit's view fullscreen is immediate and does not create a second
    // fullscreen Space for the launcher when Unreal opens its own window.
    if (![Scene enterFullScreenMode:screen withOptions:@{
        NSFullScreenModeAllScreens:@NO,
        NSFullScreenModeWindowLevel:@(NSNormalWindowLevel),
        NSFullScreenModeApplicationPresentationOptions:@(Presentation)
    }])
    {
        NSApp.presentationOptions = Presentation;
        [Window setFrame:screen.frame display:NO];
    }
    NSWindow* host = Scene.window;
    host.title = @"Sailing Simulator Pro";
    host.acceptsMouseMovedEvents = YES;
    [host makeFirstResponder:view];
    [host makeKeyAndOrderFront:nil];
    // The preview starts as a command-line process and may have no key window
    // until the fullscreen host is on screen. Activate it just like Unreal.
    if (!NSApp.active) [NSApp activateIgnoringOtherApps:YES];
    NSTimer* pad = [NSTimer timerWithTimeInterval:1./60 target:view selector:@selector(pollPad:) userInfo:nil repeats:YES];
    [NSRunLoop.mainRunLoop addTimer:pad forMode:NSModalPanelRunLoopMode];
    NSInteger action = [NSApp runModalForWindow:host];
    [pad invalidate];
    if (action <= 0) { Dismiss(); return action; }
    if (action > 0 && !NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceMotion)
    {
        NSProgressIndicator* spinner = [[[NSProgressIndicator alloc] initWithFrame:NSMakeRect(76,510,40,40)] autorelease];
        spinner.appearance = [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
        spinner.style = NSProgressIndicatorStyleSpinning;
        spinner.controlSize = NSControlSizeLarge;
        [view addSubview:spinner];
        [spinner startAnimation:nil];
    }
    [host displayIfNeeded];
    return action;
}

inline const char* Name(NSInteger action)
{
    return action==Continue ? "Continue" : action==New ? "New" : action==Load ? "Load" : "";
}
}
