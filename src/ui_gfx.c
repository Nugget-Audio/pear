#include "ui_gfx.h"
#include "innilib.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <unistd.h>
#include <fcntl.h>
#include <time.h>
#include <sys/stat.h>
#include <sys/mman.h>

#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"

#include "stb_image.h"

#define NANOSVG_IMPLEMENTATION
#include "nanosvg.h"

#define NANOSVGRAST_IMPLEMENTATION
#include "nanosvgrast.h"

static uint32_t fb[UI_W * UI_H];
static int g_clip_x0 = 0;
static int g_clip_x1 = UI_W;
static int g_clip_y0 = 0;
static int g_clip_y1 = UI_H;

static bool     g_marquee_active = false;
static bool     g_marquee_overflowed = false;
static uint64_t g_marquee_reset_ms = 0;

static uint64_t gfx_mnow_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)ts.tv_nsec / 1000000ULL;
}

void gfx_marquee_begin_frame(void) { g_marquee_overflowed = false; g_marquee_active = false; }
void gfx_marquee_reset(void)       { g_marquee_reset_ms = gfx_mnow_ms(); }
void gfx_set_marquee_active(bool a){ g_marquee_active = a; }
bool gfx_marquee_needs_redraw(void){ return g_marquee_overflowed; }

void gfx_set_clip_y(int y0, int y1)
{
    g_clip_y0 = y0 < 0 ? 0 : y0;
    g_clip_y1 = y1 > UI_H ? UI_H : y1;
}

void gfx_reset_clip(void)
{
    g_clip_x0 = 0;
    g_clip_x1 = UI_W;
    g_clip_y0 = 0;
    g_clip_y1 = UI_H;
}

/* Authentic iPod Classic 7G palette */
static const struct ui_palette k_pal_light = {
    .bg           = 0xFFFFFFFFU,
    .surface      = 0xFFE6E8ECU,
    .surface_hi   = 0xFFD4D6DAU,
    .border       = 0xFFDEDFDEU,
    .border_hi    = 0xFF3186D6U,
    .accent       = 0xFF3186D6U,
    .accent_text  = 0xFFFFFFFFU,
    .accent_soft  = 0xFFE6E8ECU,
    .sel_bg       = 0xFF3186D6U,
    .sel_text     = 0xFFFFFFFFU,
    .modal_bg     = 0xFFF7F8FAU,
    .modal_hi     = 0xFFE6E8ECU,
    .modal_border = 0xFF8C8E8CU,
    .text         = 0xFF000000U,
    .text_dim     = 0xFF6B6D6BU,
    .text_muted   = 0xFF8A8D8AU,
    .success      = 0xFF548F29U,
    .warn         = 0xFFD97706U,
    .danger       = 0xFF992D16U,
    .key_bg       = 0xFFE6E8ECU,
    .switch_icon  = 0xFFFFFFFFU,
};

static const struct ui_palette k_pal_dark = {
    .bg           = 0xFFFFFFFFU,
    .surface      = 0xFFE6E8ECU,
    .surface_hi   = 0xFFD4D6DAU,
    .border       = 0xFFDEDFDEU,
    .border_hi    = 0xFF3186D6U,
    .accent       = 0xFF3186D6U,
    .accent_text  = 0xFFFFFFFFU,
    .accent_soft  = 0xFFE6E8ECU,
    .sel_bg       = 0xFF3186D6U,
    .sel_text     = 0xFFFFFFFFU,
    .modal_bg     = 0xFFF7F8FAU,
    .modal_hi     = 0xFFE6E8ECU,
    .modal_border = 0xFF8C8E8CU,
    .text         = 0xFF000000U,
    .text_dim     = 0xFF6B6D6BU,
    .text_muted   = 0xFF8A8D8AU,
    .success      = 0xFF548F29U,
    .warn         = 0xFFD97706U,
    .danger       = 0xFF992D16U,
    .key_bg       = 0xFFE6E8ECU,
    .switch_icon  = 0xFFFFFFFFU,
};

/* Wallpaper glass palettes: colorless 50% surfaces, 100% opaque selection,
 * colorful full-opacity accents/switches, and 100% opaque modals/toasts */
static const struct ui_palette k_pal_glass_light = {
    .bg           = 0xFF000000U,
    .surface      = 0x80FFFFFFU,
    .surface_hi   = 0x99E4E4E7U,
    .border       = 0x80FFFFFFU,
    .border_hi    = 0xCC18181BU,
    .accent       = 0xFFE8B6FBU,
    .accent_text  = 0xFF3E2F42U,
    .accent_soft  = 0x80E4E4E7U,
    .sel_bg       = 0xFFFFFFFFU,
    .sel_text     = 0xFF09090BU,
    .modal_bg     = 0xFFF4F4F5U,
    .modal_hi     = 0xFFE4E4E7U,
    .modal_border = 0xFFA1A1AAU,
    .text         = 0xFF09090BU,
    .text_dim     = 0xFF27272AU,
    .text_muted   = 0xFF3F3F46U,
    .success      = 0xFF69E484U,
    .warn         = 0xFFF9D4B7U,
    .danger       = 0xFFE11D48U,
    .key_bg       = 0xFFFFFFFFU,
    .switch_icon  = 0xFF303F42U,
};

static const struct ui_palette k_pal_glass_dark = {
    .bg           = 0xFF000000U,
    .surface      = 0x8018181BU,
    .surface_hi   = 0x993F3F46U,
    .border       = 0x80A1A1AAU,
    .border_hi    = 0xCCFFFFFFU,
    .accent       = 0xFF9C7BA8U,
    .accent_text  = 0xFFFADFFFU,
    .accent_soft  = 0x803F3F46U,
    .sel_bg       = 0xFF3F3F46U,
    .sel_text     = 0xFFFFFFFFU,
    .modal_bg     = 0xFF18181BU,
    .modal_hi     = 0xFF27272AU,
    .modal_border = 0xFF71717AU,
    .text         = 0xFFFFFFFFU,
    .text_dim     = 0xFFE4E4E7U,
    .text_muted   = 0xFFD4D4D8U,
    .success      = 0xFF6BB37AU,
    .warn         = 0xFFB3846BU,
    .danger       = 0xFFF43F5EU,
    .key_bg       = 0xFF27272AU,
    .switch_icon  = 0xFFFFFFFFU,
};

const struct ui_palette *g_pal = &k_pal_light;
static struct ui_palette g_dyn_pal;
static bool g_dark_enabled = false;
static bool g_text_shadow = false;
static uint32_t *g_wp_sharp = NULL;
static uint32_t *g_wp_blur = NULL;
static uint32_t *g_wp_prev_sharp = NULL;
static uint32_t *g_wp_prev_blur = NULL;
static uint64_t  g_wp_fade_start_ms = 0;
static bool      g_wp_fade_active = false;
static bool      g_wp_is_unblurred = false;
static uint32_t  g_wp_fade_fa = 256;
static float     g_wp_hue_prev = 283.0f;
static float     g_wp_hue_curr = 283.0f;
static float     g_wp_hue_target = 283.0f;
static uint32_t  g_rgb565_lut[65536];
static bool      g_rgb565_lut_ready = false;

static void init_rgb565_lut(void)
{
    if (g_rgb565_lut_ready) return;
    for (uint32_t p = 0; p < 65536; p++) {
        uint32_t r5 = (p >> 11) & 0x1F;
        uint32_t g6 = (p >> 5)  & 0x3F;
        uint32_t b5 = p         & 0x1F;
        uint32_t r8 = (r5 << 3) | (r5 >> 2);
        uint32_t g8 = (g6 << 2) | (g6 >> 4);
        uint32_t b8 = (b5 << 3) | (b5 >> 2);
        g_rgb565_lut[p] = 0xFF000000U | (r8 << 16) | (g8 << 8) | b8;
    }
    g_rgb565_lut_ready = true;
}

static uint32_t shift_color_hue(uint32_t col, float hue_deg)
{
    uint32_t a = col & 0xFF000000U;
    float r = (float)((col >> 16) & 0xFF) / 255.0f;
    float g = (float)((col >> 8)  & 0xFF) / 255.0f;
    float b = (float)(col & 0xFF)         / 255.0f;
    float mx = fmaxf(r, fmaxf(g, b));
    float mn = fminf(r, fminf(g, b));
    float l = (mx + mn) * 0.5f;
    float d = mx - mn;
    if (d < 0.001f) return col;
    float s = (l > 0.5f) ? (d / (2.0f - mx - mn)) : (d / (mx + mn));

    float h = fmodf(hue_deg, 360.0f);
    if (h < 0.0f) h += 360.0f;
    float c = (1.0f - fabsf(2.0f * l - 1.0f)) * s;
    float x = c * (1.0f - fabsf(fmodf(h / 60.0f, 2.0f) - 1.0f));
    float m = l - c * 0.5f;
    float rr = 0, gg = 0, bb = 0;
    if (h < 60.0f)       { rr = c; gg = x; }
    else if (h < 120.0f) { rr = x; gg = c; }
    else if (h < 180.0f) { gg = c; bb = x; }
    else if (h < 240.0f) { gg = x; bb = c; }
    else if (h < 300.0f) { rr = x; bb = c; }
    else                 { rr = c; bb = x; }

    uint32_t r8 = (uint32_t)fminf(255.0f, fmaxf(0.0f, roundf((rr + m) * 255.0f)));
    uint32_t g8 = (uint32_t)fminf(255.0f, fmaxf(0.0f, roundf((gg + m) * 255.0f)));
    uint32_t b8 = (uint32_t)fminf(255.0f, fmaxf(0.0f, roundf((bb + m) * 255.0f)));
    return a | (r8 << 16) | (g8 << 8) | b8;
}

static float extract_wallpaper_hue(const uint32_t *sharp)
{
    if (!sharp) return 283.0f;
    double sum_cos = 0.0, sum_sin = 0.0, total_w = 0.0;
    for (int y = 0; y < UI_H; y += 6) {
        const uint32_t *row = sharp + y * UI_W;
        for (int x = 0; x < UI_W; x += 6) {
            uint32_t p = row[x];
            int r = (int)((p >> 16) & 0xFF);
            int g = (int)((p >> 8)  & 0xFF);
            int b = (int)(p & 0xFF);
            int mx = r > g ? (r > b ? r : b) : (g > b ? g : b);
            int mn = r < g ? (r < b ? r : b) : (g < b ? g : b);
            int d = mx - mn;
            if (d < 20 || mx < 24) continue;
            float h;
            if (mx == r)      h = 60.0f * (float)(g - b) / (float)d;
            else if (mx == g) h = 60.0f * (2.0f + (float)(b - r) / (float)d);
            else              h = 60.0f * (4.0f + (float)(r - g) / (float)d);
            if (h < 0.0f) h += 360.0f;
            double rad = (double)h * (3.14159265358979 / 180.0);
            double w = (double)d * (double)d / (double)mx;
            sum_cos += cos(rad) * w;
            sum_sin += sin(rad) * w;
            total_w += w;
        }
    }
    if (total_w < 1.0) return 283.0f;
    double deg = atan2(sum_sin, sum_cos) * (180.0 / 3.14159265358979);
    if (deg < 0.0) deg += 360.0;
    return (float)deg;
}

static uint64_t wp_now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)ts.tv_nsec / 1000000ULL;
}

static const struct ui_palette k_pal_light_hc = {
    .bg           = 0xFFFFFFFFU,
    .surface      = 0xFFFFFFFFU,
    .surface_hi   = 0xFFE5E7EBU,
    .border       = 0xFF000000U,
    .border_hi    = 0xFF000000U,
    .accent       = 0xFF000000U,
    .accent_text  = 0xFFFFFFFFU,
    .accent_soft  = 0xFFE5E7EBU,
    .sel_bg       = 0xFFFDE047U,
    .sel_text     = 0xFF000000U,
    .modal_bg     = 0xFFFFFFFFU,
    .modal_hi     = 0xFFE5E7EBU,
    .modal_border = 0xFF000000U,
    .text         = 0xFF000000U,
    .text_dim     = 0xFF111827U,
    .text_muted   = 0xFF1F2937U,
    .success      = 0xFF15803DU,
    .warn         = 0xFFB45309U,
    .danger       = 0xFFB91C1CU,
    .key_bg       = 0xFFFFFFFFU,
    .switch_icon  = 0xFFFFFFFFU,
};

static const struct ui_palette k_pal_dark_hc = {
    .bg           = 0xFF000000U,
    .surface      = 0xFF000000U,
    .surface_hi   = 0xFF1F2937U,
    .border       = 0xFFFFFFFFU,
    .border_hi    = 0xFFFFFF00U,
    .accent       = 0xFFFFFF00U,
    .accent_text  = 0xFF000000U,
    .accent_soft  = 0xFF1F2937U,
    .sel_bg       = 0xFF1D4ED8U,
    .sel_text     = 0xFFFFFFFFU,
    .modal_bg     = 0xFF000000U,
    .modal_hi     = 0xFF1F2937U,
    .modal_border = 0xFFFFFFFFU,
    .text         = 0xFFFFFFFFU,
    .text_dim     = 0xFFF3F4F6U,
    .text_muted   = 0xFFE5E7EBU,
    .success      = 0xFF22C55EU,
    .warn         = 0xFFF59E0BU,
    .danger       = 0xFFEF4444U,
    .key_bg       = 0xFF111827U,
    .switch_icon  = 0xFF000000U,
};

static const struct ui_palette k_pal_amber_hc = {
    .bg           = 0xFF000000U,
    .surface      = 0xFF0A0800U,
    .surface_hi   = 0xFF261C00U,
    .border       = 0xFFFFB000U,
    .border_hi    = 0xFFFFD000U,
    .accent       = 0xFFFFB000U,
    .accent_text  = 0xFF000000U,
    .accent_soft  = 0xFF261C00U,
    .sel_bg       = 0xFF332200U,
    .sel_text     = 0xFFFFD000U,
    .modal_bg     = 0xFF0A0800U,
    .modal_hi     = 0xFF261C00U,
    .modal_border = 0xFFFFB000U,
    .text         = 0xFFFFB000U,
    .text_dim     = 0xFFFFC840U,
    .text_muted   = 0xFFE09800U,
    .success      = 0xFFFFB000U,
    .warn         = 0xFFFF8800U,
    .danger       = 0xFFFF4400U,
    .key_bg       = 0xFF141000U,
    .switch_icon  = 0xFF000000U,
};

static const struct ui_palette k_pal_mono_hc = {
    .bg           = 0xFF000000U,
    .surface      = 0xFF000000U,
    .surface_hi   = 0xFF262626U,
    .border       = 0xFFFFFFFFU,
    .border_hi    = 0xFFFFFFFFU,
    .accent       = 0xFFFFFFFFU,
    .accent_text  = 0xFF000000U,
    .accent_soft  = 0xFF262626U,
    .sel_bg       = 0xFF262626U,
    .sel_text     = 0xFFFFFFFFU,
    .modal_bg     = 0xFF000000U,
    .modal_hi     = 0xFF262626U,
    .modal_border = 0xFFFFFFFFU,
    .text         = 0xFFFFFFFFU,
    .text_dim     = 0xFFE5E5E5U,
    .text_muted   = 0xFFD4D4D4U,
    .success      = 0xFFFFFFFFU,
    .warn         = 0xFFCCCCCCU,
    .danger       = 0xFFFFFFFFU,
    .key_bg       = 0xFF141414U,
    .switch_icon  = 0xFF000000U,
};

static void update_active_palette(void)
{
    int hc = inni_a11y_high_contrast_mode();
    if (hc == INNI_HC_LIGHT)      { g_pal = &k_pal_light_hc; return; }
    else if (hc == INNI_HC_DARK)  { g_pal = &k_pal_dark_hc;  return; }
    else if (hc == INNI_HC_AMBER) { g_pal = &k_pal_amber_hc; return; }
    else if (hc == INNI_HC_MONO)  { g_pal = &k_pal_mono_hc;  return; }
    if (g_wp_sharp && g_wp_blur) {
        const struct ui_palette *base = g_dark_enabled ? &k_pal_glass_dark : &k_pal_glass_light;
        g_dyn_pal = *base;
        g_dyn_pal.accent      = shift_color_hue(base->accent, g_wp_hue_curr);
        g_dyn_pal.accent_text = shift_color_hue(base->accent_text, g_wp_hue_curr);
        g_pal = &g_dyn_pal;
    } else {
        g_pal = g_dark_enabled ? &k_pal_dark : &k_pal_light;
    }
}

static struct ui_palette g_theme_override_pal;
static bool g_theme_override_active = false;

void gfx_set_theme_override(const struct ui_palette *pal)
{
    if (!pal) {
        g_theme_override_active = false;
        update_active_palette();
        return;
    }
    g_theme_override_pal = *pal;
    g_theme_override_active = true;
    g_pal = &g_theme_override_pal;
}

void gfx_clear_theme_override(void)
{
    g_theme_override_active = false;
    update_active_palette();
}

void gfx_refresh_a11y_palette(void)
{
    if (g_theme_override_active) {
        g_pal = &g_theme_override_pal;
        return;
    }
    update_active_palette();
}

void gfx_set_dark_mode(bool dark)
{
    g_dark_enabled = dark;
    if (!g_theme_override_active)
        update_active_palette();
}

void gfx_set_text_shadow(bool enabled)
{
    (void)enabled;
    g_text_shadow = false;
}

void gfx_blit_argb_scaled(int dx, int dy, int dw, int dh, const uint32_t *argb, int sw, int sh)
{
    if (!argb || dw <= 0 || dh <= 0 || sw <= 0 || sh <= 0) return;
    int x0 = dx < g_clip_x0 ? g_clip_x0 : dx;
    int y0 = dy < g_clip_y0 ? g_clip_y0 : dy;
    int x1 = (dx + dw) > g_clip_x1 ? g_clip_x1 : (dx + dw);
    int y1 = (dy + dh) > g_clip_y1 ? g_clip_y1 : (dy + dh);
    if (x0 >= x1 || y0 >= y1) return;

    for (int y = y0; y < y1; y++) {
        int sy = ((y - dy) * sh) / dh;
        if (sy < 0) sy = 0; else if (sy >= sh) sy = sh - 1;
        const uint32_t *srow = argb + sy * sw;
        uint32_t *drow = fb + y * UI_W;
        for (int x = x0; x < x1; x++) {
            int sx = ((x - dx) * sw) / dw;
            if (sx < 0) sx = 0; else if (sx >= sw) sx = sw - 1;
            uint32_t sp = srow[sx];
            uint32_t a = sp >> 24;
            if (a == 0) continue;
            if (a == 255) {
                drow[x] = sp;
            } else {
                uint32_t dp = drow[x];
                uint32_t ia = 255 - a;
                uint32_t r = (((sp >> 16) & 0xFF) * a + ((dp >> 16) & 0xFF) * ia) / 255;
                uint32_t g = (((sp >> 8)  & 0xFF) * a + ((dp >> 8)  & 0xFF) * ia) / 255;
                uint32_t b = (( sp        & 0xFF) * a + ( dp        & 0xFF) * ia) / 255;
                drow[x] = 0xFF000000U | (r << 16) | (g << 8) | b;
            }
        }
    }
}

/* Classic iPod / Innioasis ReflectImageView: aspect-preserving perspective-tilted cover + fading reflection */
void gfx_blit_rgb565_tilt_reflect_amt(int dx, int dy, int dw, int dh, const uint16_t *rgb565, int sw, int sh, float tilt_amt)
{
    if (!rgb565 || dw <= 0 || dh <= 0 || sw <= 0 || sh <= 0) return;
    if (tilt_amt < 0.0f) tilt_amt = 0.0f;
    if (tilt_amt > 1.0f) tilt_amt = 1.0f;
    init_rgb565_lut();

    /* Keep perspective-tilted cover tall (matching Stock ReflectImageView 200x238):
     * for non-square covers, preserve aspect ratio; for square covers, use full (dw, dh)
     * so perspective foreshortening looks natural and tall. */
    if (sw != sh) {
        int fit_w = dw, fit_h = dh;
        if (dw * sh > dh * sw) {
            fit_w = (dh * sw + sh / 2) / sh;
        } else {
            fit_h = (dw * sh + sw / 2) / sw;
        }
        if (fit_w < 2) fit_w = 2;
        if (fit_h < 2) fit_h = 2;
        dx += (dw - fit_w) / 2;
        dy += (dh - fit_h) / 2;
        dw = fit_w;
        dh = fit_h;
    }

    int taper = (int)roundf(((float)dh / 16.0f) * tilt_amt); /* 0..~6% perspective taper on the right edge */
    int refl_h = dh / 4;

    /* Faint tilt-adapted drop shadow along the right tilted edge */
    for (int s = 0; s < 5; s++) {
        int sx_sh = dx + dw + s;
        if (sx_sh < g_clip_x0 || sx_sh >= g_clip_x1) continue;
        uint8_t a = (uint8_t)(24 - s * 5);
        int y0 = dy + taper + s;
        int y1 = dy + dh - taper + s;
        if (y0 < g_clip_y0) y0 = g_clip_y0;
        if (y1 > g_clip_y1) y1 = g_clip_y1;
        for (int y = y0; y < y1; y++) {
            uint32_t dst = fb[y * UI_W + sx_sh];
            uint32_t inv = 255U - a;
            uint32_t r = (((dst >> 16) & 0xFFU) * inv) >> 8;
            uint32_t g = (((dst >> 8) & 0xFFU) * inv) >> 8;
            uint32_t b = ((dst & 0xFFU) * inv) >> 8;
            fb[y * UI_W + sx_sh] = 0xFF000000U | (r << 16) | (g << 8) | b;
        }
    }

    for (int col = 0; col < dw; col++) {
        int x = dx + col;
        if (x < g_clip_x0 || x >= g_clip_x1) continue;
        int sx = (col * sw) / dw;
        if (sx >= sw) sx = sw - 1;

        float f_inset = (float)col * (float)taper / (float)dw;
        float f_top = (float)dy + f_inset;
        float f_bot = (float)(dy + dh) - f_inset;
        int col_top = (int)floorf(f_top);
        int col_bot = (int)ceilf(f_bot);
        int col_h = col_bot - col_top;
        float col_hf = f_bot - f_top;
        if (col_hf <= 1.0f) continue;

        /* Main tilted cover column with antialiased top & bottom edges */
        for (int y = col_top; y < col_bot; y++) {
            if (y < g_clip_y0 || y >= g_clip_y1) continue;
            float cov = 1.0f;
            if (y == col_top) cov = 1.0f - (f_top - (float)col_top);
            else if (y == col_bot - 1) cov = f_bot - (float)(col_bot - 1);
            if (cov < 0.0f) cov = 0.0f;
            if (cov > 1.0f) cov = 1.0f;
            int sy = (int)(((float)y - f_top) * (float)sh / col_hf);
            if (sy < 0) sy = 0;
            if (sy >= sh) sy = sh - 1;
            uint32_t sc = g_rgb565_lut[rgb565[sy * sw + sx]];
            if (cov >= 0.99f) {
                fb[y * UI_W + x] = sc;
            } else {
                uint32_t dst = fb[y * UI_W + x];
                uint32_t a = (uint32_t)(cov * 255.0f + 0.5f);
                uint32_t inv = 255U - a;
                uint32_t r = ((((sc >> 16) & 0xFFU) * a) + (((dst >> 16) & 0xFFU) * inv)) >> 8;
                uint32_t g = ((((sc >> 8) & 0xFFU) * a) + (((dst >> 8) & 0xFFU) * inv)) >> 8;
                uint32_t b = (((sc & 0xFFU) * a) + ((dst & 0xFFU) * inv)) >> 8;
                fb[y * UI_W + x] = 0xFF000000U | (r << 16) | (g << 8) | b;
            }
        }

        /* Fading mirror reflection below the bottom edge */
        for (int ry = 0; ry < refl_h; ry++) {
            int y = col_bot + 1 + ry;
            if (y < g_clip_y0 || y >= g_clip_y1) continue;
            int sy = sh - 1 - ((ry * sh) / col_h);
            if (sy < 0) sy = 0;
            uint32_t sp = g_rgb565_lut[rgb565[sy * sw + sx]];
            int rem = refl_h - ry;
            uint32_t a = (uint32_t)((96 * rem * rem) / (refl_h * refl_h));
            uint32_t dp = fb[y * UI_W + x];
            uint32_t ia = 255 - a;
            uint32_t r = (((sp >> 16) & 0xFF) * a + ((dp >> 16) & 0xFF) * ia) / 255;
            uint32_t g = (((sp >> 8)  & 0xFF) * a + ((dp >> 8)  & 0xFF) * ia) / 255;
            uint32_t b = (( sp        & 0xFF) * a + ( dp        & 0xFF) * ia) / 255;
            fb[y * UI_W + x] = 0xFF000000U | (r << 16) | (g << 8) | b;
        }
    }
}

void gfx_blit_rgb565_tilt_reflect(int dx, int dy, int dw, int dh, const uint16_t *rgb565, int sw, int sh)
{
    gfx_blit_rgb565_tilt_reflect_amt(dx, dy, dw, dh, rgb565, sw, sh, 1.0f);
}

static uint32_t g_trans_prev[UI_W * UI_H];
static uint32_t g_trans_cur[UI_W * UI_H];

void gfx_cf_back_begin(void)
{
    memcpy(g_trans_prev, fb, sizeof(g_trans_prev));
}

void gfx_cf_back_end_flip3d(int src_x, int src_y, int src_w, int src_h, float back_t, int ox)
{
    memcpy(g_trans_cur, fb, sizeof(g_trans_cur));
    memcpy(fb, g_trans_prev, sizeof(g_trans_prev));

    if (back_t < 0.0f) back_t = 0.0f;
    if (back_t > 1.0f) back_t = 1.0f;
    float sin_a = sinf(back_t * 1.5707963f);
    if (sin_a < 0.03f) sin_a = 0.03f;
    float cos_a = cosf(back_t * 1.5707963f);

    float ease = 1.0f - (1.0f - back_t) * (1.0f - back_t);
    float cur_w_f = (184.0f + ((float)src_w - 184.0f) * ease) * sin_a;
    float cur_h_f = 184.0f + ((float)src_h - 184.0f) * ease;
    float center_y = 158.0f + ((float)(src_y + src_h / 2) - 158.0f) * ease;
    int dst_w = (int)roundf(cur_w_f);
    if (dst_w < 4) dst_w = 4;
    int dst_x0 = (UI_W - dst_w) / 2 + ox;

    float persp_taper = cur_h_f * 0.16f * cos_a;

    for (int col = 0; col < dst_w; col++) {
        int px = dst_x0 + col;
        if (px < 0 || px >= UI_W) continue;
        float u = (float)col / (float)(dst_w > 1 ? (dst_w - 1) : 1);
        int sx = src_x + (int)(u * (float)(src_w - 1));
        if (sx < 0) sx = 0;
        if (sx >= UI_W) sx = UI_W - 1;

        float col_h = cur_h_f + (0.5f - u) * 2.0f * persp_taper;
        if (col_h < 4.0f) col_h = 4.0f;
        int y0 = (int)roundf(center_y - col_h * 0.5f);
        int y1 = (int)roundf(center_y + col_h * 0.5f);
        int span = y1 - y0;
        if (span <= 0) continue;

        int shade = (int)roundf(u * cos_a * 28.0f);
        int cy0 = y0 < 30 ? 30 : y0;
        int cy1 = y1 > UI_H ? UI_H : y1;
        uint32_t sy_fp = (uint32_t)(((int64_t)(cy0 - y0) * (int64_t)(src_h << 16)) / span);
        uint32_t sy_step = (uint32_t)(((int64_t)(src_h << 16)) / span);
        for (int py = cy0; py < cy1; py++) {
            int sy = src_y + (int)(sy_fp >> 16);
            sy_fp += sy_step;
            if (sy < 0) sy = 0;
            if (sy >= UI_H) sy = UI_H - 1;
            uint32_t c = g_trans_cur[sy * UI_W + sx];
            if (shade > 0) {
                int r = ((int)((c >> 16) & 0xFFU) * (255 - shade)) >> 8;
                int g = ((int)((c >> 8) & 0xFFU) * (255 - shade)) >> 8;
                int b = ((int)(c & 0xFFU) * (255 - shade)) >> 8;
                c = 0xFF000000U | ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
            }
            fb[py * UI_W + px] = c;
        }
    }
}

static inline void blend_pixel(int x, int y, uint32_t col, uint8_t alpha);

void gfx_blit_rgb565_coverflow(int dx, int dy, int dw, int dh,
                               const uint16_t *rgb565, int sw, int sh,
                               float tilt, int darken_pct)
{
    if (!rgb565 || sw <= 0 || sh <= 0 || dw <= 1 || dh <= 1) return;
    init_rgb565_lut();
    if (tilt < -1.0f) tilt = -1.0f;
    if (tilt >  1.0f) tilt =  1.0f;
    if (darken_pct < 0) darken_pct = 0;
    if (darken_pct > 70) darken_pct = 70;
    uint32_t bright = (uint32_t)(255 - (darken_pct * 255) / 100);

    float abs_t = fabsf(tilt);
    int taper = (int)roundf((float)dh * 0.16f * abs_t);
    int refl_h = dh / 3;
    uint32_t refl_a_max = (110U * bright) >> 8;

    int col_start = (dx < g_clip_x0) ? (g_clip_x0 - dx) : 0;
    int col_end = (dx + dw > g_clip_x1) ? (g_clip_x1 - dx) : dw;
    if (col_start >= col_end) return;

    uint32_t sx_step = ((uint32_t)sw << 16) / (uint32_t)dw;
    uint32_t sx_fp = (uint32_t)col_start * sx_step;

    for (int col = col_start; col < col_end; col++, sx_fp += sx_step) {
        int x = dx + col;
        int sx = (int)(sx_fp >> 16);
        if (sx >= sw) sx = sw - 1;
        const uint16_t *src_col = rgb565 + sx;

        int inset_fp = 0;
        if (taper > 0) {
            if (tilt < 0.0f) inset_fp = (col * taper * 256) / dw;
            else             inset_fp = ((dw - 1 - col) * taper * 256) / dw;
        }
        int inset = inset_fp >> 8;
        uint8_t aa_frac = (uint8_t)(255 - (inset_fp & 0xFF));
        int col_top = dy + inset;
        int col_bot = dy + dh - inset;
        int col_h = col_bot - col_top;
        if (col_h <= 1) continue;

        /* Sub-pixel edge antialiasing on slanted top & bottom edges */
        if (taper > 0 && aa_frac > 0) {
            uint32_t top_c = g_rgb565_lut[src_col[0]];
            uint32_t bot_c = g_rgb565_lut[src_col[(sh - 1) * sw]];
            if (bright < 255U) {
                top_c = (((((top_c >> 16) & 0xFFU) * bright) >> 8) << 16) |
                        (((((top_c >> 8)  & 0xFFU) * bright) >> 8) << 8)  |
                        (((( top_c        & 0xFFU) * bright) >> 8));
                bot_c = (((((bot_c >> 16) & 0xFFU) * bright) >> 8) << 16) |
                        (((((bot_c >> 8)  & 0xFFU) * bright) >> 8) << 8)  |
                        (((( bot_c        & 0xFFU) * bright) >> 8));
            }
            if (col_top - 1 >= g_clip_y0 && col_top - 1 < g_clip_y1)
                blend_pixel(x, col_top - 1, top_c & 0x00FFFFFFU, aa_frac);
            if (col_bot >= g_clip_y0 && col_bot < g_clip_y1)
                blend_pixel(x, col_bot, bot_c & 0x00FFFFFFU, aa_frac);
        }

        uint32_t sy_step = ((uint32_t)sh << 16) / (uint32_t)col_h;
        int y0 = col_top < g_clip_y0 ? g_clip_y0 : col_top;
        int y1 = col_bot > g_clip_y1 ? g_clip_y1 : col_bot;
        if (y0 < y1) {
            uint32_t sy_fp = (uint32_t)(y0 - col_top) * sy_step;
            uint32_t *dst = fb + y0 * UI_W + x;
            if (bright >= 255U) {
                for (int y = y0; y < y1; y++, sy_fp += sy_step, dst += UI_W) {
                    int sy = (int)(sy_fp >> 16);
                    if (sy >= sh) sy = sh - 1;
                    *dst = g_rgb565_lut[src_col[sy * sw]];
                }
            } else {
                for (int y = y0; y < y1; y++, sy_fp += sy_step, dst += UI_W) {
                    int sy = (int)(sy_fp >> 16);
                    if (sy >= sh) sy = sh - 1;
                    uint32_t sp = g_rgb565_lut[src_col[sy * sw]];
                    uint32_t rb = (((sp & 0x00FF00FFU) * bright) >> 8) & 0x00FF00FFU;
                    uint32_t g  = (((sp & 0x0000FF00U) * bright) >> 8) & 0x0000FF00U;
                    *dst = 0xFF000000U | rb | g;
                }
            }
        }

        if (refl_h > 0 && refl_a_max > 0) {
            int ry_top = col_bot + 1;
            int ry0 = (ry_top < g_clip_y0) ? (g_clip_y0 - ry_top) : 0;
            int ry1 = (ry_top + refl_h > g_clip_y1) ? (g_clip_y1 - ry_top) : refl_h;
            if (ry0 < ry1) {
                uint32_t rsy_fp = (uint32_t)ry0 * sy_step;
                uint32_t a_step = (refl_a_max << 16) / (uint32_t)refl_h;
                uint32_t a_fp = (uint32_t)(refl_h - ry0) * a_step;
                uint32_t *dst = fb + (ry_top + ry0) * UI_W + x;
                for (int ry = ry0; ry < ry1; ry++, rsy_fp += sy_step, a_fp -= a_step, dst += UI_W) {
                    int sy = sh - 1 - (int)(rsy_fp >> 16);
                    if (sy < 0) sy = 0;
                    uint32_t sp = g_rgb565_lut[src_col[sy * sw]];
                    uint32_t a = a_fp >> 16;
                    uint32_t ia = 256U - a;
                    uint32_t dp = *dst;
                    uint32_t rb = (((sp & 0x00FF00FFU) * a + (dp & 0x00FF00FFU) * ia) >> 8) & 0x00FF00FFU;
                    uint32_t g  = (((sp & 0x0000FF00U) * a + (dp & 0x0000FF00U) * ia) >> 8) & 0x0000FF00U;
                    *dst = 0xFF000000U | rb | g;
                }
            }
        }
    }
}

struct font_slot {
    unsigned char *ttf_data;
    stbtt_fontinfo info;
    bool loaded;
};

static struct font_slot g_fonts[2];
#define MAX_FALLBACK_FONTS 4
static struct font_slot g_fallback_fonts[MAX_FALLBACK_FONTS];
static size_t           g_fallback_map_sz[MAX_FALLBACK_FONTS];
static int              g_fallback_count = 0;
static bool g_custom_font_active = false;

#define CUSTOM_FONT_CONF "/mnt/sdcard/.system/meui_font.conf"

#define GLYPH_CACHE_BITS 11
#define GLYPH_CACHE_SIZE (1 << GLYPH_CACHE_BITS)
#define GLYPH_CACHE_MASK (GLYPH_CACHE_SIZE - 1)

struct glyph_entry {
    uint32_t codepoint;
    uint16_t size_x10;
    uint8_t  weight;
    bool     valid;
    int      w, h;
    int      xoff, yoff;
    int      advance;
    uint8_t *alpha;
};

static struct glyph_entry g_glyphs[GLYPH_CACHE_SIZE];

static void clear_glyph_cache(void)
{
    for (int i = 0; i < GLYPH_CACHE_SIZE; i++) {
        if (g_glyphs[i].alpha) {
            free(g_glyphs[i].alpha);
            g_glyphs[i].alpha = NULL;
        }
        g_glyphs[i].valid = false;
    }
}

#define ICON_CACHE_SIZE 32
struct icon_entry {
    char     name[48];
    int      size;
    bool     valid;
    uint8_t *alpha;
};

static struct icon_entry g_icons[ICON_CACHE_SIZE];
static NSVGrasterizer *g_svg_rast = NULL;

static unsigned char *read_entire_file(const char *path, size_t *out_sz)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    if (sz <= 0 || sz > 24 * 1024 * 1024) {
        fclose(f);
        return NULL;
    }
    fseek(f, 0, SEEK_SET);
    unsigned char *buf = malloc((size_t)sz + 1);
    if (!buf) {
        fclose(f);
        return NULL;
    }
    size_t rd = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    buf[rd] = '\0';
    if (out_sz) *out_sz = rd;
    return buf;
}

static void free_fonts(void)
{
    if (g_fonts[UI_FONT_SEMIBOLD].ttf_data &&
        g_fonts[UI_FONT_SEMIBOLD].ttf_data != g_fonts[UI_FONT_REGULAR].ttf_data) {
        free(g_fonts[UI_FONT_SEMIBOLD].ttf_data);
    }
    if (g_fonts[UI_FONT_REGULAR].ttf_data) {
        free(g_fonts[UI_FONT_REGULAR].ttf_data);
    }
    memset(g_fonts, 0, sizeof(g_fonts));
}

static void load_fallback_fonts(void)
{
    static const char * const fb_names[MAX_FALLBACK_FONTS] = {
        "NotoSans-Regular.ttf",
        "NotoSansJP-Regular.ttf",
        "NotoSansSC-Regular.ttf",
        "NotoSansKR-Regular.ttf"
    };
    static const char * const roots[] = {
        "/mnt/sdcard/.pear/fonts",
        "/.pear/fonts",
        "/mnt/sdcard/.mylunch/fonts",
        "/mnt/sdcard/.meui/fonts",
        "/.meui/fonts",
        "/mnt/sdcard/.system/configapp/fonts",
        "/.system/configapp/fonts",
        NULL
    };
    g_fallback_count = 0;
    for (int f = 0; f < MAX_FALLBACK_FONTS; f++) {
        for (int r = 0; roots[r]; r++) {
            char path[256];
            snprintf(path, sizeof(path), "%s/%s", roots[r], fb_names[f]);
            int fd = open(path, O_RDONLY);
            if (fd < 0) continue;
            struct stat st;
            if (fstat(fd, &st) == 0 && st.st_size > 128) {
                void *map = mmap(NULL, (size_t)st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
                close(fd);
                if (map != MAP_FAILED) {
                    const unsigned char *data = (const unsigned char *)map;
                    if (stbtt_InitFont(&g_fallback_fonts[g_fallback_count].info, data,
                                       stbtt_GetFontOffsetForIndex(data, 0))) {
                        g_fallback_fonts[g_fallback_count].ttf_data = (unsigned char *)map;
                        g_fallback_fonts[g_fallback_count].loaded = true;
                        g_fallback_map_sz[g_fallback_count] = (size_t)st.st_size;
                        g_fallback_count++;
                        break;
                    }
                    munmap(map, (size_t)st.st_size);
                }
            } else {
                close(fd);
            }
        }
    }
}

static void free_fallback_fonts(void)
{
    for (int i = 0; i < g_fallback_count; i++) {
        if (g_fallback_fonts[i].ttf_data && g_fallback_map_sz[i] > 0)
            munmap(g_fallback_fonts[i].ttf_data, g_fallback_map_sz[i]);
    }
    memset(g_fallback_fonts, 0, sizeof(g_fallback_fonts));
    memset(g_fallback_map_sz, 0, sizeof(g_fallback_map_sz));
    g_fallback_count = 0;
}

static bool load_font_slot(enum ui_font_weight w, const char *filename)
{
    char path[256];
    const char *roots[] = {
        "/mnt/sdcard/.pear/fonts",
        "/.pear/fonts",
        "/mnt/sdcard/.mylunch/fonts",
        "/mnt/sdcard/.meui/fonts",
        "/.meui/fonts",
        "/mnt/sdcard/.system/configapp/fonts",
        "/.system/configapp/fonts",
        NULL
    };
    for (int i = 0; roots[i]; i++) {
        snprintf(path, sizeof(path), "%s/%s", roots[i], filename);
        size_t sz = 0;
        unsigned char *data = read_entire_file(path, &sz);
        if (data) {
            if (stbtt_InitFont(&g_fonts[w].info, data,
                               stbtt_GetFontOffsetForIndex(data, 0))) {
                g_fonts[w].ttf_data = data;
                g_fonts[w].loaded = true;
                return true;
            }
            free(data);
        }
    }
    return false;
}

static bool load_custom_font_file(const char *path)
{
    if (!path || !*path) return false;
    size_t sz = 0;
    unsigned char *data = read_entire_file(path, &sz);
    if (!data) return false;
    stbtt_fontinfo info;
    if (!stbtt_InitFont(&info, data, stbtt_GetFontOffsetForIndex(data, 0))) {
        free(data);
        return false;
    }
    clear_glyph_cache();
    free_fonts();
    g_fonts[UI_FONT_REGULAR].ttf_data = data;
    g_fonts[UI_FONT_REGULAR].info = info;
    g_fonts[UI_FONT_REGULAR].loaded = true;
    g_fonts[UI_FONT_SEMIBOLD] = g_fonts[UI_FONT_REGULAR];
    g_custom_font_active = true;
    return true;
}

static bool g_korean_font_active = false;

static void load_default_fonts(void)
{
    clear_glyph_cache();
    free_fonts();
    if (g_korean_font_active) {
        if (!load_font_slot(UI_FONT_REGULAR, "Pretendard-Regular.otf") &&
            !load_font_slot(UI_FONT_REGULAR, "WantedSans-Regular.ttf"))
            load_font_slot(UI_FONT_REGULAR, "TeXGyreHeros-Regular.otf");
        if (!load_font_slot(UI_FONT_SEMIBOLD, "Pretendard-SemiBold.otf") &&
            !load_font_slot(UI_FONT_SEMIBOLD, "Pretendard-Bold.otf") &&
            !load_font_slot(UI_FONT_SEMIBOLD, "WantedSans-SemiBold.ttf") &&
            !load_font_slot(UI_FONT_SEMIBOLD, "TeXGyreHeros-Bold.otf")) {
            if (g_fonts[UI_FONT_REGULAR].loaded)
                g_fonts[UI_FONT_SEMIBOLD] = g_fonts[UI_FONT_REGULAR];
        }
    } else {
        if (!load_font_slot(UI_FONT_REGULAR, "TeXGyreHeros-Regular.otf") &&
            !load_font_slot(UI_FONT_REGULAR, "Inter-Medium.ttf"))
            load_font_slot(UI_FONT_REGULAR, "WantedSans-Regular.ttf");
        if (!load_font_slot(UI_FONT_SEMIBOLD, "TeXGyreHeros-Bold.otf") &&
            !load_font_slot(UI_FONT_SEMIBOLD, "Inter-Bold.ttf") &&
            !load_font_slot(UI_FONT_SEMIBOLD, "WantedSans-SemiBold.ttf")) {
            if (g_fonts[UI_FONT_REGULAR].loaded)
                g_fonts[UI_FONT_SEMIBOLD] = g_fonts[UI_FONT_REGULAR];
        }
    }
    g_custom_font_active = false;
}

void gfx_set_korean_font(bool korean)
{
    if (g_korean_font_active == korean) return;
    g_korean_font_active = korean;
    if (!g_custom_font_active)
        load_default_fonts();
}

bool gfx_set_custom_font(const char *path)
{
    if (!load_custom_font_file(path))
        return false;
    mkdir("/mnt/sdcard/.system", 0777);
    FILE *f = fopen(CUSTOM_FONT_CONF, "w");
    if (f) {
        fprintf(f, "%s\n", path);
        fclose(f);
    }
    return true;
}

void gfx_reset_default_font(void)
{
    unlink(CUSTOM_FONT_CONF);
    load_default_fonts();
}

bool gfx_has_custom_font(void)
{
    return g_custom_font_active;
}

#define WP_SHARP_PATH   "/mnt/sdcard/.system/meui_wallpaper.raw"
#define WP_BLUR_PATH    "/mnt/sdcard/.system/meui_wallpaper_blur.raw"
#define WP_PENDING_PATH "/mnt/sdcard/.system/pending_wallpaper.png"

bool gfx_set_wallpaper_from_image(const char *path);

static void load_saved_wallpaper(void)
{
    if (access(WP_PENDING_PATH, F_OK) == 0) {
        if (gfx_set_wallpaper_from_image(WP_PENDING_PATH)) {
            unlink(WP_PENDING_PATH);
            return;
        }
    }
    size_t bytes = (size_t)UI_W * (size_t)UI_H * 4;
    FILE *fs = fopen(WP_SHARP_PATH, "rb");
    FILE *fb_f = fopen(WP_BLUR_PATH, "rb");
    if (!fs || !fb_f) {
        if (fs) fclose(fs);
        if (fb_f) fclose(fb_f);
        return;
    }
    uint32_t *sh = malloc(bytes);
    uint32_t *bl = malloc(bytes);
    if (sh && bl && fread(sh, 1, bytes, fs) == bytes && fread(bl, 1, bytes, fb_f) == bytes) {
        g_wp_sharp = sh;
        g_wp_blur = bl;
        g_wp_hue_curr = g_wp_hue_target = g_wp_hue_prev = extract_wallpaper_hue(sh);
    } else {
        free(sh);
        free(bl);
    }
    fclose(fs);
    fclose(fb_f);
    update_active_palette();
}

static void box_blur_h(const uint32_t *src, uint32_t *dst, int w, int h, int rad)
{
    int diam = rad * 2 + 1;
    for (int y = 0; y < h; y++) {
        const uint32_t *srow = src + y * w;
        uint32_t *drow = dst + y * w;
        uint32_t sr = 0, sg = 0, sb = 0;
        for (int k = -rad; k <= rad; k++) {
            int sx = k < 0 ? 0 : (k >= w ? w - 1 : k);
            uint32_t px = srow[sx];
            sr += (px >> 16) & 0xFF;
            sg += (px >> 8) & 0xFF;
            sb += px & 0xFF;
        }
        for (int x = 0; x < w; x++) {
            drow[x] = 0xFF000000U | ((sr / (uint32_t)diam) << 16) |
                      ((sg / (uint32_t)diam) << 8) | (sb / (uint32_t)diam);
            int x_out = x - rad; if (x_out < 0) x_out = 0;
            int x_in = x + rad + 1; if (x_in >= w) x_in = w - 1;
            uint32_t po = srow[x_out], pi = srow[x_in];
            sr += ((pi >> 16) & 0xFF) - ((po >> 16) & 0xFF);
            sg += ((pi >> 8) & 0xFF) - ((po >> 8) & 0xFF);
            sb += (pi & 0xFF) - (po & 0xFF);
        }
    }
}

static void box_blur_v(const uint32_t *src, uint32_t *dst, int w, int h, int rad)
{
    int diam = rad * 2 + 1;
    for (int x = 0; x < w; x++) {
        uint32_t sr = 0, sg = 0, sb = 0;
        for (int k = -rad; k <= rad; k++) {
            int sy = k < 0 ? 0 : (k >= h ? h - 1 : k);
            uint32_t px = src[sy * w + x];
            sr += (px >> 16) & 0xFF;
            sg += (px >> 8) & 0xFF;
            sb += px & 0xFF;
        }
        for (int y = 0; y < h; y++) {
            dst[y * w + x] = 0xFF000000U | ((sr / (uint32_t)diam) << 16) |
                             ((sg / (uint32_t)diam) << 8) | (sb / (uint32_t)diam);
            int y_out = y - rad; if (y_out < 0) y_out = 0;
            int y_in = y + rad + 1; if (y_in >= h) y_in = h - 1;
            uint32_t po = src[y_out * w + x], pi = src[y_in * w + x];
            sr += ((pi >> 16) & 0xFF) - ((po >> 16) & 0xFF);
            sg += ((pi >> 8) & 0xFF) - ((po >> 8) & 0xFF);
            sb += (pi & 0xFF) - (po & 0xFF);
        }
    }
}

bool gfx_has_wallpaper(void)
{
    return (g_wp_sharp != NULL && g_wp_blur != NULL);
}

bool gfx_set_wallpaper_from_image(const char *path)
{
    if (!path || !*path) return false;
    size_t fsz = 0;
    unsigned char *fbuf = read_entire_file(path, &fsz);
    if (!fbuf) return false;
    int sw = 0, sh = 0, ch = 0;
    unsigned char *img = stbi_load_from_memory(fbuf, (int)fsz, &sw, &sh, &ch, 4);
    free(fbuf);
    if (!img || sw <= 0 || sh <= 0) {
        if (img) stbi_image_free(img);
        return false;
    }

    size_t bytes = (size_t)UI_W * (size_t)UI_H * 4;
    uint32_t *sharp = malloc(bytes);
    uint32_t *blur  = malloc(bytes);
    uint32_t *tmp   = malloc(bytes);
    if (!sharp || !blur || !tmp) {
        free(sharp); free(blur); free(tmp);
        stbi_image_free(img);
        return false;
    }

    float scale_x = (float)sw / (float)UI_W;
    float scale_y = (float)sh / (float)UI_H;
    float scale = (scale_x < scale_y) ? scale_x : scale_y;
    float crop_w = (float)UI_W * scale;
    float crop_h = (float)UI_H * scale;
    float off_x = ((float)sw - crop_w) * 0.5f;
    float off_y = ((float)sh - crop_h) * 0.5f;

    for (int y = 0; y < UI_H; y++) {
        float sy = off_y + ((float)y + 0.5f) * scale - 0.5f;
        if (sy < 0.0f) sy = 0.0f;
        int y0 = (int)sy;
        int y1 = y0 + 1 < sh ? y0 + 1 : sh - 1;
        float fy = sy - (float)y0;
        for (int x = 0; x < UI_W; x++) {
            float sx = off_x + ((float)x + 0.5f) * scale - 0.5f;
            if (sx < 0.0f) sx = 0.0f;
            int x0 = (int)sx;
            int x1 = x0 + 1 < sw ? x0 + 1 : sw - 1;
            float fx = sx - (float)x0;
            const uint8_t *p00 = img + (y0 * sw + x0) * 4;
            const uint8_t *p10 = img + (y0 * sw + x1) * 4;
            const uint8_t *p01 = img + (y1 * sw + x0) * 4;
            const uint8_t *p11 = img + (y1 * sw + x1) * 4;
            uint32_t out_c[3];
            for (int c = 0; c < 3; c++) {
                float top = (float)p00[c] * (1.0f - fx) + (float)p10[c] * fx;
                float bot = (float)p01[c] * (1.0f - fx) + (float)p11[c] * fx;
                out_c[c] = (uint32_t)(top * (1.0f - fy) + bot * fy);
                if (out_c[c] > 255) out_c[c] = 255;
            }
            sharp[y * UI_W + x] = 0xFF000000U | (out_c[0] << 16) | (out_c[1] << 8) | out_c[2];
        }
    }
    stbi_image_free(img);

    memcpy(blur, sharp, bytes);
    for (int pass = 0; pass < 3; pass++) {
        box_blur_h(blur, tmp, UI_W, UI_H, 10);
        box_blur_v(tmp, blur, UI_W, UI_H, 10);
    }
    free(tmp);

    mkdir("/mnt/sdcard/.system", 0777);
    FILE *fs = fopen(WP_SHARP_PATH, "wb");
    if (fs) { fwrite(sharp, 1, bytes, fs); fclose(fs); }
    FILE *fb_f = fopen(WP_BLUR_PATH, "wb");
    if (fb_f) { fwrite(blur, 1, bytes, fb_f); fclose(fb_f); }

    free(g_wp_sharp);
    free(g_wp_blur);
    free(g_wp_prev_sharp);
    free(g_wp_prev_blur);
    g_wp_sharp = sharp;
    g_wp_blur = blur;
    g_wp_prev_sharp = NULL;
    g_wp_prev_blur = NULL;
    g_wp_fade_active = false;
    g_wp_hue_curr = g_wp_hue_target = g_wp_hue_prev = extract_wallpaper_hue(sharp);
    update_active_palette();
    return true;
}

void gfx_set_wallpaper_rgb565(const uint16_t *rgb565, int w, int h, bool crossfade_1s)
{
    uint32_t *sharp = NULL;
    uint32_t *blur = NULL;
    size_t bytes = (size_t)UI_W * UI_H * 4;

    if (rgb565 && w > 0 && h > 0) {
        sharp = malloc(bytes);
        blur = malloc(bytes);
        uint32_t *tmp = malloc(bytes);
        if (sharp && blur && tmp) {
            float sx_r = (float)w / (float)UI_W;
            float sy_r = (float)h / (float)UI_H;
            float scale = (sx_r < sy_r) ? sx_r : sy_r;
            float src_w_used = (float)UI_W * scale;
            float src_h_used = (float)UI_H * scale;
            float off_x = ((float)w - src_w_used) * 0.5f;
            float off_y = ((float)h - src_h_used) * 0.5f;

            for (int y = 0; y < UI_H; y++) {
                float sy = off_y + ((float)y + 0.5f) * scale - 0.5f;
                if (sy < 0.0f) sy = 0.0f;
                int y0 = (int)sy;
                if (y0 >= h) y0 = h - 1;
                int y1 = y0 + 1 < h ? y0 + 1 : h - 1;
                float fy = sy - (float)y0;
                for (int x = 0; x < UI_W; x++) {
                    float sx = off_x + ((float)x + 0.5f) * scale - 0.5f;
                    if (sx < 0.0f) sx = 0.0f;
                    int x0 = (int)sx;
                    if (x0 >= w) x0 = w - 1;
                    int x1 = x0 + 1 < w ? x0 + 1 : w - 1;
                    float fx = sx - (float)x0;
                    uint16_t c00 = rgb565[y0 * w + x0];
                    uint16_t c10 = rgb565[y0 * w + x1];
                    uint16_t c01 = rgb565[y1 * w + x0];
                    uint16_t c11 = rgb565[y1 * w + x1];
                    float w00 = (1.0f - fx) * (1.0f - fy);
                    float w10 = fx * (1.0f - fy);
                    float w01 = (1.0f - fx) * fy;
                    float w11 = fx * fy;
                    float rf = ((c00 >> 11) & 0x1F) * w00 + ((c10 >> 11) & 0x1F) * w10 +
                               ((c01 >> 11) & 0x1F) * w01 + ((c11 >> 11) & 0x1F) * w11;
                    float gf = ((c00 >> 5) & 0x3F) * w00 + ((c10 >> 5) & 0x3F) * w10 +
                               ((c01 >> 5) & 0x3F) * w01 + ((c11 >> 5) & 0x3F) * w11;
                    float bf = (c00 & 0x1F) * w00 + (c10 & 0x1F) * w10 +
                               (c01 & 0x1F) * w01 + (c11 & 0x1F) * w11;
                    uint32_t r = (uint32_t)(rf * (255.0f / 31.0f)); if (r > 255) r = 255;
                    uint32_t g = (uint32_t)(gf * (255.0f / 63.0f)); if (g > 255) g = 255;
                    uint32_t b = (uint32_t)(bf * (255.0f / 31.0f)); if (b > 255) b = 255;
                    sharp[y * UI_W + x] = 0xFF000000U | (r << 16) | (g << 8) | b;
                }
            }
            memcpy(blur, sharp, bytes);
            for (int pass = 0; pass < 3; pass++) {
                box_blur_h(blur, tmp, UI_W, UI_H, 10);
                box_blur_v(tmp, blur, UI_W, UI_H, 10);
            }
            free(tmp);
        } else {
            free(sharp); free(blur); free(tmp);
            sharp = NULL; blur = NULL;
        }
    }

    free(g_wp_prev_sharp);
    free(g_wp_prev_blur);
    g_wp_prev_sharp = NULL;
    g_wp_prev_blur = NULL;
    g_wp_fade_active = false;

    if (crossfade_1s) {
        if (g_wp_sharp && g_wp_blur) {
            g_wp_prev_sharp = g_wp_sharp;
            g_wp_prev_blur = g_wp_blur;
            g_wp_fade_start_ms = wp_now_ms();
            g_wp_fade_active = true;
        } else if (sharp && blur) {
            g_wp_fade_start_ms = wp_now_ms();
            g_wp_fade_active = true;
        }
    } else {
        free(g_wp_sharp);
        free(g_wp_blur);
    }

    g_wp_sharp = sharp;
    g_wp_blur = blur;
    g_wp_hue_prev = g_wp_hue_curr;
    g_wp_hue_target = extract_wallpaper_hue(sharp);
    if (!g_wp_fade_active)
        g_wp_hue_curr = g_wp_hue_target;
    update_active_palette();
}

void gfx_clear_wallpaper(void)
{
    free(g_wp_sharp);
    free(g_wp_blur);
    free(g_wp_prev_sharp);
    free(g_wp_prev_blur);
    g_wp_sharp = NULL;
    g_wp_blur = NULL;
    g_wp_prev_sharp = NULL;
    g_wp_prev_blur = NULL;
    g_wp_fade_active = false;
    unlink(WP_SHARP_PATH);
    unlink(WP_BLUR_PATH);
    update_active_palette();
}

bool gfx_wallpaper_is_fading(void)
{
    return g_wp_fade_active;
}

static inline uint32_t sample_wp_pair(const uint32_t *sh, const uint32_t *bl, int i,
                                      uint32_t a, uint32_t inv, uint32_t bg_c)
{
    if (!sh || !bl) return bg_c;
    if (a <= 2) return sh[i];
    if (a >= 253) return bl[i];
    uint32_t s = sh[i], b = bl[i];
    uint32_t rb = ((((s & 0x00FF00FFU) * inv) + ((b & 0x00FF00FFU) * a)) >> 8) & 0x00FF00FFU;
    uint32_t g  = ((((s & 0x0000FF00U) * inv) + ((b & 0x0000FF00U) * a)) >> 8) & 0x0000FF00U;
    return 0xFF000000U | rb | g;
}

void gfx_draw_wallpaper(float blur_t)
{
    int n = UI_W * UI_H;
    uint32_t bg_c = COL_BG | 0xFF000000U;
    uint32_t ba = (blur_t <= 0.01f) ? 0 : ((blur_t >= 0.99f) ? 256 : (uint32_t)(blur_t * 256.0f));
    uint32_t binv = 256 - ba;
    g_wp_is_unblurred = (g_wp_blur != NULL && blur_t < 0.99f);
    g_wp_fade_fa = 256;

    if (g_wp_fade_active) {
        uint64_t el = wp_now_ms() - g_wp_fade_start_ms;
        if (el >= 1000ULL) {
            free(g_wp_prev_sharp);
            free(g_wp_prev_blur);
            g_wp_prev_sharp = NULL;
            g_wp_prev_blur = NULL;
            g_wp_fade_active = false;
            g_wp_hue_curr = g_wp_hue_target;
            update_active_palette();
        } else {
            float ft = (float)el / 1000.0f;
            float e = ft * ft * (3.0f - 2.0f * ft);
            float dh = fmodf(g_wp_hue_target - g_wp_hue_prev + 540.0f, 360.0f) - 180.0f;
            g_wp_hue_curr = g_wp_hue_prev + dh * e;
            update_active_palette();
            uint32_t fa = (uint32_t)(e * 256.0f);
            uint32_t finv = 256 - fa;
            g_wp_fade_fa = fa;
            const uint32_t *psh = g_wp_prev_sharp;
            const uint32_t *pbl = g_wp_prev_blur;
            const uint32_t *csh = g_wp_sharp;
            const uint32_t *cbl = g_wp_blur;
            for (int i = 0; i < n; i++) {
                uint32_t pc = sample_wp_pair(psh, pbl, i, ba, binv, bg_c);
                uint32_t cc = sample_wp_pair(csh, cbl, i, ba, binv, bg_c);
                uint32_t rb = ((((pc & 0x00FF00FFU) * finv) + ((cc & 0x00FF00FFU) * fa)) >> 8) & 0x00FF00FFU;
                uint32_t g  = ((((pc & 0x0000FF00U) * finv) + ((cc & 0x0000FF00U) * fa)) >> 8) & 0x0000FF00U;
                fb[i] = 0xFF000000U | rb | g;
            }
            return;
        }
    }

    if (!g_wp_sharp || !g_wp_blur) {
        gfx_clear(COL_BG);
        return;
    }
    if (ba == 0) {
        memcpy(fb, g_wp_sharp, (size_t)n * 4);
        return;
    }
    if (ba == 256) {
        memcpy(fb, g_wp_blur, (size_t)n * 4);
        return;
    }
    const uint32_t *sh = g_wp_sharp;
    const uint32_t *bl = g_wp_blur;
    for (int i = 0; i < n; i++) {
        uint32_t s = sh[i];
        uint32_t b = bl[i];
        uint32_t rb = ((((s & 0x00FF00FFU) * binv) + ((b & 0x00FF00FFU) * ba)) >> 8) & 0x00FF00FFU;
        uint32_t g  = ((((s & 0x0000FF00U) * binv) + ((b & 0x0000FF00U) * ba)) >> 8) & 0x0000FF00U;
        fb[i] = 0xFF000000U | rb | g;
    }
}

bool gfx_init(void)
{
    init_rgb565_lut();
    memset(g_fonts, 0, sizeof(g_fonts));
    memset(g_glyphs, 0, sizeof(g_glyphs));
    memset(g_icons, 0, sizeof(g_icons));

    /* Pear is a 1:1 iPod Classic 7G clone: always use crisp Inter-Bold / Inter-Medium
     * and pure white Classic 7G chrome (never load MeUI wallpapers or custom theme fonts). */
    load_default_fonts();
    load_fallback_fonts();

    g_svg_rast = nsvgCreateRasterizer();
    return g_fonts[UI_FONT_REGULAR].loaded;
}

void gfx_shutdown(void)
{
    clear_glyph_cache();
    for (int i = 0; i < ICON_CACHE_SIZE; i++) {
        if (g_icons[i].alpha) {
            free(g_icons[i].alpha);
            g_icons[i].alpha = NULL;
        }
    }
    if (g_svg_rast) {
        nsvgDeleteRasterizer(g_svg_rast);
        g_svg_rast = NULL;
    }
    free_fonts();
    free_fallback_fonts();
    free(g_wp_sharp);
    free(g_wp_blur);
    free(g_wp_prev_sharp);
    free(g_wp_prev_blur);
    g_wp_sharp = NULL;
    g_wp_blur = NULL;
    g_wp_prev_sharp = NULL;
    g_wp_prev_blur = NULL;
    g_wp_fade_active = false;
}

static inline uint32_t div255(uint32_t v)
{
    return (v + 1 + (v >> 8)) >> 8;
}

static inline void blend_pixel(int x, int y, uint32_t col, uint8_t alpha)
{
    if (x < g_clip_x0 || x >= g_clip_x1 || y < g_clip_y0 || y >= g_clip_y1 || alpha == 0)
        return;
    if (alpha == 255) {
        fb[y * UI_W + x] = col | 0xFF000000U;
        return;
    }
    uint32_t dst = fb[y * UI_W + x];
    uint32_t inv = 255 - alpha;
    uint32_t r = div255((((col >> 16) & 0xFF) * alpha) + (((dst >> 16) & 0xFF) * inv));
    uint32_t g = div255((((col >> 8) & 0xFF) * alpha) + (((dst >> 8) & 0xFF) * inv));
    uint32_t b = div255(((col & 0xFF) * alpha) + ((dst & 0xFF) * inv));
    fb[y * UI_W + x] = 0xFF000000U | (r << 16) | (g << 8) | b;
}

static inline void blend_span_fast(uint32_t *row, int x0, int x1, uint32_t col, uint8_t alpha)
{
    if (x0 >= x1 || alpha == 0) return;
    if (alpha == 255) {
        uint32_t c = col | 0xFF000000U;
        for (int px = x0; px < x1; px++) row[px] = c;
        return;
    }
    uint32_t sr = ((col >> 16) & 0xFF) * alpha;
    uint32_t sg = ((col >> 8) & 0xFF) * alpha;
    uint32_t sb = (col & 0xFF) * alpha;
    uint32_t inv = 255 - alpha;
    if (g_wp_is_unblurred && g_wp_blur) {
        ptrdiff_t row_off = row - fb;
        if (g_wp_fade_active && g_wp_prev_blur) {
            uint32_t fa = g_wp_fade_fa, finv = 256 - fa;
            const uint32_t *pb = g_wp_prev_blur + row_off;
            const uint32_t *cb = g_wp_blur + row_off;
            for (int px = x0; px < x1; px++) {
                uint32_t p = pb[px], c = cb[px];
                uint32_t rb = ((((p & 0x00FF00FFU) * finv) + ((c & 0x00FF00FFU) * fa)) >> 8) & 0x00FF00FFU;
                uint32_t g0 = ((((p & 0x0000FF00U) * finv) + ((c & 0x0000FF00U) * fa)) >> 8) & 0x0000FF00U;
                uint32_t dst = 0xFF000000U | rb | g0;
                uint32_t r = div255(sr + (((dst >> 16) & 0xFF) * inv));
                uint32_t g = div255(sg + (((dst >> 8) & 0xFF) * inv));
                uint32_t b = div255(sb + ((dst & 0xFF) * inv));
                row[px] = 0xFF000000U | (r << 16) | (g << 8) | b;
            }
        } else {
            const uint32_t *brow = g_wp_blur + row_off;
            for (int px = x0; px < x1; px++) {
                uint32_t dst = brow[px];
                uint32_t r = div255(sr + (((dst >> 16) & 0xFF) * inv));
                uint32_t g = div255(sg + (((dst >> 8) & 0xFF) * inv));
                uint32_t b = div255(sb + ((dst & 0xFF) * inv));
                row[px] = 0xFF000000U | (r << 16) | (g << 8) | b;
            }
        }
        return;
    }
    for (int px = x0; px < x1; px++) {
        uint32_t dst = row[px];
        uint32_t r = div255(sr + (((dst >> 16) & 0xFF) * inv));
        uint32_t g = div255(sg + (((dst >> 8) & 0xFF) * inv));
        uint32_t b = div255(sb + ((dst & 0xFF) * inv));
        row[px] = 0xFF000000U | (r << 16) | (g << 8) | b;
    }
}

void gfx_clear(uint32_t color)
{
    uint32_t c = color | 0xFF000000U;
    for (int i = 0; i < UI_W * UI_H; i++)
        fb[i] = c;
}

static uint32_t g_trans_prev[UI_W * UI_H];
static uint32_t g_trans_cur[UI_W * UI_H];
static bool     g_trans_has_prev = false;

void gfx_trans_capture_prev(void)
{
    memcpy(g_trans_prev, fb, sizeof(g_trans_prev));
    g_trans_has_prev = true;
}

void gfx_trans_composite(float progress, int dir, int kind)
{
    if (!g_trans_has_prev || dir == 0) return;
    if (progress < 0.0f) progress = 0.0f;
    if (progress > 1.0f) progress = 1.0f;
    float inv = 1.0f - progress;
    float ease = 1.0f - inv * inv * inv; /* cubic ease-out */
    memcpy(g_trans_cur, fb, sizeof(g_trans_cur));

    /* Slide top header bar only on dual-pane <-> single-pane (kind 1 & 2); keep fixed otherwise */
    const int hdr_h = (kind == 1 || kind == 2) ? 0 : 30;
    const int half_w = UI_W / 2; /* 240 */

    if (kind == 1) {
        /* Split -> Full (slide-l.mp4): left pane slides LEFT, right pane slides RIGHT, revealing new full screen */
        int shift = (int)roundf(ease * (float)half_w);
        int left_vis = half_w - shift;
        int right_x0 = half_w + shift;
        int right_vis = UI_W - right_x0;
        for (int y = hdr_h; y < UI_H; y++) {
            uint32_t *dst = fb + y * UI_W;
            const uint32_t *old_row = g_trans_prev + y * UI_W;
            /* dst already holds g_trans_cur (the revealed full screen) */
            if (left_vis > 0)
                memcpy(dst, old_row + shift, (size_t)left_vis * sizeof(uint32_t));
            if (right_vis > 0)
                memcpy(dst + right_x0, old_row + half_w, (size_t)right_vis * sizeof(uint32_t));
        }
    } else if (kind == 2) {
        /* Full -> Split (slide-l.mp4): left pane slides IN from left, right pane slides IN from right */
        int shift = (int)roundf(ease * (float)half_w);
        int right_x0 = UI_W - shift;
        for (int y = hdr_h; y < UI_H; y++) {
            uint32_t *dst = fb + y * UI_W;
            const uint32_t *old_row = g_trans_prev + y * UI_W;
            const uint32_t *new_row = g_trans_cur + y * UI_W;
            memcpy(dst, old_row, (size_t)UI_W * sizeof(uint32_t));
            if (shift > 0) {
                memcpy(dst, new_row + (half_w - shift), (size_t)shift * sizeof(uint32_t));
                memcpy(dst + right_x0, new_row + half_w, (size_t)shift * sizeof(uint32_t));
            }
        }
    } else if (kind == 3) {
        /* Split -> Split (e.g. Home <-> Music): right pane stays fixed, only left 240px list slides */
        int shift = (int)roundf(ease * (float)half_w);
        for (int y = hdr_h; y < UI_H; y++) {
            uint32_t *dst = fb + y * UI_W;
            const uint32_t *old_row = g_trans_prev + y * UI_W;
            const uint32_t *new_row = g_trans_cur + y * UI_W;
            if (dir > 0) {
                int split = half_w - shift;
                if (split > 0) memcpy(dst, old_row + shift, (size_t)split * sizeof(uint32_t));
                if (shift > 0) memcpy(dst + split, new_row, (size_t)shift * sizeof(uint32_t));
            } else {
                int rem = half_w - shift;
                if (shift > 0) memcpy(dst, new_row + rem, (size_t)shift * sizeof(uint32_t));
                if (rem > 0)   memcpy(dst + shift, old_row, (size_t)rem * sizeof(uint32_t));
            }
        }
    } else {
        /* Full -> Full: slide body (y = 30..359) horizontally across 480px */
        int shift = (int)roundf(ease * (float)UI_W);
        for (int y = hdr_h; y < UI_H; y++) {
            uint32_t *dst = fb + y * UI_W;
            const uint32_t *old_row = g_trans_prev + y * UI_W;
            const uint32_t *new_row = g_trans_cur + y * UI_W;
            if (dir > 0) {
                int split = UI_W - shift;
                if (split > 0) memcpy(dst, old_row + shift, (size_t)split * sizeof(uint32_t));
                if (shift > 0) memcpy(dst + split, new_row, (size_t)shift * sizeof(uint32_t));
            } else {
                int rem = UI_W - shift;
                if (shift > 0) memcpy(dst, new_row + rem, (size_t)shift * sizeof(uint32_t));
                if (rem > 0)   memcpy(dst + shift, old_row, (size_t)rem * sizeof(uint32_t));
            }
        }
    }
}

void gfx_present(void)
{
    inni_fb_present_xrgb8888(fb);
}

void gfx_fill_vgrad(int x, int y, int w, int h, uint32_t top_col, uint32_t bot_col)
{
    if (w <= 0 || h <= 0) return;
    int x0 = x < g_clip_x0 ? g_clip_x0 : x;
    int x1 = (x + w) > g_clip_x1 ? g_clip_x1 : (x + w);
    int y0 = y < g_clip_y0 ? g_clip_y0 : y;
    int y1 = (y + h) > g_clip_y1 ? g_clip_y1 : (y + h);
    if (x0 >= x1 || y0 >= y1) return;

    int tr = (top_col >> 16) & 0xFF, tg = (top_col >> 8) & 0xFF, tb = top_col & 0xFF;
    int br = (bot_col >> 16) & 0xFF, bg = (bot_col >> 8) & 0xFF, bb = bot_col & 0xFF;
    int denom = (h > 1) ? (h - 1) : 1;

    for (int py = y0; py < y1; py++) {
        int dy = py - y;
        uint32_t r = (uint32_t)(tr + ((br - tr) * dy) / denom);
        uint32_t g = (uint32_t)(tg + ((bg - tg) * dy) / denom);
        uint32_t b = (uint32_t)(tb + ((bb - tb) * dy) / denom);
        uint32_t col = 0xFF000000U | (r << 16) | (g << 8) | b;
        uint32_t *row = &fb[py * UI_W + x0];
        for (int px = x0; px < x1; px++) *row++ = col;
    }
}

/* Precomputed Apple iPod Classic 7G right-pane steel-blue cubic surface + left drop shadow */
static uint32_t *g_ipod_pane_buf = NULL;

static void ensure_ipod_pane_buf(void)
{
    if (g_ipod_pane_buf) return;
    g_ipod_pane_buf = (uint32_t *)malloc(240 * UI_H * sizeof(uint32_t));
    if (!g_ipod_pane_buf) return;
    static const double poly[3][10] = {
        {150.44, 20.54, 24.47, -85.33, -7.72, -295.93, 43.97, 17.20, 15.44, 186.18},
        {172.67,  3.11, 26.26, -55.58,  1.50, -337.45, 28.53,  0.96, 26.97, 213.68},
        {188.49, 13.23, 23.87, -89.19, 21.19, -359.54, 49.78, -9.46, 19.82, 226.38},
    };
    for (int y = 0; y < UI_H; y++) {
        double v = ((double)y + 0.5) / (double)UI_H;
        double v2 = v * v, v3 = v2 * v;
        for (int x = 0; x < 240; x++) {
            double u = ((double)x + 0.5) / 240.0;
            double u2 = u * u, u3 = u2 * u;
            double ch[3];
            for (int c = 0; c < 3; c++) {
                const double *p = poly[c];
                double val = p[0] + p[1]*u + p[2]*v + p[3]*u2 + p[4]*u*v + p[5]*v2
                           + p[6]*u3 + p[7]*u2*v + p[8]*u*v2 + p[9]*v3;
                if (x < 16) {
                    /* Soft drop shadow cast from left white menu list */
                    double sh = 0.36 * (1.0 - (double)x / 16.0) * (1.0 - (double)x / 16.0);
                    val *= (1.0 - sh);
                }
                if (val < 0.0) val = 0.0;
                if (val > 255.0) val = 255.0;
                ch[c] = val;
            }
            g_ipod_pane_buf[y * 240 + x] = 0xFF000000U
                | ((uint32_t)(ch[0] + 0.5) << 16)
                | ((uint32_t)(ch[1] + 0.5) << 8)
                |  (uint32_t)(ch[2] + 0.5);
        }
    }
}

void gfx_draw_ipod_pane(int x0)
{
    ensure_ipod_pane_buf();
    if (!g_ipod_pane_buf) {
        gfx_fill_vgrad(x0, 0, UI_W - x0, UI_H, 0xFF8399AEU, 0xFF222D38U);
        return;
    }
    for (int y = 0; y < UI_H; y++) {
        const uint32_t *src = &g_ipod_pane_buf[y * 240];
        for (int x = 0; x < 240; x++) {
            int dx = x0 + x;
            if (dx >= 0 && dx < UI_W)
                fb[y * UI_W + dx] = src[x];
        }
    }
}

void gfx_draw_ipod_titlebar(int w)
{
    if (w <= 0) return;
    if (w > UI_W) w = UI_W;
    gfx_fill_vgrad(0, 0, w, 29, 0xFFEEEEEEU, 0xFFB8B8B8U);
    gfx_fill_rect(0, 29, w, 1, 0xFF707070U);
}

/* =========================================================================
 * Native 1.5x (480x360) PNG Bitmap Cache (Classic 7G assets)
 * ========================================================================= */
#define PEAR_BMP_CACHE_MAX 36
struct pear_bmp_entry {
    char     name[48];
    int      w;
    int      h;
    uint8_t *rgba;
    bool     tried;
};
static struct pear_bmp_entry g_pear_bmps[PEAR_BMP_CACHE_MAX];

static const struct pear_bmp_entry *get_pear_bmp(const char *name)
{
    if (!name || !name[0]) return NULL;
    for (int i = 0; i < PEAR_BMP_CACHE_MAX; i++) {
        if (g_pear_bmps[i].tried && strcmp(g_pear_bmps[i].name, name) == 0)
            return g_pear_bmps[i].rgba ? &g_pear_bmps[i] : NULL;
    }
    int slot = -1;
    for (int i = 0; i < PEAR_BMP_CACHE_MAX; i++) {
        if (!g_pear_bmps[i].tried) { slot = i; break; }
    }
    if (slot < 0) return NULL;

    struct pear_bmp_entry *e = &g_pear_bmps[slot];
    snprintf(e->name, sizeof(e->name), "%s", name);
    e->tried = true;
    e->rgba = NULL;
    e->w = e->h = 0;

    static const char * const roots[] = {
        "/mnt/sdcard/.pear/bitmaps",
        "/.pear/bitmaps",
        NULL
    };
    char path[256];
    for (int r = 0; roots[r]; r++) {
        snprintf(path, sizeof(path), "%s/%s.png", roots[r], name);
        size_t fsz = 0;
        unsigned char *fbuf = read_entire_file(path, &fsz);
        if (fbuf && fsz > 0) {
            int w = 0, h = 0, ch = 0;
            unsigned char *px = stbi_load_from_memory(fbuf, (int)fsz, &w, &h, &ch, 4);
            free(fbuf);
            if (px && w > 0 && h > 0) {
                e->rgba = px;
                e->w = w;
                e->h = h;
                return e;
            }
            if (px) stbi_image_free(px);
        } else {
            free(fbuf);
        }
    }
    return NULL;
}

static void blit_pear_bmp_sub(const struct pear_bmp_entry *e, int dx, int dy,
                              int src_y0, int sub_w, int sub_h)
{
    if (!e || !e->rgba || sub_w <= 0 || sub_h <= 0) return;
    if (sub_w > e->w) sub_w = e->w;
    if (src_y0 < 0) src_y0 = 0;
    if (src_y0 + sub_h > e->h) sub_h = e->h - src_y0;
    if (sub_h <= 0) return;
    for (int row = 0; row < sub_h; row++) {
        int py = dy + row;
        if (py < g_clip_y0 || py >= g_clip_y1) continue;
        const uint8_t *srow = e->rgba + (size_t)(src_y0 + row) * (size_t)e->w * 4U;
        for (int col = 0; col < sub_w; col++) {
            int px = dx + col;
            if (px < g_clip_x0 || px >= g_clip_x1) continue;
            uint8_t a = srow[col * 4 + 3];
            if (a == 0) continue;
            uint32_t c = ((uint32_t)srow[col * 4 + 0] << 16) |
                         ((uint32_t)srow[col * 4 + 1] << 8)  |
                         ((uint32_t)srow[col * 4 + 2]);
            if (a == 255)
                fb[py * UI_W + px] = 0xFF000000U | c;
            else
                blend_pixel(px, py, c, a);
        }
    }
}

bool gfx_draw_bitmap(const char *name, int x, int y)
{
    const struct pear_bmp_entry *e = get_pear_bmp(name);
    if (!e) return false;
    blit_pear_bmp_sub(e, x, y, 0, e->w, e->h);
    return true;
}

bool gfx_draw_bitmap_tinted(const char *name, int x, int y, uint32_t color)
{
    const struct pear_bmp_entry *e = get_pear_bmp(name);
    if (!e || !e->rgba) return false;
    uint32_t rgb = color & 0x00FFFFFFU;
    uint8_t ca = (uint8_t)((color >> 24) & 0xFFU);
    if (ca == 0) ca = 255;
    for (int row = 0; row < e->h; row++) {
        int py = y + row;
        if (py < g_clip_y0 || py >= g_clip_y1) continue;
        const uint8_t *srow = e->rgba + (size_t)row * (size_t)e->w * 4U;
        for (int col = 0; col < e->w; col++) {
            int px = x + col;
            if (px < g_clip_x0 || px >= g_clip_x1) continue;
            uint8_t a = (uint8_t)(((uint32_t)srow[col * 4 + 3] * (uint32_t)ca) / 255U);
            if (a == 0) continue;
            if (a == 255)
                fb[py * UI_W + px] = 0xFF000000U | rgb;
            else
                blend_pixel(px, py, rgb, a);
        }
    }
    return true;
}

bool gfx_draw_bitmap_clipped_w(const char *name, int x, int y, int clip_w)
{
    const struct pear_bmp_entry *e = get_pear_bmp(name);
    if (!e) return false;
    if (clip_w <= 0) return true;
    blit_pear_bmp_sub(e, x, y, 0, clip_w, e->h);
    return true;
}

bool gfx_draw_bitmap_frame(const char *name, int x, int y, int frame_idx, int total_frames)
{
    const struct pear_bmp_entry *e = get_pear_bmp(name);
    if (!e || total_frames <= 0) return false;
    if (frame_idx < 0) frame_idx = 0;
    if (frame_idx >= total_frames) frame_idx = total_frames - 1;
    int fh = e->h / total_frames;
    if (fh <= 0) return false;
    blit_pear_bmp_sub(e, x, y, frame_idx * fh, e->w, fh);
    return true;
}

void gfx_draw_ipod_pane_shadow(int x0)
{
    for (int col = 0; col < 18; col++) {
        int px = x0 + col;
        if (px < g_clip_x0 || px >= g_clip_x1) continue;
        float t = 1.0f - (float)col / 18.0f;
        uint8_t a = (uint8_t)roundf(t * t * 92.0f);
        if (a == 0) continue;
        for (int py = g_clip_y0; py < g_clip_y1; py++)
            blend_pixel(px, py, 0x00000000U, a);
    }
}

void gfx_draw_ipod_play_glyph(int x, int y, bool playing)
{
    gfx_draw_bitmap_frame("status_playing", x, y, playing ? 0 : 1, 2);
}

void gfx_draw_radio_reflection(int ox, int x0, int y_foot, int w, int reflect_h, uint32_t ink_rgb, int max_alpha)
{
    const struct pear_bmp_entry *bg = get_pear_bmp("radio_backdrop");
    if (!bg || !bg->rgba || reflect_h <= 0) return;
    int ir = (int)((ink_rgb >> 16) & 0xFF);
    int ig = (int)((ink_rgb >> 8) & 0xFF);
    int ib = (int)(ink_rgb & 0xFF);
    int px0 = x0 < 0 ? 0 : x0;
    int px1 = (x0 + w) > UI_W ? UI_W : (x0 + w);
    for (int d = 0; d < reflect_h; d++) {
        int from = y_foot - d;
        int to = y_foot + 1 + d;
        if (from < 33 || to >= 298) break;
        int alpha = max_alpha * (reflect_h - d) / reflect_h;
        if (alpha <= 0) break;
        for (int px = px0; px < px1; px++) {
            int bx = px - ox;
            if (bx < 0 || bx >= bg->w || from >= bg->h) continue;
            const uint8_t *bp = bg->rgba + ((size_t)from * (size_t)bg->w + (size_t)bx) * 4;
            int gr = bp[0], gg = bp[1], gb = bp[2];
            uint32_t cur = fb[from * UI_W + px];
            int pr = (int)((cur >> 16) & 0xFF) - gr;
            int pg = (int)((cur >> 8) & 0xFF) - gg;
            int pb = (int)(cur & 0xFF) - gb;
            int dr = ir - gr, dg = ig - gg, db = ib - gb;
            int den = dr * dr + dg * dg + db * db;
            if (den < 48) continue;
            int share = (pr * dr + pg * dg + pb * db) * 256 / den;
            if (share <= 0) continue;
            if (share > 256) share = 256;
            int a = (share * alpha) >> 8;
            if (a > 0) blend_pixel(px, to, ink_rgb & 0x00FFFFFFU, (uint8_t)a);
        }
    }
}

static void blit_pear_bmp_stretch_w(const char *name, int x, int y, int dst_w, int clip_w)
{
    const struct pear_bmp_entry *e = get_pear_bmp(name);
    if (!e || !e->rgba || dst_w <= 0 || clip_w <= 0) return;
    if (clip_w > dst_w) clip_w = dst_w;
    int cap = 8;
    if (cap * 2 > e->w) cap = e->w / 2;
    if (cap * 2 > dst_w) cap = dst_w / 2;
    int mid_src = e->w - cap * 2;
    int mid_dst = dst_w - cap * 2;
    for (int row = 0; row < e->h; row++) {
        int py = y + row;
        if (py < g_clip_y0 || py >= g_clip_y1) continue;
        const uint8_t *srow = e->rgba + (size_t)row * (size_t)e->w * 4U;
        for (int col = 0; col < clip_w; col++) {
            int px = x + col;
            if (px < g_clip_x0 || px >= g_clip_x1) continue;
            int sc;
            if (col < cap) sc = col;
            else if (col >= dst_w - cap) sc = e->w - (dst_w - col);
            else sc = cap + (mid_dst > 0 ? ((col - cap) * mid_src) / mid_dst : 0);
            if (sc < 0) sc = 0;
            if (sc >= e->w) sc = e->w - 1;
            uint8_t a = srow[sc * 4 + 3];
            if (a == 0) continue;
            uint32_t c = ((uint32_t)srow[sc * 4 + 0] << 16) |
                         ((uint32_t)srow[sc * 4 + 1] << 8)  |
                         ((uint32_t)srow[sc * 4 + 2]);
            if (a == 255) fb[py * UI_W + px] = 0xFF000000U | c;
            else blend_pixel(px, py, c, a);
        }
    }
}

void gfx_draw_ipod_np_bar(int x, int y, int w, float ratio, bool scrubber, bool show_reflect)
{
    (void)show_reflect;
    if (w <= 4) return;
    if (ratio < 0.0f) ratio = 0.0f;
    if (ratio > 1.0f) ratio = 1.0f;
    blit_pear_bmp_stretch_w("bar_track", x, y, w, w);
    if (!scrubber) {
        int fw = (int)roundf(ratio * (float)w);
        if (fw > 0)
            blit_pear_bmp_stretch_w("bar_fill", x, y, w, fw);
    } else {
        int kx = x + (int)roundf(ratio * (float)(w - 20));
        gfx_draw_bitmap("scrub_knob", kx, y);
    }
}

void gfx_draw_ipod_disk_bar(int x, int y, int w, int h, float used_ratio)
{
    (void)w; (void)h;
    if (used_ratio < 0.0f) used_ratio = 0.0f;
    if (used_ratio > 1.0f) used_ratio = 1.0f;
    gfx_draw_bitmap("disk_track", x, y);
    int fw = (int)roundf(used_ratio * 186.0f);
    if (fw > 0)
        gfx_draw_bitmap_clipped_w("disk_fill", x, y, fw);
}

void gfx_draw_ipod_stars(int x, int y, int rating_0_10, bool large)
{
    if (rating_0_10 < 0) rating_0_10 = 0;
    if (rating_0_10 > 10) rating_0_10 = 10;
    if (large)
        gfx_draw_bitmap_frame("stars_big", x, y, rating_0_10, 11);
    else
        gfx_draw_bitmap_frame("ratings_small", x, y, rating_0_10, 11);
}

void gfx_draw_ipod_chevron(int x, int y, uint32_t color)
{
    bool white = (((color >> 16) & 0xFF) + ((color >> 8) & 0xFF) + (color & 0xFF)) > 380;
    gfx_draw_bitmap(white ? "chevron_white" : "chevron_black", x, y);
}

void gfx_fill_rect(int x, int y, int w, int h, uint32_t color)
{
    uint8_t a = (uint8_t)((color >> 24) & 0xFF);
    if (a == 0) a = 255;
    int x0 = x < 0 ? 0 : x;
    int y0 = y < g_clip_y0 ? g_clip_y0 : y;
    int x1 = (x + w > UI_W) ? UI_W : x + w;
    int y1 = (y + h > g_clip_y1) ? g_clip_y1 : y + h;
    for (int py = y0; py < y1; py++)
        blend_span_fast(fb + py * UI_W, x0, x1, color, a);
}

static float corner_inset_f(int r, float exp_p, float dy)
{
    if (dy <= 0.0f || r <= 0) return 0.0f;
    if (dy >= (float)r) return (float)r;
    if (exp_p <= 2.01f) {
        float rr = (float)r;
        return rr - sqrtf(rr * rr - dy * dy);
    }
    float v = dy / (float)r;
    float vn = powf(v, exp_p);
    float rem = 1.0f - vn;
    float x_lim = (rem > 0.0f) ? (float)r * powf(rem, 1.0f / exp_p) : 0.0f;
    return (float)r - x_lim;
}

#define CORNER_CACHE_MAX 64
struct corner_cache_entry {
    int   r;
    int   exp_x10;
    bool  valid;
    float insets[65];
};
static struct corner_cache_entry g_corner_cache[CORNER_CACHE_MAX];
static int g_corner_cache_next = 0;

static int calc_corner_exp_x10(int r, int w, int h)
{
    int min_d = (w < h) ? w : h;
    if (min_d <= 0 || r * 2 >= min_d) return 20;
    float ratio = (float)(r * 2) / (float)min_d;
    if (ratio <= 0.5f) return 32;
    float t = (ratio - 0.5f) * 2.0f;
    int px10 = (int)roundf((3.2f - 1.2f * t) * 10.0f);
    if (px10 < 20) px10 = 20;
    if (px10 > 32) px10 = 32;
    return px10;
}

static const float *get_corner_insets_aa(int r, int exp_x10)
{
    for (int i = 0; i < CORNER_CACHE_MAX; i++) {
        if (g_corner_cache[i].valid && g_corner_cache[i].r == r && g_corner_cache[i].exp_x10 == exp_x10)
            return g_corner_cache[i].insets;
    }
    struct corner_cache_entry *e = &g_corner_cache[g_corner_cache_next];
    g_corner_cache_next = (g_corner_cache_next + 1) % CORNER_CACHE_MAX;
    e->r = r;
    e->exp_x10 = exp_x10;
    e->valid = true;
    float exp_p = (float)exp_x10 * 0.1f;
    for (int dy = 0; dy < r; dy++) {
        float sum = 0.0f;
        for (int s = 0; s < 4; s++) {
            float sub_dy = (float)dy + (0.125f + 0.25f * (float)s);
            sum += corner_inset_f(r, exp_p, sub_dy);
        }
        e->insets[dy] = sum * 0.25f;
    }
    return e->insets;
}

void gfx_fill_round_rect(int x, int y, int w, int h, int r, uint32_t color)
{
    if (w <= 0 || h <= 0) return;
    int exp_x10 = calc_corner_exp_x10(r, w, h);
    if (r * 2 > w) r = w / 2;
    if (r * 2 > h) r = h / 2;
    if (r > 64) r = 64;
    uint8_t a = (uint8_t)((color >> 24) & 0xFF);
    if (a == 0) a = 255;

    const float *insets = (r > 0) ? get_corner_insets_aa(r, exp_x10) : NULL;

    int py0 = y < g_clip_y0 ? g_clip_y0 : y;
    int py1 = (y + h) > g_clip_y1 ? g_clip_y1 : (y + h);
    for (int py = py0; py < py1; py++) {
        int dy = -1;
        if (py < y + r) dy = (y + r - 1) - py;
        else if (py >= y + h - r) dy = py - (y + h - r);

        float ins_f = (insets && dy >= 0 && dy < r) ? insets[dy] : 0.0f;
        int ins_i = (int)ins_f;
        float frac = ins_f - (float)ins_i;
        uint8_t edge_a = (uint8_t)((1.0f - frac) * (float)a);

        int rx0 = x + ins_i;
        int rx1 = x + w - ins_i;
        if (ins_f > 0.0f && edge_a > 0) {
            if (rx0 >= 0 && rx0 < UI_W) blend_pixel(rx0, py, color, edge_a);
            if (rx1 - 1 >= 0 && rx1 - 1 < UI_W && rx1 - 1 != rx0) blend_pixel(rx1 - 1, py, color, edge_a);
            rx0++;
            rx1--;
        }

        if (rx0 < 0) rx0 = 0;
        if (rx1 > UI_W) rx1 = UI_W;
        blend_span_fast(fb + py * UI_W, rx0, rx1, color, a);
    }
}

void gfx_fill_round_rect_corners(int x, int y, int w, int h, int rtl, int rtr, int rbl, int rbr, uint32_t color)
{
    if (w <= 0 || h <= 0) return;
    int max_r = (w < h ? w : h) / 2;
    if (max_r > 64) max_r = 64;
    if (rtl > max_r) rtl = max_r;
    if (rtr > max_r) rtr = max_r;
    if (rbl > max_r) rbl = max_r;
    if (rbr > max_r) rbr = max_r;
    if (rtl < 0) rtl = 0;
    if (rtr < 0) rtr = 0;
    if (rbl < 0) rbl = 0;
    if (rbr < 0) rbr = 0;

    uint8_t a = (uint8_t)((color >> 24) & 0xFF);
    if (a == 0) a = 255;

    const float *itl = (rtl > 0) ? get_corner_insets_aa(rtl, calc_corner_exp_x10(rtl, w, h)) : NULL;
    const float *itr = (rtr > 0) ? get_corner_insets_aa(rtr, calc_corner_exp_x10(rtr, w, h)) : NULL;
    const float *ibl = (rbl > 0) ? get_corner_insets_aa(rbl, calc_corner_exp_x10(rbl, w, h)) : NULL;
    const float *ibr = (rbr > 0) ? get_corner_insets_aa(rbr, calc_corner_exp_x10(rbr, w, h)) : NULL;

    int py0 = y < g_clip_y0 ? g_clip_y0 : y;
    int py1 = y + h > g_clip_y1 ? g_clip_y1 : y + h;

    for (int py = py0; py < py1; py++) {
        float ins_l = 0.0f, ins_r = 0.0f;
        if (py < y + rtl && itl) ins_l = itl[(y + rtl - 1) - py];
        else if (py >= y + h - rbl && ibl) ins_l = ibl[py - (y + h - rbl)];
        if (py < y + rtr && itr) ins_r = itr[(y + rtr - 1) - py];
        else if (py >= y + h - rbr && ibr) ins_r = ibr[py - (y + h - rbr)];

        int il = (int)ins_l, ir = (int)ins_r;
        uint8_t al = (uint8_t)((1.0f - (ins_l - (float)il)) * (float)a);
        uint8_t ar = (uint8_t)((1.0f - (ins_r - (float)ir)) * (float)a);
        int rx0 = x + il;
        int rx1 = x + w - ir;
        if (ins_l > 0.0f && al > 0) {
            if (rx0 >= 0 && rx0 < UI_W) blend_pixel(rx0, py, color, al);
            rx0++;
        }
        if (ins_r > 0.0f && ar > 0) {
            if (rx1 - 1 >= 0 && rx1 - 1 < UI_W && rx1 - 1 >= rx0) blend_pixel(rx1 - 1, py, color, ar);
            rx1--;
        }
        if (rx0 < 0) rx0 = 0;
        if (rx1 > UI_W) rx1 = UI_W;
        blend_span_fast(fb + py * UI_W, rx0, rx1, color, a);
    }
}

void gfx_draw_figma_slider(int x, int y, int w, int h, float ratio, bool neutral, bool slim)
{
    if (h <= 0) h = slim ? 38 : 60;
    if (ratio < 0.0f) ratio = 0.0f;
    if (ratio > 1.0f) ratio = 1.0f;

    gfx_fill_round_rect(x, y, w, h, 40, 0xFF000000U | COL_MODAL_HI);

    int pad_x = 10, pad_y = 8, gap = 6, handle_w = 10;
    int ix = x + pad_x;
    int iy = y + pad_y;
    int iw = w - pad_x * 2;
    int ih = h - pad_y * 2;
    if (iw <= handle_w + gap * 2 || ih <= 4) return;

    int avail = iw - handle_w - gap * 2;
    int lw = (int)roundf(ratio * (float)avail);
    if (lw < 0) lw = 0;
    if (lw > avail) lw = avail;

    int hx = ix + lw + gap;
    int rx = hx + handle_w + gap;
    int rw = (ix + iw) - rx;

    int inner_r = slim ? 8 : 12;
    if (lw > 0) {
        uint32_t lcol = neutral ? COL_SURFACE_HI : COL_ACCENT;
        int r_right = neutral ? inner_r : 100;
        gfx_fill_round_rect_corners(ix, iy, lw, ih, 100, r_right, 100, r_right, lcol);
    }
    gfx_fill_round_rect(hx, iy, handle_w, ih, 100, 0xFFFFFFFFU);
    if (rw > 0) {
        gfx_fill_round_rect_corners(rx, iy, rw, ih, inner_r, 100, inner_r, 100, COL_SURFACE_HI);
    }
}

void gfx_stroke_round_rect(int x, int y, int w, int h, int r, int thickness, uint32_t color)
{
    if (w <= 0 || h <= 0 || thickness <= 0) return;
    int exp_x10 = calc_corner_exp_x10(r, w, h);
    if (r * 2 > w) r = w / 2;
    if (r * 2 > h) r = h / 2;
    if (r > 64) r = 64;
    uint8_t a = (uint8_t)((color >> 24) & 0xFF);
    if (a == 0) a = 255;

    const float *outer = (r > 0) ? get_corner_insets_aa(r, exp_x10) : NULL;
    int ir = r - thickness;
    const float *inner = (ir > 0) ? get_corner_insets_aa(ir, exp_x10) : NULL;

    int py0 = y < g_clip_y0 ? g_clip_y0 : y;
    int py1 = (y + h) > g_clip_y1 ? g_clip_y1 : (y + h);
    for (int py = py0; py < py1; py++) {
        int dy = -1;
        if (py < y + r) dy = (y + r - 1) - py;
        else if (py >= y + h - r) dy = py - (y + h - r);

        float o_f = (outer && dy >= 0 && dy < r) ? outer[dy] : 0.0f;
        int o_i = (int)o_f;
        uint8_t o_ea = (uint8_t)((1.0f - (o_f - (float)o_i)) * (float)a);
        int ox0 = x + o_i;
        int ox1 = x + w - o_i;
        uint32_t *row = fb + py * UI_W;

        bool top_bot = (py < y + thickness || py >= y + h - thickness);
        if (top_bot) {
            if (o_f > 0.0f && o_ea > 0) {
                if (ox0 >= 0 && ox0 < UI_W) blend_pixel(ox0, py, color, o_ea);
                if (ox1 - 1 >= 0 && ox1 - 1 < UI_W && ox1 - 1 != ox0) blend_pixel(ox1 - 1, py, color, o_ea);
                ox0++; ox1--;
            }
            if (ox0 < 0) ox0 = 0;
            if (ox1 > UI_W) ox1 = UI_W;
            blend_span_fast(row, ox0, ox1, color, a);
        } else {
            int idy = -1;
            int iy = y + thickness;
            int ih = h - thickness * 2;
            if (ir > 0) {
                if (py < iy + ir) idy = (iy + ir - 1) - py;
                else if (py >= iy + ih - ir) idy = py - (iy + ih - ir);
            }
            float i_f = (inner && idy >= 0 && idy < ir) ? inner[idy] : 0.0f;
            int i_i = (int)i_f;
            uint8_t i_ea = (uint8_t)((i_f - (float)i_i) * (float)a);
            int ix0 = x + thickness + i_i;
            int ix1 = x + w - thickness - i_i;

            if (o_f > 0.0f && o_ea > 0) {
                if (ox0 >= 0 && ox0 < UI_W) blend_pixel(ox0, py, color, o_ea);
                if (ox1 - 1 >= 0 && ox1 - 1 < UI_W && ox1 - 1 != ox0) blend_pixel(ox1 - 1, py, color, o_ea);
                ox0++; ox1--;
            }
            int lx0 = ox0 < 0 ? 0 : ox0;
            int lx1 = ix0 > UI_W ? UI_W : ix0;
            blend_span_fast(row, lx0, lx1, color, a);
            int rx0 = ix1 < 0 ? 0 : ix1;
            int rx1 = ox1 > UI_W ? UI_W : ox1;
            blend_span_fast(row, rx0, rx1, color, a);
            if (i_f > 0.0f && i_ea > 0) {
                if (ix0 >= 0 && ix0 < UI_W) blend_pixel(ix0, py, color, i_ea);
                if (ix1 - 1 >= 0 && ix1 - 1 < UI_W && ix1 - 1 != ix0) blend_pixel(ix1 - 1, py, color, i_ea);
            }
        }
    }
}

void gfx_draw_battery_icon(int x, int y, int pct, bool charging, uint32_t color)
{
    (void)color;
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    int lvl = (pct * 20 + 50) / 100;
    if (lvl < 0) lvl = 0;
    if (lvl > 20) lvl = 20;
    int frame = charging ? (22 + lvl) : (1 + lvl);
    gfx_draw_bitmap_frame("status_battery", x, y, frame, 43);
}

void gfx_draw_battery_icon_mono(int x, int y, int pct, bool charging, uint32_t color)
{
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    uint32_t col = (color & 0xFF000000U) ? color : (0xFF000000U | color);
    /* 39x20 monotone iPod Classic battery: 35x20 body + 3x8 right nub */
    int bw = 35, bh = 20;
    gfx_fill_rect(x, y, bw, 2, col);
    gfx_fill_rect(x, y + bh - 2, bw, 2, col);
    gfx_fill_rect(x, y, 2, bh, col);
    gfx_fill_rect(x + bw - 2, y, 2, bh, col);
    gfx_fill_rect(x + bw, y + 6, 3, 8, col);
    int inner_w = bw - 8;
    int fill_w = (inner_w * pct + 50) / 100;
    if (pct > 0 && fill_w < 2) fill_w = 2;
    if (fill_w > inner_w) fill_w = inner_w;
    if (fill_w > 0)
        gfx_fill_rect(x + 4, y + 4, fill_w, bh - 8, col);
    if (charging) {
        /* Subtle charging bolt cutout/accent in center */
        uint32_t bolt = ((col & 0x00FFFFFFU) == 0x00FFFFFFU) ? 0xFF000000U : 0xFFFFFFFFU;
        gfx_fill_rect(x + 15, y + 6, 5, 2, bolt);
        gfx_fill_rect(x + 13, y + 8, 7, 2, bolt);
        gfx_fill_rect(x + 16, y + 10, 5, 2, bolt);
        gfx_fill_rect(x + 14, y + 12, 4, 2, bolt);
    }
}

static uint64_t g_sb_last_touch_ms = 0;

bool gfx_scrollbar_anim_active(void)
{
    if (!inni_wheel_pads_available() || !inni_wheel_pads_is_enabled())
        return false;
    if (inni_wheel_pads_is_touched()) {
        g_sb_last_touch_ms = gfx_mnow_ms();
        return false;
    }
    if (g_sb_last_touch_ms == 0) return false;
    uint64_t dt = gfx_mnow_ms() - g_sb_last_touch_ms;
    return (dt >= 3000ULL && dt < 3450ULL);
}

void gfx_draw_scrollbar(int x, int y, int h, float scroll_pos, int visible_items, int total_items)
{
    if (total_items <= visible_items || h < 20) return;
    float vis_a = 1.0f;
    if (inni_wheel_pads_available() && inni_wheel_pads_is_enabled()) {
        uint64_t now = gfx_mnow_ms();
        if (inni_wheel_pads_is_touched()) {
            g_sb_last_touch_ms = now;
            vis_a = 1.0f;
        } else if (g_sb_last_touch_ms == 0) {
            return;
        } else {
            uint64_t dt = (now >= g_sb_last_touch_ms) ? (now - g_sb_last_touch_ms) : 0;
            if (dt < 3000ULL) {
                vis_a = 1.0f;
            } else if (dt < 3400ULL) {
                vis_a = 1.0f - (float)(dt - 3000ULL) / 400.0f;
            } else {
                return;
            }
        }
    }
    /* 6px translucent darker capsule (0.5 opacity) with white border (0.6 opacity) */
    int track_w = 6;
    int draw_x = (x + track_w > UI_W - 2) ? (UI_W - track_w - 2) : x;
    float ratio = (float)visible_items / (float)total_items;
    int thumb_h = (int)(h * ratio);
    if (thumb_h < 28) thumb_h = 28;
    if (thumb_h > h) thumb_h = h;
    float max_scroll = (float)(total_items - visible_items);
    float frac = max_scroll > 0.0f ? (scroll_pos / max_scroll) : 0.0f;
    if (frac < 0.0f) frac = 0.0f;
    if (frac > 1.0f) frac = 1.0f;
    int thumb_y = y + (int)((h - thumb_h) * frac);
    uint32_t fill_a = (uint32_t)roundf(128.0f * vis_a);
    uint32_t bord_a = (uint32_t)roundf(153.0f * vis_a);
    if (fill_a > 0)
        gfx_fill_round_rect(draw_x, thumb_y, track_w, thumb_h, 3, (fill_a << 24) | 0x00242628U);
    if (bord_a > 0)
        gfx_stroke_round_rect(draw_x, thumb_y, track_w, thumb_h, 3, 1, (bord_a << 24) | 0x00FFFFFFU);
}

void gfx_blit_rgb565_squircle_pan(int x, int y, int dst_w, int dst_h, int r,
                                  const uint16_t *src, int src_w, int src_h,
                                  float zoom, float pan_x, float pan_y)
{
    if (!src || dst_w <= 0 || dst_h <= 0 || src_w <= 0 || src_h <= 0)
        return;
    if (zoom < 1.0f) zoom = 1.0f;
    if (pan_x < 0.0f) pan_x = 0.0f;
    if (pan_x > 1.0f) pan_x = 1.0f;
    if (pan_y < 0.0f) pan_y = 0.0f;
    if (pan_y > 1.0f) pan_y = 1.0f;

    if (r * 2 > dst_w) r = dst_w / 2;
    if (r * 2 > dst_h) r = dst_h / 2;
    if (r > 64) r = 64;

    const float *insets = (r > 0) ? get_corner_insets_aa(r, 32) : NULL;

    /* Aspect-fill (cover) without stretching, then zoom in by `zoom` */
    float scale_x = (float)src_w / (float)dst_w;
    float scale_y = (float)src_h / (float)dst_h;
    float base_scale = (scale_x < scale_y) ? scale_x : scale_y;
    float step_f = base_scale / zoom;
    float crop_w = (float)dst_w * step_f;
    float crop_h = (float)dst_h * step_f;
    float avail_x = (float)src_w - crop_w;
    float avail_y = (float)src_h - crop_h;
    if (avail_x < 0.0f) avail_x = 0.0f;
    if (avail_y < 0.0f) avail_y = 0.0f;
    float off_x = pan_x * avail_x;
    float off_y = pan_y * avail_y;

    int32_t step_fp = (int32_t)(step_f * 65536.0f);
    int32_t ox_fp   = (int32_t)(off_x * 65536.0f);
    int32_t oy_fp   = (int32_t)(off_y * 65536.0f);

    for (int row = 0; row < dst_h; row++) {
        int py = y + row;
        if (py < g_clip_y0 || py >= g_clip_y1) continue;
        int dy = -1;
        if (row < r) dy = (r - 1) - row;
        else if (row >= dst_h - r) dy = row - (dst_h - r);

        float ins_f = (insets && dy >= 0 && dy < r) ? insets[dy] : 0.0f;
        int ins_i = (int)ins_f;
        uint8_t edge_a = (uint8_t)((1.0f - (ins_f - (float)ins_i)) * 255.0f);

        int sy = (oy_fp + row * step_fp) >> 16;
        if (sy < 0) sy = 0;
        if (sy >= src_h) sy = src_h - 1;
        const uint16_t *srow = src + sy * src_w;
        uint32_t *drow = fb + py * UI_W;

        int c0 = ins_i;
        int c1 = dst_w - ins_i;
        int32_t sx_fp = ox_fp + c0 * step_fp;
        for (int col = c0; col < c1; col++, sx_fp += step_fp) {
            int px = x + col;
            if ((unsigned)px >= UI_W) continue;
            int sx = sx_fp >> 16;
            if (sx < 0) sx = 0;
            else if (sx >= src_w) sx = src_w - 1;
            uint32_t c32 = g_rgb565_lut[srow[sx]];
            if (ins_f > 0.0f && (col == c0 || col == c1 - 1))
                blend_pixel(px, py, c32, edge_a);
            else
                drow[px] = c32;
        }
    }
}

void gfx_blit_rgb565_pan_alpha(int x, int y, int dst_w, int dst_h,
                               const uint16_t *src, int src_w, int src_h,
                               float zoom, float pan_x, float pan_y, uint8_t alpha)
{
    if (!src || dst_w <= 0 || dst_h <= 0 || src_w <= 0 || src_h <= 0 || alpha == 0)
        return;
    if (alpha == 255) {
        gfx_blit_rgb565_squircle_pan(x, y, dst_w, dst_h, 0, src, src_w, src_h, zoom, pan_x, pan_y);
        return;
    }
    if (zoom < 1.0f) zoom = 1.0f;
    if (pan_x < 0.0f) pan_x = 0.0f;
    if (pan_x > 1.0f) pan_x = 1.0f;
    if (pan_y < 0.0f) pan_y = 0.0f;
    if (pan_y > 1.0f) pan_y = 1.0f;

    float scale_x = (float)src_w / (float)dst_w;
    float scale_y = (float)src_h / (float)dst_h;
    float base_scale = (scale_x < scale_y) ? scale_x : scale_y;
    float step_f = base_scale / zoom;
    float avail_x = (float)src_w - (float)dst_w * step_f;
    float avail_y = (float)src_h - (float)dst_h * step_f;
    if (avail_x < 0.0f) avail_x = 0.0f;
    if (avail_y < 0.0f) avail_y = 0.0f;

    int32_t step_fp = (int32_t)(step_f * 65536.0f);
    int32_t ox_fp   = (int32_t)(pan_x * avail_x * 65536.0f);
    int32_t oy_fp   = (int32_t)(pan_y * avail_y * 65536.0f);
    uint32_t fa = alpha, finv = 255U - alpha;

    for (int row = 0; row < dst_h; row++) {
        int py = y + row;
        if (py < g_clip_y0 || py >= g_clip_y1) continue;
        int sy = (oy_fp + row * step_fp) >> 16;
        if (sy < 0) sy = 0;
        if (sy >= src_h) sy = src_h - 1;
        const uint16_t *srow = src + sy * src_w;
        uint32_t *drow = fb + py * UI_W;
        int32_t sx_fp = ox_fp;
        for (int col = 0; col < dst_w; col++, sx_fp += step_fp) {
            int px = x + col;
            if ((unsigned)px >= UI_W) continue;
            int sx = sx_fp >> 16;
            if (sx < 0) sx = 0;
            else if (sx >= src_w) sx = src_w - 1;
            uint32_t s = g_rgb565_lut[srow[sx]];
            uint32_t d = drow[px];
            uint32_t r = div255((((s >> 16) & 0xFF) * fa) + (((d >> 16) & 0xFF) * finv));
            uint32_t g = div255((((s >> 8)  & 0xFF) * fa) + (((d >> 8)  & 0xFF) * finv));
            uint32_t b = div255(((s & 0xFF) * fa) + ((d & 0xFF) * finv));
            drow[px] = 0xFF000000U | (r << 16) | (g << 8) | b;
        }
    }
}

void gfx_blit_rgb565_squircle(int x, int y, int dst_w, int dst_h, int r,
                              const uint16_t *src, int src_w, int src_h)
{
    gfx_blit_rgb565_squircle_pan(x, y, dst_w, dst_h, r, src, src_w, src_h, 1.0f, 0.5f, 0.5f);
}

void gfx_blit_rgb565_fit_zoom(const uint16_t *src, int src_w, int src_h, float zoom)
{
    gfx_clear(0xFF000000U);
    if (!src || src_w <= 0 || src_h <= 0) return;
    if (zoom < 1.0f) zoom = 1.0f;
    float fit_x = (float)UI_W / (float)src_w;
    float fit_y = (float)UI_H / (float)src_h;
    float base_s = (fit_x < fit_y) ? fit_x : fit_y;
    float disp_s = base_s * zoom;

    int32_t inv_s_fp = (int32_t)(65536.0f / disp_s);
    float half_w = (float)UI_W * 0.5f;
    float half_h = (float)UI_H * 0.5f;
    float src_cx = (float)src_w * 0.5f;
    float src_cy = (float)src_h * 0.5f;
    int32_t ox_fp = (int32_t)((src_cx - half_w / disp_s) * 65536.0f);
    int32_t oy_fp = (int32_t)((src_cy - half_h / disp_s) * 65536.0f);

    for (int y = 0; y < UI_H; y++) {
        int sy = (oy_fp + y * inv_s_fp) >> 16;
        if (sy < 0 || sy >= src_h) continue;
        const uint16_t *srow = src + sy * src_w;
        uint32_t *drow = fb + y * UI_W;
        int32_t sx_fp = ox_fp;
        for (int x = 0; x < UI_W; x++, sx_fp += inv_s_fp) {
            int sx = sx_fp >> 16;
            if ((unsigned)sx < (unsigned)src_w)
                drow[x] = g_rgb565_lut[srow[sx]];
        }
    }
}

static uint32_t next_utf8(const char **p)
{
    const unsigned char *s = (const unsigned char *)(*p);
    if (!s || !*s) return 0;
    uint32_t cp;
    if (s[0] < 0x80) {
        cp = s[0];
        *p += 1;
    } else if ((s[0] & 0xE0) == 0xC0 && (s[1] & 0xC0) == 0x80) {
        cp = ((s[0] & 0x1F) << 6) | (s[1] & 0x3F);
        *p += 2;
    } else if ((s[0] & 0xF0) == 0xE0 && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80) {
        cp = ((s[0] & 0x0F) << 12) | ((s[1] & 0x3F) << 6) | (s[2] & 0x3F);
        *p += 3;
    } else if ((s[0] & 0xF8) == 0xF0 && (s[1] & 0xC0) == 0x80 &&
               (s[2] & 0xC0) == 0x80 && (s[3] & 0xC0) == 0x80) {
        cp = ((s[0] & 0x07) << 18) | ((s[1] & 0x3F) << 12) |
             ((s[2] & 0x3F) << 6) | (s[3] & 0x3F);
        *p += 4;
    } else {
        cp = '?';
        *p += 1;
    }
    return cp;
}

static const struct glyph_entry *get_glyph(uint32_t cp, float size_px, enum ui_font_weight w)
{
    if (!g_fonts[w].loaded) return NULL;
    uint16_t sz10 = (uint16_t)(size_px * 10.0f + 0.5f);
    uint32_t h = (cp * 2654435761U) ^ ((uint32_t)sz10 * 40503U) ^ ((uint32_t)w * 97U);
    uint32_t idx = h & GLYPH_CACHE_MASK;

    for (int probe = 0; probe < 4; probe++) {
        uint32_t s = (idx + (uint32_t)probe) & GLYPH_CACHE_MASK;
        if (g_glyphs[s].valid && g_glyphs[s].codepoint == cp &&
            g_glyphs[s].size_x10 == sz10 && g_glyphs[s].weight == (uint8_t)w)
            return &g_glyphs[s];
        if (!g_glyphs[s].valid) {
            idx = s;
            break;
        }
    }

    struct glyph_entry *slot = &g_glyphs[idx];
    if (slot->alpha) { free(slot->alpha); slot->alpha = NULL; }

    stbtt_fontinfo *fi = &g_fonts[w].info;
    int gidx = stbtt_FindGlyphIndex(fi, (int)cp);
    if (gidx == 0) {
        for (int f = 0; f < g_fallback_count; f++) {
            if (!g_fallback_fonts[f].loaded) continue;
            int fg = stbtt_FindGlyphIndex(&g_fallback_fonts[f].info, (int)cp);
            if (fg != 0) {
                fi = &g_fallback_fonts[f].info;
                gidx = fg;
                break;
            }
        }
    }
    float scale = stbtt_ScaleForPixelHeight(fi, size_px);
    int adv = 0, lsb = 0;
    stbtt_GetGlyphHMetrics(fi, gidx, &adv, &lsb);

    int gw = 0, gh = 0, xoff = 0, yoff = 0;
    unsigned char *bmp = stbtt_GetGlyphBitmap(fi, 0, scale, gidx, &gw, &gh, &xoff, &yoff);

    slot->codepoint = cp;
    slot->size_x10 = sz10;
    slot->weight = (uint8_t)w;
    slot->w = gw;
    slot->h = gh;
    slot->xoff = xoff;
    slot->yoff = yoff;
    slot->advance = (int)roundf((float)adv * scale);
    slot->alpha = bmp;
    slot->valid = true;
    return slot;
}

int gfx_text_width(const char *utf8, float size_px, enum ui_font_weight weight)
{
    if (!utf8 || !g_fonts[weight].loaded) return 0;
    size_px *= inni_a11y_font_scale();
    int width = 0;
    const char *p = utf8;
    while (*p) {
        uint32_t cp = next_utf8(&p);
        if (!cp) break;
        const struct glyph_entry *ge = get_glyph(cp, size_px, weight);
        if (ge) width += ge->advance;
    }
    return width;
}

static void draw_text_pass(int x, int y, const char *utf8, float size_px,
                           enum ui_font_weight weight, uint32_t color)
{
    int ascent = 0, descent = 0, linegap = 0;
    float scale = stbtt_ScaleForPixelHeight(&g_fonts[weight].info, size_px);
    stbtt_GetFontVMetrics(&g_fonts[weight].info, &ascent, &descent, &linegap);
    int baseline = y + (int)roundf((float)ascent * scale);

    uint8_t base_a = (uint8_t)((color >> 24) & 0xFF);
    if (base_a == 0) base_a = 255;

    uint32_t solid_col = color | 0xFF000000U;
    uint32_t src_rb = color & 0x00FF00FFU;
    uint32_t src_g  = color & 0x0000FF00U;

    int pen_x = x;
    const char *p = utf8;
    while (*p) {
        uint32_t cp = next_utf8(&p);
        if (!cp) break;
        const struct glyph_entry *ge = get_glyph(cp, size_px, weight);
        if (!ge) continue;
        if (ge->alpha && ge->w > 0 && ge->h > 0) {
            int gx0 = pen_x + ge->xoff;
            int gy0 = baseline + ge->yoff;
            int r0 = (gy0 < g_clip_y0) ? (g_clip_y0 - gy0) : 0;
            int r1 = (gy0 + ge->h > g_clip_y1) ? (g_clip_y1 - gy0) : ge->h;
            int c0 = (gx0 < g_clip_x0) ? (g_clip_x0 - gx0) : 0;
            int c1 = (gx0 + ge->w > g_clip_x1) ? (g_clip_x1 - gx0) : ge->w;
            if (r0 < r1 && c0 < c1) {
                for (int r = r0; r < r1; r++) {
                    const uint8_t *arow = ge->alpha + r * ge->w + c0;
                    uint32_t *dst = fb + (gy0 + r) * UI_W + gx0 + c0;
                    int cnt = c1 - c0;
                    if (base_a == 255) {
                        for (int i = 0; i < cnt; i++) {
                            uint32_t a = arow[i];
                            if (a == 0) continue;
                            if (a == 255) {
                                dst[i] = solid_col;
                            } else {
                                uint32_t dp = dst[i];
                                uint32_t ia = 256U - a;
                                uint32_t rb = ((src_rb * a + (dp & 0x00FF00FFU) * ia) >> 8) & 0x00FF00FFU;
                                uint32_t g  = ((src_g  * a + (dp & 0x0000FF00U) * ia) >> 8) & 0x0000FF00U;
                                dst[i] = 0xFF000000U | rb | g;
                            }
                        }
                    } else {
                        for (int i = 0; i < cnt; i++) {
                            uint32_t a = (arow[i] * (uint32_t)base_a) >> 8;
                            if (a == 0) continue;
                            uint32_t dp = dst[i];
                            uint32_t ia = 256U - a;
                            uint32_t rb = ((src_rb * a + (dp & 0x00FF00FFU) * ia) >> 8) & 0x00FF00FFU;
                            uint32_t g  = ((src_g  * a + (dp & 0x0000FF00U) * ia) >> 8) & 0x0000FF00U;
                            dst[i] = 0xFF000000U | rb | g;
                        }
                    }
                }
            }
        }
        pen_x += ge->advance;
    }
}

static void draw_text_shadow_blurred(int x, int y, const char *utf8, float size_px,
                                     enum ui_font_weight weight, uint32_t sh_rgb)
{
    int ascent = 0, descent = 0, linegap = 0;
    float scale = stbtt_ScaleForPixelHeight(&g_fonts[weight].info, size_px);
    stbtt_GetFontVMetrics(&g_fonts[weight].info, &ascent, &descent, &linegap);
    int baseline = y + (int)roundf((float)ascent * scale);

    int pen_x = x;
    const char *p = utf8;
    while (*p) {
        uint32_t cp = next_utf8(&p);
        if (!cp) break;
        const struct glyph_entry *ge = get_glyph(cp, size_px, weight);
        if (!ge) continue;
        if (ge->alpha && ge->w > 0 && ge->h > 0) {
            int gx0 = pen_x + ge->xoff + 1;
            int gy0 = baseline + ge->yoff + 1;
            int gw = ge->w, gh = ge->h;
            const int pad = 7;
            int bw = gw + pad * 2;
            int bh = gh + pad * 2;
            size_t bsz = (size_t)bw * (size_t)bh;
            uint8_t s_a[96 * 96], s_b[96 * 96];
            uint8_t *buf_a = (bsz <= sizeof(s_a)) ? s_a : malloc(bsz);
            uint8_t *buf_b = (bsz <= sizeof(s_b)) ? s_b : malloc(bsz);
            if (buf_a && buf_b) {
                /* 1. 3px spread (separable max dilation) */
                for (int r = 0; r < bh; r++) {
                    int sr = r - pad;
                    uint8_t *dst = buf_a + r * bw;
                    if (sr < 0 || sr >= gh) {
                        memset(dst, 0, (size_t)bw);
                        continue;
                    }
                    const uint8_t *arow = ge->alpha + sr * gw;
                    for (int c = 0; c < bw; c++) {
                        int sc0 = c - pad - 3, sc1 = c - pad + 3;
                        if (sc0 < 0) sc0 = 0;
                        if (sc1 >= gw) sc1 = gw - 1;
                        uint8_t mx = 0;
                        for (int sc = sc0; sc <= sc1; sc++) {
                            if (arow[sc] > mx) mx = arow[sc];
                        }
                        dst[c] = mx;
                    }
                }
                for (int r = 0; r < bh; r++) {
                    int r0 = r - 3 < 0 ? 0 : r - 3;
                    int r1 = r + 3 >= bh ? bh - 1 : r + 3;
                    uint8_t *dst = buf_b + r * bw;
                    for (int c = 0; c < bw; c++) {
                        uint8_t mx = 0;
                        for (int rr = r0; rr <= r1; rr++) {
                            uint8_t v = buf_a[rr * bw + c];
                            if (v > mx) mx = v;
                        }
                        dst[c] = mx;
                    }
                }
                /* 2. 4px separable box blur (9x9 total) at 60% opacity (153 / 255) */
                for (int r = 0; r < bh; r++) {
                    const uint8_t *src = buf_b + r * bw;
                    uint8_t *dst = buf_a + r * bw;
                    for (int c = 0; c < bw; c++) {
                        int c0 = c - 4 < 0 ? 0 : c - 4;
                        int c1 = c + 4 >= bw ? bw - 1 : c + 4;
                        uint32_t sum = 0;
                        for (int cc = c0; cc <= c1; cc++) sum += src[cc];
                        dst[c] = (uint8_t)(sum / 9U);
                    }
                }
                for (int r = 0; r < bh; r++) {
                    int dy = gy0 + r - pad;
                    if (dy < g_clip_y0 || dy >= g_clip_y1) continue;
                    int r0 = r - 4 < 0 ? 0 : r - 4;
                    int r1 = r + 4 >= bh ? bh - 1 : r + 4;
                    for (int c = 0; c < bw; c++) {
                        uint32_t sum = 0;
                        for (int rr = r0; rr <= r1; rr++) sum += buf_a[rr * bw + c];
                        uint8_t a = (uint8_t)((sum * 153U) / 2295U);
                        if (a > 0) blend_pixel(gx0 + c - pad, dy, sh_rgb, a);
                    }
                }
            }
            if (buf_a != s_a) free(buf_a);
            if (buf_b != s_b) free(buf_b);
        }
        pen_x += ge->advance;
    }
}

void gfx_draw_text(int x, int y, const char *utf8, float size_px,
                   enum ui_font_weight weight, uint32_t color)
{
    if (!utf8 || !g_fonts[weight].loaded) return;
    size_px *= inni_a11y_font_scale();
    if (g_text_shadow && g_wp_sharp && g_wp_blur) {
        uint32_t sh_rgb = g_dark_enabled ? 0x00000000U : 0x00FFFFFFU;
        draw_text_pass(x + 1, y + 1, utf8, size_px, weight, sh_rgb | 0x90000000U);
    }
    draw_text_pass(x, y, utf8, size_px, weight, color);
}

void gfx_draw_text_ellipsize(int x, int y, int max_w, const char *utf8, float size_px,
                             enum ui_font_weight weight, uint32_t color)
{
    if (!utf8 || max_w <= 0) return;
    int full_w = gfx_text_width(utf8, size_px, weight);
    if (full_w <= max_w) {
        gfx_draw_text(x, y, utf8, size_px, weight, color);
        if (g_marquee_active && inni_a11y_button_shapes())
            gfx_fill_rect(x, y + (int)size_px + 2, full_w, 2, color);
        return;
    }
    if (g_marquee_active) {
        g_marquee_overflowed = true;
        int overflow = full_w - max_w + 4;
        uint64_t elapsed = gfx_mnow_ms() - g_marquee_reset_ms;
        int scroll_px = 0;
        if (inni_a11y_reduce_motion()) {
            scroll_px = ((elapsed / 1800ULL) % 2ULL) ? overflow : 0;
        } else {
            int spd = inni_a11y_marquee_speed_px();
            uint64_t hold_ms = 550ULL;
            uint64_t pan_ms  = ((uint64_t)overflow * 1000ULL) / (uint64_t)spd;
            if (pan_ms < 350ULL) pan_ms = 350ULL;
            uint64_t cycle = hold_ms + pan_ms + hold_ms + pan_ms;
            uint64_t pos = elapsed % cycle;
            if (pos <= hold_ms) scroll_px = 0;
            else if (pos < hold_ms + pan_ms) scroll_px = (int)(((pos - hold_ms) * (uint64_t)overflow) / pan_ms);
            else if (pos <= hold_ms + pan_ms + hold_ms) scroll_px = overflow;
            else scroll_px = overflow - (int)(((pos - (hold_ms + pan_ms + hold_ms)) * (uint64_t)overflow) / pan_ms);
        }
        int prev_x0 = g_clip_x0, prev_x1 = g_clip_x1;
        g_clip_x0 = x < 0 ? 0 : x;
        g_clip_x1 = (x + max_w) > UI_W ? UI_W : (x + max_w);
        gfx_draw_text(x - scroll_px, y, utf8, size_px, weight, color);
        if (inni_a11y_button_shapes())
            gfx_fill_rect(g_clip_x0, y + (int)size_px + 2, g_clip_x1 - g_clip_x0, 2, color);
        g_clip_x0 = prev_x0;
        g_clip_x1 = prev_x1;
        return;
    }
    /* Fast binary-search ellipsize (O(log N) instead of O(N^2)) */
    char buf[192];
    size_t len = strlen(utf8);
    if (len >= sizeof(buf) - 4) len = sizeof(buf) - 5;
    size_t lo = 0, hi = len, best = 0;
    while (lo <= hi) {
        size_t mid = (lo + hi) / 2;
        while (mid > 0 && ((unsigned char)utf8[mid] & 0xC0) == 0x80) mid--;
        memcpy(buf, utf8, mid);
        memcpy(buf + mid, "...", 4);
        if (gfx_text_width(buf, size_px, weight) <= max_w) {
            best = mid;
            size_t next = mid + 1;
            while (next <= len && ((unsigned char)utf8[next] & 0xC0) == 0x80) next++;
            if (next > hi) break;
            lo = next;
        } else {
            if (mid <= lo) break;
            hi = mid - 1;
        }
    }
    memcpy(buf, utf8, best);
    memcpy(buf + best, "...", 4);
    gfx_draw_text(x, y, buf, size_px, weight, color);
}

static const struct icon_entry *get_icon(const char *name, int size_px)
{
    if (!name || !g_svg_rast || size_px <= 0) return NULL;
    for (int i = 0; i < ICON_CACHE_SIZE; i++) {
        if (g_icons[i].valid && g_icons[i].size == size_px &&
            strcmp(g_icons[i].name, name) == 0)
            return &g_icons[i];
    }

    int slot_idx = 0;
    for (int i = 0; i < ICON_CACHE_SIZE; i++) {
        if (!g_icons[i].valid) { slot_idx = i; break; }
    }
    if (g_icons[slot_idx].alpha) {
        free(g_icons[slot_idx].alpha);
        g_icons[slot_idx].alpha = NULL;
    }
    g_icons[slot_idx].valid = false;

    char path[256];
    const char *roots[] = {
        "/mnt/sdcard/.pear/icons",
        "/.pear/icons",
        "/mnt/sdcard/.mylunch/icons",
        "/.mylunch/icons",
        "/mnt/sdcard/.meui/icons",
        "/.meui/icons",
        "/mnt/sdcard/.system/configapp/icons",
        "/.system/configapp/icons",
        NULL
    };
    unsigned char *svg_text = NULL;
    for (int i = 0; roots[i]; i++) {
        snprintf(path, sizeof(path), "%s/%s.svg", roots[i], name);
        svg_text = read_entire_file(path, NULL);
        if (svg_text) break;
    }
    if (!svg_text) return NULL;

    for (char *p = (char *)svg_text; (p = strstr(p, "currentColor")) != NULL; p += 12)
        memcpy(p, "#ffffff     ", 12);

    NSVGimage *img = nsvgParse((char *)svg_text, "px", 96.0f);
    free(svg_text);
    if (!img || img->width <= 0.0f || img->height <= 0.0f) {
        if (img) nsvgDelete(img);
        return NULL;
    }

    uint8_t *rgba = malloc((size_t)size_px * (size_t)size_px * 4);
    uint8_t *alpha = malloc((size_t)size_px * (size_t)size_px);
    if (!rgba || !alpha) {
        free(rgba); free(alpha); nsvgDelete(img);
        return NULL;
    }

    float scale = (float)size_px / img->width;
    nsvgRasterize(g_svg_rast, img, 0.0f, 0.0f, scale, rgba, size_px, size_px, size_px * 4);
    nsvgDelete(img);

    for (int i = 0; i < size_px * size_px; i++)
        alpha[i] = rgba[i * 4 + 3];
    free(rgba);

    snprintf(g_icons[slot_idx].name, sizeof(g_icons[slot_idx].name), "%s", name);
    g_icons[slot_idx].size = size_px;
    g_icons[slot_idx].alpha = alpha;
    g_icons[slot_idx].valid = true;
    return &g_icons[slot_idx];
}

void gfx_draw_icon(const char *name, int x, int y, int size_px, uint32_t color)
{
    /* Pear uses ONLY authentic 1.5x Classic 7G bitmaps — ZERO Lucide SVGs! */
    (void)size_px;
    if (!name || !name[0]) return;
    bool white = (((color >> 16) & 0xFF) + ((color >> 8) & 0xFF) + (color & 0xFF)) > 380;
    if (strcmp(name, "lock") == 0) {
        gfx_draw_bitmap("status_hold", x, y);
    } else if (strcmp(name, "chevron-right") == 0) {
        gfx_draw_bitmap(white ? "chevron_white" : "chevron_black", x, y);
    } else if (strcmp(name, "check") == 0) {
        gfx_draw_bitmap(white ? "check_white" : "check_blue", x, y);
    } else if (strcmp(name, "shuffle") == 0) {
        gfx_draw_bitmap("shuffle_icon", x, y);
    } else if (strcmp(name, "repeat") == 0) {
        gfx_draw_bitmap_frame("repeat_icon", x, y, 0, 4);
    } else if (strcmp(name, "repeat-1") == 0) {
        gfx_draw_bitmap_frame("repeat_icon", x, y, 1, 4);
    } else if (strcmp(name, "volume-1") == 0) {
        gfx_draw_bitmap("volume_left", x, y);
    } else if (strcmp(name, "volume-2") == 0) {
        gfx_draw_bitmap("volume_right", x, y);
    } else if (strcmp(name, "play") == 0) {
        gfx_draw_bitmap_frame("status_playing", x, y, 0, 2);
    } else if (strcmp(name, "pause") == 0) {
        gfx_draw_bitmap_frame("status_playing", x, y, 1, 2);
    } else if (strcmp(name, "delete") == 0 || strcmp(name, "corner-down-left") == 0 ||
               strcmp(name, "arrow-up") == 0 || strcmp(name, "arrow-big-up") == 0 ||
               strcmp(name, "chevron-left") == 0 || strcmp(name, "globe") == 0 ||
               strcmp(name, "search") == 0 || strcmp(name, "x") == 0 ||
               strcmp(name, "arrow-left") == 0 || strcmp(name, "arrow-right") == 0) {
        /* Lucide SVG icons allowed ONLY for on-screen keyboard */
        const struct icon_entry *ic = get_icon(name, size_px);
        if (!ic || !ic->alpha) return;
        for (int r = 0; r < size_px; r++) {
            int dy = y + r;
            if (dy < g_clip_y0 || dy >= g_clip_y1) continue;
            const uint8_t *arow = ic->alpha + r * size_px;
            for (int c = 0; c < size_px; c++) {
                uint8_t a = arow[c];
                if (a > 0) blend_pixel(x + c, dy, color, a);
            }
        }
    }
}
