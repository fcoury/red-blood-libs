// NSPasteboard text operations from arboard's osx.rs. Each returned handle
// owns one retain across the autorelease pool until Blood hands it back.
#import <AppKit/AppKit.h>

uintptr_t red_pasteboard_general(void) {
    @autoreleasepool {
        // Can be nil for a daemon without a logged-in user.
        return (uintptr_t)CFBridgingRetain([NSPasteboard generalPasteboard]);
    }
}

void red_pasteboard_close(uintptr_t handle) {
    @autoreleasepool {
        (void)CFBridgingRelease((void *)handle);
    }
}

// Return 1 for a snapshot, 0 for no text, -1 for an AppKit error.
int red_pasteboard_read(uintptr_t handle, uintptr_t *snapshot, size_t *length) {
    @autoreleasepool {
        NSPasteboard *board = (__bridge NSPasteboard *)(void *)handle;
        NSArray *items = board.pasteboardItems;
        if (!items) return -1;

        // Asking the board directly would concatenate all strings.
        for (NSPasteboardItem *item in items) {
            NSString *text = [item stringForType:NSPasteboardTypeString];
            if (!text) continue;
            NSData *data = [text dataUsingEncoding:NSUTF8StringEncoding];
            if (!data) return -1;
            *length = data.length;
            *snapshot = (uintptr_t)CFBridgingRetain(data);
            return 1;
        }
        return 0;
    }
}

void red_pasteboard_take(uintptr_t snapshot, void *out, size_t length) {
    @autoreleasepool {
        NSData *data = CFBridgingRelease((void *)snapshot);
        if (length) [data getBytes:out length:length];
    }
}

int red_pasteboard_write(uintptr_t handle, const void *bytes, size_t length) {
    @autoreleasepool {
        NSPasteboard *board = (__bridge NSPasteboard *)(void *)handle;
        NSString *text = [[NSString alloc] initWithBytes:bytes
                                                length:length
                                              encoding:NSUTF8StringEncoding];
        if (!text) return 0;
        [board clearContents];
        return [board writeObjects:@[text]];
    }
}
