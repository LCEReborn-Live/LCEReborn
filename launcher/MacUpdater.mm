#include "MacUpdater.hpp"

#import <Sparkle/Sparkle.h>

static SPUStandardUpdaterController* controller = nil;

bool MacUpdateInProgress()
{
    return controller && controller.updater.sessionInProgress;
}

QString MacCheckForUpdates()
{
    @autoreleasepool {
        NSBundle* bundle = [NSBundle mainBundle];
        NSString* feed = [bundle objectForInfoDictionaryKey:@"SUFeedURL"];
        NSString* key = [bundle objectForInfoDictionaryKey:@"SUPublicEDKey"];
        if (!feed.length || !key.length)
            return QStringLiteral("This build has no signed macOS update feed configured. "
                                  "Install a release build configured with its publisher's update key.");
        static bool started = false;
        if (!controller)
            controller = [[SPUStandardUpdaterController alloc] initWithStartingUpdater:NO
                updaterDelegate:nil userDriverDelegate:nil];
        NSError* error = nil;
        if (!started && ![controller.updater startUpdater:&error])
            return QString::fromUtf8(error.localizedDescription.UTF8String);
        started = true;
        [controller checkForUpdates:nil];
        return {};
    }
}
