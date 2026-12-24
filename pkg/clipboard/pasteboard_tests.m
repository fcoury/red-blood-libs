// Test fixtures for arboard's osx.rs. No connection to the general pasteboard.
#import <AppKit/AppKit.h>

// A headless host has no pasteboard server. Exercise the same bridge with
// local AppKit items, including the conversion from NSString to an item.
@interface RedLocalBoard : NSObject
@property(copy) NSArray *pasteboardItems;
@end

@implementation RedLocalBoard
- (NSInteger)clearContents {
    self.pasteboardItems = @[];
    return 0;
}

- (BOOL)writeObjects:(NSArray *)objects {
    NSMutableArray *items = [NSMutableArray array];
    for (id object in objects) {
        if ([object isKindOfClass:[NSString class]]) {
            NSPasteboardItem *item = [NSPasteboardItem new];
            if (![item setString:object forType:NSPasteboardTypeString]) return NO;
            [items addObject:item];
        } else {
            [items addObject:object];
        }
    }
    self.pasteboardItems = items;
    return YES;
}
@end

uintptr_t red_pasteboard_local(void) {
    @autoreleasepool {
        RedLocalBoard *board = [RedLocalBoard new];
        [board clearContents];
        return (uintptr_t)CFBridgingRetain(board);
    }
}

uintptr_t red_pasteboard_unique(void) {
    @autoreleasepool {
        return (uintptr_t)CFBridgingRetain([NSPasteboard pasteboardWithUniqueName]);
    }
}

void red_pasteboard_release_unique(uintptr_t handle) {
    @autoreleasepool {
        NSPasteboard *board = (__bridge NSPasteboard *)(void *)handle;
        [board releaseGlobally];
    }
}

int red_pasteboard_items(uintptr_t handle, int with_text) {
    @autoreleasepool {
        NSPasteboard *board = (__bridge NSPasteboard *)(void *)handle;
        NSPasteboardItem *other = [NSPasteboardItem new];
        if (![other setData:[NSData data] forType:@"org.red.test"]) return 0;
        [board clearContents];
        NSArray *items = with_text ? @[other, @"first", @"second"] : @[other];
        return [board writeObjects:items];
    }
}
