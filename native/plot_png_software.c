// Zero-dependency Pure-C99 Anti-Aliased Software Rasterizer & PNG Writer for Linux/non-macOS.
// Implements the exact same `sdr_plot_png_*` ABI as `native/plot_png_macos.m`:
//   - Rounded & sharp rectangles, AA circles, styled thick lines/polylines, supersampled polygons
//   - Clip stack, embedded 5x7 scalable rotated ASCII bitmap font
//   - Standards-compliant PNG encoder (IHDR + uncompressed zlib IDAT + Adler32 + CRC32 + IEND)

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

typedef struct {
    double x;
    double y;
} sdr_pt_t;

typedef struct {
    int32_t x0, y0, x1, y1;
} sdr_clip_t;

typedef struct {
    uint8_t *rgba;
    int32_t pw;
    int32_t ph;
    double scale;
    sdr_clip_t clips[32];
    int32_t clip_top;
    sdr_pt_t *pts;
    size_t pts_len;
    size_t pts_cap;
} sdr_sw_ctx_t;

static inline double clamp01(double v) {
    return v < 0.0 ? 0.0 : (v > 1.0 ? 1.0 : v);
}

static inline int32_t clamp_i(int32_t v, int32_t lo, int32_t hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

static inline void blend_px(sdr_sw_ctx_t *ctx, int32_t px, int32_t py,
                            int32_t r, int32_t g, int32_t b, double a) {
    sdr_clip_t cl = ctx->clips[ctx->clip_top];
    if (px < cl.x0 || px >= cl.x1 || py < cl.y0 || py >= cl.y1) return;
    if (a <= 0.001) return;
    if (a > 1.0) a = 1.0;
    size_t idx = ((size_t)py * (size_t)ctx->pw + (size_t)px) * 4;
    double da = ctx->rgba[idx + 3] / 255.0;
    double out_a = a + da * (1.0 - a);
    if (out_a <= 1e-6) return;
    double inv = 1.0 - a;
    double out_r = (r * a + ctx->rgba[idx + 0] * da * inv) / out_a;
    double out_g = (g * a + ctx->rgba[idx + 1] * da * inv) / out_a;
    double out_b = (b * a + ctx->rgba[idx + 2] * da * inv) / out_a;
    ctx->rgba[idx + 0] = (uint8_t)clamp_i((int32_t)(out_r + 0.5), 0, 255);
    ctx->rgba[idx + 1] = (uint8_t)clamp_i((int32_t)(out_g + 0.5), 0, 255);
    ctx->rgba[idx + 2] = (uint8_t)clamp_i((int32_t)(out_b + 0.5), 0, 255);
    ctx->rgba[idx + 3] = (uint8_t)clamp_i((int32_t)(out_a * 255.0 + 0.5), 0, 255);
}

int64_t sdr_plot_png_begin(int32_t w, int32_t h, double scale) {
    if (w <= 0 || h <= 0) return 0;
    if (scale <= 0.0) scale = 2.0;
    int32_t pw = (int32_t)llround((double)w * scale);
    int32_t ph = (int32_t)llround((double)h * scale);
    if (pw <= 0 || ph <= 0 || pw > 16384 || ph > 16384) return 0;
    uint8_t *buf = (uint8_t *)calloc((size_t)pw * (size_t)ph * 4, 1);
    if (!buf) return 0;
    sdr_sw_ctx_t *ctx = (sdr_sw_ctx_t *)calloc(1, sizeof(sdr_sw_ctx_t));
    if (!ctx) { free(buf); return 0; }
    ctx->rgba = buf;
    ctx->pw = pw;
    ctx->ph = ph;
    ctx->scale = scale;
    ctx->clip_top = 0;
    ctx->clips[0].x0 = 0;
    ctx->clips[0].y0 = 0;
    ctx->clips[0].x1 = pw;
    ctx->clips[0].y1 = ph;
    return (int64_t)(uintptr_t)ctx;
}

static double sdf_rounded_rect(double px, double py, double cx, double cy, double hx, double hy, double r) {
    double qx = fabs(px - cx) - (hx - r);
    double qy = fabs(py - cy) - (hy - r);
    double mx = qx > 0.0 ? qx : 0.0;
    double my = qy > 0.0 ? qy : 0.0;
    double outside = sqrt(mx * mx + my * my);
    double inside = (qx > qy ? qx : qy);
    if (inside > 0.0) inside = 0.0;
    return outside + inside - r;
}

void sdr_plot_png_rect(
    int64_t h, double x, double y, double w, double hgt, double rx,
    int32_t fr, int32_t fg, int32_t fb, double fa,
    int32_t sr, int32_t sg, int32_t sb, double sa, double sw
) {
    sdr_sw_ctx_t *ctx = (sdr_sw_ctx_t *)(uintptr_t)h;
    if (!ctx || w <= 0.0 || hgt <= 0.0) return;
    double sc = ctx->scale;
    double sx = x * sc, sy = y * sc, swd = w * sc, sht = hgt * sc;
    double sr_px = rx * sc;
    if (sr_px > swd * 0.5) sr_px = swd * 0.5;
    if (sr_px > sht * 0.5) sr_px = sht * 0.5;
    double stroke_px = sw * sc;
    double pad = stroke_px * 0.5 + 2.0;

    sdr_clip_t cl = ctx->clips[ctx->clip_top];
    int32_t minX = clamp_i((int32_t)floor(sx - pad), cl.x0, cl.x1);
    int32_t maxX = clamp_i((int32_t)ceil(sx + swd + pad), cl.x0, cl.x1);
    int32_t minY = clamp_i((int32_t)floor(sy - pad), cl.y0, cl.y1);
    int32_t maxY = clamp_i((int32_t)ceil(sy + sht + pad), cl.y0, cl.y1);

    // Fast path for opaque sharp unstroked background rects
    if (sr_px <= 0.01 && (sa <= 0.001 || stroke_px <= 0.0) && fa >= 0.999) {
        int32_t ix0 = clamp_i((int32_t)llround(sx), cl.x0, cl.x1);
        int32_t ix1 = clamp_i((int32_t)llround(sx + swd), cl.x0, cl.x1);
        int32_t iy0 = clamp_i((int32_t)llround(sy), cl.y0, cl.y1);
        int32_t iy1 = clamp_i((int32_t)llround(sy + sht), cl.y0, cl.y1);
        for (int32_t py = iy0; py < iy1; py++) {
            uint8_t *row = ctx->rgba + ((size_t)py * (size_t)ctx->pw + (size_t)ix0) * 4;
            for (int32_t px = ix0; px < ix1; px++) {
                row[0] = (uint8_t)fr; row[1] = (uint8_t)fg; row[2] = (uint8_t)fb; row[3] = 255;
                row += 4;
            }
        }
        return;
    }

    double cx = sx + swd * 0.5;
    double cy = sy + sht * 0.5;
    double hx = swd * 0.5;
    double hy = sht * 0.5;
    double half_sw = stroke_px * 0.5;

    for (int32_t py = minY; py < maxY; py++) {
        double pcy = (double)py + 0.5;
        for (int32_t px = minX; px < maxX; px++) {
            double pcx = (double)px + 0.5;
            double d = sdf_rounded_rect(pcx, pcy, cx, cy, hx, hy, sr_px);
            if (fa > 0.001) {
                double cov = clamp01(0.5 - d);
                if (cov > 0.0) blend_px(ctx, px, py, fr, fg, fb, fa * cov);
            }
            if (sa > 0.001 && stroke_px > 0.0) {
                double sd = fabs(d) - half_sw;
                double scov = clamp01(0.5 - sd);
                if (scov > 0.0) blend_px(ctx, px, py, sr, sg, sb, sa * scov);
            }
        }
    }
}

void sdr_plot_png_circle(
    int64_t h, double cx, double cy, double r,
    int32_t fr, int32_t fg, int32_t fb, double fa,
    int32_t sr, int32_t sg, int32_t sb, double sa, double sw
) {
    sdr_sw_ctx_t *ctx = (sdr_sw_ctx_t *)(uintptr_t)h;
    if (!ctx || r <= 0.0) return;
    double sc = ctx->scale;
    double scx = cx * sc, scy = cy * sc, sr_px = r * sc, sw_px = sw * sc;
    double pad = sr_px + sw_px * 0.5 + 2.0;
    sdr_clip_t cl = ctx->clips[ctx->clip_top];
    int32_t minX = clamp_i((int32_t)floor(scx - pad), cl.x0, cl.x1);
    int32_t maxX = clamp_i((int32_t)ceil(scx + pad), cl.x0, cl.x1);
    int32_t minY = clamp_i((int32_t)floor(scy - pad), cl.y0, cl.y1);
    int32_t maxY = clamp_i((int32_t)ceil(scy + pad), cl.y0, cl.y1);
    double half_sw = sw_px * 0.5;

    for (int32_t py = minY; py < maxY; py++) {
        double dy = ((double)py + 0.5) - scy;
        for (int32_t px = minX; px < maxX; px++) {
            double dx = ((double)px + 0.5) - scx;
            double d = sqrt(dx * dx + dy * dy) - sr_px;
            if (fa > 0.001) {
                double cov = clamp01(0.5 - d);
                if (cov > 0.0) blend_px(ctx, px, py, fr, fg, fb, fa * cov);
            }
            if (sa > 0.001 && sw_px > 0.0) {
                double sd = fabs(d) - half_sw;
                double scov = clamp01(0.5 - sd);
                if (scov > 0.0) blend_px(ctx, px, py, sr, sg, sb, sa * scov);
            }
        }
    }
}

static int dash_visible(double dist, int32_t lineStyle) {
    if (lineStyle == 0) return 1;
    if (lineStyle == 1) {
        double m = fmod(dist, 10.0);
        return m < 6.0;
    }
    if (lineStyle == 2) {
        double m = fmod(dist, 5.0);
        return m < 2.0;
    }
    if (lineStyle == 3) {
        double m = fmod(dist, 14.0);
        return (m < 6.0) || (m >= 9.0 && m < 11.0);
    }
    return 1;
}

static void draw_segment_aa(
    sdr_sw_ctx_t *ctx, double x1, double y1, double x2, double y2,
    int32_t sr, int32_t sg, int32_t sb, double sa, double sw,
    int32_t lineStyle, double distOffset
) {
    if (sa <= 0.001 || sw <= 0.0) return;
    double sc = ctx->scale;
    double ax = x1 * sc, ay = y1 * sc, bx = x2 * sc, by = y2 * sc;
    double half_w = sw * sc * 0.5;
    if (half_w < 0.5) half_w = 0.5;
    double dx = bx - ax, dy = by - ay;
    double len2 = dx * dx + dy * dy;
    double len = sqrt(len2);
    double pad = half_w + 2.0;

    sdr_clip_t cl = ctx->clips[ctx->clip_top];
    int32_t minX = clamp_i((int32_t)floor((ax < bx ? ax : bx) - pad), cl.x0, cl.x1);
    int32_t maxX = clamp_i((int32_t)ceil((ax > bx ? ax : bx) + pad), cl.x0, cl.x1);
    int32_t minY = clamp_i((int32_t)floor((ay < by ? ay : by) - pad), cl.y0, cl.y1);
    int32_t maxY = clamp_i((int32_t)ceil((ay > by ? ay : by) + pad), cl.y0, cl.y1);

    for (int32_t py = minY; py < maxY; py++) {
        double pcy = (double)py + 0.5;
        for (int32_t px = minX; px < maxX; px++) {
            double pcx = (double)px + 0.5;
            double t = (len2 > 1e-9) ? clamp01(((pcx - ax) * dx + (pcy - ay) * dy) / len2) : 0.0;
            if (lineStyle != 0) {
                double along = distOffset + (t * len) / sc;
                if (!dash_visible(along, lineStyle)) continue;
            }
            double qx = ax + t * dx, qy = ay + t * dy;
            double dist = sqrt((pcx - qx) * (pcx - qx) + (pcy - qy) * (pcy - qy));
            double cov = clamp01(half_w + 0.5 - dist);
            if (cov > 0.0) blend_px(ctx, px, py, sr, sg, sb, sa * cov);
        }
    }
}

void sdr_plot_png_line(
    int64_t h, double x1, double y1, double x2, double y2,
    int32_t sr, int32_t sg, int32_t sb, double sa, double sw, int32_t lineStyle
) {
    sdr_sw_ctx_t *ctx = (sdr_sw_ctx_t *)(uintptr_t)h;
    if (!ctx) return;
    draw_segment_aa(ctx, x1, y1, x2, y2, sr, sg, sb, sa, sw, lineStyle, 0.0);
}

void sdr_plot_png_path_begin(int64_t h) {
    sdr_sw_ctx_t *ctx = (sdr_sw_ctx_t *)(uintptr_t)h;
    if (!ctx) return;
    ctx->pts_len = 0;
}

static void push_pt(sdr_sw_ctx_t *ctx, double x, double y) {
    if (ctx->pts_len >= ctx->pts_cap) {
        size_t ncap = ctx->pts_cap == 0 ? 64 : ctx->pts_cap * 2;
        sdr_pt_t *np = (sdr_pt_t *)realloc(ctx->pts, ncap * sizeof(sdr_pt_t));
        if (!np) return;
        ctx->pts = np;
        ctx->pts_cap = ncap;
    }
    ctx->pts[ctx->pts_len].x = x;
    ctx->pts[ctx->pts_len].y = y;
    ctx->pts_len++;
}

void sdr_plot_png_path_move(int64_t h, double x, double y) {
    sdr_sw_ctx_t *ctx = (sdr_sw_ctx_t *)(uintptr_t)h;
    if (!ctx) return;
    push_pt(ctx, x, y);
}

void sdr_plot_png_path_line(int64_t h, double x, double y) {
    sdr_sw_ctx_t *ctx = (sdr_sw_ctx_t *)(uintptr_t)h;
    if (!ctx) return;
    push_pt(ctx, x, y);
}

void sdr_plot_png_path_stroke(
    int64_t h, int32_t sr, int32_t sg, int32_t sb, double sa, double sw, int32_t lineStyle
) {
    sdr_sw_ctx_t *ctx = (sdr_sw_ctx_t *)(uintptr_t)h;
    if (!ctx || ctx->pts_len < 2) return;
    double acc = 0.0;
    for (size_t i = 0; i + 1 < ctx->pts_len; i++) {
        double x1 = ctx->pts[i].x, y1 = ctx->pts[i].y;
        double x2 = ctx->pts[i + 1].x, y2 = ctx->pts[i + 1].y;
        draw_segment_aa(ctx, x1, y1, x2, y2, sr, sg, sb, sa, sw, lineStyle, acc);
        acc += sqrt((x2 - x1) * (x2 - x1) + (y2 - y1) * (y2 - y1));
    }
}

static int cmp_double(const void *a, const void *b) {
    double da = *(const double *)a;
    double db = *(const double *)b;
    return (da < db) ? -1 : (da > db ? 1 : 0);
}

void sdr_plot_png_path_fill_stroke(
    int64_t h,
    int32_t fr, int32_t fg, int32_t fb, double fa,
    int32_t sr, int32_t sg, int32_t sb, double sa, double sw
) {
    sdr_sw_ctx_t *ctx = (sdr_sw_ctx_t *)(uintptr_t)h;
    if (!ctx || ctx->pts_len < 3) return;
    double sc = ctx->scale;
    size_t n = ctx->pts_len;

    if (fa > 0.001) {
        double minY_f = ctx->pts[0].y * sc, maxY_f = minY_f;
        for (size_t i = 1; i < n; i++) {
            double yy = ctx->pts[i].y * sc;
            if (yy < minY_f) minY_f = yy;
            if (yy > maxY_f) maxY_f = yy;
        }
        sdr_clip_t cl = ctx->clips[ctx->clip_top];
        int32_t minY = clamp_i((int32_t)floor(minY_f), cl.y0, cl.y1);
        int32_t maxY = clamp_i((int32_t)ceil(maxY_f), cl.y0, cl.y1);
        double *xs = (double *)malloc(n * sizeof(double));
        float *covRow = (float *)malloc((size_t)ctx->pw * sizeof(float));
        if (xs && covRow) {
            for (int32_t py = minY; py < maxY; py++) {
                memset(covRow, 0, (size_t)ctx->pw * sizeof(float));
                // 4x vertical supersampling
                for (int sub = 0; sub < 4; sub++) {
                    double sy = (double)py + (sub + 0.5) * 0.25;
                    size_t cnt = 0;
                    for (size_t i = 0; i < n; i++) {
                        size_t j = (i + 1) % n;
                        double y1 = ctx->pts[i].y * sc, y2 = ctx->pts[j].y * sc;
                        if ((y1 <= sy && y2 > sy) || (y2 <= sy && y1 > sy)) {
                            double x1 = ctx->pts[i].x * sc, x2 = ctx->pts[j].x * sc;
                            xs[cnt++] = x1 + (sy - y1) * (x2 - x1) / (y2 - y1);
                        }
                    }
                    if (cnt < 2) continue;
                    qsort(xs, cnt, sizeof(double), cmp_double);
                    for (size_t k = 0; k + 1 < cnt; k += 2) {
                        int32_t x0 = clamp_i((int32_t)floor(xs[k]), cl.x0, cl.x1);
                        int32_t x1 = clamp_i((int32_t)ceil(xs[k + 1]), cl.x0, cl.x1);
                        for (int32_t px = x0; px < x1; px++) {
                            double left = (double)px;
                            double right = left + 1.0;
                            double ov = (xs[k + 1] < right ? xs[k + 1] : right) - (xs[k] > left ? xs[k] : left);
                            if (ov > 0.0) covRow[px] += (float)(ov * 0.25);
                        }
                    }
                }
                for (int32_t px = cl.x0; px < cl.x1; px++) {
                    if (covRow[px] > 0.001f) {
                        blend_px(ctx, px, py, fr, fg, fb, fa * clamp01((double)covRow[px]));
                    }
                }
            }
        }
        free(xs);
        free(covRow);
    }

    if (sa > 0.001 && sw > 0.0) {
        for (size_t i = 0; i < n; i++) {
            size_t j = (i + 1) % n;
            draw_segment_aa(ctx, ctx->pts[i].x, ctx->pts[i].y, ctx->pts[j].x, ctx->pts[j].y,
                            sr, sg, sb, sa, sw, 0, 0.0);
        }
    }
}

// Clean 5x7 ASCII bitmap font (32..126, 5 columns x 7 rows packed as 7 bytes, bit 4..0)
static const uint8_t FONT5X7[95][7] = {
    {0x00,0x00,0x00,0x00,0x00,0x00,0x00}, // ' '
    {0x04,0x04,0x04,0x04,0x04,0x00,0x04}, // '!'
    {0x0A,0x0A,0x00,0x00,0x00,0x00,0x00}, // '"'
    {0x0A,0x1F,0x0A,0x0A,0x1F,0x0A,0x00}, // '#'
    {0x04,0x0F,0x14,0x0E,0x05,0x1E,0x04}, // '$'
    {0x18,0x19,0x02,0x04,0x08,0x13,0x03}, // '%'
    {0x08,0x14,0x14,0x08,0x15,0x12,0x0D}, // '&'
    {0x04,0x04,0x00,0x00,0x00,0x00,0x00}, // '''
    {0x02,0x04,0x08,0x08,0x08,0x04,0x02}, // '('
    {0x08,0x04,0x02,0x02,0x02,0x04,0x08}, // ')'
    {0x00,0x0A,0x04,0x1F,0x04,0x0A,0x00}, // '*'
    {0x00,0x04,0x04,0x1F,0x04,0x04,0x00}, // '+'
    {0x00,0x00,0x00,0x00,0x04,0x04,0x08}, // ','
    {0x00,0x00,0x00,0x1F,0x00,0x00,0x00}, // '-'
    {0x00,0x00,0x00,0x00,0x00,0x06,0x06}, // '.'
    {0x01,0x02,0x02,0x04,0x08,0x08,0x10}, // '/'
    {0x0E,0x11,0x13,0x15,0x19,0x11,0x0E}, // '0'
    {0x04,0x0C,0x04,0x04,0x04,0x04,0x0E}, // '1'
    {0x0E,0x11,0x01,0x06,0x08,0x10,0x1F}, // '2'
    {0x1F,0x02,0x04,0x06,0x01,0x11,0x0E}, // '3'
    {0x02,0x06,0x0A,0x12,0x1F,0x02,0x02}, // '4'
    {0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E}, // '5'
    {0x06,0x08,0x10,0x1E,0x11,0x11,0x0E}, // '6'
    {0x1F,0x01,0x02,0x04,0x08,0x08,0x08}, // '7'
    {0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E}, // '8'
    {0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C}, // '9'
    {0x00,0x06,0x06,0x00,0x06,0x06,0x00}, // ':'
    {0x00,0x06,0x06,0x00,0x06,0x04,0x08}, // ';'
    {0x02,0x04,0x08,0x10,0x08,0x04,0x02}, // '<'
    {0x00,0x00,0x1F,0x00,0x1F,0x00,0x00}, // '='
    {0x08,0x04,0x02,0x01,0x02,0x04,0x08}, // '>'
    {0x0E,0x11,0x02,0x04,0x04,0x00,0x04}, // '?'
    {0x0E,0x11,0x17,0x15,0x17,0x10,0x0E}, // '@'
    {0x0E,0x11,0x11,0x1F,0x11,0x11,0x11}, // 'A'
    {0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E}, // 'B'
    {0x0E,0x11,0x10,0x10,0x10,0x11,0x0E}, // 'C'
    {0x1C,0x12,0x11,0x11,0x11,0x12,0x1C}, // 'D'
    {0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F}, // 'E'
    {0x1F,0x10,0x10,0x1E,0x10,0x10,0x10}, // 'F'
    {0x0E,0x11,0x10,0x17,0x11,0x11,0x0F}, // 'G'
    {0x11,0x11,0x11,0x1F,0x11,0x11,0x11}, // 'H'
    {0x0E,0x04,0x04,0x04,0x04,0x04,0x0E}, // 'I'
    {0x07,0x02,0x02,0x02,0x02,0x12,0x0C}, // 'J'
    {0x11,0x12,0x14,0x18,0x14,0x12,0x11}, // 'K'
    {0x10,0x10,0x10,0x10,0x10,0x10,0x1F}, // 'L'
    {0x11,0x1B,0x15,0x15,0x11,0x11,0x11}, // 'M'
    {0x11,0x19,0x15,0x13,0x11,0x11,0x11}, // 'N'
    {0x0E,0x11,0x11,0x11,0x11,0x11,0x0E}, // 'O'
    {0x1E,0x11,0x11,0x1E,0x10,0x10,0x10}, // 'P'
    {0x0E,0x11,0x11,0x11,0x15,0x12,0x0D}, // 'Q'
    {0x1E,0x11,0x11,0x1E,0x14,0x12,0x11}, // 'R'
    {0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E}, // 'S'
    {0x1F,0x04,0x04,0x04,0x04,0x04,0x04}, // 'T'
    {0x11,0x11,0x11,0x11,0x11,0x11,0x0E}, // 'U'
    {0x11,0x11,0x11,0x11,0x11,0x0A,0x04}, // 'V'
    {0x11,0x11,0x11,0x15,0x15,0x1B,0x11}, // 'W'
    {0x11,0x11,0x0A,0x04,0x0A,0x11,0x11}, // 'X'
    {0x11,0x11,0x0A,0x04,0x04,0x04,0x04}, // 'Y'
    {0x1F,0x01,0x02,0x04,0x08,0x10,0x1F}, // 'Z'
    {0x0E,0x08,0x08,0x08,0x08,0x08,0x0E}, // '['
    {0x10,0x08,0x08,0x04,0x02,0x02,0x01}, // '\'
    {0x0E,0x02,0x02,0x02,0x02,0x02,0x0E}, // ']'
    {0x04,0x0A,0x11,0x00,0x00,0x00,0x00}, // '^'
    {0x00,0x00,0x00,0x00,0x00,0x00,0x1F}, // '_'
    {0x08,0x04,0x00,0x00,0x00,0x00,0x00}, // '`'
    {0x00,0x00,0x0E,0x01,0x0F,0x11,0x0F}, // 'a'
    {0x10,0x10,0x1E,0x11,0x11,0x11,0x1E}, // 'b'
    {0x00,0x00,0x0E,0x10,0x10,0x11,0x0E}, // 'c'
    {0x01,0x01,0x0F,0x11,0x11,0x11,0x0F}, // 'd'
    {0x00,0x00,0x0E,0x11,0x1F,0x10,0x0E}, // 'e'
    {0x06,0x08,0x1C,0x08,0x08,0x08,0x08}, // 'f'
    {0x00,0x00,0x0F,0x11,0x0F,0x01,0x0E}, // 'g'
    {0x10,0x10,0x1E,0x11,0x11,0x11,0x11}, // 'h'
    {0x04,0x00,0x0C,0x04,0x04,0x04,0x0E}, // 'i'
    {0x02,0x00,0x06,0x02,0x02,0x12,0x0C}, // 'j'
    {0x10,0x10,0x12,0x14,0x18,0x14,0x12}, // 'k'
    {0x0C,0x04,0x04,0x04,0x04,0x04,0x0E}, // 'l'
    {0x00,0x00,0x1A,0x15,0x15,0x15,0x11}, // 'm'
    {0x00,0x00,0x1E,0x11,0x11,0x11,0x11}, // 'n'
    {0x00,0x00,0x0E,0x11,0x11,0x11,0x0E}, // 'o'
    {0x00,0x00,0x1E,0x11,0x1E,0x10,0x10}, // 'p'
    {0x00,0x00,0x0F,0x11,0x0F,0x01,0x01}, // 'q'
    {0x00,0x00,0x16,0x19,0x10,0x10,0x10}, // 'r'
    {0x00,0x00,0x0F,0x10,0x0E,0x01,0x1E}, // 's'
    {0x08,0x08,0x1C,0x08,0x08,0x09,0x06}, // 't'
    {0x00,0x00,0x11,0x11,0x11,0x13,0x0D}, // 'u'
    {0x00,0x00,0x11,0x11,0x11,0x0A,0x04}, // 'v'
    {0x00,0x00,0x11,0x11,0x15,0x15,0x0A}, // 'w'
    {0x00,0x00,0x11,0x0A,0x04,0x0A,0x11}, // 'x'
    {0x00,0x00,0x11,0x11,0x0F,0x01,0x0E}, // 'y'
    {0x00,0x00,0x1F,0x02,0x04,0x08,0x1F}, // 'z'
    {0x02,0x04,0x04,0x08,0x04,0x04,0x02}, // '{'
    {0x04,0x04,0x04,0x04,0x04,0x04,0x04}, // '|'
    {0x08,0x04,0x04,0x02,0x04,0x04,0x08}, // '}'
    {0x00,0x08,0x15,0x02,0x00,0x00,0x00}, // '~'
};

static double sample_glyph(int ch, double gx, double gy, int bold) {
    if (ch < 32 || ch > 126) ch = '?';
    int idx = ch - 32;
    int ix = (int)floor(gx);
    int iy = (int)floor(gy);
    double fx = gx - ix, fy = gy - iy;
    double acc = 0.0;
    for (int dy = 0; dy <= 1; dy++) {
        double wy = dy == 0 ? (1.0 - fy) : fy;
        int ry = iy + dy;
        if (ry < 0 || ry >= 7) continue;
        uint8_t row = FONT5X7[idx][ry];
        for (int dx = 0; dx <= 1; dx++) {
            double wx = dx == 0 ? (1.0 - fx) : fx;
            int rx = ix + dx;
            if (rx < 0 || rx >= 5) continue;
            int on = (row >> (4 - rx)) & 1;
            if (!on && bold && rx > 0) on = (row >> (4 - (rx - 1))) & 1;
            if (on) acc += wx * wy;
        }
    }
    return clamp01(acc * 1.25);
}

void sdr_plot_png_text(
    int64_t h, double x, double y, const char *text,
    double size, int32_t bold,
    int32_t r, int32_t g, int32_t b, double a,
    int32_t anchor, double rotateDeg
) {
    sdr_sw_ctx_t *ctx = (sdr_sw_ctx_t *)(uintptr_t)h;
    if (!ctx || !text || text[0] == '\0' || a <= 0.001 || size <= 1.0) return;
    size_t len = strlen(text);
    double sc = ctx->scale;
    double cellH = size * 0.86;
    double cellW = cellH * (5.0 / 7.0);
    double adv = cellW * 1.22;
    double totalW = (double)len * adv;
    double dx0 = 0.0;
    if (anchor == 1) dx0 = -totalW * 0.5;
    else if (anchor == 2) dx0 = -totalW;
    double dy0 = -cellH * 0.5;

    double rad = rotateDeg * M_PI / 180.0;
    double cs = cos(rad), sn = sin(rad);

    // Bounding box of rotated text in pixel coordinates
    double corners[4][2] = {
        {dx0, dy0}, {dx0 + totalW, dy0},
        {dx0 + totalW, dy0 + cellH}, {dx0, dy0 + cellH}
    };
    double bx0 = 1e9, by0 = 1e9, bx1 = -1e9, by1 = -1e9;
    for (int i = 0; i < 4; i++) {
        double rx = (x + corners[i][0] * cs - corners[i][1] * sn) * sc;
        double ry = (y + corners[i][0] * sn + corners[i][1] * cs) * sc;
        if (rx < bx0) bx0 = rx;
        if (ry < by0) by0 = ry;
        if (rx > bx1) bx1 = rx;
        if (ry > by1) by1 = ry;
    }
    sdr_clip_t cl = ctx->clips[ctx->clip_top];
    int32_t minX = clamp_i((int32_t)floor(bx0 - 1.0), cl.x0, cl.x1);
    int32_t maxX = clamp_i((int32_t)ceil(bx1 + 1.0), cl.x0, cl.x1);
    int32_t minY = clamp_i((int32_t)floor(by0 - 1.0), cl.y0, cl.y1);
    int32_t maxY = clamp_i((int32_t)ceil(by1 + 1.0), cl.y0, cl.y1);

    for (int32_t py = minY; py < maxY; py++) {
        double wy = ((double)py + 0.5) / sc - y;
        for (int32_t px = minX; px < maxX; px++) {
            double wx = ((double)px + 0.5) / sc - x;
            // Inverse rotate to local text space
            double lx = wx * cs + wy * sn - dx0;
            double ly = -wx * sn + wy * cs - dy0;
            if (lx < 0.0 || lx >= totalW || ly < 0.0 || ly >= cellH) continue;
            size_t ci = (size_t)(lx / adv);
            if (ci >= len) continue;
            double in_x = lx - (double)ci * adv;
            if (in_x > cellW) continue;
            double gx = (in_x / cellW) * 5.0 - 0.5;
            double gy = (ly / cellH) * 7.0 - 0.5;
            double cov = sample_glyph((unsigned char)text[ci], gx, gy, bold);
            if (cov > 0.01) blend_px(ctx, px, py, r, g, b, a * cov);
        }
    }
}

void sdr_plot_png_clip_push(int64_t h, double x, double y, double w, double hgt) {
    sdr_sw_ctx_t *ctx = (sdr_sw_ctx_t *)(uintptr_t)h;
    if (!ctx || ctx->clip_top >= 31) return;
    sdr_clip_t prev = ctx->clips[ctx->clip_top];
    double sc = ctx->scale;
    sdr_clip_t next;
    next.x0 = clamp_i((int32_t)floor(x * sc), prev.x0, prev.x1);
    next.y0 = clamp_i((int32_t)floor(y * sc), prev.y0, prev.y1);
    next.x1 = clamp_i((int32_t)ceil((x + w) * sc), prev.x0, prev.x1);
    next.y1 = clamp_i((int32_t)ceil((y + hgt) * sc), prev.y0, prev.y1);
    ctx->clip_top++;
    ctx->clips[ctx->clip_top] = next;
}

void sdr_plot_png_clip_pop(int64_t h) {
    sdr_sw_ctx_t *ctx = (sdr_sw_ctx_t *)(uintptr_t)h;
    if (!ctx || ctx->clip_top <= 0) return;
    ctx->clip_top--;
}

// ---- Standards-Compliant Zero-Dependency PNG Encoder ----

static uint32_t crc32_update(uint32_t crc, const uint8_t *buf, size_t len) {
    uint32_t c = crc ^ 0xffffffffu;
    for (size_t i = 0; i < len; i++) {
        c ^= buf[i];
        for (int k = 0; k < 8; k++) {
            c = (c & 1u) ? (0xedb88320u ^ (c >> 1)) : (c >> 1);
        }
    }
    return c ^ 0xffffffffu;
}

static void write_be32(FILE *f, uint32_t v) {
    uint8_t b[4] = {(uint8_t)(v >> 24), (uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v};
    fwrite(b, 1, 4, f);
}

static int write_chunk(FILE *f, const char type[4], const uint8_t *payload, size_t len) {
    write_be32(f, (uint32_t)len);
    fwrite(type, 1, 4, f);
    if (len > 0) fwrite(payload, 1, len, f);
    uint32_t crc = crc32_update(0, (const uint8_t *)type, 4);
    if (len > 0) crc = crc32_update(crc, payload, len);
    write_be32(f, crc);
    return ferror(f) ? -1 : 0;
}

int32_t sdr_plot_png_save(int64_t h, const char *path) {
    sdr_sw_ctx_t *ctx = (sdr_sw_ctx_t *)(uintptr_t)h;
    if (!ctx || !path) return -1;
    FILE *f = fopen(path, "wb");
    if (!f) return -1;

    static const uint8_t sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    fwrite(sig, 1, 8, f);

    uint8_t ihdr[13];
    ihdr[0] = (uint8_t)(ctx->pw >> 24); ihdr[1] = (uint8_t)(ctx->pw >> 16);
    ihdr[2] = (uint8_t)(ctx->pw >> 8);  ihdr[3] = (uint8_t)ctx->pw;
    ihdr[4] = (uint8_t)(ctx->ph >> 24); ihdr[5] = (uint8_t)(ctx->ph >> 16);
    ihdr[6] = (uint8_t)(ctx->ph >> 8);  ihdr[7] = (uint8_t)ctx->ph;
    ihdr[8] = 8; // bit depth
    ihdr[9] = 6; // RGBA
    ihdr[10] = 0; ihdr[11] = 0; ihdr[12] = 0;
    if (write_chunk(f, "IHDR", ihdr, 13) != 0) { fclose(f); return -1; }

    // Build raw filtered scanlines (filter=0 per row) wrapped in stored zlib blocks
    size_t rowBytes = (size_t)ctx->pw * 4 + 1;
    size_t rawTotal = rowBytes * (size_t)ctx->ph;
    size_t maxBlock = 65535;
    size_t nBlocks = (rawTotal + maxBlock - 1) / maxBlock;
    size_t zlibLen = 2 + rawTotal + nBlocks * 5 + 4;
    uint8_t *zbuf = (uint8_t *)malloc(zlibLen);
    if (!zbuf) { fclose(f); return -1; }

    size_t zp = 0;
    zbuf[zp++] = 0x78;
    zbuf[zp++] = 0x01;

    uint32_t s1 = 1, s2 = 0;
    size_t rawPos = 0;
    uint8_t *rawImg = (uint8_t *)malloc(rawTotal);
    if (!rawImg) { free(zbuf); fclose(f); return -1; }
    for (int32_t y = 0; y < ctx->ph; y++) {
        uint8_t *dst = rawImg + (size_t)y * rowBytes;
        dst[0] = 0;
        memcpy(dst + 1, ctx->rgba + ((size_t)y * (size_t)ctx->pw) * 4, (size_t)ctx->pw * 4);
    }
    for (size_t i = 0; i < rawTotal; i++) {
        s1 = (s1 + rawImg[i]) % 65521u;
        s2 = (s2 + s1) % 65521u;
    }
    while (rawPos < rawTotal) {
        size_t chunk = rawTotal - rawPos;
        if (chunk > maxBlock) chunk = maxBlock;
        uint8_t finalFlag = (rawPos + chunk >= rawTotal) ? 1 : 0;
        uint16_t len16 = (uint16_t)chunk;
        uint16_t nlen16 = (uint16_t)(~len16);
        zbuf[zp++] = finalFlag;
        zbuf[zp++] = (uint8_t)(len16 & 0xff);
        zbuf[zp++] = (uint8_t)(len16 >> 8);
        zbuf[zp++] = (uint8_t)(nlen16 & 0xff);
        zbuf[zp++] = (uint8_t)(nlen16 >> 8);
        memcpy(zbuf + zp, rawImg + rawPos, chunk);
        zp += chunk;
        rawPos += chunk;
    }
    uint32_t adler = (s2 << 16) | s1;
    zbuf[zp++] = (uint8_t)(adler >> 24);
    zbuf[zp++] = (uint8_t)(adler >> 16);
    zbuf[zp++] = (uint8_t)(adler >> 8);
    zbuf[zp++] = (uint8_t)adler;

    int rc = write_chunk(f, "IDAT", zbuf, zp);
    free(rawImg);
    free(zbuf);
    if (rc == 0) rc = write_chunk(f, "IEND", NULL, 0);
    fclose(f);
    return rc == 0 ? 0 : -1;
}

void sdr_plot_png_free(int64_t h) {
    sdr_sw_ctx_t *ctx = (sdr_sw_ctx_t *)(uintptr_t)h;
    if (!ctx) return;
    free(ctx->pts);
    free(ctx->rgba);
    free(ctx);
}
