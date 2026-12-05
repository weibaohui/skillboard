#import <Cocoa/Cocoa.h>
#import <CoreGraphics/CoreGraphics.h>
#include "image_preview_macos.h"
#include <math.h>
#include <stdlib.h>

bool macos_svg_preview_available(void) {
    static int supported = -1;
    if (supported < 0) supported = [[NSImage imageTypes] containsObject:@"public.svg-image"];
    return supported != 0;
}

static void convert_to_straight_alpha(unsigned char *pixels, size_t bytes) {
    for (size_t i = 0; i < bytes; i += 4) {
        unsigned int alpha = pixels[i + 3];
        if (alpha == 0 || alpha == 255) continue;
        for (size_t channel = 0; channel < 3; channel++) {
            unsigned int value = (pixels[i + channel] * 255 + alpha / 2) / alpha;
            pixels[i + channel] = value < 255 ? value : 255;
        }
    }
}

cui_texture macos_svg_texture(cui_ctx *ui, const char *path, const char *source, size_t length,
                              int *width, int *height) {
    @autoreleasepool {
        NSData *data = source ? [NSData dataWithBytes:source length:length]
                              : [NSData dataWithContentsOfFile:[NSString stringWithUTF8String:path]
                                                       options:NSDataReadingMappedIfSafe error:NULL];
        NSImage *svg = data ? [[NSImage alloc] initWithData:data] : nil;
        NSSize size = svg.size;
        if (!svg.isValid || !isfinite(size.width) || !isfinite(size.height) ||
            size.width <= 0 || size.height <= 0) return 0;

        /* 用矢量尺寸比例生成足够清晰的纹理，避免放大小尺寸图标时模糊。 */
        const CGFloat texture_edge = 1024;
        CGFloat longest = MAX(size.width, size.height);
        int w = (int)MAX(1, round(size.width / longest * texture_edge));
        int h = (int)MAX(1, round(size.height / longest * texture_edge));
        size_t stride = (size_t)w * 4;
        unsigned char *pixels = calloc((size_t)h, stride);
        if (!pixels) return 0;

        CGColorSpaceRef color_space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
        CGContextRef context = color_space
            ? CGBitmapContextCreate(pixels, w, h, 8, stride, color_space,
                                    kCGImageAlphaPremultipliedLast | kCGBitmapByteOrder32Big)
            : NULL;
        if (color_space) CGColorSpaceRelease(color_space);
        cui_texture texture = 0;
        if (context) {
            [NSGraphicsContext saveGraphicsState];
            NSGraphicsContext.currentContext = [NSGraphicsContext graphicsContextWithCGContext:context flipped:NO];
            [svg drawInRect:NSMakeRect(0, 0, w, h) fromRect:NSZeroRect
                  operation:NSCompositingOperationCopy fraction:1.0];
            [NSGraphicsContext restoreGraphicsState];
            CGContextRelease(context);
            convert_to_straight_alpha(pixels, (size_t)h * stride);
            texture = cui_image_create(ui, w, h, pixels);
        }
        free(pixels);
        if (texture) {
            *width = w;
            *height = h;
        }
        return texture;
    }
}
