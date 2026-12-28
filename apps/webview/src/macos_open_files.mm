#include "macos_open_files.hpp"

#import <Cocoa/Cocoa.h>

#include <utility>

namespace {

std::function<void(std::filesystem::path)> g_onOpen;
std::filesystem::path g_pending; // a file that came before anyone could take it

} // namespace

@interface EmboiteOpenFilesHandler : NSObject
- (void)handleOpenDocuments:(NSAppleEventDescriptor*)event withReply:(NSAppleEventDescriptor*)reply;
@end

@implementation EmboiteOpenFilesHandler
- (void)handleOpenDocuments:(NSAppleEventDescriptor*)event withReply:(NSAppleEventDescriptor*)reply {
    (void)reply;
    NSAppleEventDescriptor* list = [event paramDescriptorForKeyword:keyDirectObject];
    for (NSInteger index = 1; index <= [list numberOfItems]; ++index) {
        NSString* text = [[[list descriptorAtIndex:index] coerceToDescriptorType:typeFileURL] stringValue];
        NSURL* url = text != nil ? [NSURL URLWithString:text] : nil;
        if (url != nil && [url isFileURL]) {
            const std::filesystem::path file([[url path] UTF8String]); // the first file only
            if (g_onOpen) {
                g_onOpen(file);
            } else {
                g_pending = file;
            }
            return;
        }
    }
}
@end

namespace emboite::webview {

void watchOpenFiles() {
    // Direct registration, and before the window exists: the webview library runs the application's
    // launch inside its constructor, where a file opened from a cold start is delivered.
    static EmboiteOpenFilesHandler* handler = [[EmboiteOpenFilesHandler alloc] init];
    [[NSAppleEventManager sharedAppleEventManager] setEventHandler:handler
                                                       andSelector:@selector(handleOpenDocuments:withReply:)
                                                     forEventClass:kCoreEventClass
                                                        andEventID:kAEOpenDocuments];
}

void onOpenFiles(std::function<void(std::filesystem::path)> onOpen) {
    g_onOpen = std::move(onOpen);
    if (!g_pending.empty() && g_onOpen) {
        std::filesystem::path file;
        std::swap(file, g_pending);
        g_onOpen(std::move(file));
    }
}

} // namespace emboite::webview
