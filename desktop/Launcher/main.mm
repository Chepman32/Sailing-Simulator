// Development preview. Keep the loading window visible until the watcher
// reports that Unreal has its own window, including through a C++ rebuild.
#include "SailingTitle.h"

int main(int argc, const char* argv[])
{
    @autoreleasepool
    {
        if (argc != 2) return 1;
        NSProcessInfo.processInfo.processName = @"Sailing Simulator Pro";
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
        [NSApp finishLaunching];
        NSString* root = @(argv[1]);
        NSString* saved = [root stringByAppendingPathComponent:@"Saved"];
        NSString* menu = [root stringByAppendingPathComponent:@"Content/Menu"];
        NSInteger action = SailingTitle::Run(menu,saved,[saved stringByAppendingPathComponent:@"Config/MacEditor/GameUserSettings.ini"]);
        const char* name = SailingTitle::Name(action);
        if (!*name) return 0;
        puts(name);
        fflush(stdout);
        dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY,0), ^{
            while (getchar() != EOF) {}
            dispatch_async(dispatch_get_main_queue(), ^{
                SailingTitle::Dismiss();
                [NSApp terminate:nil];
            });
        });
        [NSApp run];
    }
    return 0;
}
