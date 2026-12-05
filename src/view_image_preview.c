#include "view_image_preview.h"
#include "file_preview.h"
#ifdef __APPLE__
#include "image_preview_macos.h"
#endif

#include <string.h>
#include <sys/stat.h>

bool is_preview_svg(const char *path) {
#ifdef __APPLE__
    return is_svg_file(path) && macos_svg_preview_available();
#else
    (void)path;
    return false;
#endif
}

void clear_image_preview(cui_ctx *ui, image_preview_t *image) {
    if (image->texture) cui_image_destroy(ui, image->texture);
    *image = (image_preview_t){0};
}

void load_image_preview(cui_ctx *ui, image_preview_t *image, const char *path) {
    clear_image_preview(ui, image);
    struct stat st;
    if (stat(path, &st) != 0 || !S_ISREG(st.st_mode)) return;

    image->size = st.st_size;
#ifdef __APPLE__
    if (is_preview_svg(path)) {
        image->texture = macos_svg_texture(ui, path, NULL, 0, &image->width, &image->height);
        return;
    }
#endif
    image->texture = cui_image_load(ui, path, &image->width, &image->height);
}

void load_svg_source_preview(cui_ctx *ui, image_preview_t *image, const char *source) {
    clear_image_preview(ui, image);
#ifdef __APPLE__
    image->size = strlen(source);
    image->texture = macos_svg_texture(ui, NULL, source, image->size, &image->width, &image->height);
#else
    (void)source;
#endif
}

void render_image_preview(cui_ctx *ui, const char *id, image_preview_t *image) {
    if (image->texture) {
        cui_image_viewer(ui, id, image->texture, image->width, image->height, &image->view,
                         .width = CUI_FILL, .height = CUI_FILL, .checkerboard = true);
    } else {
        cui_text(ui, "无法加载图片", .color = CUI_COLOR_TEXT_SECONDARY);
    }
}
