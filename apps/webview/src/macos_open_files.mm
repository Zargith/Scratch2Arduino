#include "macos_open_files.hpp"

#import <Cocoa/Cocoa.h>

#include <utility>

namespace {

std::function<void(std::filesystem::path)> g_onOpen;

} // namespace

@interface S2AOpenFilesHandler : NSObject
- (void)handleOpenDocuments:(NSAppleEventDescriptor*)event withReply:(NSAppleEventDescriptor*)reply;
@end

@implementation S2AOpenFilesHandler
- (void)handleOpenDocuments:(NSAppleEventDescriptor*)event withReply:(NSAppleEventDescriptor*)reply {
    (void)reply;
    NSAppleEventDescriptor* list = [event paramDescriptorForKeyword:keyDirectObject];
    for (NSInteger index = 1; index <= [list numberOfItems]; ++index) {
        NSString* text = [[[list descriptorAtIndex:index] coerceToDescriptorType:typeFileURL] stringValue];
        NSURL* url = text != nil ? [NSURL URLWithString:text] : nil;
        if (url != nil && [url isFileURL] && g_onOpen) {
            g_onOpen(std::filesystem::path([[url path] UTF8String])); // the first file only
            return;
        }
    }
}
@end

namespace s2a::webview {

void onOpenFiles(std::function<void(std::filesystem::path)> onOpen) {
    static S2AOpenFilesHandler* handler = [[S2AOpenFilesHandler alloc] init];
    g_onOpen = std::move(onOpen);
    // NSApplication installs its own handler of this event when it finishes launching: ours goes in
    // right before, as Apple advises (applicationWillFinishLaunching).
    [[NSNotificationCenter defaultCenter] addObserverForName:NSApplicationWillFinishLaunchingNotification
                                                      object:nil
                                                       queue:nil
                                                  usingBlock:^(NSNotification* note) {
                                                    (void)note;
                                                    [[NSAppleEventManager sharedAppleEventManager]
                                                        setEventHandler:handler
                                                            andSelector:@selector(handleOpenDocuments:withReply:)
                                                          forEventClass:kCoreEventClass
                                                             andEventID:kAEOpenDocuments];
                                                  }];
}

} // namespace s2a::webview
