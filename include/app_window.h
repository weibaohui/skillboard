#ifndef APP_WINDOW_H
#define APP_WINDOW_H

#include <cui/cui_app.h>

typedef struct {
    float height;
    float leading_padding;
    const char *label;
    cui_paint_fn paint_drag_region;
    void *drag_view;
} app_titlebar_t;

#define APP_TITLEBAR_HEIGHT 44
#define APP_TITLEBAR_PADDING 16

#ifdef __APPLE__
bool app_window_can_integrate_titlebar(void);
void app_window_show_integrated(cui_app *app, app_titlebar_t *titlebar);
void app_window_update_titlebar(app_titlebar_t *titlebar, bool dark);
#endif

#endif
