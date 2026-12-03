// Native macOS CoreGraphics + CoreText + ImageIO Retina PNG renderer for `plot.sdr`.
#import <Foundation/Foundation.h>
#import <CoreGraphics/CoreGraphics.h>
#import <CoreText/CoreText.h>
#import <ImageIO/ImageIO.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>

typedef struct {
    CGContextRef cg;
    CGColorSpaceRef cs;
    CGMutablePathRef path;
    int32_t width;
    int32_t height;
    double scale;
} sdr_png_ctx_t;

static void set_rgba_fill(CGContextRef cg, int32_t r, int32_t g, int32_t b, double a) {
    CGContextSetRGBFillColor(cg, r / 255.0, g / 255.0, b / 255.0, a);
}

static void set_rgba_stroke(CGContextRef cg, int32_t r, int32_t g, int32_t b, double a) {
    CGContextSetRGBStrokeColor(cg, r / 255.0, g / 255.0, b / 255.0, a);
}

static void apply_line_style(CGContextRef cg, int32_t lineStyle) {
    if (lineStyle == 1) {
        CGFloat dash[2] = {6.0, 4.0};
        CGContextSetLineDash(cg, 0.0, dash, 2);
    } else if (lineStyle == 2) {
        CGFloat dash[2] = {2.0, 3.0};
        CGContextSetLineDash(cg, 0.0, dash, 2);
    } else if (lineStyle == 3) {
        CGFloat dash[4] = {6.0, 3.0, 2.0, 3.0};
        CGContextSetLineDash(cg, 0.0, dash, 4);
    }
}

int64_t sdr_plot_png_begin(int32_t w, int32_t h, double scale) {
    if (w <= 0 || h <= 0) return 0;
    if (scale <= 0.0) scale = 2.0;
    size_t pw = (size_t)llround((double)w * scale);
    size_t ph = (size_t)llround((double)h * scale);
    CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
    CGContextRef cg = CGBitmapContextCreate(
        NULL, pw, ph, 8, pw * 4, cs,
        (CGBitmapInfo)kCGImageAlphaPremultipliedLast | kCGBitmapByteOrder32Big
    );
    if (!cg) {
        CGColorSpaceRelease(cs);
        return 0;
    }
    CGContextSetShouldAntialias(cg, true);
    CGContextSetAllowsAntialiasing(cg, true);
    CGContextSetShouldSmoothFonts(cg, true);
    CGContextTranslateCTM(cg, 0.0, (CGFloat)ph);
    CGContextScaleCTM(cg, (CGFloat)scale, -(CGFloat)scale);

    sdr_png_ctx_t *ctx = (sdr_png_ctx_t *)calloc(1, sizeof(sdr_png_ctx_t));
    ctx->cg = cg;
    ctx->cs = cs;
    ctx->path = NULL;
    ctx->width = w;
    ctx->height = h;
    ctx->scale = scale;
    return (int64_t)(uintptr_t)ctx;
}

void sdr_plot_png_rect(
    int64_t h, double x, double y, double w, double hgt, double rx,
    int32_t fr, int32_t fg, int32_t fb, double fa,
    int32_t sr, int32_t sg, int32_t sb, double sa, double sw
) {
    sdr_png_ctx_t *ctx = (sdr_png_ctx_t *)(uintptr_t)h;
    if (!ctx || w <= 0.0 || hgt <= 0.0) return;
    double r = rx;
    if (r > w * 0.5) r = w * 0.5;
    if (r > hgt * 0.5) r = hgt * 0.5;
    CGRect rect = CGRectMake(x, y, w, hgt);
    CGPathRef p = (r > 0.01)
        ? CGPathCreateWithRoundedRect(rect, r, r, NULL)
        : CGPathCreateWithRect(rect, NULL);
    if (fa > 0.001) {
        set_rgba_fill(ctx->cg, fr, fg, fb, fa);
        CGContextAddPath(ctx->cg, p);
        CGContextFillPath(ctx->cg);
    }
    if (sa > 0.001 && sw > 0.0) {
        set_rgba_stroke(ctx->cg, sr, sg, sb, sa);
        CGContextSetLineWidth(ctx->cg, sw);
        CGContextAddPath(ctx->cg, p);
        CGContextStrokePath(ctx->cg);
    }
    CGPathRelease(p);
}

void sdr_plot_png_circle(
    int64_t h, double cx, double cy, double r,
    int32_t fr, int32_t fg, int32_t fb, double fa,
    int32_t sr, int32_t sg, int32_t sb, double sa, double sw
) {
    sdr_png_ctx_t *ctx = (sdr_png_ctx_t *)(uintptr_t)h;
    if (!ctx || r <= 0.0) return;
    CGRect rect = CGRectMake(cx - r, cy - r, r * 2.0, r * 2.0);
    if (fa > 0.001) {
        set_rgba_fill(ctx->cg, fr, fg, fb, fa);
        CGContextFillEllipseInRect(ctx->cg, rect);
    }
    if (sa > 0.001 && sw > 0.0) {
        set_rgba_stroke(ctx->cg, sr, sg, sb, sa);
        CGContextSetLineWidth(ctx->cg, sw);
        CGContextStrokeEllipseInRect(ctx->cg, rect);
    }
}

void sdr_plot_png_line(
    int64_t h, double x1, double y1, double x2, double y2,
    int32_t sr, int32_t sg, int32_t sb, double sa, double sw, int32_t lineStyle
) {
    sdr_png_ctx_t *ctx = (sdr_png_ctx_t *)(uintptr_t)h;
    if (!ctx || sa <= 0.001 || sw <= 0.0) return;
    CGContextSaveGState(ctx->cg);
    set_rgba_stroke(ctx->cg, sr, sg, sb, sa);
    CGContextSetLineWidth(ctx->cg, sw);
    apply_line_style(ctx->cg, lineStyle);
    CGContextBeginPath(ctx->cg);
    CGContextMoveToPoint(ctx->cg, x1, y1);
    CGContextAddLineToPoint(ctx->cg, x2, y2);
    CGContextStrokePath(ctx->cg);
    CGContextRestoreGState(ctx->cg);
}

void sdr_plot_png_path_begin(int64_t h) {
    sdr_png_ctx_t *ctx = (sdr_png_ctx_t *)(uintptr_t)h;
    if (!ctx) return;
    if (ctx->path) CGPathRelease(ctx->path);
    ctx->path = CGPathCreateMutable();
}

void sdr_plot_png_path_move(int64_t h, double x, double y) {
    sdr_png_ctx_t *ctx = (sdr_png_ctx_t *)(uintptr_t)h;
    if (!ctx || !ctx->path) return;
    CGPathMoveToPoint(ctx->path, NULL, x, y);
}

void sdr_plot_png_path_line(int64_t h, double x, double y) {
    sdr_png_ctx_t *ctx = (sdr_png_ctx_t *)(uintptr_t)h;
    if (!ctx || !ctx->path) return;
    CGPathAddLineToPoint(ctx->path, NULL, x, y);
}

void sdr_plot_png_path_stroke(
    int64_t h, int32_t sr, int32_t sg, int32_t sb, double sa, double sw, int32_t lineStyle
) {
    sdr_png_ctx_t *ctx = (sdr_png_ctx_t *)(uintptr_t)h;
    if (!ctx || !ctx->path || sa <= 0.001 || sw <= 0.0) return;
    CGContextSaveGState(ctx->cg);
    set_rgba_stroke(ctx->cg, sr, sg, sb, sa);
    CGContextSetLineWidth(ctx->cg, sw);
    CGContextSetLineJoin(ctx->cg, kCGLineJoinRound);
    CGContextSetLineCap(ctx->cg, kCGLineCapRound);
    apply_line_style(ctx->cg, lineStyle);
    CGContextAddPath(ctx->cg, ctx->path);
    CGContextStrokePath(ctx->cg);
    CGContextRestoreGState(ctx->cg);
}

void sdr_plot_png_path_fill_stroke(
    int64_t h,
    int32_t fr, int32_t fg, int32_t fb, double fa,
    int32_t sr, int32_t sg, int32_t sb, double sa, double sw
) {
    sdr_png_ctx_t *ctx = (sdr_png_ctx_t *)(uintptr_t)h;
    if (!ctx || !ctx->path) return;
    CGPathCloseSubpath(ctx->path);
    if (fa > 0.001) {
        set_rgba_fill(ctx->cg, fr, fg, fb, fa);
        CGContextAddPath(ctx->cg, ctx->path);
        CGContextFillPath(ctx->cg);
    }
    if (sa > 0.001 && sw > 0.0) {
        set_rgba_stroke(ctx->cg, sr, sg, sb, sa);
        CGContextSetLineWidth(ctx->cg, sw);
        CGContextAddPath(ctx->cg, ctx->path);
        CGContextStrokePath(ctx->cg);
    }
}

void sdr_plot_png_text(
    int64_t h, double x, double y, const char *text,
    double size, int32_t bold,
    int32_t r, int32_t g, int32_t b, double a,
    int32_t anchor, double rotateDeg
) {
    sdr_png_ctx_t *ctx = (sdr_png_ctx_t *)(uintptr_t)h;
    if (!ctx || !text || text[0] == '\0' || a <= 0.001) return;
    @autoreleasepool {
        NSString *nsStr = [NSString stringWithUTF8String:text];
        if (!nsStr) return;
        CTFontRef font = CTFontCreateUIFontForLanguage(
            bold ? kCTFontUIFontEmphasizedSystem : kCTFontUIFontSystem,
            (CGFloat)size, NULL
        );
        CGFloat comps[4] = {r / 255.0, g / 255.0, b / 255.0, a};
        CGColorRef col = CGColorCreate(ctx->cs, comps);
        NSDictionary *attrs = @{
            (__bridge id)kCTFontAttributeName: (__bridge id)font,
            (__bridge id)kCTForegroundColorAttributeName: (__bridge id)col,
        };
        NSAttributedString *attrStr = [[NSAttributedString alloc] initWithString:nsStr attributes:attrs];
        CTLineRef line = CTLineCreateWithAttributedString((__bridge CFAttributedStringRef)attrStr);

        CGFloat ascent = 0.0, descent = 0.0, leading = 0.0;
        double width = CTLineGetTypographicBounds(line, &ascent, &descent, &leading);

        double dx = 0.0;
        if (anchor == 1) dx = -width * 0.5;
        else if (anchor == 2) dx = -width;
        double dy = -(ascent - descent) * 0.5;

        CGContextSaveGState(ctx->cg);
        CGContextTranslateCTM(ctx->cg, x, y);
        if (fabs(rotateDeg) > 0.001) {
            CGContextRotateCTM(ctx->cg, rotateDeg * M_PI / 180.0);
        }
        CGContextScaleCTM(ctx->cg, 1.0, -1.0);
        CGContextSetTextPosition(ctx->cg, dx, dy);
        CTLineDraw(line, ctx->cg);
        CGContextRestoreGState(ctx->cg);

        CFRelease(line);
        CGColorRelease(col);
        CFRelease(font);
    }
}

void sdr_plot_png_clip_push(int64_t h, double x, double y, double w, double hgt) {
    sdr_png_ctx_t *ctx = (sdr_png_ctx_t *)(uintptr_t)h;
    if (!ctx) return;
    CGContextSaveGState(ctx->cg);
    CGContextClipToRect(ctx->cg, CGRectMake(x, y, w, hgt));
}

void sdr_plot_png_clip_pop(int64_t h) {
    sdr_png_ctx_t *ctx = (sdr_png_ctx_t *)(uintptr_t)h;
    if (!ctx) return;
    CGContextRestoreGState(ctx->cg);
}

int32_t sdr_plot_png_save(int64_t h, const char *path) {
    sdr_png_ctx_t *ctx = (sdr_png_ctx_t *)(uintptr_t)h;
    if (!ctx || !path) return -1;
    @autoreleasepool {
        CGImageRef img = CGBitmapContextCreateImage(ctx->cg);
        if (!img) return -1;
        NSURL *url = [NSURL fileURLWithPath:[NSString stringWithUTF8String:path]];
        CGImageDestinationRef dest = CGImageDestinationCreateWithURL(
            (__bridge CFURLRef)url, CFSTR("public.png"), 1, NULL
        );
        if (!dest) {
            CGImageRelease(img);
            return -1;
        }
        CGImageDestinationAddImage(dest, img, NULL);
        bool ok = CGImageDestinationFinalize(dest);
        CFRelease(dest);
        CGImageRelease(img);
        return ok ? 0 : -1;
    }
}

void sdr_plot_png_free(int64_t h) {
    sdr_png_ctx_t *ctx = (sdr_png_ctx_t *)(uintptr_t)h;
    if (!ctx) return;
    if (ctx->path) CGPathRelease(ctx->path);
    if (ctx->cg) CGContextRelease(ctx->cg);
    if (ctx->cs) CGColorSpaceRelease(ctx->cs);
    free(ctx);
}
