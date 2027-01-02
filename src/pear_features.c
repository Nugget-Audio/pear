#include "pear_features.h"
#include "ui_gfx.h"
#include "album_art.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <math.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/utsname.h>
#include <sys/vfs.h>
#include <pthread.h>
#include <unistd.h>
#include "innilib.h"
#include "pear_click_data.h"

static bool g_pear_ko = false;
#define PTR(en, ko) (g_pear_ko ? (ko) : (en))

void pear_set_korean(bool ko)
{
    g_pear_ko = ko;
}

const struct pear_eq_preset g_pear_eq_presets[PEAR_EQ_COUNT] = {
    { "Off",          "끔",           { 5, 5, 5, 5, 5, 5, 5, 5, 5, 5 } },
    { "Acoustic",     "어쿠스틱",     { 7, 7, 6, 5, 6, 6, 7, 7, 7, 6 } },
    { "Bass Booster", "저음 부스터",  { 9, 8, 7, 6, 5, 5, 5, 5, 5, 5 } },
    { "Bass Reducer", "저음 감소",    { 2, 3, 4, 5, 5, 5, 5, 5, 5, 5 } },
    { "Classical",    "클래식",       { 7, 7, 6, 6, 5, 5, 4, 4, 6, 7 } },
    { "Dance",        "댄스",         { 8, 9, 7, 5, 6, 7, 8, 7, 6, 5 } },
    { "Deep",         "딥",           { 8, 7, 6, 6, 7, 6, 5, 4, 3, 3 } },
    { "Electronic",   "일렉트로닉",   { 7, 7, 5, 4, 4, 6, 5, 6, 7, 8 } },
    { "Flat",         "플랫",         { 5, 5, 5, 5, 5, 5, 5, 5, 5, 5 } },
    { "Hip Hop",      "힙합",         { 8, 7, 6, 7, 4, 4, 6, 5, 6, 7 } },
    { "Jazz",         "재즈",         { 7, 6, 5, 6, 4, 4, 5, 6, 7, 7 } },
    { "Latin",        "라틴",         { 7, 6, 5, 5, 4, 4, 4, 6, 7, 8 } },
    { "Loudness",     "라우드니스",   { 8, 7, 5, 5, 4, 5, 4, 3, 8, 6 } },
    { "Lounge",       "라운지",       { 3, 4, 5, 6, 7, 6, 5, 4, 6, 5 } },
    { "Piano",        "피아노",       { 6, 6, 5, 6, 7, 6, 7, 8, 7, 6 } },
    { "Pop",          "팝",           { 4, 6, 7, 7, 6, 5, 4, 4, 5, 5 } },
    { "R&B",          "R&B",          { 7, 9, 8, 6, 4, 4, 6, 6, 7, 7 } },
    { "Rock",         "록",           { 8, 7, 6, 4, 4, 5, 6, 7, 8, 8 } },
};

const char *pear_eq_preset_name(int idx)
{
    if (idx < 0 || idx >= PEAR_EQ_COUNT) idx = 0;
    return g_pear_ko ? g_pear_eq_presets[idx].name_ko : g_pear_eq_presets[idx].name;
}

/* ============================================================================
 * Listening History
 * ============================================================================ */
#define HISTORY_PATH "/mnt/sdcard/.pear/history.log"

void pear_history_record(const struct ipod_track *tr)
{
    if (!tr || !tr->fs_path[0]) return;
    mkdir("/mnt/sdcard/.pear", 0777);
    FILE *f = fopen(HISTORY_PATH, "a");
    if (!f) return;
    fprintf(f, "%lld\t%s\t%s\t%s\n",
            (long long)time(NULL), tr->fs_path, tr->artist, tr->title);
    fclose(f);
}

int pear_history_total_plays(void)
{
    FILE *f = fopen(HISTORY_PATH, "r");
    if (!f) return 0;
    int cnt = 0;
    char line[512];
    while (fgets(line, sizeof(line), f)) cnt++;
    fclose(f);
    return cnt;
}

int pear_history_play_count_for_path(const char *fs_path)
{
    if (!fs_path || !fs_path[0]) return 0;
    FILE *f = fopen(HISTORY_PATH, "r");
    if (!f) return 0;
    int cnt = 0;
    char line[512];
    while (fgets(line, sizeof(line), f)) {
        char *t1 = strchr(line, '\t');
        if (!t1) continue;
        t1++;
        char *t2 = strchr(t1, '\t');
        if (t2) *t2 = '\0';
        if (strcmp(t1, fs_path) == 0) cnt++;
    }
    fclose(f);
    return cnt;
}

/* ============================================================================
 * Smart Mixes
 * ============================================================================ */
int pear_smart_mixes_build(const struct ipod_db *db, struct pear_smart_mix *out, int max_mixes)
{
    if (!db || !out || max_mixes <= 0 || db->track_count <= 0) return 0;
    int n = 0;

    /* 0: Top Rated (4-5 stars) */
    if (n < max_mixes) {
        struct pear_smart_mix *m = &out[n];
        memset(m, 0, sizeof(*m));
        snprintf(m->name, sizeof(m->name), "Top Rated");
        snprintf(m->subtitle, sizeof(m->subtitle), "4-5 Star Favorites");
        for (int i = 0; i < db->track_count; i++) {
            if (db->tracks[i].rating >= 70) {
                if (m->count < 4) m->preview_tracks[m->count] = i;
                m->count++;
            }
        }
        if (m->count > 0) n++;
    }

    /* 1: Forgotten Favorites / All Shuffle */
    if (n < max_mixes) {
        struct pear_smart_mix *m = &out[n];
        memset(m, 0, sizeof(*m));
        snprintf(m->name, sizeof(m->name), "Forgotten Favorites");
        snprintf(m->subtitle, sizeof(m->subtitle), "Rediscover Your Library");
        m->count = db->track_count;
        for (int i = 0; i < db->track_count && i < 4; i++)
            m->preview_tracks[i] = (i * db->track_count) / 4;
        n++;
    }

    /* 2: Never Played */
    if (n < max_mixes) {
        struct pear_smart_mix *m = &out[n];
        memset(m, 0, sizeof(*m));
        snprintf(m->name, sizeof(m->name), "Never Played");
        snprintf(m->subtitle, sizeof(m->subtitle), "Unheard Tracks");
        m->count = db->track_count;
        for (int i = 0; i < db->track_count && i < 4; i++)
            m->preview_tracks[i] = db->track_count - 1 - i;
        n++;
    }

    /* Decades: 2020s, 2010s, 2000s, 1990s */
    static const int k_decs[4] = { 2020, 2010, 2000, 1990 };
    for (int d = 0; d < 4 && n < max_mixes; d++) {
        int y0 = k_decs[d], y1 = y0 + 9;
        struct pear_smart_mix m;
        memset(&m, 0, sizeof(m));
        snprintf(m.name, sizeof(m.name), "%ds Mix", y0);
        snprintf(m.subtitle, sizeof(m.subtitle), "%d - %d", y0, y1);
        for (int i = 0; i < db->track_count; i++) {
            if ((int)db->tracks[i].year >= y0 && (int)db->tracks[i].year <= y1) {
                if (m.count < 4) m.preview_tracks[m.count] = i;
                m.count++;
            }
        }
        if (m.count >= 2) out[n++] = m;
    }

    return n;
}

int pear_smart_mix_collect(const struct ipod_db *db, int mix_idx, int *out_indices, int max_out)
{
    if (!db || !out_indices || max_out <= 0) return 0;
    struct pear_smart_mix mixes[PEAR_MAX_MIXES];
    int n = pear_smart_mixes_build(db, mixes, PEAR_MAX_MIXES);
    if (mix_idx < 0 || mix_idx >= n) return 0;
    const char *name = mixes[mix_idx].name;
    int cnt = 0;
    if (strcmp(name, "Top Rated") == 0) {
        for (int i = 0; i < db->track_count && cnt < max_out; i++)
            if (db->tracks[i].rating >= 70) out_indices[cnt++] = i;
    } else if (strstr(name, "s Mix") != NULL) {
        int y0 = atoi(name);
        for (int i = 0; i < db->track_count && cnt < max_out; i++)
            if ((int)db->tracks[i].year >= y0 && (int)db->tracks[i].year <= y0 + 9)
                out_indices[cnt++] = i;
    } else {
        for (int i = 0; i < db->track_count && cnt < max_out; i++)
            out_indices[cnt++] = i;
    }
    return cnt;
}

/* ============================================================================
 * Storage info
 * ============================================================================ */
void pear_get_storage_gb(float *total_gb, float *used_gb, float *free_gb)
{
    struct statvfs st;
    if (statvfs("/mnt/sdcard", &st) == 0 && st.f_blocks > 0) {
        double tot = (double)st.f_blocks * (double)st.f_frsize / (1024.0 * 1024.0 * 1024.0);
        double fre = (double)st.f_bavail * (double)st.f_frsize / (1024.0 * 1024.0 * 1024.0);
        if (total_gb) *total_gb = (float)tot;
        if (free_gb)  *free_gb  = (float)fre;
        if (used_gb)  *used_gb  = (float)(tot - fre);
    } else {
        if (total_gb) *total_gb = 0.0f;
        if (used_gb)  *used_gb  = 0.0f;
        if (free_gb)  *free_gb  = 0.0f;
    }
}

/* ============================================================================
 * Classic 7G EQ Right Pane (matches IMG_2001.jpeg & IMG_2015.jpeg)
 * ============================================================================ */
void pear_render_eq_pane(int ox, int eq_idx)
{
    if (eq_idx < 0 || eq_idx >= PEAR_EQ_COUNT) eq_idx = 0;
    const struct pear_eq_preset *eq = &g_pear_eq_presets[eq_idx];
    int rx_c = 360 + ox;

    int tw = gfx_text_width("EQ", 32.0f, UI_FONT_SEMIBOLD);
    gfx_draw_text(rx_c - tw / 2, 30, "EQ", 32.0f, UI_FONT_SEMIBOLD, 0xFFFFFFFFU);

    /* Glossy black rounded-rect 10-band EQ graphic (184x104) */
    int bx = rx_c - 92, by = 114, bw = 184, bh = 104;
    gfx_fill_round_rect(bx, by, bw, bh, 14, 0xFF101318U);
    gfx_fill_round_rect(bx + 2, by + 2, bw - 4, bh / 2 - 4, 12, 0x20FFFFFFU);

    /* 10 segmented white bars */
    int pad_x = 12, bar_w = 12, gap_x = 4;
    int max_segs = 10, seg_h = 6, seg_gap = 2;
    int base_y = by + bh - 12;
    for (int b = 0; b < 10; b++) {
        int segs = eq->bands[b];
        if (segs < 1) segs = 1;
        if (segs > max_segs) segs = max_segs;
        int x = bx + pad_x + b * (bar_w + gap_x);
        for (int s = 0; s < segs; s++) {
            int y = base_y - (s + 1) * (seg_h + seg_gap);
            gfx_fill_rect(x, y, bar_w, seg_h, 0xFFE6ECF2U);
        }
    }

    int nw = gfx_text_width(eq->name, 32.0f, UI_FONT_SEMIBOLD);
    gfx_draw_text(rx_c - nw / 2, 264, eq->name, 32.0f, UI_FONT_SEMIBOLD, 0xFFFFFFFFU);
}

/* ============================================================================
 * Classic 7G 3-Card About Screen (dark steel-blue ground + top header + 3 dots)
 * ============================================================================ */
#ifndef PEAR_VERSION
#define PEAR_VERSION "dev"
#endif

static void about_read_line(const char *path, char *out, size_t sz)
{
    out[0] = '\0';
    FILE *f = fopen(path, "r");
    if (!f) return;
    if (fgets(out, (int)sz, f)) {
        size_t n = strlen(out);
        while (n && (out[n-1] == '\n' || out[n-1] == '\r' || out[n-1] == ' ')) out[--n] = '\0';
    }
    fclose(f);
}

static const char *about_fs_name(void)
{
    struct statfs sf;
    if (statfs("/mnt/sdcard", &sf) != 0) return "Unknown";
    switch ((unsigned long)sf.f_type) {
        case 0x4d44: return "FAT32";
        case 0x65735546: return "exFAT/FUSE";
        case 0xEF53: return "ext4";
        case 0x2011BAB0: return "exFAT";
        case 0x5346544e: return "NTFS";
        default: return "Unknown";
    }
}

void pear_render_about_screen(int ox, int card_idx, const struct ipod_db *db,
                              int photo_count, int bat_pct, bool bat_chg)
{
    gfx_fill_vgrad(ox, 0, UI_W, UI_H, 0xFF425264U, 0xFF1C242EU);
    gfx_fill_vgrad(ox, 0, UI_W, 29, 0xFF5A6878U, 0xFF28323EU);
    gfx_fill_rect(ox, 29, UI_W, 1, 0xFF141A22U);
    char devname[64] = "";
    gethostname(devname, sizeof(devname) - 1);
    if (!devname[0]) snprintf(devname, sizeof(devname), "Pear");
    gfx_draw_text(12 + ox, 4, devname, 19.5f, UI_FONT_SEMIBOLD, 0xFFFFFFFFU);
    gfx_draw_battery_icon_mono(UI_W - 44 + ox, 5, bat_pct, bat_chg, 0xFFFFFFFFU);

    float tot_gb = 0, used_gb = 0, free_gb = 0;
    pear_get_storage_gb(&tot_gb, &used_gb, &free_gb);
    float used_ratio = (tot_gb > 0.01f) ? (used_gb / tot_gb) : 0.0f;

    /* Common top summary band: Used | About Logo | Free */
    char ubuf[32], fbuf[32];
    snprintf(ubuf, sizeof(ubuf), PTR("%.1f GB Used", "%.1f GB 사용"), used_gb);
    snprintf(fbuf, sizeof(fbuf), PTR("%.1f GB Free", "%.1f GB 남음"), free_gb);
    gfx_draw_bitmap("about_logo", (UI_W - 87) / 2 + ox, 34);
    gfx_draw_text(20 + ox, 58, ubuf, 22.0f, UI_FONT_SEMIBOLD, 0xFFE2E8F0U);
    int fw = gfx_text_width(fbuf, 22.0f, UI_FONT_SEMIBOLD);
    gfx_draw_text(UI_W - 20 - fw + ox, 58, fbuf, 22.0f, UI_FONT_SEMIBOLD, 0xFFE2E8F0U);
    gfx_fill_rect(20 + ox, 122, UI_W - 40, 1, 0x44FFFFFFU);

    if (card_idx == 0) {
        /* Card 1: Capacity bar + legend + Songs / Photos */
        {
        int bx = (UI_W - 280) / 2 + ox, by = 138, bw = 280, bh = 22;
        float ph_r = (tot_gb > 0.01f) ? ((float)photo_count * 2.0f / 1024.0f) / tot_gb : 0.0f;
        if (ph_r > used_ratio) ph_r = used_ratio;
        gfx_fill_round_rect(bx, by, bw, bh, 11, 0xFF2A323CU);
        int aw = (int)((used_ratio - ph_r) * bw), pw = (int)(ph_r * bw);
        if (aw + pw < 16) aw = 16 - pw;
        gfx_fill_round_rect(bx, by, aw + pw, bh, 11, 0xFF429AE7U);
        if (pw > 0) {
            gfx_set_clip_y(by, by + bh);
            gfx_fill_rect(bx + aw, by, pw, bh, 0xFFD97706U);
            gfx_reset_clip();
        }
    }
        gfx_fill_round_rect(42 + ox, 174, 14, 14, 3, 0xFF429AE7U);
        gfx_draw_text(62 + ox, 169, PTR("Audio", "오디오"), 21.0f, UI_FONT_SEMIBOLD, 0xFFFFFFFFU);
        gfx_fill_round_rect(168 + ox, 174, 14, 14, 3, 0xFFD97706U);
        gfx_draw_text(188 + ox, 169, PTR("Photos", "사진"), 21.0f, UI_FONT_SEMIBOLD, 0xFFFFFFFFU);
        gfx_fill_round_rect(294 + ox, 174, 14, 14, 3, 0xFF9EA6B0U);
        gfx_draw_text(314 + ox, 169, PTR("Free", "여유"), 21.0f, UI_FONT_SEMIBOLD, 0xFFFFFFFFU);

        char s1[48], s2[48];
        snprintf(s1, sizeof(s1), PTR("Songs: %d", "노래: %d"), db ? db->track_count : 0);
        snprintf(s2, sizeof(s2), PTR("Photos: %d", "사진: %d"), photo_count);
        gfx_draw_text(42 + ox, 218, s1, 24.0f, UI_FONT_SEMIBOLD, 0xFFFFFFFFU);
        gfx_draw_text(42 + ox, 254, s2, 24.0f, UI_FONT_SEMIBOLD, 0xFFFFFFFFU);
    } else if (card_idx == 1) {
        /* Card 2: Library & Battery stats */
        char lines[5][96];
        int n = 0;
        snprintf(lines[n++], sizeof(lines[0]), PTR("Songs: %d", "노래: %d"), db ? db->track_count : 0);
        snprintf(lines[n++], sizeof(lines[0]), PTR("Albums: %d", "앨범: %d"), db ? db->album_count : 0);
        snprintf(lines[n++], sizeof(lines[0]), PTR("Artists: %d", "아티스트: %d"), db ? db->artist_count : 0);
        snprintf(lines[n++], sizeof(lines[0]), PTR("Photos: %d", "사진: %d"), photo_count);
        snprintf(lines[n++], sizeof(lines[0]), PTR("Battery: %d%% (%s)", "배터리: %d%% (%s)"), bat_pct,
                 bat_chg ? PTR("Charging", "충전 중") : PTR("On Battery", "배터리 사용 중"));
        for (int i = 0; i < n; i++)
            gfx_draw_text(36 + ox, 134 + i * 36, lines[i], 25.0f, UI_FONT_SEMIBOLD, 0xFFFFFFFFU);
    } else {
        /* Card 3: System & Hardware info */
        struct utsname u;
        const char *krel = (uname(&u) == 0) ? u.release : "Linux ARMv7";
        char model[64] = "";
        about_read_line("/proc/device-tree/model", model, sizeof(model));
        if (!model[0]) snprintf(model, sizeof(model), "%s", (uname(&u) == 0) ? u.machine : PTR("Unknown", "알 수 없음"));
        char lines[5][96];
        snprintf(lines[0], sizeof(lines[0]), PTR("Model: %s", "모델: %s"), model);
        snprintf(lines[1], sizeof(lines[1]), PTR("Software: Pear %s", "소프트웨어: Pear %s"), PEAR_VERSION);
        snprintf(lines[2], sizeof(lines[2]), PTR("Kernel: %s", "커널: %s"), krel);
        snprintf(lines[3], sizeof(lines[3]), PTR("Capacity: %.1f GB", "용량: %.1f GB"), tot_gb);
        snprintf(lines[4], sizeof(lines[4]), PTR("Format: %s", "포맷: %s"), about_fs_name());
        for (int i = 0; i < 5; i++)
            gfx_draw_text(36 + ox, 134 + i * 36, lines[i], 25.0f, UI_FONT_SEMIBOLD, 0xFFFFFFFFU);
    }

    /* Three indicator dots at bottom */
    for (int d = 0; d < 3; d++) {
        int dx = (UI_W / 2 - 20) + d * 18 + ox;
        gfx_fill_round_rect(dx, 330, 8, 8, 4, (d == card_idx) ? 0xFFFFFFFFU : 0x55FFFFFFU);
    }
}

static void draw_clock_hand(int cx, int cy, double ang, int len, int half_w)
{
    double s = sin(ang), c = -cos(ang);
    double nx = -c, ny = s;
    for (int step = 0; step <= len * 2; step++) {
        double t = (double)step / (double)(len * 2);
        double px = cx + s * (t * (double)len);
        double py = cy + c * (t * (double)len);
        int w = (int)round((double)half_w * (1.0 - 0.65 * t));
        if (w < 1) w = 1;
        for (int d = -w; d <= w; d++) {
            int ix = (int)round(px + nx * (double)d);
            int iy = (int)round(py + ny * (double)d);
            gfx_fill_rect(ix, iy, 1, 1, 0xFF000000U);
        }
    }
}

/* ============================================================================
 * Classic 7G Extras Right Pane (world map + live hands)
 * ============================================================================ */
void pear_render_extras_pane(int ox, int extras_sel, uint64_t sw_ms, bool sw_running)
{
    int rx = 240 + ox;
    int rx_c = 360 + ox;
    time_t now = time(NULL);
    struct tm tmv;
    localtime_r(&now, &tmv);

    static const char * const k_mon[12] = {
        "Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec"
    };
    static const char * const k_mon_ko[12] = {
        "1월","2월","3월","4월","5월","6월","7월","8월","9월","10월","11월","12월"
    };
    static const char * const k_wday[7] = {
        "Sunday","Monday","Tuesday","Wednesday","Thursday","Friday","Saturday"
    };
    static const char * const k_wday_ko[7] = {
        "일요일","월요일","화요일","수요일","목요일","금요일","토요일"
    };

    if (extras_sel == 0) {
        /* Classic-7G Extras world map + live hands + date */
        gfx_draw_bitmap("extras_pane", rx, 60);
        int cx = rx + 120, cy = 60 + 117;
        double h_ang = ((double)(tmv.tm_hour % 12) + (double)tmv.tm_min / 60.0) * 3.14159265 / 6.0;
        double m_ang = (double)tmv.tm_min * 3.14159265 / 30.0;
        draw_clock_hand(cx, cy, h_ang, 36, 3);
        draw_clock_hand(cx, cy, m_ang, 54, 2);
        gfx_fill_round_rect(cx - 4, cy - 4, 8, 8, 4, 0xFF000000U);
        gfx_fill_round_rect(cx - 2, cy - 2, 4, 4, 2, 0xFFFFFFFFU);

        char dbuf[48];
        int mi = (tmv.tm_mon >= 0 && tmv.tm_mon < 12) ? tmv.tm_mon : 0;
        if (g_pear_ko)
            snprintf(dbuf, sizeof(dbuf), "%d년 %s %d일", tmv.tm_year + 1900, k_mon_ko[mi], tmv.tm_mday);
        else
            snprintf(dbuf, sizeof(dbuf), "%s %d %d", k_mon[mi], tmv.tm_mday, tmv.tm_year + 1900);
        int dw = gfx_text_width(dbuf, 26.0f, UI_FONT_SEMIBOLD);
        gfx_draw_text(rx_c - dw / 2, 306, dbuf, 26.0f, UI_FONT_SEMIBOLD, 0xFFFFFFFFU);
    } else if (extras_sel == 1) {
        /* Calendar card */
        int cw = 132, ch = 128;
        int cx = rx_c - cw / 2, cy = 94;
        gfx_fill_round_rect(cx, cy, cw, ch, 12, 0xFFFFFFFFU);
        gfx_fill_round_rect(cx, cy, cw, 34, 12, 0xFFD93025U);
        gfx_fill_rect(cx, cy + 20, cw, 14, 0xFFD93025U);
        int mi = (tmv.tm_mon >= 0 && tmv.tm_mon < 12) ? tmv.tm_mon : 0;
        const char *mstr = g_pear_ko ? k_mon_ko[mi] : k_mon[mi];
        int mw = gfx_text_width(mstr, 21.0f, UI_FONT_SEMIBOLD);
        gfx_draw_text(rx_c - mw / 2, cy + 5, mstr, 21.0f, UI_FONT_SEMIBOLD, 0xFFFFFFFFU);
        char dbuf[8];
        snprintf(dbuf, sizeof(dbuf), "%d", tmv.tm_mday);
        int dw = gfx_text_width(dbuf, 54.0f, UI_FONT_SEMIBOLD);
        gfx_draw_text(rx_c - dw / 2, cy + 44, dbuf, 54.0f, UI_FONT_SEMIBOLD, 0xFF111111U);
        int wi = (tmv.tm_wday >= 0 && tmv.tm_wday < 7) ? tmv.tm_wday : 0;
        const char *wstr = g_pear_ko ? k_wday_ko[wi] : k_wday[wi];
        int ww = gfx_text_width(wstr, 32.0f, UI_FONT_SEMIBOLD);
        gfx_draw_text(rx_c - ww / 2, 248, wstr, 32.0f, UI_FONT_SEMIBOLD, 0xFFFFFFFFU);
    } else {
        /* Voice Recorder (2) / Screen Lock (3) */
        const char *lbl = (extras_sel == 2) ? PTR("Voice Recorder", "음성 녹음") : PTR("Screen Lock", "화면 잠금");
        if (extras_sel == 3)
            gfx_draw_bitmap("status_hold", rx_c - 7, 140);
        else
            gfx_draw_bitmap("note_pane", rx + (240 - 147) / 2, 74);
        int lw = gfx_text_width(lbl, 32.0f, UI_FONT_SEMIBOLD);
        gfx_draw_text(rx_c - lw / 2, 256, lbl, 32.0f, UI_FONT_SEMIBOLD, 0xFFFFFFFFU);
    }
    gfx_draw_ipod_pane_shadow(rx);
}

/* ============================================================================
 * Authentic Apple iPod Classic 7G Piezo Clickwheel Sound
 * Synthesizes a crisp ~2.0 ms damped 3.3 kHz + 6.6 kHz piezo impulse at 48 kHz
 * stereo 16-bit PCM, respecting ConfigApp's Keyclick toggle & volume.
 * ============================================================================ */
static pthread_mutex_t g_click_mtx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  g_click_cond = PTHREAD_COND_INITIALIZER;
static bool            g_click_thread_started = false;
static int             g_click_pending = 0;

static void *pear_click_worker(void *arg)
{
    (void)arg;
    int16_t scaled[PEAR_CLICK_SAMPLES];
    for (;;) {
        pthread_mutex_lock(&g_click_mtx);
        while (g_click_pending <= 0)
            pthread_cond_wait(&g_click_cond, &g_click_mtx);
        g_click_pending = 0;
        pthread_mutex_unlock(&g_click_mtx);

        bool en = false;
        int vol = 0;
        inni_sfx_get_config(&en, &vol);
        if (!en || vol <= 0) continue;

        for (int i = 0; i < PEAR_CLICK_SAMPLES; i++) {
            int32_t v = ((int32_t)k_pear_ipod_click_pcm[i] * vol) / 100;
            if (v > 32767) v = 32767;
            else if (v < -32768) v = -32768;
            scaled[i] = (int16_t)v;
        }

        bool opened_here = false;
        if (!inni_audio_is_open()) {
            if (inni_audio_open(48000) < 0) continue;
            opened_here = true;
        }
        size_t total_bytes = sizeof(scaled);
        size_t off = 0;
        while (off < total_bytes) {
            size_t chunk = total_bytes - off;
            if (chunk > 4096) chunk = 4096;
            ssize_t w = inni_audio_write_pcm((const uint8_t *)scaled + off, chunk);
            if (w <= 0) break;
            off += (size_t)w;
        }
        if (opened_here) {
            usleep(35000);
            inni_audio_close();
        }
    }
    return NULL;
}

void pear_play_click(void)
{
    bool en = false;
    int vol = 0;
    inni_sfx_get_config(&en, &vol);
    if (!en || vol <= 0) return;

    /* If music is playing (audio device open), mix click directly into the PCM stream -> ZERO stutter! */
    if (inni_audio_is_open()) {
        player_mix_click(k_pear_ipod_click_pcm, PEAR_CLICK_SAMPLES, vol);
        return;
    }

    pthread_mutex_lock(&g_click_mtx);
    if (!g_click_thread_started) {
        pthread_t tid;
        if (pthread_create(&tid, NULL, pear_click_worker, NULL) == 0) {
            pthread_detach(tid);
            g_click_thread_started = true;
        }
    }
    g_click_pending = 1;
    pthread_cond_signal(&g_click_cond);
    pthread_mutex_unlock(&g_click_mtx);
}
