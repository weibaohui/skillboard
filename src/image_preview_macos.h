#ifndef IMAGE_PREVIEW_MACOS_H
#define IMAGE_PREVIEW_MACOS_H

#include <cui/cui.h>

bool macos_svg_preview_available(void);
cui_texture macos_svg_texture(cui_ctx *ui, const char *path, const char *source, size_t length,
                              int *width, int *height);

#endif
