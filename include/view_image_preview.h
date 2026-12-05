#ifndef VIEW_IMAGE_PREVIEW_H
#define VIEW_IMAGE_PREVIEW_H

#include <cui/cui.h>

typedef struct {
    cui_texture texture;
    int width, height;
    size_t size;
    cui_image_view view;
} image_preview_t;

bool is_preview_svg(const char *path);
void clear_image_preview(cui_ctx *ui, image_preview_t *image);
void load_image_preview(cui_ctx *ui, image_preview_t *image, const char *path);
void load_svg_source_preview(cui_ctx *ui, image_preview_t *image, const char *source);
void render_image_preview(cui_ctx *ui, const char *id, image_preview_t *image);

#endif
