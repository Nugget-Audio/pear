#define _FILE_OFFSET_BITS 64
#include "inni_theme.h"
#include "ui_gfx.h"
#include "stb_image.h"

#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define MYLUNCH_THEME_CONF "/mnt/sdcard/.mylunch/theme.conf"

static bool file_exists_path(const char *p)
{
    struct stat st;
    return p && p[0] && stat(p, &st) == 0 && S_ISREG(st.st_mode);
}

static void free_img(struct inni_theme_img *img)
{
    if (!img) return;
    free(img->argb);
    img->argb = NULL;
    img->w = 0;
    img->h = 0;
}

static void load_img_from_path(const char *path, struct inni_theme_img *out)
{
    free_img(out);
    if (!file_exists_path(path)) return;
    FILE *f = fopen(path, "rb");
    if (!f) return;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return; }
    long sz = ftell(f);
    if (sz <= 0 || sz > 4 * 1024 * 1024) { fclose(f); return; }
    rewind(f);
    unsigned char *raw = malloc((size_t)sz);
    if (!raw) { fclose(f); return; }
    size_t nread = fread(raw, 1, (size_t)sz, f);
    fclose(f);
    int w = 0, h = 0, ch = 0;
    unsigned char *rgba = stbi_load_from_memory(raw, (int)nread, &w, &h, &ch, 4);
    free(raw);
    if (!rgba || w <= 0 || h <= 0) {
        if (rgba) stbi_image_free(rgba);
        return;
    }
    uint32_t *argb = malloc((size_t)w * (size_t)h * sizeof(uint32_t));
    if (!argb) {
        stbi_image_free(rgba);
        return;
    }
    size_t n = (size_t)w * (size_t)h;
    for (size_t i = 0; i < n; i++) {
        uint32_t r = rgba[i * 4 + 0];
        uint32_t g = rgba[i * 4 + 1];
        uint32_t b = rgba[i * 4 + 2];
        uint32_t a = rgba[i * 4 + 3];
        argb[i] = (a << 24) | (r << 16) | (g << 8) | b;
    }
    stbi_image_free(rgba);
    out->argb = argb;
    out->w = w;
    out->h = h;
}

static char *read_entire_file(const char *path, size_t *len_out)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
    long sz = ftell(f);
    if (sz <= 0 || sz > 256 * 1024) { fclose(f); return NULL; }
    rewind(f);
    char *buf = malloc((size_t)sz + 1);
    if (!buf) { fclose(f); return NULL; }
    size_t n = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    buf[n] = '\0';
    if (len_out) *len_out = n;
    return buf;
}

static bool parse_hex_color(const char *s, uint32_t *out)
{
    if (!s) return false;
    while (*s == ' ' || *s == '\t') s++;
    if (*s == '#') s++;
    size_t n = 0;
    while (isxdigit((unsigned char)s[n])) n++;
    if (n != 6 && n != 8) return false;
    uint32_t v = (uint32_t)strtoul(s, NULL, 16);
    if (n == 6) v |= 0xFF000000U;
    *out = v;
    return true;
}

static bool json_get_string(const char *region, const char *region_end,
                            const char *key, char *out, size_t out_sz)
{
    if (!region || !key || !out || out_sz == 0) return false;
    char pat[96];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    size_t plen = strlen(pat);

    const char *p = region;
    while (p < region_end) {
        const char *hit = strstr(p, pat);
        if (!hit || hit >= region_end) return false;
        const char *q = hit + plen;
        while (q < region_end && (*q == ' ' || *q == '\t' || *q == '\r' || *q == '\n')) q++;
        if (q < region_end && *q == ':') {
            q++;
            while (q < region_end && (*q == ' ' || *q == '\t' || *q == '\r' || *q == '\n')) q++;
            if (q < region_end && *q == '"') {
                q++;
                size_t w = 0;
                while (q < region_end && *q != '"' && w + 1 < out_sz) {
                    if (*q == '\\' && q + 1 < region_end) q++;
                    out[w++] = *q++;
                }
                out[w] = '\0';
                return w > 0;
            }
        }
        p = hit + plen;
    }
    return false;
}

static int json_get_string_array(const char *region, const char *region_end,
                                 const char *key, char out[][128], int max_items)
{
    char pat[96];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    const char *hit = strstr(region, pat);
    if (!hit || hit >= region_end) return 0;
    const char *p = hit + strlen(pat);
    while (p < region_end && *p != '[') p++;
    if (p >= region_end) return 0;
    p++;
    int count = 0;
    while (p < region_end && *p != ']' && count < max_items) {
        while (p < region_end && *p != '"' && *p != ']') p++;
        if (p >= region_end || *p == ']') break;
        p++;
        size_t w = 0;
        while (p < region_end && *p != '"' && w + 1 < 128) {
            if (*p == '\\' && p + 1 < region_end) p++;
            out[count][w++] = *p++;
        }
        out[count][w] = '\0';
        if (p < region_end && *p == '"') p++;
        if (w > 0) count++;
    }
    return count;
}

static bool json_find_object(const char *json, const char *json_end,
                             const char *section, const char **start_out, const char **end_out)
{
    char pat[96];
    snprintf(pat, sizeof(pat), "\"%s\"", section);
    const char *hit = strstr(json, pat);
    if (!hit || hit >= json_end) return false;
    const char *p = hit + strlen(pat);
    while (p < json_end && *p != '{') p++;
    if (p >= json_end) return false;
    int depth = 0;
    const char *s = p;
    while (p < json_end) {
        if (*p == '{') depth++;
        else if (*p == '}') {
            depth--;
            if (depth == 0) {
                *start_out = s;
                *end_out = p + 1;
                return true;
            }
        }
        p++;
    }
    return false;
}

static void resolve_asset(const char *dir, const char *rel, char *out, size_t out_sz)
{
    if (!rel || !rel[0] || !out || out_sz == 0) return;
    if (rel[0] == '/') {
        if (file_exists_path(rel)) snprintf(out, out_sz, "%s", rel);
        return;
    }
    char cand[320];
    snprintf(cand, sizeof(cand), "%s/%s", dir, rel);
    if (file_exists_path(cand))
        snprintf(out, out_sz, "%s", cand);
}

static void load_theme_asset_img(const char *dir, const char *rel, struct inni_theme_img *out)
{
    char full[320] = "";
    resolve_asset(dir, rel, full, sizeof(full));
    if (full[0])
        load_img_from_path(full, out);
}

void inni_theme_free_assets(struct inni_theme_active *th)
{
    if (!th) return;
    free_img(&th->desktop_mask);
    free_img(&th->setting_mask);
    free_img(&th->item_bg_img);
    free_img(&th->item_sel_bg_img);
    free_img(&th->item_arrow_img);
    free_img(&th->dialog_opt_bg_img);
    free_img(&th->dialog_opt_sel_bg_img);
    for (int i = 0; i < INNI_HOME_ICON_MAX; i++)
        free_img(&th->home_icons[i]);
    for (int i = 0; i < 12; i++)
        free_img(&th->setting_icons[i]);
    free_img(&th->st_playing);
    free_img(&th->st_pause);
    free_img(&th->st_stop);
    free_img(&th->st_fm);
    free_img(&th->st_bt_conn);
    free_img(&th->st_bt_disc);
    for (int i = 0; i < 4; i++) {
        free_img(&th->st_battery[i]);
        free_img(&th->st_battery_chg[i]);
    }
}

static void scan_dir_into(const char *root, struct inni_theme_entry *out, int *count, int max_count)
{
    DIR *d = opendir(root);
    if (!d) return;
    struct dirent *de;
    while ((de = readdir(d)) != NULL && *count < max_count) {
        if (de->d_name[0] == '.') continue;
        char dirp[256], cfgp[300];
        snprintf(dirp, sizeof(dirp), "%s/%s", root, de->d_name);
        snprintf(cfgp, sizeof(cfgp), "%s/config.json", dirp);
        if (!file_exists_path(cfgp)) continue;

        struct inni_theme_entry *e = &out[*count];
        memset(e, 0, sizeof(*e));
        snprintf(e->name, sizeof(e->name), "%s", de->d_name);
        snprintf(e->dir_path, sizeof(e->dir_path), "%s", dirp);

        size_t len = 0;
        char *json = read_entire_file(cfgp, &len);
        if (json) {
            const char *ts = json, *te = json + len;
            const char *is = NULL, *ie = NULL;
            if (json_find_object(ts, te, "theme_info", &is, &ie)) {
                char title[96] = "", author[64] = "";
                if (json_get_string(is, ie, "title", title, sizeof(title)))
                    snprintf(e->name, sizeof(e->name), "%s", title);
                if (json_get_string(is, ie, "author", author, sizeof(author)))
                    snprintf(e->author, sizeof(e->author), "%s", author);
            }
            free(json);
        }
        (*count)++;
    }
    closedir(d);
}

int inni_theme_scan(struct inni_theme_entry *out, int max_count)
{
    if (!out || max_count <= 0) return 0;
    int count = 0;
    memset(&out[0], 0, sizeof(out[0]));
    snprintf(out[0].name, sizeof(out[0].name), "Stock (Default)");
    snprintf(out[0].author, sizeof(out[0].author), "Innioasis");
    out[0].dir_path[0] = '\0';
    count = 1;

    scan_dir_into("/mnt/sdcard/Themes", out, &count, max_count);
    scan_dir_into("/mnt/sdcard/.mylunch/themes", out, &count, max_count);
    return count;
}

bool inni_theme_load(const char *theme_dir, struct inni_theme_active *out)
{
    if (!out) return false;
    inni_theme_free_assets(out);
    memset(out, 0, sizeof(*out));
    if (!theme_dir || !theme_dir[0]) return false;

    char cfgp[300];
    snprintf(cfgp, sizeof(cfgp), "%s/config.json", theme_dir);
    size_t len = 0;
    char *json = read_entire_file(cfgp, &len);
    if (!json) return false;

    const char *jend = json + len;
    out->loaded = true;
    snprintf(out->dir_path, sizeof(out->dir_path), "%s", theme_dir);
    const char *base = strrchr(theme_dir, '/');
    snprintf(out->name, sizeof(out->name), "%s", base ? base + 1 : theme_dir);

    const char *s = NULL, *e = NULL;
    if (json_find_object(json, jend, "theme_info", &s, &e))
        json_get_string(s, e, "title", out->name, sizeof(out->name));

    char wp_desk[192] = "", wp_glob[192] = "", wp_theme[192] = "", wp_cov[192] = "";
    json_get_string(json, jend, "desktopWallpaper", wp_desk, sizeof(wp_desk));
    json_get_string(json, jend, "globalWallpaper",  wp_glob, sizeof(wp_glob));
    json_get_string(json, jend, "themeWallpaper",   wp_theme, sizeof(wp_theme));
    json_get_string(json, jend, "themeCover",       wp_cov, sizeof(wp_cov));

    const char *home_src = wp_desk[0] ? wp_desk : (wp_glob[0] ? wp_glob : (wp_theme[0] ? wp_theme : wp_cov));
    const char *glob_src = wp_glob[0] ? wp_glob : (wp_desk[0] ? wp_desk : (wp_theme[0] ? wp_theme : wp_cov));
    resolve_asset(theme_dir, home_src, out->desktop_wp, sizeof(out->desktop_wp));
    resolve_asset(theme_dir, glob_src, out->global_wp, sizeof(out->global_wp));

    char mask_rel[192] = "";
    if (json_get_string(json, jend, "desktopMask", mask_rel, sizeof(mask_rel)))
        load_theme_asset_img(theme_dir, mask_rel, &out->desktop_mask);
    if (json_find_object(json, jend, "settingConfig", &s, &e)) {
        mask_rel[0] = '\0';
        if (json_get_string(s, e, "settingMask", mask_rel, sizeof(mask_rel)))
            load_theme_asset_img(theme_dir, mask_rel, &out->setting_mask);
        mask_rel[0] = '\0';
        if (json_get_string(s, e, "theme", mask_rel, sizeof(mask_rel)))
            load_theme_asset_img(theme_dir, mask_rel, &out->home_icons[15]);

        /* Load settingConfig icons for split-pane Settings right preview */
        static const char * const k_set_keys[12] = {
            "brightness", "categorySystem", "wallpaper", "theme",
            "shuffleOn", "repeatAll", "language", "categorySystem",
            "categoryDisplay", "categoryDisplay", "categoryDisplay", "shutdown"
        };
        for (int i = 0; i < 12; i++) {
            mask_rel[0] = '\0';
            if (json_get_string(s, e, k_set_keys[i], mask_rel, sizeof(mask_rel)))
                load_theme_asset_img(theme_dir, mask_rel, &out->setting_icons[i]);
        }
    }

    char fnt[192] = "";
    if (!json_get_string(json, jend, "fontFamily", fnt, sizeof(fnt)))
        json_get_string(json, jend, "font", fnt, sizeof(fnt));
    resolve_asset(theme_dir, fnt, out->font_path, sizeof(out->font_path));

    char val[192];
    if (json_find_object(json, jend, "itemConfig", &s, &e)) {
        if (json_get_string(s, e, "itemTextColor", val, sizeof(val)))
            out->has_text_col = parse_hex_color(val, &out->text_col);
        if (json_get_string(s, e, "itemSelectedTextColor", val, sizeof(val)))
            out->has_sel_text_col = parse_hex_color(val, &out->sel_text_col);
        if (json_get_string(s, e, "itemSelectedBackground", val, sizeof(val))) {
            if (!parse_hex_color(val, &out->sel_bg_col))
                load_theme_asset_img(theme_dir, val, &out->item_sel_bg_img);
            else
                out->has_sel_bg_col = true;
        }
        if (json_get_string(s, e, "itemBackground", val, sizeof(val))) {
            if (!parse_hex_color(val, &out->item_bg_col))
                load_theme_asset_img(theme_dir, val, &out->item_bg_img);
            else
                out->has_item_bg_col = true;
        }
        if (json_get_string(s, e, "itemRightArrow", val, sizeof(val)))
            load_theme_asset_img(theme_dir, val, &out->item_arrow_img);
    }

    if (json_find_object(json, jend, "menuConfig", &s, &e)) {
        if (!out->has_text_col && json_get_string(s, e, "menuItemTextColor", val, sizeof(val)))
            out->has_text_col = parse_hex_color(val, &out->text_col);
        if (!out->has_sel_text_col && json_get_string(s, e, "menuItemSelectedTextColor", val, sizeof(val)))
            out->has_sel_text_col = parse_hex_color(val, &out->sel_text_col);
        if (json_get_string(s, e, "menuBackgroundColor", val, sizeof(val)))
            out->has_menu_bg_col = parse_hex_color(val, &out->menu_bg_col);
    }

    if (json_find_object(json, jend, "dialogConfig", &s, &e)) {
        if (json_get_string(s, e, "dialogBackgroundColor", val, sizeof(val)))
            out->has_dialog_bg_col = parse_hex_color(val, &out->dialog_bg_col);
        if (json_get_string(s, e, "dialogTextColor", val, sizeof(val)))
            out->has_dialog_text_col = parse_hex_color(val, &out->dialog_text_col);
        if (json_get_string(s, e, "dialogOptionTextColor", val, sizeof(val)))
            out->has_dialog_opt_text_col = parse_hex_color(val, &out->dialog_opt_text_col);
        if (json_get_string(s, e, "dialogOptionSelectedTextColor", val, sizeof(val)))
            out->has_dialog_opt_sel_text_col = parse_hex_color(val, &out->dialog_opt_sel_text_col);
        if (json_get_string(s, e, "dialogOptionBackground", val, sizeof(val)))
            load_theme_asset_img(theme_dir, val, &out->dialog_opt_bg_img);
        if (json_get_string(s, e, "dialogOptionSelectedBackground", val, sizeof(val)))
            load_theme_asset_img(theme_dir, val, &out->dialog_opt_sel_bg_img);
    }

    if (json_find_object(json, jend, "playerConfig", &s, &e)) {
        if (json_get_string(s, e, "progressColor", val, sizeof(val)))
            out->has_progress_col = parse_hex_color(val, &out->progress_col);
        if (json_get_string(s, e, "progressBackgroundColor", val, sizeof(val)))
            out->has_progress_bg_col = parse_hex_color(val, &out->progress_bg_col);
    }

    if (json_find_object(json, jend, "statusConfig", &s, &e)) {
        if (json_get_string(s, e, "statusBarColor", val, sizeof(val)))
            out->has_status_bg_col = parse_hex_color(val, &out->status_bg_col);
        if (json_get_string(s, e, "playing", val, sizeof(val)))
            load_theme_asset_img(theme_dir, val, &out->st_playing);
        if (json_get_string(s, e, "pause", val, sizeof(val)))
            load_theme_asset_img(theme_dir, val, &out->st_pause);
        if (json_get_string(s, e, "stop", val, sizeof(val)))
            load_theme_asset_img(theme_dir, val, &out->st_stop);
        if (json_get_string(s, e, "fmPlaying", val, sizeof(val)))
            load_theme_asset_img(theme_dir, val, &out->st_fm);
        if (json_get_string(s, e, "blConnected", val, sizeof(val)))
            load_theme_asset_img(theme_dir, val, &out->st_bt_conn);
        if (json_get_string(s, e, "blDisconnected", val, sizeof(val)))
            load_theme_asset_img(theme_dir, val, &out->st_bt_disc);

        char arr[4][128];
        int nb = json_get_string_array(s, e, "battery", arr, 4);
        for (int i = 0; i < nb; i++) load_theme_asset_img(theme_dir, arr[i], &out->st_battery[i]);
        int nc = json_get_string_array(s, e, "batteryCharging", arr, 4);
        for (int i = 0; i < nc; i++) load_theme_asset_img(theme_dir, arr[i], &out->st_battery_chg[i]);
    }

    if (json_find_object(json, jend, "homePageConfig", &s, &e)) {
        /* Map to Stock 9-item k_home_items[0..8] */
        static const char * const k_map[9] = {
            "nowPlaying", "music", "video", "photos",
            "fm", "bluetooth", "audiobooks", "settings", "shuffleQuick"
        };
        for (int i = 0; i < 9; i++) {
            val[0] = '\0';
            if (json_get_string(s, e, k_map[i], val, sizeof(val)))
                load_theme_asset_img(theme_dir, val, &out->home_icons[i]);
        }
    }

    free(json);
    return true;
}

void inni_theme_switch_backdrop(const struct inni_theme_active *th, bool on_home)
{
    if (!th || !th->loaded) return;
    const char *wp = on_home ? (th->desktop_wp[0] ? th->desktop_wp : th->global_wp)
                             : (th->global_wp[0] ? th->global_wp : th->desktop_wp);
    if (wp && wp[0])
        gfx_set_wallpaper_from_image(wp);
}

void inni_theme_apply(const struct inni_theme_active *th, bool on_home)
{
    if (!th || !th->loaded) {
        gfx_clear_theme_override();
        gfx_clear_wallpaper();
        gfx_reset_default_font();
        return;
    }

    struct ui_palette pal = *g_pal;
    if (th->has_menu_bg_col)
        pal.bg = th->menu_bg_col;
    if (th->has_text_col) {
        pal.text = th->text_col;
        pal.text_dim = th->text_col;
    }
    if (th->has_sel_text_col)
        pal.sel_text = th->sel_text_col;
    if (th->has_sel_bg_col) {
        pal.sel_bg = th->sel_bg_col;
        pal.accent = th->sel_bg_col;
    }
    if (th->has_item_bg_col)
        pal.surface = th->item_bg_col;
    if (th->has_progress_col)
        pal.accent = th->progress_col;
    if (th->has_progress_bg_col)
        pal.surface_hi = th->progress_bg_col;
    if (th->has_dialog_bg_col)
        pal.modal_bg = th->dialog_bg_col;
    gfx_set_theme_override(&pal);

    const char *wp = on_home ? (th->desktop_wp[0] ? th->desktop_wp : th->global_wp)
                             : (th->global_wp[0] ? th->global_wp : th->desktop_wp);
    if (wp && wp[0])
        gfx_set_wallpaper_from_image(wp);
    else
        gfx_clear_wallpaper();

    if (th->font_path[0])
        gfx_set_custom_font(th->font_path);
    else
        gfx_reset_default_font();
}

void inni_theme_reset_default(struct inni_theme_active *th)
{
    if (th) {
        inni_theme_free_assets(th);
        memset(th, 0, sizeof(*th));
    }
    gfx_clear_theme_override();
    gfx_clear_wallpaper();
    gfx_reset_default_font();
}

void inni_theme_save_choice(const char *theme_dir)
{
    mkdir("/mnt/sdcard/.mylunch", 0755);
    FILE *f = fopen(MYLUNCH_THEME_CONF, "w");
    if (!f) return;
    fprintf(f, "%s\n", theme_dir ? theme_dir : "");
    fclose(f);
}

bool inni_theme_load_saved_choice(char *dir_out, size_t sz)
{
    if (!dir_out || sz == 0) return false;
    dir_out[0] = '\0';
    FILE *f = fopen(MYLUNCH_THEME_CONF, "r");
    if (!f) return false;
    if (!fgets(dir_out, (int)sz, f)) { fclose(f); return false; }
    fclose(f);
    size_t n = strlen(dir_out);
    while (n > 0 && (dir_out[n - 1] == '\n' || dir_out[n - 1] == '\r'))
        dir_out[--n] = '\0';
    return n > 0;
}
