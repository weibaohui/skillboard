#import <Cocoa/Cocoa.h>
#include "app_window.h"
#include <string.h>

@interface SkillBoardTitlebarDragView : NSView
@end

@implementation SkillBoardTitlebarDragView
- (void)mouseDown:(NSEvent *)event {
    [self.window performWindowDragWithEvent:event];
}
@end

static void place_drag_view(cui_ctx *ui, cui_rect rect, void *data) {
    (void)ui;
    SkillBoardTitlebarDragView *view = (__bridge SkillBoardTitlebarDragView *)*(void **)data;
    NSRect frame = NSMakeRect(rect.x, rect.y, rect.w, rect.h);
    if (!NSEqualRects(view.frame, frame)) view.frame = frame;
}

bool app_window_can_integrate_titlebar(void) {
    if (@available(macOS 11.0, *)) {
        return strcmp(cui_app_backend(NULL), "cocoa") == 0;
    }
    return false;
}

void app_window_show_integrated(cui_app *app, app_titlebar_t *titlebar) {
    NSWindow *window = (__bridge NSWindow *)cui_app_native_window(app);
    if (@available(macOS 11.0, *)) {
        NSSize size = window.contentView.bounds.size;
        window.styleMask |= NSWindowStyleMaskFullSizeContentView;
        window.titleVisibility = NSWindowTitleHidden;
        window.titlebarAppearsTransparent = YES;
        window.toolbar = [[NSToolbar alloc] initWithIdentifier:@"SkillBoardTitlebar"];
        window.toolbarStyle = NSWindowToolbarStyleUnified;
        window.titlebarSeparatorStyle = NSTitlebarSeparatorStyleNone;
        [window setContentSize:size];
    }

    SkillBoardTitlebarDragView *drag_view = [[SkillBoardTitlebarDragView alloc] initWithFrame:NSZeroRect];
    [window.contentView addSubview:drag_view];
    titlebar->drag_view = (__bridge void *)drag_view;
    titlebar->paint_drag_region = place_drag_view;
    [window makeKeyAndOrderFront:nil];
    if (@available(macOS 14.0, *)) {
        [NSApp activate];
    } else {
        [NSApp activateIgnoringOtherApps:YES];
    }
}

void app_window_update_titlebar(app_titlebar_t *titlebar, bool dark) {
    SkillBoardTitlebarDragView *view = (__bridge SkillBoardTitlebarDragView *)titlebar->drag_view;
    if (!view) return;

    NSWindow *window = view.window;
    if (@available(macOS 10.14, *)) {
        NSAppearanceName appearance = dark ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua;
        if (![window.appearance.name isEqualToString:appearance]) {
            window.appearance = [NSAppearance appearanceNamed:appearance];
        }
    }

    bool fullscreen = (window.styleMask & NSWindowStyleMaskFullScreen) != 0;
    view.hidden = fullscreen;
    titlebar->height = APP_TITLEBAR_HEIGHT;
    titlebar->leading_padding = APP_TITLEBAR_PADDING;
    if (fullscreen) return;

    /* Cocoa positions the traffic lights based on the system titlebar metrics. */
    NSView *content = window.contentView;
    NSButton *zoom = [window standardWindowButton:NSWindowZoomButton];
    NSRect buttons = [zoom convertRect:zoom.bounds toView:content];
    NSRect layout = [content convertRect:window.contentLayoutRect fromView:nil];
    titlebar->leading_padding = NSMaxX(buttons) + APP_TITLEBAR_PADDING;
    titlebar->height = MAX(APP_TITLEBAR_HEIGHT, NSMinY(layout));
}
