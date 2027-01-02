#include "ui_gfx.h"
#include "ipod_db.h"
#include "audio_player.h"
#include "album_art.h"
#include "photos.h"
#include "video_player.h"
#include "hangul_ime.h"
#include "lyrics.h"
#include "inni_theme.h"
#include "pear_features.h"
#include "lang.h"
#include "innilib.h"
#include "books_support.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include <errno.h>
#include <unistd.h>
#include <signal.h>
#include <dirent.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <pthread.h>

#define SHARED_CONF_PATH "/mnt/sdcard/.system/configapp/settings.conf"
#define MEUI_CONF_PATH   "/mnt/sdcard/.pear/pear.conf"
#define RESUME_CONF_PATH "/mnt/sdcard/.pear/resume.conf"
#define SAFE_VOL_LIMIT   60  /* 60 dB real in-ear safe threshold */

enum screen_id {
    SCR_HOME = 0,
    SCR_COVERFLOW,
    SCR_SONGS,
    SCR_ARTISTS,
    SCR_ARTIST_ALBUMS,
    SCR_ALBUMS,
    SCR_PLAYLISTS,
    SCR_FAV_RATINGS,
    SCR_PHOTO_ALBUMS,
    SCR_PHOTOS,
    SCR_PHOTO_VIEW,
    SCR_VIDEOS_MENU,
    SCR_VIDEOS,
    SCR_VIDEO_PLAY,
    SCR_FILTERED_SONGS,
    SCR_QUEUE,
    SCR_NOW_PLAYING,
    SCR_SEARCH,
    SCR_SETTINGS,
    SCR_ADVANCED_SETTINGS,
    SCR_HOLD_SETTINGS,
    SCR_WALLPAPER,
    SCR_FONT_PICKER,
    SCR_BT_MENU,
    SCR_BT_PAIRED,
    SCR_BT_NEW,
    SCR_BT_FORGET,
    SCR_FM_RADIO,
    SCR_SETUP_LANG,
    SCR_MUSIC_MENU,
    SCR_THEMES,
    SCR_VOICE_REC,
    SCR_ABOUT,
    SCR_EQ,
    SCR_EXTRAS,
    SCR_SMART_MIXES,
    SCR_HISTORY,
    SCR_BOOKS,
    SCR_BOOK_READ,
    SCR_GENRES,
    SCR_YEARS,
    SCR_CAT_ARTISTS
};

static int  g_lang = 0;
static int  g_dark_mode = 0;
static int  g_brightness = 50;
static int  g_vol_step = 5;            /* 1, 2, 5, 10 */
static int  g_seek_sec = 10;           /* 5, 10, 15, 30 */
static int  g_use_ipod_db = 1;         /* 1 = iPod DB, 0 = Normal Files */
static int  g_screen_timeout_sec = 15; /* 15, 30, 60, 120, 0 (Never) */
static int  g_hold_enabled = 1;        /* 1 = Double-click MENU toggles HOLD */
static int  g_screen_off_media_keys = 1; /* 1 = Play/Next/Prev work while screen off & not HOLD */
static int  g_show_years = 0;          /* 0 = hidden by default, toggle in Settings > Advanced */
static int  g_show_ratings = 0;        /* 0 = hidden by default, toggle in Settings > Advanced */
static bool g_hold_active = false;
static bool g_menu_pending = false;
static uint64_t g_menu_last_ms = 0;
static int  g_safe_vol_enabled = 1;    /* 1 = Warn > 60 dB, 0 = Off */
static int  g_bat_pct_in_bar = 0;      /* 1 = show battery % left of battery in title bar */
static int  g_time_in_title = 1;       /* 1 = auto-show clock in title bar after 2s idle */
static uint64_t g_screen_enter_ms = 0; /* timestamp when current screen was entered */
static float g_title_clock_alpha = 0.0f; /* 0.0 = screen title, 1.0 = clock (smooth crossfade) */
static int  g_eq_preset = 0;           /* 0..PEAR_EQ_COUNT-1 */
static int  g_about_card = 0;          /* 0..2 */
static int  g_np_view_mode = 0;        /* 0=Progress, 1=Scrubber, 2=Rating, 3=Shuffle, 4=Repeat */
static int  g_np_prev_mode = 0;
static uint64_t g_np_bar_anim_ms = 0;  /* 230ms left-push animation for bottom row */
static bool g_cf_flipped = false;      /* Cover Flow flip-to-tracks overlay */
static bool g_cf_to_np_active = false; /* Cover Flow -> Now Playing flip & glide animation */
static uint64_t g_cf_to_np_start_ms = 0;
static int  g_cf_to_np_album_idx = 0;
static int  g_cf_last_sel = 0;         /* Remember last selected Cover Flow album */
static float g_cf_flip_anim = 0.0f;    /* 0.0 = cover front, 1.0 = tracks back */
static int  g_cf_track_sel = 0;
static bool g_sw_running = false;      /* Extras Stopwatch */
static uint64_t g_sw_start_ms = 0;
static uint64_t g_sw_accum_ms = 0;
static struct pear_smart_mix g_smart_mixes[PEAR_MAX_MIXES];
static int  g_smart_mix_count = 0;
static int  g_last_logged_track = -1;
static bool g_should_exit = false;

/* Power, CPU, Screen Timeout, Jack, BT & USB state */
static bool     g_screen_off = false;
static bool     g_wake_swallow_select = false;
static uint64_t g_last_activity_ms = 0;
static int      g_cur_cpu_mode = -1;
static bool     g_usb_was_online = false;
static bool     g_usb_active = false;
static bool     g_usb_charge_only = false;
static bool     g_jack_was_inserted = false;

/* FM Radio state (via liby1) */
static int  g_fm_freq_hz = 89100000;
static bool g_fm_muted   = false;
static int  g_fm_rssi    = 0;
static bool g_fm_stereo  = false;

static void fm_enter(void)
{
    if (inni_bt_is_receiver_mode())
        inni_bt_set_receiver_mode(false);
    player_pause();
    player_wait_audio_closed(200);
    g_fm_muted = false;
    inni_fm_power(true);
    inni_fm_set_mute(false);
    inni_fm_tune(g_fm_freq_hz);
    struct player_status pst;
    player_get_status(&pst);
    player_set_volume(pst.volume_pct);
    g_fm_rssi = inni_fm_get_rssi();
    g_fm_stereo = inni_fm_is_stereo();
}

static void fm_exit(void)
{
    if (inni_fm_is_powered()) {
        inni_fm_power(false);
    }
    g_fm_muted = false;
}

/* Voice Recorder state & worker (48 kHz 16-bit stereo WAV via liby1) */
static pthread_t        g_vrec_thread;
static volatile bool    g_vrec_active   = false;
static volatile bool    g_vrec_paused   = false;
static volatile bool    g_vrec_stop_req = false;
static volatile float   g_vrec_level    = 0.0f;
static volatile uint32_t g_vrec_bytes   = 0;
static int              g_vrec_gain_db  = 18;
static char             g_vrec_path[256] = "";
static char             g_vrec_last_name[96] = "";
static bool             g_vrec_using_headset = false;

static void write_wav_header(FILE *fp, uint32_t data_bytes, uint32_t sample_rate)
{
    uint32_t riff_size = 36 + data_bytes;
    uint32_t byte_rate = sample_rate * 4;
    uint16_t channels = 2, block_align = 4, bits = 16, fmt_pcm = 1;
    uint32_t fmt_size = 16;
    fseek(fp, 0, SEEK_SET);
    fwrite("RIFF", 1, 4, fp);
    fwrite(&riff_size, 4, 1, fp);
    fwrite("WAVEfmt ", 1, 8, fp);
    fwrite(&fmt_size, 4, 1, fp);
    fwrite(&fmt_pcm, 2, 1, fp);
    fwrite(&channels, 2, 1, fp);
    fwrite(&sample_rate, 4, 1, fp);
    fwrite(&byte_rate, 4, 1, fp);
    fwrite(&block_align, 2, 1, fp);
    fwrite(&bits, 2, 1, fp);
    fwrite("data", 1, 4, fp);
    fwrite(&data_bytes, 4, 1, fp);
}

static void *vrec_worker_fn(void *arg)
{
    (void)arg;
    FILE *fp = fopen(g_vrec_path, "wb");
    if (!fp) {
        inni_audio_rec_stop();
        g_vrec_active = false;
        return NULL;
    }
    write_wav_header(fp, 0, 48000);

    int16_t buf[2048];
    uint32_t total_bytes = 0;
    while (!g_vrec_stop_req) {
        ssize_t n = inni_audio_rec_read(buf, sizeof(buf));
        if (n <= 0) {
            usleep(2000);
            continue;
        }
        int peak = 0;
        int samples = (int)(n / 2);
        for (int i = 0; i < samples; i += 2) {
            int av = buf[i] < 0 ? -buf[i] : buf[i];
            if (av > peak) peak = av;
        }
        float lvl = (float)peak / 16384.0f;
        if (lvl > 1.0f) lvl = 1.0f;
        g_vrec_level = g_vrec_level * 0.55f + lvl * 0.45f;

        if (!g_vrec_paused) {
            fwrite(buf, 1, (size_t)n, fp);
            total_bytes += (uint32_t)n;
            g_vrec_bytes = total_bytes;
        }
    }

    write_wav_header(fp, total_bytes, 48000);
    fflush(fp);
    fsync(fileno(fp));
    fclose(fp);
    inni_audio_rec_stop();
    g_vrec_level = 0.0f;
    g_vrec_active = false;
    return NULL;
}

static void vrec_start(void)
{
    if (g_vrec_active) return;
    if (inni_bt_is_receiver_mode())
        inni_bt_set_receiver_mode(false);
    fm_exit();
    player_pause();
    player_wait_audio_closed(200);

    mkdir("/mnt/sdcard/Recordings", 0777);
    time_t now = (time_t)inni_rtc_get_time();
    struct tm tm_now;
    localtime_r(&now, &tm_now);
    snprintf(g_vrec_last_name, sizeof(g_vrec_last_name),
             "REC_%04d%02d%02d_%02d%02d%02d.wav",
             tm_now.tm_year + 1900, tm_now.tm_mon + 1, tm_now.tm_mday,
             tm_now.tm_hour, tm_now.tm_min, tm_now.tm_sec);
    snprintf(g_vrec_path, sizeof(g_vrec_path),
             "/mnt/sdcard/Recordings/%s", g_vrec_last_name);

    g_vrec_using_headset = inni_jack_has_mic();
    enum inni_audio_rec_source src = g_vrec_using_headset
        ? INNI_REC_SOURCE_HEADPHONE_MIC
        : INNI_REC_SOURCE_INTERNAL_MIC;

    if (!inni_audio_rec_start(src, 48000)) {
        g_vrec_last_name[0] = '\0';
        return;
    }
    inni_audio_set_recording_pga_db(g_vrec_gain_db);
    g_vrec_bytes = 0;
    g_vrec_level = 0.0f;
    g_vrec_paused = false;
    g_vrec_stop_req = false;
    g_vrec_active = true;
    if (pthread_create(&g_vrec_thread, NULL, vrec_worker_fn, NULL) != 0) {
        inni_audio_rec_stop();
        g_vrec_active = false;
    }
}

static void show_toast(const char *msg, int dur_ms);

static void vrec_stop(bool show_msg)
{
    if (!g_vrec_active) return;
    g_vrec_stop_req = true;
    pthread_join(g_vrec_thread, NULL);
    g_vrec_paused = false;
    g_vrec_level = 0.0f;
    if (show_msg && g_vrec_last_name[0])
        show_toast(TR_ID(STR_REC_SAVED), 1400);
}

/* MFB multi-click state */
static int      g_mfb_clicks = 0;
static uint64_t g_mfb_last_ms = 0;

/* Bluetooth callback flags & device list cache */
static volatile int     g_bt_ev_connected = 0;
static volatile int     g_bt_ev_disconnected = 0;
static volatile uint8_t g_bt_avrcp_op = 0;
static struct inni_bt_device g_bt_devs[INNI_BT_MAX_DEVICES];
static int                 g_bt_dev_count = 0;

/* ABC Fast Scroll state */
static uint64_t g_scroll_last_ms = 0;
static int      g_scroll_fast_streak = 0;
static int      g_scroll_last_dir = 0;
static bool     g_abc_active = false;
static uint64_t g_abc_until_ms = 0;
static char     g_abc_label[8] = "";

/* Safe Volume Warning Modal (> 60 dB) */
static bool     g_vol_warn_open = false;
static int      g_vol_warn_sel = 0; /* 0 = No, 1 = Yes */
static int      g_vol_warn_pending_delta = 0;
static bool     g_safe_vol_acked = false;
static uint64_t g_vol_up_last_ms = 0;
static int      g_vol_up_rapid_count = 0;

/* Slider & Dropdown Modals for Settings */
enum meui_dd_kind {
    DD_REPEAT = 0,
    DD_LANG,
    DD_SOURCE,
    DD_TIMEOUT,
    DD_VOL_STEP,
    DD_SEEK_STEP
};
static bool              g_slider_open = false;
static int               g_slider_orig = 65;
static bool              g_dd_open = false;
static enum meui_dd_kind g_dd_kind = DD_REPEAT;
static int               g_dd_sel = 0;

static struct ipod_db g_db;

/* Navigation Stack */
struct nav_frame {
    enum screen_id screen;
    int            sel;
    int            scroll;
};
#define NAV_STACK_MAX 12
static struct nav_frame g_nav_stack[NAV_STACK_MAX];
static int              g_nav_depth = 0;

static enum screen_id g_screen = SCR_HOME;
static int   g_home_sel = 0;
static int   g_home_scroll = 0;
static float g_home_scroll_anim = 0.0f;
static int   g_list_sel = 0;
static int   g_list_scroll = 0;
static float g_list_scroll_anim = 0.0f;
static float g_trans_x = 0.0f;
static int   g_trans_dir = 0;
static int   g_trans_kind = 0; /* 0=full-full, 1=split->full, 2=full->split, 3=split->split */
static uint64_t g_trans_start_ms = 0;
#define PEAR_TRANS_MS 200ULL

static bool is_split_screen(enum screen_id s)
{
    return (s == SCR_HOME || s == SCR_MUSIC_MENU || s == SCR_EQ || s == SCR_EXTRAS || s == SCR_SETTINGS || s == SCR_SETUP_LANG);
}

static int calc_trans_kind(enum screen_id from_s, enum screen_id to_s)
{
    bool a = is_split_screen(from_s), b = is_split_screen(to_s);
    if (a && !b) return 1; /* Split -> Full curtain open (slide-l.mp4) */
    if (!a && b) return 2; /* Full -> Split curtain close (slide-l.mp4) */
    if (a && b)  return 3; /* Split -> Split left-only slide */
    return 0;              /* Full -> Full horizontal slide */
}
static float g_bg_blur_anim = 0.0f; /* 0.0 = sharp (Home/Now Playing), 1.0 = blurred (submenus) */

/* Right-pane iPod-style smooth corner pan state */
static float    g_art_pan_x0 = 0.5f, g_art_pan_y0 = 0.5f;
static float    g_art_pan_x1 = 0.0f, g_art_pan_y1 = 0.0f;
static uint64_t g_art_pan_start_ms = 0;
static uint64_t g_art_pan_dur_ms = 5500;
static bool     g_art_pan_to_corner = true;
static int      g_art_pan_last_corner = -1;
static float    g_art_pan_cur_x = 0.5f, g_art_pan_cur_y = 0.5f;

/* Wallpaper / Font file picker */
#define WP_MAX_ENTRIES 256
struct wp_entry {
    char name[128];
    char path[384];
    bool is_dir;
    bool is_clear;
    bool is_album_art;
};
static char            g_wp_dir[256] = "/mnt/sdcard";
static struct wp_entry g_wp_items[WP_MAX_ENTRIES];
static int             g_wp_count = 0;
static bool            g_picker_is_font = false;
static int             g_wp_album_art = 0;
static int             g_last_wp_art_track = -2;

/* Play/Pause 1s hold-to-stop */
static bool     g_play_held = false;
static bool     g_play_hold_fired = false;
static uint64_t g_play_press_ms = 0;

/* Filtered song list (dynamically allocated for 100k+ song libraries) */
static char  g_filter_title[96] = "";
static int  *g_filter_indices = NULL;
static int   g_filter_count = 0;
static int   g_filter_cap = 0;
static bool  g_filter_is_album = false;
static struct ipod_group *g_artist_album_groups = NULL;
static int   g_artist_album_count = 0;
static int   g_artist_album_cap = 0;
static char  g_artist_album_artist[96] = "";
static int   g_artist_album_mode = 0; /* 0 = artist, 1 = genre, 2 = year, 3 = rating */
static uint16_t g_artist_album_year = 0;
static int   g_artist_album_rating = 0;

static char  g_cat_artists[256][96];
static int   g_cat_artist_count = 0;
static int   g_cat_mode = 0;
static char  g_cat_label[96] = "";
static uint16_t g_cat_year = 0;
static int   g_cat_rating = 0;

static int cmp_cat_artist(const void *a, const void *b)
{
    return strcasecmp((const char *)a, (const char *)b);
}

static bool  g_filter_is_search = false;

static void reset_filter_list(void)
{
    g_filter_count = 0;
    g_filter_is_album = false;
    g_filter_is_search = false;
}

static int cmp_filter_track_num(const void *a, const void *b)
{
    int ia = *(const int *)a;
    int ib = *(const int *)b;
    uint16_t ta = g_db.tracks[ia].track_num;
    uint16_t tb = g_db.tracks[ib].track_num;
    if (ta != tb) {
        if (ta == 0) return 1;
        if (tb == 0) return -1;
        return (int)ta - (int)tb;
    }
    return ia - ib;
}

static void format_meta_pair(char *out, size_t sz, const char *a, const char *b)
{
    bool ha = (a && a[0] != '\0');
    bool hb = (b && b[0] != '\0');
    if (ha && hb)
        snprintf(out, sz, "%s \xE2\x80\xA2 %s", a, b);
    else if (ha)
        snprintf(out, sz, "%s", a);
    else if (hb)
        snprintf(out, sz, "%s", b);
    else if (sz > 0)
        out[0] = '\0';
}

static void push_filter_index(int idx)
{
    if (g_filter_count >= g_filter_cap) {
        int nc = g_filter_cap > 0 ? g_filter_cap * 2 : 1024;
        int *ni = realloc(g_filter_indices, sizeof(int) * (size_t)nc);
        if (!ni) return;
        g_filter_indices = ni;
        g_filter_cap = nc;
    }
    g_filter_indices[g_filter_count++] = idx;
}

/* Context Menu overlay */
static bool g_ctx_open = false;
static int  g_ctx_track_idx = -1;
static int  g_ctx_sel = 0;
static int  g_ctx_scroll = 0;
static float g_ctx_scroll_anim = 0.0f;
static bool g_ctx_from_np = false;
static bool g_ctx_from_queue = false;
static int  g_ctx_queue_pos = -1;

/* Playlist Picker modal */
#define PL_PICK_MAX 32
static bool g_pl_pick_open = false;
static int  g_pl_pick_track_idx = -1;
static int  g_pl_pick_sel = 0;
static int  g_pl_pick_scroll = 0;
static int  g_pl_pick_count = 0;
static char g_pl_pick_names[PL_PICK_MAX][96];
static char g_pl_pick_paths[PL_PICK_MAX][256];

/* Photos full-view state */
static int      g_photo_idx = 0;
static float    g_photo_zoom = 1.0f;
static bool     g_photo_slideshow = false;
static uint64_t g_photo_slide_ms = 0;
static uint64_t g_photo_zoom_hud_ms = 0;

static bool g_show_lyrics = false;
static bool g_np_info_boxes = false;
static bool g_menu_blur = false;
static bool g_cover_tilt_reflect = true;
static uint32_t lyrics_sync_pos_ms(const struct player_status *st)
{
    int dma_kb = inni_audio_get_dma_buffer_kb();
    if (dma_kb <= 0) dma_kb = 64;
    unsigned long sr = inni_audio_get_sample_rate();
    if (sr < 8000) sr = 44100;
    uint32_t lat_ms = (uint32_t)(((uint64_t)dma_kb * 1024ULL * 1000ULL) / ((uint64_t)sr * 4ULL));
    /* Lead by ~50ms so the slide animation starts slightly before the vocal lands */
    uint32_t lead_ms = 50;
    uint32_t adj_pos = st->pos_ms + lead_ms;
    return (adj_pos > lat_ms) ? (adj_pos - lat_ms) : 0;
}

static struct lyric_doc g_lyrics = { NULL, 0, false, -1 };
static struct inni_theme_active g_inni_theme;
static bool g_inni_last_on_home = true;
static struct inni_theme_entry g_theme_list[INNI_THEME_MAX];
static int g_theme_count = 0;

static int ctx_item_count(void) { return g_ctx_from_queue ? 6 : (g_ctx_from_np ? 11 : 7); }

/* Long-press detection for Center/Select & Prev/Next seek */
static bool     g_sel_held = false;
static bool     g_sel_long_fired = false;
static uint64_t g_sel_press_ms = 0;

static uint32_t g_media_held_btn = INNI_BTN_NONE;
static bool     g_media_seek_fired = false;
static uint64_t g_media_press_ms = 0;
static uint64_t g_media_last_seek_ms = 0;

/* Favorites bitset (dynamically sized to g_db.track_count) */
static bool *g_fav_flags = NULL;
static int   g_fav_cap = 0;

static bool is_track_fav(int ti)
{
    return (ti >= 0 && ti < g_fav_cap && g_fav_flags) ? g_fav_flags[ti] : false;
}

static void set_track_fav(int ti, bool v)
{
    if (ti >= 0 && ti < g_fav_cap && g_fav_flags) g_fav_flags[ti] = v;
}

static void play_all_tracks(int start_pos)
{
    if (g_db.track_count <= 0) return;
    int *all_idx = malloc(sizeof(int) * (size_t)g_db.track_count);
    if (!all_idx) return;
    for (int i = 0; i < g_db.track_count; i++) all_idx[i] = i;
    player_play_queue(all_idx, g_db.track_count, start_pos);
    free(all_idx);
}

/* Cached hardware telemetry (updated every 1s in poll loop; zero sysfs I/O in render!) */
static int  g_cached_bat_pct = 100;
static bool g_cached_bat_chg = false;
static bool g_cached_bt_conn = false;

/* Search OSK state */
static char g_search_buf[96] = "";
static int  g_search_len = 0;
static int  g_search_cursor = 0;
static int  g_search_lang = INNI_KBD_LANG_ID_EN;
static int  g_search_page = 0;  /* 0 = typing, 1 = symbols/numbers */
static int  g_search_shift = 0; /* page 0: 0=off, 1=one-shot, 2=lock; page 1: 0=nums, 1=more syms */
static int  g_search_row = 0;   /* 0..3 */
static int  g_search_col = 0;
static float g_search_anim = 0.0f;
static struct hangul_ime g_search_ime = { -1, -1, -1, 0 };

/* Toast & Volume HUD */
static char     g_toast[96] = "";
static uint64_t g_toast_start_ms = 0;
static uint64_t g_toast_until_ms = 0;
static int      g_toast_dur_ms = 1200;
static uint64_t g_vol_hud_until_ms = 0;

static float    g_modal_anim = 0.0f;
static int      g_last_modal_kind = 0; /* 1=ctx, 2=pl_pick, 3=vol_warn, 4=slider, 5=dd */
static float    g_slider_anim_ratio = 0.0f;

static inline float anim_damp(float rate_60hz, float dt_sec)
{
    float steps = dt_sec * 60.0f;
    if (steps <= 0.0f) return 0.0f;
    if (steps > 4.0f) steps = 4.0f;
    return 1.0f - powf(1.0f - rate_60hz, steps);
}

static uint64_t now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)(ts.tv_nsec / 1000000L);
}

#define MAX_ITEM_PILLS 24
struct item_pill_anim {
    int      scope;
    int      idx;
    float    cur;
    float    start;
    float    target;
    uint64_t start_ms;
    bool     active;
    bool     valid;
};
static struct item_pill_anim g_item_pills[MAX_ITEM_PILLS];
static int g_item_pill_next = 0;

static void item_pill_clear_scope(int scope)
{
    for (int i = 0; i < MAX_ITEM_PILLS; i++) {
        if (g_item_pills[i].valid && g_item_pills[i].scope == scope)
            g_item_pills[i].valid = false;
    }
}

static float item_pill_get(int scope, int idx, bool sel, uint64_t tnow)
{
    float want = sel ? 1.0f : 0.0f;
    struct item_pill_anim *a = NULL;
    for (int i = 0; i < MAX_ITEM_PILLS; i++) {
        if (g_item_pills[i].valid && g_item_pills[i].scope == scope && g_item_pills[i].idx == idx) {
            a = &g_item_pills[i];
            break;
        }
    }
    if (!a) {
        a = &g_item_pills[g_item_pill_next];
        g_item_pill_next = (g_item_pill_next + 1) % MAX_ITEM_PILLS;
        a->scope = scope;
        a->idx = idx;
        a->cur = want;
        a->start = want;
        a->target = want;
        a->active = false;
        a->valid = true;
        return a->cur;
    }
    if (a->target != want) {
        a->start = a->cur;
        a->target = want;
        a->start_ms = tnow;
        a->active = true;
    }
    return a->cur;
}

static bool item_pill_update_all(uint64_t tnow)
{
    bool any = false;
    for (int i = 0; i < MAX_ITEM_PILLS; i++) {
        struct item_pill_anim *a = &g_item_pills[i];
        if (!a->valid || !a->active) continue;
        uint64_t el = (tnow >= a->start_ms) ? (tnow - a->start_ms) : 0;
        if (el >= 400) {
            a->cur = a->target;
            a->active = false;
            any = true;
        } else {
            float t = (float)el / 400.0f;
            float inv = 1.0f - t;
            float ease = 1.0f - inv * inv * inv; /* Smooth 0.4s cubic ease-out */
            a->cur = a->start + (a->target - a->start) * ease;
            any = true;
        }
    }
    return any;
}

static bool item_pill_any_active(void)
{
    for (int i = 0; i < MAX_ITEM_PILLS; i++) {
        if (g_item_pills[i].valid && g_item_pills[i].active) return true;
    }
    return false;
}

#define MAX_SW_ANIMS 16
struct switch_anim {
    int      scope;
    int      idx;
    float    cur;
    float    start;
    float    target;
    uint64_t start_ms;
    bool     active;
    bool     valid;
};
static struct switch_anim g_sw_anims[MAX_SW_ANIMS];
static int g_sw_anim_next = 0;

static float sw_anim_get(int scope, int idx, bool on, uint64_t tnow)
{
    float want = on ? 1.0f : 0.0f;
    struct switch_anim *sw = NULL;
    for (int i = 0; i < MAX_SW_ANIMS; i++) {
        if (g_sw_anims[i].valid && g_sw_anims[i].scope == scope && g_sw_anims[i].idx == idx) {
            sw = &g_sw_anims[i];
            break;
        }
    }
    if (!sw) {
        sw = &g_sw_anims[g_sw_anim_next];
        g_sw_anim_next = (g_sw_anim_next + 1) % MAX_SW_ANIMS;
        sw->scope = scope;
        sw->idx = idx;
        sw->cur = want;
        sw->start = want;
        sw->target = want;
        sw->active = false;
        sw->valid = true;
        return sw->cur;
    }
    if (sw->target != want) {
        sw->start = sw->cur;
        sw->target = want;
        sw->start_ms = tnow;
        sw->active = true;
    }
    return sw->cur;
}

static bool sw_anim_update_all(uint64_t tnow)
{
    bool any = false;
    for (int i = 0; i < MAX_SW_ANIMS; i++) {
        struct switch_anim *sw = &g_sw_anims[i];
        if (!sw->valid || !sw->active) continue;
        uint64_t el = (tnow >= sw->start_ms) ? (tnow - sw->start_ms) : 0;
        if (el >= 260) {
            sw->cur = sw->target;
            sw->active = false;
            any = true;
        } else {
            float t = (float)el / 260.0f;
            float inv = 1.0f - t;
            float ease = 1.0f - inv * inv * inv;
            sw->cur = sw->start + (sw->target - sw->start) * ease;
            any = true;
        }
    }
    return any;
}

static bool sw_anim_any_active(void)
{
    for (int i = 0; i < MAX_SW_ANIMS; i++) {
        if (g_sw_anims[i].valid && g_sw_anims[i].active) return true;
    }
    return false;
}

static uint32_t lerp_argb(uint32_t c0, uint32_t c1, float t)
{
    if (t <= 0.0f) return c0;
    if (t >= 1.0f) return c1;
    uint32_t a0 = (c0 >> 24) & 0xFF, r0 = (c0 >> 16) & 0xFF, g0 = (c0 >> 8) & 0xFF, b0 = c0 & 0xFF;
    uint32_t a1 = (c1 >> 24) & 0xFF, r1 = (c1 >> 16) & 0xFF, g1 = (c1 >> 8) & 0xFF, b1 = c1 & 0xFF;
    uint32_t a = (uint32_t)((float)a0 + ((float)a1 - (float)a0) * t + 0.5f);
    uint32_t r = (uint32_t)((float)r0 + ((float)r1 - (float)r0) * t + 0.5f);
    uint32_t g = (uint32_t)((float)g0 + ((float)g1 - (float)g0) * t + 0.5f);
    uint32_t b = (uint32_t)((float)b0 + ((float)b1 - (float)b0) * t + 0.5f);
    return (a << 24) | (r << 16) | (g << 8) | b;
}

static void update_art_pan(uint64_t tnow)
{
    static const float corners[4][2] = {
        { 0.0f, 0.0f }, { 1.0f, 0.0f }, { 0.0f, 1.0f }, { 1.0f, 1.0f }
    };
    if (g_art_pan_start_ms == 0) {
        g_art_pan_start_ms = tnow;
        g_art_pan_x0 = 0.5f; g_art_pan_y0 = 0.5f;
        int c = rand() % 4;
        g_art_pan_last_corner = c;
        g_art_pan_x1 = corners[c][0];
        g_art_pan_y1 = corners[c][1];
        g_art_pan_to_corner = true;
    }
    uint64_t el = (tnow >= g_art_pan_start_ms) ? (tnow - g_art_pan_start_ms) : 0;
    if (el >= g_art_pan_dur_ms) {
        g_art_pan_start_ms = tnow;
        g_art_pan_x0 = g_art_pan_x1;
        g_art_pan_y0 = g_art_pan_y1;
        g_art_pan_to_corner = !g_art_pan_to_corner;
        if (g_art_pan_to_corner) {
            int c = rand() % 4;
            if (c == g_art_pan_last_corner) c = (c + 1 + (rand() % 3)) % 4;
            g_art_pan_last_corner = c;
            g_art_pan_x1 = corners[c][0];
            g_art_pan_y1 = corners[c][1];
        } else {
            g_art_pan_x1 = 0.5f;
            g_art_pan_y1 = 0.5f;
        }
        el = 0;
    }
    float t = (float)el / (float)g_art_pan_dur_ms;
    float e = t * t * (3.0f - 2.0f * t); /* Smoothstep */
    g_art_pan_cur_x = g_art_pan_x0 + (g_art_pan_x1 - g_art_pan_x0) * e;
    g_art_pan_cur_y = g_art_pan_y0 + (g_art_pan_y1 - g_art_pan_y0) * e;
}

static void show_toast(const char *msg, int dur_ms)
{
    snprintf(g_toast, sizeof(g_toast), "%s", msg ? msg : "");
    g_toast_start_ms = now_ms();
    g_toast_dur_ms = dur_ms > 0 ? dur_ms : 1200;
    g_toast_until_ms = g_toast_start_ms + (uint64_t)g_toast_dur_ms;
}

static bool toast_anim_active(void)
{
    uint64_t now = now_ms();
    if (!g_toast[0] || now >= g_toast_until_ms) return false;
    return ((now - g_toast_start_ms) < 200ULL || (g_toast_until_ms - now) < 220ULL);
}

static void update_cpu_power_state(bool ui_burst, bool bt_stream)
{
    inni_cpu_set_workload_hint(ui_burst, bt_stream);
}

static bool     g_vol_save_pending = false;
static uint64_t g_vol_save_at_ms = 0;
static bool     g_wp_art_deferred = false;

static void schedule_volume_save(void)
{
    g_vol_save_pending = true;
    g_vol_save_at_ms = now_ms() + 2500ULL;
}

static void invalidate_cpu_cache(void)
{
    g_cur_cpu_mode = -1;
}

static void apply_base_low_power(void)
{
    invalidate_cpu_cache();
    inni_fb_set_eco_mode(true);
    update_cpu_power_state(false, false);
}

static void fade_backlight(int from_pct, int to_pct)
{
    const int steps = 8;
    for (int i = 1; i <= steps; i++) {
        int val = from_pct + ((to_pct - from_pct) * i) / steps;
        if (val < 0) val = 0;
        if (val > 100) val = 100;
        inni_backlight_set_percent(val);
        usleep(18000);
    }
}

/* =========================================================================
 * Bluetooth Callbacks & Submenu Helpers (Auto Best Codec: SBC < SBC-XQ < AAC)
 * ========================================================================= */
static void bt_on_connect(void)
{
    g_bt_ev_connected = 1;
}

static void bt_on_disconnect(void)
{
    player_pause();
    g_bt_ev_disconnected = 1;
}

static void bt_on_avrcp(uint8_t op_id)
{
    g_bt_avrcp_op = op_id;
}

static void bt_on_abs_volume(uint8_t abs_vol)
{
    int pct = ((int)abs_vol * 100 + 63) / 127;
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    player_sync_bt_volume(pct);
    g_vol_hud_until_ms = now_ms() + 1500;
}

static void init_bluetooth_callbacks(void)
{
    static const struct inni_bt_callbacks cbs = {
        .on_audio_connect = bt_on_connect,
        .on_audio_disconnect = bt_on_disconnect,
        .on_receiver_stream_state = player_receiver_set_active,
        .on_receiver_pcm = player_receiver_write_pcm,
        .on_avrcp_passthrough = bt_on_avrcp,
    };
    inni_bt_init();
    inni_bt_set_callbacks(&cbs);
    inni_bt_set_volume_callback(bt_on_abs_volume);
}

static void refresh_bt_sublist(void)
{
    if (g_screen == SCR_BT_PAIRED || g_screen == SCR_BT_FORGET)
        g_bt_dev_count = inni_bt_get_paired_devices(g_bt_devs, INNI_BT_MAX_DEVICES);
    else if (g_screen == SCR_BT_NEW)
        g_bt_dev_count = inni_bt_get_new_devices(g_bt_devs, INNI_BT_MAX_DEVICES);
    else
        g_bt_dev_count = 0;
    if (g_list_sel >= g_bt_dev_count && g_bt_dev_count > 0)
        g_list_sel = g_bt_dev_count - 1;
}

static void bt_connect_best_codec(const uint8_t bdaddr[6])
{
    /* liby1 avdtp_configure_best_endpoint negotiates AAC > SBC-XQ > SBC when AAC is preferred */
    inni_bt_set_device_codec(bdaddr, INNI_BT_CODEC_AAC);
    inni_bt_connect_device(bdaddr);
}

/* =========================================================================
 * ABC Fast Scroll Helper (English A-Z + Korean Choseong ㄱ-ㅎ + #)
 * ========================================================================= */
static int meui_abc_bucket(const char *s, char *out_lbl, size_t lbl_sz)
{
    static const char *const k_cho[19] = {
        "ㄱ","ㄲ","ㄴ","ㄷ","ㄸ","ㄹ","ㅁ","ㅂ","ㅃ",
        "ㅅ","ㅆ","ㅇ","ㅈ","ㅉ","ㅊ","ㅋ","ㅌ","ㅍ","ㅎ"
    };
    if (!s || !*s) { snprintf(out_lbl, lbl_sz, "#"); return 0; }
    const unsigned char *u = (const unsigned char *)s;
    uint32_t cp = 0;
    if (u[0] < 0x80) cp = u[0];
    else if ((u[0] & 0xE0) == 0xC0 && u[1]) cp = ((u[0] & 0x1F) << 6) | (u[1] & 0x3F);
    else if ((u[0] & 0xF0) == 0xE0 && u[1] && u[2]) cp = ((u[0] & 0x0F) << 12) | ((u[1] & 0x3F) << 6) | (u[2] & 0x3F);

    if (cp >= 'a' && cp <= 'z') cp -= 32;
    if (cp >= 'A' && cp <= 'Z') {
        snprintf(out_lbl, lbl_sz, "%c", (char)cp);
        return (int)(cp - 'A' + 1);
    }
    if (cp >= 0xAC00 && cp <= 0xD7A3) {
        int cho = (int)((cp - 0xAC00) / 588);
        snprintf(out_lbl, lbl_sz, "%s", k_cho[cho]);
        return 100 + cho;
    }
    snprintf(out_lbl, lbl_sz, "#");
    return 0;
}

static bool screen_is_abc_sortable(enum screen_id scr)
{
    return (scr == SCR_SONGS || scr == SCR_ARTISTS || scr == SCR_ALBUMS ||
            scr == SCR_ARTIST_ALBUMS || scr == SCR_COVERFLOW ||
            scr == SCR_FILTERED_SONGS || scr == SCR_PLAYLISTS);
}

/* Cover Flow album index order sorted alphabetically by Artist, then Album */
static int *g_cf_order = NULL;
static int  g_cf_order_count = 0;

static const char *cf_album_artist(int album_idx)
{
    if (album_idx < 0 || album_idx >= g_db.album_count) return "";
    if (g_db.albums[album_idx].is_compilation) return "Various Artists";
    int ti = g_db.albums[album_idx].first_track_idx;
    if (ti >= 0 && ti < g_db.track_count && g_db.tracks[ti].artist[0])
        return g_db.tracks[ti].artist;
    return "";
}

static int cf_cmp_artist(const void *a, const void *b)
{
    int ia = *(const int *)a;
    int ib = *(const int *)b;
    int c = strcasecmp(cf_album_artist(ia), cf_album_artist(ib));
    if (c != 0) return c;
    return strcasecmp(g_db.albums[ia].name, g_db.albums[ib].name);
}

static void ensure_cf_order(void)
{
    if (g_cf_order_count == g_db.album_count && (g_db.album_count == 0 || g_cf_order != NULL))
        return;
    free(g_cf_order);
    g_cf_order = NULL;
    g_cf_order_count = g_db.album_count;
    if (g_cf_order_count <= 0) return;
    g_cf_order = malloc(sizeof(int) * (size_t)g_cf_order_count);
    if (!g_cf_order) { g_cf_order_count = 0; return; }
    for (int i = 0; i < g_cf_order_count; i++) g_cf_order[i] = i;
    qsort(g_cf_order, (size_t)g_cf_order_count, sizeof(int), cf_cmp_artist);
}

static int cf_album_at(int pos)
{
    ensure_cf_order();
    if (pos >= 0 && pos < g_cf_order_count && g_cf_order) return g_cf_order[pos];
    return pos;
}

static const char *list_item_sort_name(int idx)
{
    if (g_screen == SCR_SONGS) {
        if (idx >= 0 && idx < g_db.track_count) {
            if (g_db.tracks[idx].is_compilation) return "Various Artists";
            return g_db.tracks[idx].artist[0] ? g_db.tracks[idx].artist : g_db.tracks[idx].title;
        }
    }
    if (g_screen == SCR_FILTERED_SONGS) {
        int ridx = g_filter_is_search ? (idx - 1) : idx;
        if (ridx >= 0 && ridx < g_filter_count)
            return g_db.tracks[g_filter_indices[ridx]].title;
    }
    if (g_screen == SCR_ARTISTS && idx >= 0 && idx < g_db.artist_count)
        return g_db.artists[idx].name;
    if (g_screen == SCR_ARTIST_ALBUMS && idx >= 0 && idx < g_artist_album_count) {
        if (g_artist_album_mode != 0) {
            int ti = g_artist_album_groups[idx].first_track_idx;
            if (ti >= 0 && ti < g_db.track_count && g_db.tracks[ti].artist[0])
                return g_db.tracks[ti].artist;
        }
        return g_artist_album_groups[idx].name;
    }
    if (g_screen == SCR_COVERFLOW && idx >= 0 && idx < g_db.album_count)
        return cf_album_artist(cf_album_at(idx));
    if (g_screen == SCR_ALBUMS && idx >= 0 && idx < g_db.album_count)
        return cf_album_artist(idx);
    if (g_screen == SCR_PLAYLISTS && idx >= 0 && idx < g_db.playlist_count)
        return g_db.playlists[idx].name;
    return "";
}

/* =========================================================================
 * Preferences & Instant Resume Persistence
 * ========================================================================= */
static void load_prefs(void)
{
    FILE *f = fopen(SHARED_CONF_PATH, "r");
    if (f) {
        char line[128];
        while (fgets(line, sizeof(line), f)) {
            char k[64]; int v = 0;
            if (sscanf(line, "%63[^=]=%d", k, &v) == 2) {
                if (strcmp(k, "lang") == 0) g_lang = (v == 1) ? 1 : 0;
                else if (strcmp(k, "dark_mode") == 0) g_dark_mode = v ? 1 : 0;
                else if (strcmp(k, "brightness_pct") == 0 && v >= 1 && v <= 100) g_brightness = v;
            }
        }
        fclose(f);
    }
    f = fopen(MEUI_CONF_PATH, "r");
    if (f) {
        char line[128];
        while (fgets(line, sizeof(line), f)) {
            char k[64]; int v = 0;
            if (sscanf(line, "%63[^=]=%d", k, &v) == 2) {
                if (strcmp(k, "vol_step") == 0 && v >= 1 && v <= 20) g_vol_step = v;
                else if (strcmp(k, "seek_sec") == 0 && v >= 5 && v <= 60) g_seek_sec = v;
                else if (strcmp(k, "use_ipod_db") == 0) g_use_ipod_db = v ? 1 : 0;
                else if (strcmp(k, "screen_timeout") == 0 && v >= 0 && v <= 600) g_screen_timeout_sec = v;
                else if (strcmp(k, "hold_mode") == 0) g_hold_enabled = (v != 0) ? 1 : 0;
                else if (strcmp(k, "screen_off_media_keys") == 0) g_screen_off_media_keys = (v != 0) ? 1 : 0;
                else if (strcmp(k, "safe_vol") == 0) g_safe_vol_enabled = v ? 1 : 0;
                else if (strcmp(k, "wp_album_art") == 0) g_wp_album_art = v ? 1 : 0;
                else if (strcmp(k, "lang") == 0 && v >= 0 && v <= 1) g_lang = v;
                else if (strcmp(k, "brightness") == 0 && v >= 5 && v <= 100) g_brightness = v;
                else if (strcmp(k, "eq_preset") == 0 && v >= 0 && v < PEAR_EQ_COUNT) g_eq_preset = v;
                else if (strcmp(k, "show_years") == 0) g_show_years = v ? 1 : 0;
                else if (strcmp(k, "show_ratings") == 0) g_show_ratings = v ? 1 : 0;
            }
        }
        fclose(f);
    }
    gfx_set_dark_mode(g_dark_mode != 0);
    inni_usb_set_ipod_mode(g_use_ipod_db != 0);
}

static void save_meui_prefs(void)
{
    mkdir("/mnt/sdcard/.pear", 0777);
    FILE *f = fopen(MEUI_CONF_PATH, "w");
    if (!f) return;
    fprintf(f, "vol_step=%d\nseek_sec=%d\nuse_ipod_db=%d\nscreen_timeout=%d\nsafe_vol=%d\nwp_album_art=%d\nhold_mode=%d\nscreen_off_media_keys=%d\nlang=%d\nbrightness=%d\neq_preset=%d\nshow_years=%d\nshow_ratings=%d\n",
            g_vol_step, g_seek_sec, g_use_ipod_db, g_screen_timeout_sec, g_safe_vol_enabled, g_wp_album_art, g_hold_enabled, g_screen_off_media_keys,
            g_lang, g_brightness, g_eq_preset, g_show_years, g_show_ratings);
    fclose(f);
    sync();
}

static void save_resume_state(void)
{
    struct player_status st;
    player_get_status(&st);
    if (!st.has_track || st.track_idx < 0 || st.track_idx >= g_db.track_count)
        return;
    mkdir("/mnt/sdcard/.pear", 0777);
    FILE *f = fopen(RESUME_CONF_PATH, "w");
    if (!f) return;
    fprintf(f, "fs_path=%s\npos_ms=%u\nvol_pct=%d\n",
            g_db.tracks[st.track_idx].fs_path, st.pos_ms, st.volume_pct);
    fclose(f);
    if (ab_is_audiobook(g_db.tracks[st.track_idx].fs_path, g_db.tracks[st.track_idx].genre))
        ab_save_bookmark(g_db.tracks[st.track_idx].fs_path, st.pos_ms);
}

static void load_resume_state(void)
{
    FILE *f = fopen(RESUME_CONF_PATH, "r");
    if (!f) return;
    char saved_path[256] = "";
    uint32_t saved_pos = 0;
    int saved_vol = 50;
    char line[320];
    while (fgets(line, sizeof(line), f)) {
        size_t n = strlen(line);
        while (n > 0 && (line[n - 1] == '\n' || line[n - 1] == '\r')) line[--n] = '\0';
        if (strncmp(line, "fs_path=", 8) == 0) {
            snprintf(saved_path, sizeof(saved_path), "%.255s", line + 8);
        } else if (strncmp(line, "pos_ms=", 7) == 0) {
            saved_pos = (uint32_t)strtoul(line + 7, NULL, 10);
        } else if (strncmp(line, "vol_pct=", 8) == 0) {
            saved_vol = atoi(line + 8);
        }
    }
    fclose(f);

    if (saved_vol < 0) saved_vol = 0;
    if (saved_vol > 100) saved_vol = 100;
    player_set_volume(saved_vol);
    if (saved_vol > SAFE_VOL_LIMIT) g_safe_vol_acked = true;

    if (!saved_path[0] || g_db.track_count <= 0) return;

    int found = -1;
    for (int i = 0; i < g_db.track_count; i++) {
        if (strcmp(g_db.tracks[i].fs_path, saved_path) == 0) {
            found = i;
            break;
        }
    }
    if (found >= 0) {
        int *all_idx = malloc(sizeof(int) * (size_t)g_db.track_count);
        if (all_idx) {
            for (int i = 0; i < g_db.track_count; i++) all_idx[i] = i;
            player_prepare_resume(all_idx, g_db.track_count, found, saved_pos, saved_vol);
            free(all_idx);
        }
    }
}

/* =========================================================================
 * Safe Volume Adjustment (> 60 dB Warning)
 * ========================================================================= */
static void request_volume_delta(int delta)
{
    struct player_status st;
    player_get_status(&st);

    if (delta < 0) {
        g_vol_up_rapid_count = 0;
        player_adjust_volume(delta);
        player_get_status(&st);
        if (st.volume_pct <= SAFE_VOL_LIMIT - 10)
            g_safe_vol_acked = false;
        g_vol_hud_until_ms = now_ms() + 1500;
        schedule_volume_save();
        return;
    }

    uint64_t tnow = now_ms();
    if (tnow - g_vol_up_last_ms <= 650) g_vol_up_rapid_count++;
    else g_vol_up_rapid_count = 1;
    g_vol_up_last_ms = tnow;

    int target = st.volume_pct + delta;
    if (target > 100) target = 100;

    if (g_safe_vol_enabled && !g_safe_vol_acked && target > SAFE_VOL_LIMIT &&
        (g_vol_up_rapid_count >= 2 || st.volume_pct >= SAFE_VOL_LIMIT)) {
        if (st.volume_pct < SAFE_VOL_LIMIT)
            player_set_volume(SAFE_VOL_LIMIT);
        g_vol_warn_open = true;
        inni_sfx_play(INNI_SFX_ALERT);
        g_vol_warn_sel = 0;
        g_vol_warn_pending_delta = delta;
        inni_vibrate(25);
        return;
    }

    player_adjust_volume(delta);
    g_vol_hud_until_ms = now_ms() + 1500;
    schedule_volume_save();
}

static bool has_image_ext(const char *name)
{
    size_t n = strlen(name);
    if (n >= 4 && (strcasecmp(name + n - 4, ".png") == 0 || strcasecmp(name + n - 4, ".jpg") == 0))
        return true;
    if (n >= 5 && strcasecmp(name + n - 5, ".jpeg") == 0)
        return true;
    return false;
}

static bool has_font_ext(const char *name)
{
    size_t n = strlen(name);
    if (n >= 4 && (strcasecmp(name + n - 4, ".ttf") == 0 || strcasecmp(name + n - 4, ".otf") == 0))
        return true;
    return false;
}

static int cmp_wp_entry(const void *a, const void *b)
{
    const struct wp_entry *ea = (const struct wp_entry *)a;
    const struct wp_entry *eb = (const struct wp_entry *)b;
    if (ea->is_dir != eb->is_dir) return ea->is_dir ? -1 : 1;
    return strcasecmp(ea->name, eb->name);
}

static void sync_album_art_wallpaper(const struct player_status *st, bool crossfade_1s)
{
    if (!g_wp_album_art) return;
    int ti = (st && st->has_track && st->track_idx >= 0 && st->track_idx < g_db.track_count)
             ? st->track_idx : -1;
    if (ti == g_last_wp_art_track) return;
    g_last_wp_art_track = ti;
    const struct art_bitmap *art = (ti >= 0) ? album_art_get_for_track(&g_db.tracks[ti]) : NULL;
    /* Pear does not use wallpapers */
    (void)art; (void)crossfade_1s;
    gfx_clear_wallpaper();
}

static void scan_picker_dir(const char *dir, bool is_font)
{
    g_picker_is_font = is_font;
    snprintf(g_wp_dir, sizeof(g_wp_dir), "%s", dir);
    g_wp_count = 0;
    if (!is_font && (gfx_has_wallpaper() || g_wp_album_art) && g_wp_count < WP_MAX_ENTRIES) {
        snprintf(g_wp_items[g_wp_count].name, sizeof(g_wp_items[0].name), "%s",
                 TR_ID(STR_CLEAR_WALLPAPER));
        g_wp_items[g_wp_count].path[0] = '\0';
        g_wp_items[g_wp_count].is_dir = false;
        g_wp_items[g_wp_count].is_clear = true;
        g_wp_items[g_wp_count].is_album_art = false;
        g_wp_count++;
    } else if (is_font && gfx_has_custom_font() && g_wp_count < WP_MAX_ENTRIES) {
        snprintf(g_wp_items[g_wp_count].name, sizeof(g_wp_items[0].name), "%s",
                 TR_ID(STR_RESET_DEFAULT_FONT));
        g_wp_items[g_wp_count].path[0] = '\0';
        g_wp_items[g_wp_count].is_dir = false;
        g_wp_items[g_wp_count].is_clear = true;
        g_wp_items[g_wp_count].is_album_art = false;
        g_wp_count++;
    }
    if (!is_font && strcmp(g_wp_dir, "/mnt/sdcard") == 0 && g_wp_count < WP_MAX_ENTRIES) {
        snprintf(g_wp_items[g_wp_count].name, sizeof(g_wp_items[0].name), "%s",
                 TR_ID(STR_USE_ALBUM_ART));
        g_wp_items[g_wp_count].path[0] = '\0';
        g_wp_items[g_wp_count].is_dir = false;
        g_wp_items[g_wp_count].is_clear = false;
        g_wp_items[g_wp_count].is_album_art = true;
        g_wp_count++;
    }
    if (strcmp(g_wp_dir, "/mnt/sdcard") != 0 && g_wp_count < WP_MAX_ENTRIES) {
        snprintf(g_wp_items[g_wp_count].name, sizeof(g_wp_items[0].name), "..");
        snprintf(g_wp_items[g_wp_count].path, sizeof(g_wp_items[0].path), "%s", g_wp_dir);
        char *sl = strrchr(g_wp_items[g_wp_count].path, '/');
        if (sl && sl != g_wp_items[g_wp_count].path) *sl = '\0';
        else snprintf(g_wp_items[g_wp_count].path, sizeof(g_wp_items[0].path), "/mnt/sdcard");
        g_wp_items[g_wp_count].is_dir = true;
        g_wp_items[g_wp_count].is_clear = false;
        g_wp_items[g_wp_count].is_album_art = false;
        g_wp_count++;
    }
    int sort_start = g_wp_count;
    DIR *d = opendir(g_wp_dir);
    if (!d) return;
    struct dirent *de;
    while ((de = readdir(d)) != NULL && g_wp_count < WP_MAX_ENTRIES) {
        if (de->d_name[0] == '.') continue;
        char full[384];
        snprintf(full, sizeof(full), "%s/%s", g_wp_dir, de->d_name);
        struct stat st;
        if (stat(full, &st) != 0) continue;
        bool match = is_font ? has_font_ext(de->d_name) : has_image_ext(de->d_name);
        if (S_ISDIR(st.st_mode) || (S_ISREG(st.st_mode) && match)) {
            snprintf(g_wp_items[g_wp_count].name, sizeof(g_wp_items[0].name), "%.127s", de->d_name);
            snprintf(g_wp_items[g_wp_count].path, sizeof(g_wp_items[0].path), "%.383s", full);
            g_wp_items[g_wp_count].is_dir = S_ISDIR(st.st_mode);
            g_wp_items[g_wp_count].is_clear = false;
            g_wp_count++;
        }
    }
    closedir(d);
    if (g_wp_count - sort_start > 1)
        qsort(&g_wp_items[sort_start], (size_t)(g_wp_count - sort_start), sizeof(struct wp_entry), cmp_wp_entry);
}

static void push_screen(enum screen_id next)
{
    if (next == g_screen) return;
    int existing = -1;
    for (int i = 0; i < g_nav_depth; i++) {
        if (g_nav_stack[i].screen == next) {
            existing = i;
            break;
        }
    }
    if (existing >= 0) {
        g_nav_depth = existing;
        gfx_trans_capture_prev();
        g_trans_kind = calc_trans_kind(g_screen, next);
        g_trans_dir = -1;
        g_trans_start_ms = now_ms();
    } else {
        if (g_nav_depth < NAV_STACK_MAX) {
            g_nav_stack[g_nav_depth].screen = g_screen;
            g_nav_stack[g_nav_depth].sel    = (g_screen == SCR_HOME) ? g_home_sel : g_list_sel;
            g_nav_stack[g_nav_depth].scroll = (g_screen == SCR_HOME) ? g_home_scroll : g_list_scroll;
            g_nav_depth++;
        }
        gfx_trans_capture_prev();
        g_trans_kind = calc_trans_kind(g_screen, next);
        g_trans_dir = 1;
        g_trans_start_ms = now_ms();
    }
    g_screen = next;
    g_screen_enter_ms = now_ms();
    g_abc_active = false;
    g_scroll_fast_streak = 0;
    if (next == SCR_QUEUE) {
        struct player_status st;
        player_get_status(&st);
        int qpos = (st.queue_len > 0 && st.queue_pos >= 0 && st.queue_pos < st.queue_len) ? st.queue_pos : 0;
        g_list_sel = qpos;
        g_list_scroll = qpos > 1 ? qpos - 1 : 0;
        g_list_scroll_anim = (float)g_list_scroll;
        item_pill_clear_scope((int)next);
    } else if (next == SCR_COVERFLOW) {
        int csel = (g_cf_last_sel >= 0 && g_cf_last_sel < g_db.album_count) ? g_cf_last_sel : 0;
        g_list_sel = csel;
        g_list_scroll = csel;
        g_list_scroll_anim = (float)csel;
        item_pill_clear_scope((int)next);
    } else if (next == SCR_FILTERED_SONGS) {
        g_list_sel = 0;
        g_list_scroll = 0;
        struct player_status st;
        player_get_status(&st);
        if (st.has_track && g_filter_count > 0) {
            for (int i = 0; i < g_filter_count; i++) {
                if (g_filter_indices[i] == st.track_idx) {
                    g_list_sel = i + 1; /* +1 for top Shuffle row */
                    g_list_scroll = (g_list_sel > 1) ? (g_list_sel - 1) : 0;
                    break;
                }
            }
        }
        g_list_scroll_anim = (float)g_list_scroll;
        item_pill_clear_scope((int)next);
    } else if (next != SCR_HOME && next != SCR_NOW_PLAYING) {
        g_list_sel = 0;
        g_list_scroll = 0;
        g_list_scroll_anim = 0.0f;
        item_pill_clear_scope((int)next);
    }
    if (next == SCR_BT_NEW) {
        if (!inni_bt_is_enabled()) inni_bt_set_enabled(true);
        inni_bt_start_scan();
    }
    if (next == SCR_BT_PAIRED || next == SCR_BT_NEW || next == SCR_BT_FORGET)
        refresh_bt_sublist();
}

static void pop_screen(void)
{
    if (g_screen == SCR_COVERFLOW) g_cf_last_sel = g_list_sel;
    g_abc_active = false;
    g_scroll_fast_streak = 0;
    if (g_nav_depth > 0) {
        g_nav_depth--;
        struct nav_frame prev = g_nav_stack[g_nav_depth];
        gfx_trans_capture_prev();
        g_trans_kind = calc_trans_kind(g_screen, prev.screen);
        g_trans_dir = -1;
        g_trans_start_ms = now_ms();
        g_screen = prev.screen;
        g_screen_enter_ms = now_ms();
        if (prev.screen == SCR_HOME) {
            g_home_sel = prev.sel;
            g_home_scroll = prev.scroll;
            g_home_scroll_anim = (float)prev.scroll;
            item_pill_clear_scope(SCR_HOME);
        } else {
            g_list_sel = prev.sel;
            g_list_scroll = prev.scroll;
            g_list_scroll_anim = (float)prev.scroll;
            item_pill_clear_scope((int)prev.screen);
        }
    } else if (g_screen != SCR_HOME) {
        gfx_trans_capture_prev();
        g_trans_kind = calc_trans_kind(g_screen, SCR_HOME);
        g_trans_dir = -1;
        g_trans_start_ms = now_ms();
        g_screen = SCR_HOME;
        g_screen_enter_ms = now_ms();
    }
}

static uint64_t g_scan_last_draw_ms = 0;

static void draw_header(const char *title, const char *icon_name, const struct player_status *st);

static bool db_scan_progress_cb(int tracks_found, int dirs_scanned, const char *cur_path, void *user)
{
    bool *cancelled = (bool *)user;
    struct inni_input_event ev;
    while (inni_input_poll(&ev, 0) > 0) {
        if (ev.button == INNI_BTN_MENU && ev.value == 1) {
            if (cancelled) *cancelled = true;
            return false;
        }
    }

    uint64_t tnow = now_ms();
    if (tnow - g_scan_last_draw_ms < 60)
        return true;
    g_scan_last_draw_ms = tnow;

    gfx_clear(COL_BG);
    draw_header(TR_ID(STR_SCANNING_FILES), "hard-drive", NULL);

    int cw = UI_W - 40, ch = 220;
    int cx = 20, cy = 84;
    gfx_fill_round_rect(cx, cy, cw, ch, 34, COL_SURFACE);

    char msg[96];
    snprintf(msg, sizeof(msg),
             TR_ID(STR_FOUND_SONGS_FOLDERS),
             tracks_found, dirs_scanned);
    int mw = gfx_text_width(msg, 23.0f, UI_FONT_SEMIBOLD);
    gfx_draw_text(cx + (cw - mw) / 2, cy + 28, msg, 23.0f, UI_FONT_SEMIBOLD, COL_TEXT);

    if (cur_path && cur_path[0]) {
        const char *short_p = cur_path;
        if (strncmp(short_p, "/mnt/sdcard", 11) == 0) short_p += 11;
        if (!short_p[0]) short_p = "/";
        gfx_draw_text_ellipsize(cx + 24, cy + 66, cw - 48, short_p, 17.0f, UI_FONT_REGULAR, COL_TEXT_DIM);
    }

    /* Animated indeterminate / track-fill progress bar */
    int bx = cx + 28, by = cy + 108, bw = cw - 56, bh = 18;
    gfx_fill_round_rect(bx, by, bw, bh, 9, COL_SURFACE_HI);
    int span = bw / 3;
    int pos = (int)((tnow / 8) % (uint64_t)(bw + span)) - span;
    int fx0 = pos < 0 ? 0 : pos;
    int fx1 = pos + span > bw ? bw : pos + span;
    if (fx1 > fx0)
        gfx_fill_round_rect(bx + fx0, by, fx1 - fx0, bh, 9, COL_ACCENT);

    const char *cancel_lbl = TR_ID(STR_PRESS_MENU_TO_CANCEL);
    int clw = gfx_text_width(cancel_lbl, 19.0f, UI_FONT_SEMIBOLD);
    int pw = clw + 36;
    if (pw > cw - 40) pw = cw - 40;
    int px = cx + (cw - pw) / 2;
    int py = cy + ch - 62;
    gfx_fill_round_rect(px, py, pw, 42, 21, COL_SURFACE_HI);
    gfx_draw_text_ellipsize(px + 18, py + 10, pw - 36, cancel_lbl, 19.0f, UI_FONT_SEMIBOLD, COL_DANGER);

    gfx_present();
    return true;
}

static void load_library_with_ui(bool initial_boot)
{
    if (!initial_boot) {
        save_resume_state();
        player_stop();
        album_art_shutdown();
    photos_shutdown();
    videos_shutdown();
        album_art_init();
    }
    inni_ipod_native_invalidate();

    free(g_artist_album_groups);
    g_artist_album_groups = NULL;
    g_artist_album_count = 0;
    g_artist_album_cap = 0;
    g_artist_album_artist[0] = '\0';

    bool cancelled = false;
    g_scan_last_draw_ms = 0;
    ipod_db_load(&g_db, g_use_ipod_db != 0,
                 g_use_ipod_db ? NULL : db_scan_progress_cb, &cancelled);
    free(g_fav_flags);
    g_fav_cap = g_db.track_count > 0 ? g_db.track_count : 1;
    g_fav_flags = calloc((size_t)g_fav_cap, sizeof(bool));
    if (g_fav_flags) {
        for (int i = 0; i < g_db.track_count; i++)
            g_fav_flags[i] = g_db.tracks[i].is_favorite;
    }
    if (cancelled)
        show_toast(TR_ID(STR_SCAN_CANCELLED), 1200);
    if (!initial_boot)
        load_resume_state();
}

static void reload_library(void)
{
    load_library_with_ui(false);
}

/* =========================================================================
 * Screen Power Management (Fade In/Out + Keep Audio Playing!) & USB Mode
 * ========================================================================= */
static bool          g_sleep_have_prev_delta = false;
static int64_t       g_sleep_prev_delta_ns = 0;
static bool          g_sleep_have_wake_irqs = false;
static unsigned long g_sleep_prev_wake_irqs = 0;

static void capture_pre_sleep_baseline(void)
{
    struct timespec rt, mt;
    if (clock_gettime(CLOCK_REALTIME, &rt) == 0 &&
        clock_gettime(CLOCK_MONOTONIC, &mt) == 0) {
        g_sleep_prev_delta_ns =
            ((int64_t)rt.tv_sec - (int64_t)mt.tv_sec) * 1000000000LL +
            ((int64_t)rt.tv_nsec - (int64_t)mt.tv_nsec);
        g_sleep_have_prev_delta = true;
    }
    g_sleep_prev_wake_irqs = inni_input_read_wake_irq_count();
    g_sleep_have_wake_irqs = true;
}

static uint64_t g_screen_off_entered_ms = 0;

static uint64_t boot_now_ms(void)
{
    struct timespec ts;
#ifdef CLOCK_BOOTTIME
    if (clock_gettime(CLOCK_BOOTTIME, &ts) == 0)
        return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)(ts.tv_nsec / 1000000ULL);
#endif
    return now_ms();
}

static void enter_screen_off(void)
{
    if (g_screen_off) return;
    inni_mod_publish_int("sleep.enter", "sleeping", 1);
    save_resume_state();
    g_screen_off = true;
    g_screen_off_entered_ms = boot_now_ms();
    g_sel_held = false;
    g_sel_long_fired = false;

    fade_backlight(g_brightness, 0);
    inni_display_enter_early_suspend();
    {
        struct inni_input_event fl;
        while (inni_input_poll(&fl, 0) > 0) {}
    }
    g_screen_off_entered_ms = boot_now_ms();

    struct player_status st;
    player_get_status(&st);
    bool keep_awake = st.playing || player_is_rx_active() || inni_fm_is_powered();
    if (keep_awake) {
        /* Keep audio playing smoothly when screen turns off; clamp wired playback to 390MHz single-core */
        inni_power_set_idle_sleep(false);
        inni_audio_wake_lock(true);
        bool bt_stream = inni_bt_a2dp_is_streaming();
        inni_cpu_set_screen_off_clamp(!bt_stream);
        invalidate_cpu_cache();
        if (bt_stream)
            update_cpu_power_state(false, true);
    } else {
        player_wait_audio_closed(500);
        inni_cpu_set_screen_off_clamp(true);
        invalidate_cpu_cache();
        capture_pre_sleep_baseline();
        inni_power_set_idle_sleep(true);
    }
}

static void render_current_frame(const struct player_status *st);

static void exit_screen_off(const struct player_status *st)
{
    if (!g_screen_off) return;
    inni_mod_publish_int("sleep.exit", "sleeping", 0);
    g_screen_off = false;
    g_sleep_have_prev_delta = false;
    g_sleep_have_wake_irqs = false;
    g_last_activity_ms = now_ms();
    inni_power_set_idle_sleep(false);
    inni_cpu_set_screen_off_clamp(false);
    invalidate_cpu_cache();
    update_cpu_power_state(true, inni_bt_a2dp_is_streaming());
    inni_display_exit_early_suspend();
    inni_input_set_touch_scanning(true);
    if (g_wp_art_deferred && g_wp_album_art && st) {
        g_wp_art_deferred = false;
        sync_album_art_wallpaper(st, false);
    }
    if (st) render_current_frame(st);
    fade_backlight(0, g_brightness);
}

static void enter_usb_mode(void)
{
    if (g_usb_active) return;
    exit_screen_off(NULL);
    save_resume_state();
    g_ctx_open = false;
    g_vol_warn_open = false;
    g_sel_held = false;
    player_stop();
    inni_usb_set_ipod_mode(g_use_ipod_db != 0);
    inni_usb_attach_mass_storage();
    g_usb_active = true;
    g_last_activity_ms = now_ms();
}

static void exit_usb_mode(bool to_charge_only)
{
    if (!g_usb_active) return;
    inni_usb_detach_mass_storage();
    g_usb_active = false;
    g_usb_charge_only = to_charge_only;
    inni_usb_sync_clock_from_sdcard();
    reload_library();
    apply_base_low_power();
    g_last_activity_ms = now_ms();
    if (to_charge_only)
        show_toast(TR_ID(STR_CHARGE_ONLY_MODE), 1400);
    else
        show_toast(TR_ID(STR_USB_DISCONNECTED), 1200);
}

static void format_clock(char *buf, size_t len)
{
    time_t now = (time_t)inni_rtc_get_time();
    struct tm *tm = localtime(&now);
    if (!tm) { snprintf(buf, len, "--:--"); return; }
    int h12 = tm->tm_hour % 12;
    if (h12 == 0) h12 = 12;
    bool pm = tm->tm_hour >= 12;
    if (g_lang == 1)
        snprintf(buf, len, "%s %d:%02d", meui_ampm_ko(pm), h12, tm->tm_min);
    else
        snprintf(buf, len, "%d:%02d %s", h12, tm->tm_min, pm ? "PM" : "AM");
}

static void format_count(char *buf, size_t sz, int n,
                         const char *sg_en, const char *pl_en, const char *ko_fmt)
{
    if (g_lang == 1)
        snprintf(buf, sz, ko_fmt, n);
    else
        snprintf(buf, sz, "%d %s", n, (n == 1) ? sg_en : pl_en);
}

static void format_mmss(uint32_t ms, char *buf, size_t len)
{
    uint32_t sec = ms / 1000;
    snprintf(buf, len, "%u:%02u", sec / 60, sec % 60);
}

static void open_genre_tracks(const char *genre_name)
{
    snprintf(g_filter_title, sizeof(g_filter_title), "%s", genre_name);
    reset_filter_list();
    for (int i = 0; i < g_db.track_count; i++) {
        const char *g = (g_db.tracks[i].genre && g_db.tracks[i].genre[0])
                            ? g_db.tracks[i].genre
                            : "Unknown Genre";
        if (strcasecmp(g, genre_name) == 0) push_filter_index(i);
    }
    push_screen(SCR_FILTERED_SONGS);
}

static void open_year_tracks(uint16_t year, const char *label)
{
    snprintf(g_filter_title, sizeof(g_filter_title), "%s", label);
    reset_filter_list();
    for (int i = 0; i < g_db.track_count; i++) {
        if (g_db.tracks[i].year == year) push_filter_index(i);
    }
    push_screen(SCR_FILTERED_SONGS);
}

static void open_audiobooks(void)
{
    snprintf(g_filter_title, sizeof(g_filter_title), "%s", TR("Audiobooks", "오디오북"));
    reset_filter_list();
    for (int i = 0; i < g_db.track_count; i++) {
        if (ab_is_audiobook(g_db.tracks[i].fs_path, g_db.tracks[i].genre))
            push_filter_index(i);
    }
    push_screen(SCR_FILTERED_SONGS);
}

static void open_album_tracks(const char *album_name)
{
    snprintf(g_filter_title, sizeof(g_filter_title), "%s", album_name);
    reset_filter_list();
    g_filter_is_album = true;
    for (int i = 0; i < g_db.track_count; i++) {
        const char *a = g_db.tracks[i].album[0] ? g_db.tracks[i].album : "Unknown Album";
        if (strcasecmp(a, album_name) == 0) push_filter_index(i);
    }
    if (g_filter_count > 1)
        qsort(g_filter_indices, (size_t)g_filter_count, sizeof(int), cmp_filter_track_num);
    push_screen(SCR_FILTERED_SONGS);
}

static int find_album_group_index(const char *album_name)
{
    for (int i = 0; i < g_db.album_count; i++) {
        if (strcasecmp(g_db.albums[i].name, album_name) == 0)
            return i;
    }
    return -1;
}

static int cmp_ipod_group_name(const void *a, const void *b)
{
    const struct ipod_group *ga = (const struct ipod_group *)a;
    const struct ipod_group *gb = (const struct ipod_group *)b;
    const char *aa = (ga->first_track_idx >= 0 && ga->first_track_idx < g_db.track_count &&
                      g_db.tracks[ga->first_track_idx].artist[0])
                         ? g_db.tracks[ga->first_track_idx].artist : "";
    const char *ab = (gb->first_track_idx >= 0 && gb->first_track_idx < g_db.track_count &&
                      g_db.tracks[gb->first_track_idx].artist[0])
                         ? g_db.tracks[gb->first_track_idx].artist : "";
    int c = strcasecmp(aa, ab);
    if (c != 0) return c;
    return strcasecmp(ga->name, gb->name);
}

static bool track_matches_fav_rating_cat(int track_idx, int cat);

static bool track_matches_album_filter(int track_idx, const struct ipod_track *tr)
{
    if (g_artist_album_mode == 1) {
        const char *g = (tr->genre && tr->genre[0]) ? tr->genre : "Unknown Genre";
        return strcasecmp(g, g_artist_album_artist) == 0;
    }
    if (g_artist_album_mode == 2) {
        return tr->year == g_artist_album_year;
    }
    if (g_artist_album_mode == 3) {
        return track_matches_fav_rating_cat(track_idx, g_artist_album_rating);
    }
    if (strcasecmp(g_artist_album_artist, "Compilations") == 0)
        return tr->is_compilation;
    if (tr->is_compilation)
        return false;
    const char *a = tr->artist[0] ? tr->artist : "Unknown Artist";
    return strcasecmp(a, g_artist_album_artist) == 0;
}

static bool build_filtered_album_list(int mode, const char *label, uint16_t year, int rating_cat)
{
    free(g_artist_album_groups);
    g_artist_album_groups = NULL;
    g_artist_album_count = 0;
    g_artist_album_cap = 0;
    g_artist_album_mode = mode;
    g_artist_album_year = year;
    g_artist_album_rating = rating_cat;
    snprintf(g_artist_album_artist, sizeof(g_artist_album_artist), "%s", label);

    if (g_db.album_count <= 0) return true;

    int *album_map = malloc(sizeof(int) * (size_t)g_db.album_count);
    if (!album_map) return false;
    for (int i = 0; i < g_db.album_count; i++)
        album_map[i] = -1;

    for (int i = 0; i < g_db.track_count; i++) {
        const struct ipod_track *tr = &g_db.tracks[i];
        if (!track_matches_album_filter(i, tr)) continue;

        const char *album_name = tr->album[0] ? tr->album : "Unknown Album";
        int album_idx = find_album_group_index(album_name);
        if (album_idx < 0) continue;

        int artist_album_idx = album_map[album_idx];
        if (artist_album_idx < 0) {
            if (g_artist_album_count >= g_artist_album_cap) {
                int new_cap = g_artist_album_cap > 0 ? g_artist_album_cap * 2 : 8;
                if (new_cap > g_db.album_count) new_cap = g_db.album_count;
                struct ipod_group *groups = realloc(
                    g_artist_album_groups, sizeof(struct ipod_group) * (size_t)new_cap);
                if (!groups) {
                    free(album_map);
                    free(g_artist_album_groups);
                    g_artist_album_groups = NULL;
                    g_artist_album_count = 0;
                    g_artist_album_cap = 0;
                    return false;
                }
                g_artist_album_groups = groups;
                g_artist_album_cap = new_cap;
            }
            artist_album_idx = g_artist_album_count++;
            album_map[album_idx] = artist_album_idx;
            g_artist_album_groups[artist_album_idx] = g_db.albums[album_idx];
        }
    }

    free(album_map);
    if (g_artist_album_count > 1)
        qsort(g_artist_album_groups, (size_t)g_artist_album_count,
              sizeof(struct ipod_group), cmp_ipod_group_name);
    return true;
}

static bool build_artist_album_list(const char *artist_name)
{
    return build_filtered_album_list(0, artist_name, 0, 0);
}

static void build_cat_artists(int mode, const char *label, uint16_t year, int rating_cat)
{
    g_cat_mode = mode;
    g_cat_year = year;
    g_cat_rating = rating_cat;
    snprintf(g_cat_label, sizeof(g_cat_label), "%s", label);
    g_cat_artist_count = 0;
    g_artist_album_mode = mode;
    g_artist_album_year = year;
    g_artist_album_rating = rating_cat;
    snprintf(g_artist_album_artist, sizeof(g_artist_album_artist), "%s", label);

    for (int i = 0; i < g_db.track_count; i++) {
        const struct ipod_track *tr = &g_db.tracks[i];
        if (!track_matches_album_filter(i, tr)) continue;
        const char *a = tr->artist[0] ? tr->artist : "Unknown Artist";
        bool dup = false;
        for (int j = 0; j < g_cat_artist_count; j++) {
            if (strcasecmp(g_cat_artists[j], a) == 0) { dup = true; break; }
        }
        if (!dup && g_cat_artist_count < 256) {
            snprintf(g_cat_artists[g_cat_artist_count], sizeof(g_cat_artists[0]), "%s", a);
            g_cat_artist_count++;
        }
    }
    if (g_cat_artist_count > 1)
        qsort(g_cat_artists, (size_t)g_cat_artist_count, sizeof(g_cat_artists[0]), cmp_cat_artist);
}

static void open_artist_album_tracks(const char *album_name)
{
    open_album_tracks(album_name);
}

static void launch_system_settings(void)
{
    save_resume_state();
    const char *paths[] = {
        "/mnt/sdcard/.system/configapp/configapp",
        "/.system/configapp/configapp",
        NULL
    };
    const char *exe = NULL;
    for (int i = 0; paths[i]; i++) {
        if (access(paths[i], X_OK) == 0) { exe = paths[i]; break; }
    }
    if (!exe) {
        show_toast(TR_ID(STR_CONFIGAPP_NOT_FOUND), 1400);
        return;
    }

    /* Close MeUI's input fds BEFORE launching ConfigApp so events inside ConfigApp
     * don't buffer in MeUI and cause an instant re-launch soft-lock on exit! */
    inni_input_close();
    g_sel_held = false;
    g_sel_long_fired = false;

    pid_t pid = fork();
    if (pid == 0) {
        char *const argv[] = { (char *)exe, NULL };
        execv(exe, argv);
        _exit(127);
    } else if (pid > 0) {
        int st = 0;
        while (waitpid(pid, &st, 0) < 0 && errno == EINTR) {}
    }

    /* Re-open input (reloads smooth clickwheel config & kernel state) and flush any residual key events */
    inni_input_set_touch_scanning(true);
    inni_input_init();
    struct inni_input_event flush_ev;
    while (inni_input_poll(&flush_ev, 0) > 0) {}

    load_prefs();
    gfx_set_korean_font(g_lang == 1);
    pear_set_korean(g_lang == 1);
    if (access("/mnt/sdcard/.pear/setup_done", F_OK) != 0) {
        g_screen = SCR_SETUP_LANG;
        g_list_sel = g_lang;
    }
    apply_base_low_power();
    inni_backlight_set_percent(g_brightness);
    g_last_activity_ms = now_ms();
}

static bool bt_rx_is_playing(void)
{
    uint8_t s = inni_bt_receiver_get_play_status();
    return (s == 1 || s == 3 || s == 4);
}

static void trigger_play_pause(void)
{
    if (inni_bt_is_receiver_mode()) {
        inni_bt_receiver_send_control(INNI_BT_RECEIVER_PLAY_PAUSE);
        return;
    }
    struct player_status st;
    player_get_status(&st);
    if (!st.has_track && g_db.track_count > 0) {
        play_all_tracks(0);
    } else {
        player_toggle_pause();
    }
    save_resume_state();
}

/* =========================================================================
 * UI Helpers
 * ========================================================================= */
static void draw_toggle_switch(int scope, int idx, int x, int y, int w, int row_h, bool on, bool sel)
{
    float t = sw_anim_get(scope, idx, on, now_ms());
    int pw = 58, ph = 34;
    int px = x + w - 16 - pw;
    int py = y + (row_h - ph) / 2;
    gfx_fill_round_rect(px, py, pw, ph, 17, sel ? COL_SURFACE : COL_SURFACE_HI);
    int tx = px + (int)roundf(t * (float)(pw - 34));
    uint32_t thumb_col = lerp_argb(COL_WARN, COL_SUCCESS, t);
    gfx_fill_round_rect(tx, py, 34, 34, 14, thumb_col);
    gfx_draw_icon(t >= 0.5f ? "check" : "x", tx + 7, py + 7, 20, COL_SWITCH_ICON);
}

static const char *active_status_icon(const struct player_status *st)
{
    if (g_media_seek_fired) {
        if (g_media_held_btn == INNI_BTN_RIGHT) return "fast-forward";
        if (g_media_held_btn == INNI_BTN_LEFT)  return "rewind";
    }
    if (inni_bt_is_receiver_mode())
        return bt_rx_is_playing() ? "play" : "pause";
    return (st && st->playing) ? "play" : "pause";
}

static void draw_ipod_sel_bar(int x, int y, int w, int h)
{
    /* Exact iPod Classic 7G selection gradient (#3FACE4 -> #1380CF) + top/bottom rules */
    gfx_fill_vgrad(x, y + 1, w, h - 2, 0xFF3FACE4U, 0xFF1380CFU);
    gfx_fill_rect(x, y, w, 1, 0xFF8CD0F0U);
    gfx_fill_rect(x, y + h - 1, w, 1, 0xFF0E64A8U);
}

static void draw_header(const char *title, const char *icon_name, const struct player_status *st)
{
    (void)icon_name;
    bool rx_mode = inni_bt_is_receiver_mode();
    bool rx_playing = rx_mode && bt_rx_is_playing();
    bool split = is_split_screen(g_screen) && !g_ctx_open && !g_dd_open && !g_slider_open && !g_pl_pick_open;
    int hdr_w = split ? 240 : UI_W;
    gfx_reset_clip();

    /* Exact Apple iPod Classic 7G glossy silver title bar (30px) */
    gfx_draw_ipod_titlebar(hdr_w);

    int rx = hdr_w - 7;
    /* Exact 1.5x Classic-7G status bar bitmaps (39x20 battery, 24x24 beveled play/pause, 14x20 hold) */
    rx -= 39;
    gfx_draw_battery_icon(rx, 5, g_cached_bat_pct, g_cached_bat_chg, 0);

    if (g_bat_pct_in_bar) {
        char pbuf[12];
        snprintf(pbuf, sizeof(pbuf), "%d%%", g_cached_bat_pct);
        int pw = gfx_text_width(pbuf, 14.5f, UI_FONT_SEMIBOLD);
        rx -= (pw + 5);
        gfx_draw_text(rx, 6, pbuf, 14.5f, UI_FONT_SEMIBOLD, 0xFF000000U);
    }

    if ((rx_mode && g_cached_bt_conn) || (!rx_mode && st && st->has_track)) {
        bool is_play = rx_mode ? rx_playing : (st && st->playing);
        rx -= 27;
        gfx_draw_ipod_play_glyph(rx, 2, is_play);
    }

    if (g_hold_active) {
        rx -= 20;
        gfx_draw_bitmap("status_hold", rx, 5);
    }

    const char *show_title = title ? title : "iPod";
    int max_tw = rx - 14;
    if (max_tw < 54) max_tw = 54;
    if (g_title_clock_alpha <= 0.02f) {
        gfx_draw_text_ellipsize(9, 2, max_tw, show_title, 24.5f, UI_FONT_SEMIBOLD, 0xFF000000U);
    } else if (g_title_clock_alpha >= 0.98f) {
        char hdr_buf[64];
        format_clock(hdr_buf, sizeof(hdr_buf));
        gfx_draw_text_ellipsize(9, 2, max_tw, hdr_buf, 24.5f, UI_FONT_SEMIBOLD, 0xFF000000U);
    } else {
        char hdr_buf[64];
        format_clock(hdr_buf, sizeof(hdr_buf));
        uint32_t ta = (uint32_t)roundf((1.0f - g_title_clock_alpha) * 255.0f);
        uint32_t ca = (uint32_t)roundf(g_title_clock_alpha * 255.0f);
        if (ta > 4)
            gfx_draw_text_ellipsize(9, 2, max_tw, show_title, 24.5f, UI_FONT_SEMIBOLD, (ta << 24));
        if (ca > 4)
            gfx_draw_text_ellipsize(9, 2, max_tw, hdr_buf, 24.5f, UI_FONT_SEMIBOLD, (ca << 24));
    }
}

static void render_abc_badge(void)
{
    if (!g_abc_active || now_ms() >= g_abc_until_ms || !g_abc_label[0]) {
        g_abc_active = false;
        return;
    }
    gfx_reset_clip();
    int sz = 88;
    int bx = (UI_W - sz) / 2, by = (UI_H - sz) / 2;
    gfx_fill_round_rect(bx, by, sz, sz, 28, COL_ACCENT);
    gfx_stroke_round_rect(bx, by, sz, sz, 28, 3, COL_BORDER_HI);
    int tw = gfx_text_width(g_abc_label, 42.0f, UI_FONT_SEMIBOLD);
    gfx_draw_text(bx + (sz - tw) / 2, by + 20, g_abc_label, 42.0f, UI_FONT_SEMIBOLD, COL_ACCENT_TEXT);
}

/* =========================================================================
 * USB Mass Storage / iPod Mode Blocking Screen
 * ========================================================================= */
static void render_usb_screen(void)
{
    /* Authentic Apple iPod Classic 7G / USB Connected screen (make_classic_charge.py) */
    gfx_reset_clip();
    gfx_set_text_shadow(false);
    gfx_fill_vgrad(0, 0, UI_W, UI_H, 0xFF9AAABBU, 0xFF48515AU);
    /* Dark metallic 30px title bar */
    gfx_fill_vgrad(0, 0, UI_W, 29, 0xFF4B5058U, 0xFF1B1E23U);
    gfx_fill_rect(0, 29, UI_W, 1, 0xFF050608U);
    gfx_draw_text(10, 2, "iPod", 24.5f, UI_FONT_SEMIBOLD, 0xFFF2F4F7U);
    gfx_draw_battery_icon_mono(UI_W - 46, 5, g_cached_bat_pct, g_cached_bat_chg, 0xFFFFFFFFU);

    /* Glossy orange disc with 30-pin dock connector (148x148 centered at y=150) */
    gfx_draw_bitmap("usb_disc", (UI_W - 148) / 2, 76);

    const char *title = TR("Connected", "연결됨");
    int tw = gfx_text_width(title, 32.0f, UI_FONT_SEMIBOLD);
    gfx_draw_text((UI_W - tw) / 2, 246, title, 32.0f, UI_FONT_SEMIBOLD, 0xFFF8F9FBU);

    const char *sub = TR("Eject before disconnecting.", "연결을 해제하기 전에 꺼내기 하세요.");
    int sw = gfx_text_width(sub, 20.0f, UI_FONT_REGULAR);
    gfx_draw_text((UI_W - sw) / 2, 284, sub, 20.0f, UI_FONT_REGULAR, 0xFFEEF1F4U);

    const char *hint = TR_ID(STR_PRESS_ANY_BUTTON_FOR_CHARGE_ONLY);
    int hw = gfx_text_width(hint, 16.5f, UI_FONT_REGULAR);
    gfx_draw_text_ellipsize((hw < UI_W - 24) ? ((UI_W - hw) / 2) : 12, 324, UI_W - 24,
                            hint, 16.5f, UI_FONT_REGULAR, 0xFFD0D8E2U);
}

/* =========================================================================
 * Home Screen (iPod 6G Split-Screen)
 * ========================================================================= */
/* Home menu entries are defined in lang.h */

static const struct art_bitmap *cf_slide_art_for(int slide_idx)
{
    if (g_db.album_count <= 0) return NULL;
    for (int tries = 0; tries < g_db.album_count && tries < 8; tries++) {
        int ai = (slide_idx + tries) % g_db.album_count;
        int ti = g_db.albums[ai].first_track_idx;
        if (ti >= 0 && ti < g_db.track_count) {
            const struct art_bitmap *a = album_art_get_for_track(&g_db.tracks[ti]);
            if (a) return a;
        }
    }
    return NULL;
}

static const uint16_t *media_slide_art(int mode, int idx, int *ow, int *oh)
{
    if (mode == 0) {
        const struct art_bitmap *a = cf_slide_art_for(idx);
        if (a && a->rgb565) { *ow = a->w; *oh = a->h; return a->rgb565; }
        return NULL;
    }
    if (mode == 1) {
        int vc = videos_count();
        if (vc <= 0) return NULL;
        for (int tries = 0; tries < vc && tries < 8; tries++) {
            const struct video_item *vi = videos_get((idx + tries) % vc);
            if (!vi) continue;
            struct ipod_track vt;
            memset(&vt, 0, sizeof(vt));
            vt.fs_path = vi->path;
            vt.rb_path = vi->rb_path;
            vt.artist = "";
            vt.album = "";
            const struct art_bitmap *a = album_art_get_for_track(&vt);
            if (a && a->rgb565) { *ow = a->w; *oh = a->h; return a->rgb565; }
        }
        return NULL;
    }
    if (mode == 2) {
        int pc = photos_count();
        if (pc <= 0) return NULL;
        const struct photo_bitmap *tb = photos_get_thumb(idx % pc);
        if (tb && tb->rgb565) { *ow = tb->w; *oh = tb->h; return tb->rgb565; }
        return NULL;
    }
    return NULL;
}

static void render_media_slideshow_pane(int mode, int rx, int rw, uint8_t alpha)
{
    int rx_c = rx + rw / 2;
    uint64_t tnow = now_ms();
    const uint64_t slide_ms = 6500ULL;
    const uint64_t fade_ms  = 700ULL;
    int count = (mode == 0) ? g_db.album_count : (mode == 1) ? videos_count() : photos_count();
    int slide_idx = (count > 0) ? (int)((tnow / slide_ms) % (uint64_t)count) : 0;
    uint64_t pos_ms = tnow % slide_ms;
    int aw = 0, ah = 0;
    const uint16_t *art = media_slide_art(mode, slide_idx, &aw, &ah);

    if (art) {
        /* Continuous phase across [fade_ms .. slide_ms + fade_ms] so incoming image moves during crossfade
         * and hands off seamlessly with zero jump when slide_idx advances */
        const float total_span = (float)(slide_ms + fade_ms);
        float phase = (float)(pos_ms + fade_ms) / total_span;
        if (phase > 1.0f) phase = 1.0f;
        int dir = (int)((tnow / slide_ms) % 4ULL);
        /* Authentic iPod Classic 7G diagonal Ken Burns pan */
        float pan_x = (dir == 0 || dir == 2) ? phase : (1.0f - phase);
        float pan_y = (dir == 0 || dir == 1) ? phase : (1.0f - phase);
        if (alpha >= 250) {
            gfx_blit_rgb565_squircle_pan(rx, 0, rw, UI_H, 0, art, aw, ah, 1.32f, pan_x, pan_y);
        } else {
            gfx_blit_rgb565_pan_alpha(rx, 0, rw, UI_H, art, aw, ah, 1.32f, pan_x, pan_y, alpha);
        }

        /* Smooth 700ms crossfade into next item (already moving from start of crossfade) */
        if (alpha >= 250 && count > 1 && pos_ms >= (slide_ms - fade_ms)) {
            int next_idx = (slide_idx + 1) % count;
            int naw = 0, nah = 0;
            const uint16_t *nart = media_slide_art(mode, next_idx, &naw, &nah);
            if (nart && nart != art) {
                uint64_t fade_el = pos_ms - (slide_ms - fade_ms);
                float ft = (float)fade_el / (float)fade_ms;
                if (ft > 1.0f) ft = 1.0f;
                float nphase = (float)fade_el / total_span;
                int ndir = (dir + 1) % 4;
                float npx = (ndir == 0 || ndir == 2) ? nphase : (1.0f - nphase);
                float npy = (ndir == 0 || ndir == 1) ? nphase : (1.0f - nphase);
                gfx_blit_rgb565_pan_alpha(rx, 0, rw, UI_H, nart, naw, nah,
                                          1.32f, npx, npy, (uint8_t)roundf(ft * 255.0f));
            }
        }
        gfx_draw_ipod_pane_shadow(rx);
    } else if (alpha >= 128) {
        gfx_draw_ipod_pane(rx);
        if (mode == 0) {
            gfx_draw_bitmap("note_pane", rx + (rw - 147) / 2, 68);
            char cnt[48];
            format_count(cnt, sizeof(cnt), g_db.track_count, "Song", "Songs", "%d곡");
            int cw = gfx_text_width(cnt, 32.0f, UI_FONT_SEMIBOLD);
            gfx_draw_text(rx_c - cw / 2, 250, cnt, 32.0f, UI_FONT_SEMIBOLD, 0xFFFFFFFFU);
        } else if (mode == 1) {
            gfx_draw_icon("film", rx + (rw - 110) / 2, 92, 110, 0xFFFFFFFFU);
            int vc = videos_count();
            char vbuf[40];
            if (vc > 0) format_count(vbuf, sizeof(vbuf), vc, "Video", "Videos", "동영상 %d개");
            else snprintf(vbuf, sizeof(vbuf), "%s", TR("No Videos", "동영상 없음"));
            int vw = gfx_text_width(vbuf, 28.0f, UI_FONT_SEMIBOLD);
            gfx_draw_text(rx_c - vw / 2, 248, vbuf, 28.0f, UI_FONT_SEMIBOLD, 0xFFFFFFFFU);
        } else {
            gfx_draw_bitmap("photos_pane", rx + (rw - 195) / 2, 68);
            int pc = photos_count();
            char pbuf[40];
            if (pc > 0) format_count(pbuf, sizeof(pbuf), pc, "Photo", "Photos", "사진 %d장");
            else snprintf(pbuf, sizeof(pbuf), "%s", TR("No Photos", "사진 없음"));
            int pw = gfx_text_width(pbuf, 32.0f, UI_FONT_SEMIBOLD);
            gfx_draw_text(rx_c - pw / 2, 252, pbuf, 32.0f, UI_FONT_SEMIBOLD, 0xFFFFFFFFU);
        }
        gfx_draw_ipod_pane_shadow(rx);
    }
}

static void render_music_slideshow_pane(int ox)
{
    render_media_slideshow_pane(0, 240 + ox, UI_W - 240, 255);
}

static int      g_pane_last_sel = -1;
static int      g_pane_prev_media = 0;
static int      g_pane_cur_media = 0;
static int      g_pane_prev_other = 3;
static uint64_t g_pane_change_ms = 0;
static int      g_pane_anim_kind = 0; /* 0=none, 1=media->other, 2=other->media, 3=media->media */

static void render_home_non_media_pane(int sel, const struct player_status *st, int ox)
{
    int rx = 240 + ox, rw = UI_W - 240, rx_c = rx + rw / 2;
    if (sel == 3) {
        int ab_cnt = 0;
        for (int i = 0; i < g_db.track_count; i++) {
            if (ab_is_audiobook(g_db.tracks[i].fs_path, g_db.tracks[i].genre)) ab_cnt++;
        }
        gfx_draw_icon("headphones", rx + (rw - 110) / 2, 92, 110, 0xFFFFFFFFU);
        char cnt[48];
        format_count(cnt, sizeof(cnt), ab_cnt, "Audiobook", "Audiobooks", "오디오북 %d개");
        int cw = gfx_text_width(cnt, 26.0f, UI_FONT_SEMIBOLD);
        gfx_draw_text(rx_c - cw / 2, 248, cnt, 26.0f, UI_FONT_SEMIBOLD, 0xFFFFFFFFU);
        gfx_draw_ipod_pane_shadow(rx);
    } else if (sel == 4) {
        pear_render_extras_pane(ox, 0, 0, false);
    } else if (sel == 5) {
        float tot_gb = 0, used_gb = 0, free_gb = 0;
        pear_get_storage_gb(&tot_gb, &used_gb, &free_gb);
        float used_r = (tot_gb > 0.01f) ? (used_gb / tot_gb) : 0.15f;
        const char *nm = "iPod";
        int nw = gfx_text_width(nm, 32.0f, UI_FONT_SEMIBOLD);
        gfx_draw_text(rx_c - nw / 2, 28, nm, 32.0f, UI_FONT_SEMIBOLD, 0xFFFFFFFFU);
        gfx_draw_bitmap("settings_logo", rx + (rw - 99) / 2, 105);
        gfx_draw_ipod_disk_bar(rx + (rw - 186) / 2, 264, 186, 20, used_r);
        char fbuf[40];
        snprintf(fbuf, sizeof(fbuf), "%.1f GB Free", free_gb);
        int fw = gfx_text_width(fbuf, 32.0f, UI_FONT_SEMIBOLD);
        gfx_draw_text(rx_c - fw / 2, 296, fbuf, 32.0f, UI_FONT_SEMIBOLD, 0xFFFFFFFFU);
        gfx_draw_ipod_pane_shadow(rx);
    } else if (sel == 6) {
        const char *nm = "iPod";
        int nw = gfx_text_width(nm, 32.0f, UI_FONT_SEMIBOLD);
        gfx_draw_text(rx_c - nw / 2, 28, nm, 32.0f, UI_FONT_SEMIBOLD, 0xFFFFFFFFU);
        gfx_draw_bitmap("shuffle_pane", rx + (rw - 144) / 2, 104);
        char cnt[48];
        format_count(cnt, sizeof(cnt), g_db.track_count, "Song", "Songs", "%d곡");
        int cw = gfx_text_width(cnt, 32.0f, UI_FONT_SEMIBOLD);
        gfx_draw_text(rx_c - cw / 2, 288, cnt, 32.0f, UI_FONT_SEMIBOLD, 0xFFFFFFFFU);
        gfx_draw_ipod_pane_shadow(rx);
    } else if (st && st->has_track && st->track_idx >= 0 && st->track_idx < g_db.track_count) {
        const struct ipod_track *tr = &g_db.tracks[st->track_idx];
        const struct art_bitmap *art = album_art_get_for_track(tr);
        if (art) {
            for (int s = 7; s >= 1; s--) {
                uint32_t a = (uint32_t)(12 + (7 - s) * 4);
                gfx_fill_round_rect(rx + 48 - s + 2, 78 - s + 4, 144 + s * 2, 144 + s * 2, s + 2, a << 24);
            }
            gfx_blit_rgb565_squircle(rx + 48, 78, 144, 144, 0, art->rgb565, art->w, art->h);
        } else {
            gfx_draw_bitmap("note_pane", rx + (rw - 147) / 2, 68);
        }
        int tw1 = gfx_text_width(tr->title, 26.0f, UI_FONT_SEMIBOLD);
        gfx_draw_text_ellipsize(tw1 < 220 ? (rx_c - tw1 / 2) : (rx + 10), 248, 220, tr->title, 26.0f, UI_FONT_SEMIBOLD, 0xFFFFFFFFU);
        int tw2 = gfx_text_width(tr->artist, 20.0f, UI_FONT_SEMIBOLD);
        gfx_draw_text_ellipsize(tw2 < 220 ? (rx_c - tw2 / 2) : (rx + 10), 282, 220, tr->artist, 20.0f, UI_FONT_SEMIBOLD, 0xFFFFFFFFU);
        int tw3 = gfx_text_width(tr->album, 20.0f, UI_FONT_SEMIBOLD);
        gfx_draw_text_ellipsize(tw3 < 220 ? (rx_c - tw3 / 2) : (rx + 10), 308, 220, tr->album, 20.0f, UI_FONT_SEMIBOLD, 0xFFFFFFFFU);
        gfx_draw_ipod_pane_shadow(rx);
    } else {
        gfx_draw_bitmap("note_pane", rx + (rw - 147) / 2, 68);
        char cnt[48];
        format_count(cnt, sizeof(cnt), g_db.track_count, "Song", "Songs", "%d곡");
        int cw = gfx_text_width(cnt, 32.0f, UI_FONT_SEMIBOLD);
        gfx_draw_text(rx_c - cw / 2, 250, cnt, 32.0f, UI_FONT_SEMIBOLD, 0xFFFFFFFFU);
        gfx_draw_ipod_pane_shadow(rx);
    }
}

static void render_home(const struct player_status *st, int ox)
{
    gfx_set_text_shadow(false);
    /* Exact Apple iPod Classic 7G Split-Screen: Right 240px cubic steel-blue pane + left shadow */
    gfx_draw_ipod_pane(240 + ox);
    draw_header("iPod", NULL, st);

    int lx = ox, ly = 30, lw = 240;
    /* 9 rows x 36px = 324px exact (fills y=36..360 at 1.5x with zero bottom peeking) */
    int row_h = 36, visible = 9;
    if (g_home_sel < g_home_scroll) g_home_scroll = g_home_sel;
    if (g_home_sel >= g_home_scroll + visible) g_home_scroll = g_home_sel - visible + 1;
    if (g_home_scroll < 0) g_home_scroll = 0;

    gfx_set_clip_y(30, UI_H);
    for (int i = 0; i < NUM_HOME_ITEMS; i++) {
        int y = ly + (i - g_home_scroll) * row_h;
        if (y + row_h <= 30 || y >= UI_H) continue;
        bool sel = (i == g_home_sel);
        if (sel) draw_ipod_sel_bar(lx, y, lw, row_h);
        uint32_t fg = sel ? 0xFFFFFFFFU : 0xFF000000U;
        gfx_set_marquee_active(sel);
        gfx_draw_text_ellipsize(lx + 10, y + 1, lw - 32,
                                TR(k_home_items[i].en, k_home_items[i].ko),
                                32.0f, UI_FONT_SEMIBOLD, fg);
        gfx_set_marquee_active(false);
        if (sel) gfx_draw_ipod_chevron(lx + lw - 19, y + 8, 0xFFFFFFFFU);
    }
    gfx_reset_clip();

    /* Right 240px preview pane with authentic iPod Classic 7G transitions:
     * - Media (Music/Videos/Photos) <-> Other: 500ms hold, then 320ms slide right out / in
     * - Media <-> Media: 350ms crossfade (unless still holding in other->media, avoiding early flicker) */
    int rx = 240 + ox, rw = UI_W - 240;
    uint64_t pnow = now_ms();
    if (g_home_sel != g_pane_last_sel) {
        bool prev_m = (g_pane_last_sel >= 0 && g_pane_last_sel <= 2);
        bool cur_m  = (g_home_sel >= 0 && g_home_sel <= 2);
        if (g_pane_last_sel < 0) {
            g_pane_anim_kind = 0;
            if (cur_m) g_pane_cur_media = g_home_sel;
            else g_pane_prev_other = g_home_sel;
        } else if (prev_m && !cur_m) {
            if (g_pane_anim_kind == 2 && (pnow - g_pane_change_ms) < 500ULL) {
                g_pane_anim_kind = 0;
            } else {
                g_pane_prev_media = g_pane_last_sel;
                g_pane_anim_kind = 1;
                g_pane_change_ms = pnow;
            }
            g_pane_prev_other = g_home_sel;
        } else if (!prev_m && cur_m) {
            if (g_pane_anim_kind == 1 && (pnow - g_pane_change_ms) < 500ULL) {
                g_pane_cur_media = g_home_sel;
                g_pane_anim_kind = (g_pane_cur_media == g_pane_prev_media) ? 0 : 3;
                g_pane_change_ms = pnow;
            } else {
                g_pane_prev_other = g_pane_last_sel;
                g_pane_cur_media = g_home_sel;
                g_pane_anim_kind = 2;
                g_pane_change_ms = pnow;
            }
        } else if (prev_m && cur_m) {
            if (g_pane_anim_kind == 2) {
                /* Scrolling through Other -> Photos -> Videos -> Music: stay in hold, reset timer */
                g_pane_cur_media = g_home_sel;
                if ((pnow - g_pane_change_ms) < 500ULL)
                    g_pane_change_ms = pnow;
            } else {
                g_pane_prev_media = g_pane_last_sel;
                g_pane_cur_media = g_home_sel;
                g_pane_anim_kind = 3;
                g_pane_change_ms = pnow;
            }
        } else {
            g_pane_prev_other = g_home_sel;
            if (g_pane_anim_kind == 1 && (pnow - g_pane_change_ms) < 500ULL)
                g_pane_change_ms = pnow;
            else if (g_pane_anim_kind != 1)
                g_pane_anim_kind = 0;
        }
        g_pane_last_sel = g_home_sel;
    }

    if (g_home_sel >= 0 && g_home_sel <= 2) {
        if (g_pane_anim_kind == 2) {
            uint64_t dt = pnow - g_pane_change_ms;
            render_home_non_media_pane(g_pane_prev_other, st, ox);
            if (dt < 500ULL) {
                /* Hold 0.5s on previous non-media pane before sliding media in from right */
            } else if (dt < 820ULL) {
                float t = (float)(dt - 500ULL) / 320.0f;
                t = 1.0f - (1.0f - t) * (1.0f - t);
                int sx = (int)roundf((1.0f - t) * (float)rw);
                render_media_slideshow_pane(g_pane_cur_media, rx + sx, rw, 255);
            } else {
                g_pane_anim_kind = 0;
                render_media_slideshow_pane(g_home_sel, rx, rw, 255);
            }
        } else if (g_pane_anim_kind == 3) {
            uint64_t dt = pnow - g_pane_change_ms;
            if (dt < 350ULL) {
                float ft = (float)dt / 350.0f;
                render_media_slideshow_pane(g_pane_prev_media, rx, rw, 255);
                render_media_slideshow_pane(g_pane_cur_media, rx, rw, (uint8_t)roundf(ft * 255.0f));
            } else {
                g_pane_anim_kind = 0;
                render_media_slideshow_pane(g_home_sel, rx, rw, 255);
            }
        } else {
            render_media_slideshow_pane(g_home_sel, rx, rw, 255);
        }
    } else {
        render_home_non_media_pane(g_home_sel, st, ox);
        /* Media -> Other transition: hold media slideshow for 0.5s then slide right out */
        if (g_pane_anim_kind == 1) {
            uint64_t dt = pnow - g_pane_change_ms;
            if (dt < 500ULL) {
                render_media_slideshow_pane(g_pane_prev_media, rx, rw, 255);
            } else if (dt < 820ULL) {
                float t = (float)(dt - 500ULL) / 320.0f;
                t = t * t;
                int sx = (int)roundf(t * (float)rw);
                render_media_slideshow_pane(g_pane_prev_media, rx + sx, rw, 255);
            } else {
                g_pane_anim_kind = 0;
            }
        }
    }
}

/* =========================================================================
 * Cover Flow (Basic 3x2 Album Art Grid)
 * ========================================================================= */
static void render_cf_tracklist_card(int cx, int cy, int cw, int ch,
                                     const struct ipod_group *alb, const char *artist)
{
    gfx_fill_rect(cx, cy, cw, ch, 0xFFFFFFFFU);
    gfx_fill_vgrad(cx, cy, cw, 60, 0xFF7BA8D9U, 0xFF5A8EC8U);
    gfx_fill_rect(cx, cy + 60, cw, 1, 0xFF4778B0U);
    gfx_draw_text_ellipsize(cx + 14, cy + 4, cw - 28, alb->name, 28.0f, UI_FONT_SEMIBOLD, 0xFFFFFFFFU);
    gfx_draw_text_ellipsize(cx + 14, cy + 34, cw - 28, artist ? artist : "", 22.0f, UI_FONT_SEMIBOLD, 0xFFD2E5F9U);

    int vis = 7, rh = 37;
    int sc = 0;
    if (g_cf_track_sel >= vis) sc = g_cf_track_sel - vis + 1;
    if (sc > g_filter_count - vis) sc = g_filter_count - vis;
    if (sc < 0) sc = 0;
    bool cf_has_tnums = false;
    for (int k = 0; k < g_filter_count; k++) {
        if (g_db.tracks[g_filter_indices[k]].track_num > 0) { cf_has_tnums = true; break; }
    }
    int sb_pad = (g_filter_count > vis) ? 10 : 0;
    for (int i = 0; i < vis && (sc + i) < g_filter_count; i++) {
        int ti = g_filter_indices[sc + i];
        const struct ipod_track *tr = &g_db.tracks[ti];
        int ry = cy + 61 + i * rh;
        bool s = ((sc + i) == g_cf_track_sel);
        if (s) draw_ipod_sel_bar(cx, ry, cw, rh);
        char dstr[16] = "";
        if (tr->duration_ms > 0) format_mmss(tr->duration_ms, dstr, sizeof(dstr));
        int dw = gfx_text_width(dstr, 22.0f, UI_FONT_SEMIBOLD);
        int tx = cx + 14;
        if (cf_has_tnums) {
            if (tr->track_num > 0) {
                char tnum[12];
                snprintf(tnum, sizeof(tnum), "%u", (unsigned)tr->track_num);
                int nw = gfx_text_width(tnum, 22.0f, UI_FONT_SEMIBOLD);
                gfx_draw_text(cx + 10 + (28 - nw) / 2, ry + 6, tnum, 22.0f, UI_FONT_SEMIBOLD,
                              s ? 0xFFFFFFFFU : 0xFF555555U);
            }
            tx = cx + 46;
        }
        gfx_draw_text_ellipsize(tx, ry + 3, (cx + cw - 20 - sb_pad - dw) - tx, tr->title, 26.0f, UI_FONT_SEMIBOLD,
                                s ? 0xFFFFFFFFU : 0xFF000000U);
        if (dstr[0])
            gfx_draw_text(cx + cw - 14 - sb_pad - dw, ry + 6, dstr, 22.0f, UI_FONT_SEMIBOLD,
                          s ? 0xFFFFFFFFU : 0xFF000000U);
    }
    if (g_filter_count > vis) {
        gfx_draw_scrollbar(cx + cw - 8, cy + 63, ch - 66, (float)sc, vis, g_filter_count);
    }
}

static bool g_cf_art_pending = false;

static void render_coverflow(const struct player_status *st, int ox)
{
    g_cf_art_pending = false;
    draw_header(TR_ID(STR_COVER_FLOW), "layout-grid", st);

    if (g_db.album_count == 0) {
        gfx_fill_round_rect(24 + ox, 110, UI_W - 48, 120, 34, COL_SURFACE);
        const char *msg = TR_ID(STR_NO_ALBUMS_FOUND);
        int mw = gfx_text_width(msg, 24.0f, UI_FONT_SEMIBOLD);
        gfx_draw_text((UI_W - mw) / 2 + ox, 154, msg, 24.0f, UI_FONT_SEMIBOLD, COL_TEXT_DIM);
        return;
    }

    /* Smooth horizontal scroll tracks selected album index directly */
    g_list_scroll = g_list_sel;
    float center_f = g_list_scroll_anim;
    int center_i = (int)roundf(center_f);
    if (center_i < 0) center_i = 0;
    if (center_i >= g_db.album_count) center_i = g_db.album_count - 1;

    /* Painter's order: draw all 9 covers (far side first, center on top).
     * While scrolling, use cached art only; when settled, decode at most 1 uncached
     * cover per frame (center-out) so Cover Flow never stalls clickwheel input. */
    bool cf_fast = (fabsf((float)g_list_sel - g_list_scroll_anim) > 0.25f) ||
                   ((now_ms() - g_last_activity_ms) < 220ULL);
    static const int load_order[9] = { 0, -1, 1, -2, 2, -3, 3, -4, 4 };
    bool decoded_one = false;
    for (int k = 0; k < 9; k++) {
        int idx = center_i + load_order[k];
        if (idx < 0 || idx >= g_db.album_count) continue;
        int ti = g_db.albums[cf_album_at(idx)].first_track_idx;
        if (ti < 0 || ti >= g_db.track_count) continue;
        if (!album_art_is_cached_for_track(&g_db.tracks[ti])) {
            if (!cf_fast && !decoded_one) {
                (void)album_art_get_for_track(&g_db.tracks[ti]);
                decoded_one = true;
            } else {
                g_cf_art_pending = true;
            }
        }
    }

    static const int draw_order[9] = { -4, 4, -3, 3, -2, 2, -1, 1, 0 };
    gfx_set_clip_y(44, UI_H);
    for (int k = 0; k < 9; k++) {
        int idx = center_i + draw_order[k];
        if (idx < 0 || idx >= g_db.album_count) continue;
        float d = (float)idx - center_f;
        float ad = fabsf(d);
        float sign = (d < 0.0f) ? -1.0f : 1.0f;

        float t = (ad < 1.0f) ? ad : 1.0f;
        int cw = (int)roundf(184.0f - t * 116.0f);   /* 184 center -> 68 side */
        int ch = (int)roundf(184.0f - t * 18.0f);    /* 184 center -> 166 side */
        float x_off;
        if (ad <= 1.0f) {
            x_off = d * 116.0f;
        } else {
            x_off = sign * (116.0f + (ad - 1.0f) * 44.0f);
        }
        /* Smoothly spread side covers outward as the center card flips open */
        if (draw_order[k] != 0 && g_cf_flip_anim > 0.005f)
            x_off += sign * g_cf_flip_anim * 58.0f;
        int cx = (UI_W / 2) + ox + (int)roundf(x_off);
        float flip_scale = 1.0f;
        float tilt = (ad < 0.02f) ? 0.0f : (sign * t);
        if (draw_order[k] == 0 && g_cf_flip_anim > 0.005f) {
            if (g_cf_flip_anim >= 0.5f) continue; /* cover has flipped to back */
            float f_e = g_cf_flip_anim * 2.0f; /* 0..1 */
            flip_scale = cosf(f_e * 1.5707963f);
            if (flip_scale < 0.02f) flip_scale = 0.02f;
            cw = (int)roundf((float)cw * flip_scale);
            if (cw < 2) cw = 2;
            tilt = f_e * 0.95f;
        }
        int dx = cx - cw / 2;
        int dy = 158 - ch / 2;
        int darken = (int)roundf(ad * 11.0f);
        if (darken > 45) darken = 45;

        int alb_idx = cf_album_at(idx);
        int ti = g_db.albums[alb_idx].first_track_idx;
        const struct art_bitmap *art = NULL;
        if (ti >= 0 && ti < g_db.track_count) {
            art = album_art_get_cached_for_track(&g_db.tracks[ti]);
        }
        if (art) {
            gfx_blit_rgb565_coverflow(dx, dy, cw, ch, art->rgb565, art->w, art->h, tilt, darken);
        } else {
            static uint16_t s_cf_ph[64 * 64];
            static bool s_cf_ph_init = false;
            if (!s_cf_ph_init) {
                for (int py = 0; py < 64; py++) {
                    int v = 232 - (py * 30) / 63;
                    uint16_t c = (uint16_t)(((v >> 3) << 11) | ((v >> 2) << 5) | (v >> 3));
                    for (int px = 0; px < 64; px++)
                        s_cf_ph[py * 64 + px] = c;
                }
                s_cf_ph_init = true;
            }
            gfx_blit_rgb565_coverflow(dx, dy, cw, ch, s_cf_ph, 64, 64, tilt, darken);
        }
    }
    gfx_reset_clip();

    /* Centered Album Name & Artist below the center cover (iPod Cover Flow style) */
    const struct ipod_group *alb = &g_db.albums[cf_album_at(g_list_sel)];
    const char *artist = "";
    if (alb->first_track_idx >= 0 && alb->first_track_idx < g_db.track_count)
        artist = g_db.tracks[alb->first_track_idx].artist;

    int tw1 = gfx_text_width(alb->name, 30.0f, UI_FONT_SEMIBOLD);
    int tx1 = (tw1 < UI_W - 32) ? ((UI_W - tw1) / 2 + ox) : (16 + ox);
    gfx_draw_text_ellipsize(tx1, 286, UI_W - 32, alb->name, 30.0f, UI_FONT_SEMIBOLD, COL_TEXT);

    if (artist && artist[0]) {
        int tw2 = gfx_text_width(artist, 30.0f, UI_FONT_SEMIBOLD);
        int tx2 = (tw2 < UI_W - 32) ? ((UI_W - tw2) / 2 + ox) : (16 + ox);
        gfx_draw_text_ellipsize(tx2, 314, UI_W - 32, artist, 30.0f, UI_FONT_SEMIBOLD, COL_TEXT);
    }

    /* Authentic Apple iPod Classic 7G / Cover Flow Flipped Track Sheet:
     * True 3D Y-axis flip attached to the back of the album art */
    if (g_cf_flip_anim >= 0.5f) {
        float b_t = (g_cf_flip_anim - 0.5f) * 2.0f; /* 0..1 */
        int full_w = 384;
        int cy = 38;
        int ch = UI_H - cy;
        int full_x = (UI_W - full_w) / 2;

        if (b_t < 0.995f) {
            gfx_cf_back_begin();
            render_cf_tracklist_card(full_x, cy, full_w, ch, alb, artist);
            gfx_cf_back_end_flip3d(full_x, cy, full_w, ch, b_t, ox);
        } else {
            int cx = full_x + ox;
            /* Soft feathered drop shadows on left and right sides of the flipped sheet */
            for (int s = 0; s < 10; s++) {
                float t = 1.0f - (float)s / 10.0f;
                uint32_t a = (uint32_t)roundf(t * t * 68.0f);
                if (a == 0) continue;
                uint32_t scol = (a << 24);
                gfx_fill_rect(cx - 1 - s, cy + 2, 1, ch - 2, scol);
                gfx_fill_rect(cx + full_w + s, cy + 2, 1, ch - 2, scol);
            }
            render_cf_tracklist_card(cx, cy, full_w, ch, alb, artist);
        }
    }
}

/* =========================================================================
 * Full-Width Lists (Songs / Artists / Albums / Playlists / Queue / Settings / BT Submenus)
 * ========================================================================= */
#define NUM_SETTINGS_ITEMS  11
#define NUM_ADVANCED_ITEMS  11

static int pear_music_menu_items(int ids[10])
{
    int n = 0;
    ids[n++] = 0; /* Cover Flow */
    ids[n++] = 1; /* Playlists */
    ids[n++] = 2; /* Artists */
    ids[n++] = 3; /* Albums */
    ids[n++] = 4; /* Songs */
    ids[n++] = 5; /* Genres */
    if (g_show_years) ids[n++] = 6; /* Years */
    ids[n++] = 7; /* Audiobooks */
    if (g_show_ratings) ids[n++] = 8; /* Ratings */
    ids[n++] = 9; /* Search */
    return n;
}
#define NUM_BT_MENU_ITEMS   5

#define NUM_FAV_RATING_ITEMS 6

static bool track_matches_fav_rating_cat(int ti, int cat)
{
    if (ti < 0 || ti >= g_db.track_count) return false;
    uint8_t r = g_db.tracks[ti].rating;
    switch (cat) {
        case 0: return r >= 90;
        case 1: return r >= 70 && r < 90;
        case 2: return r >= 50 && r < 70;
        case 3: return r >= 30 && r < 50;
        case 4: return r >= 10 && r < 30;
        case 5: return r >= 10;
        default: return false;
    }
}

static int count_fav_rating_cat(int cat)
{
    int cnt = 0;
    for (int i = 0; i < g_db.track_count; i++)
        if (track_matches_fav_rating_cat(i, cat)) cnt++;
    return cnt;
}

static const char *fav_rating_cat_label(int cat)
{
    static const char *const en[NUM_FAV_RATING_ITEMS] = {
        "5 Stars", "4 Stars", "3 Stars", "2 Stars", "1 Star", "All Rated"
    };
    static const char *const ko[NUM_FAV_RATING_ITEMS] = {
        "별점 5점", "별점 4점", "별점 3점", "별점 2점", "별점 1점", "별점 있는 노래"
    };
    if (cat < 0 || cat >= NUM_FAV_RATING_ITEMS) return "";
    return TR(en[cat], ko[cat]);
}

static void format_star_rating(uint8_t rating, char *buf, size_t len)
{
    int stars = (rating + 10) / 20;
    if (stars < 0) stars = 0;
    if (stars > 5) stars = 5;
    if (stars == 0) {
        buf[0] = '\0';
        return;
    }
    snprintf(buf, len, "%d*", stars);
}

static int current_list_count(void)
{
    if (g_screen == SCR_COVERFLOW) return g_db.album_count;
    if (g_screen == SCR_PHOTO_ALBUMS) return 1 + photos_album_count();
    if (g_screen == SCR_PHOTOS) return photos_count();
    if (g_screen == SCR_VIDEOS_MENU) return 4;
    if (g_screen == SCR_VIDEOS) return videos_count();
    if (g_screen == SCR_SONGS) return g_db.track_count;
    if (g_screen == SCR_ARTISTS) return g_db.artist_count;
    if (g_screen == SCR_ARTIST_ALBUMS) return g_artist_album_count;
    if (g_screen == SCR_ALBUMS) return g_db.album_count;
    if (g_screen == SCR_PLAYLISTS) return g_db.playlist_count;
    if (g_screen == SCR_FAV_RATINGS) return NUM_FAV_RATING_ITEMS;
    if (g_screen == SCR_FILTERED_SONGS) return g_filter_is_search ? (g_filter_count + 1) : g_filter_count;
    if (g_screen == SCR_QUEUE) {
        struct player_status st;
        player_get_status(&st);
        return st.queue_len;
    }
    if (g_screen == SCR_SETTINGS) return NUM_SETTINGS_ITEMS;
    if (g_screen == SCR_SETUP_LANG) return 2;
    if (g_screen == SCR_MUSIC_MENU) { int ids[10]; return pear_music_menu_items(ids); }
    if (g_screen == SCR_EQ) return PEAR_EQ_COUNT;
    if (g_screen == SCR_EXTRAS) return 6;
    if (g_screen == SCR_BOOKS) return g_book_count;
    if (g_screen == SCR_GENRES) return g_genre_count;
    if (g_screen == SCR_YEARS) return g_year_count;
    if (g_screen == SCR_CAT_ARTISTS) return 1 + g_cat_artist_count;
    if (g_screen == SCR_SMART_MIXES) return g_smart_mix_count;
    if (g_screen == SCR_HISTORY) return 1;
    if (g_screen == SCR_THEMES) return g_theme_count + 3;
    if (g_screen == SCR_ADVANCED_SETTINGS) return NUM_ADVANCED_ITEMS;
    if (g_screen == SCR_HOLD_SETTINGS) return 2;
    if (g_screen == SCR_WALLPAPER || g_screen == SCR_FONT_PICKER) return g_wp_count;
    if (g_screen == SCR_BT_MENU) return NUM_BT_MENU_ITEMS;
    if (g_screen == SCR_BT_PAIRED || g_screen == SCR_BT_NEW || g_screen == SCR_BT_FORGET)
        return g_bt_dev_count;
    return 0;
}

static void render_list_screen(const struct player_status *st, int ox)
{
    if (g_screen == SCR_BT_PAIRED || g_screen == SCR_BT_NEW || g_screen == SCR_BT_FORGET)
        refresh_bt_sublist();

    const char *hdr = TR_ID(STR_SONGS);
    const char *ico = "music";
    if (g_screen == SCR_ARTISTS) { hdr = TR_ID(STR_ARTISTS); ico = "user"; }
    else if (g_screen == SCR_ARTIST_ALBUMS) { hdr = g_artist_album_artist; ico = "disc-3"; }
    else if (g_screen == SCR_ALBUMS) { hdr = TR_ID(STR_ALBUMS); ico = "disc-3"; }
    else if (g_screen == SCR_PLAYLISTS) { hdr = TR_ID(STR_PLAYLISTS); ico = "list-music"; }
    else if (g_screen == SCR_FAV_RATINGS) { hdr = TR("Ratings", "별점"); ico = "heart"; }
    else if (g_screen == SCR_PHOTO_ALBUMS) { hdr = TR_ID(STR_PHOTOS); ico = "images"; }
    else if (g_screen == SCR_VIDEOS_MENU) { hdr = TR_ID(STR_VIDEOS); ico = "film"; }
    else if (g_screen == SCR_VIDEOS) {
        int vf = videos_get_category_filter();
        if (vf == VID_CAT_MOVIE) hdr = TR("Movies", "영화");
        else if (vf == VID_CAT_TVSHOW) hdr = TR("TV Shows", "TV 프로그램");
        else if (vf == VID_CAT_MUSICVID) hdr = TR("Music Videos", "뮤직 비디오");
        else hdr = TR_ID(STR_VIDEOS);
        ico = "film";
    }
    else if (g_screen == SCR_FILTERED_SONGS) { hdr = g_filter_title; ico = "music"; }
    else if (g_screen == SCR_QUEUE) { hdr = TR_ID(STR_QUEUE); ico = "list-ordered"; }
    else if (g_screen == SCR_SETTINGS) { hdr = TR_ID(STR_SETTINGS); ico = "settings"; }
    else if (g_screen == SCR_SETUP_LANG) { hdr = "Language"; ico = "globe"; }
    else if (g_screen == SCR_MUSIC_MENU) { hdr = TR("Music", "음악"); ico = "music"; }
    else if (g_screen == SCR_EQ) { hdr = "EQ"; ico = "sliders"; }
    else if (g_screen == SCR_EXTRAS) { hdr = TR("Extras", "기타"); ico = "clock"; }
    else if (g_screen == SCR_BOOKS) { hdr = TR("Books", "전자책"); ico = "book-open"; }
    else if (g_screen == SCR_GENRES) { hdr = TR("Genres", "장르"); ico = "music"; }
    else if (g_screen == SCR_YEARS) { hdr = TR("Years", "연도"); ico = "calendar"; }
    else if (g_screen == SCR_CAT_ARTISTS) { hdr = g_cat_label; ico = "music"; }
    else if (g_screen == SCR_SMART_MIXES) { hdr = TR("Smart Mixes", "스마트 믹스"); ico = "sparkles"; }
    else if (g_screen == SCR_HISTORY) { hdr = TR("Listening History", "재생 기록"); ico = "clock"; }
    else if (g_screen == SCR_THEMES)   { hdr = TR("Themes", "테마"); ico = "images"; }
    else if (g_screen == SCR_ADVANCED_SETTINGS) { hdr = TR_ID(STR_ADVANCED); ico = "sliders"; }
    else if (g_screen == SCR_HOLD_SETTINGS) { hdr = TR("Hold Mode", "홀드 모드"); ico = "lock"; }
    else if (g_screen == SCR_WALLPAPER) { hdr = TR_ID(STR_WALLPAPER); ico = "image"; }
    else if (g_screen == SCR_FONT_PICKER) { hdr = TR_ID(STR_FONT); ico = "type"; }
    else if (g_screen == SCR_BT_MENU) { hdr = TR_ID(STR_BLUETOOTH); ico = "bluetooth"; }
    else if (g_screen == SCR_BT_PAIRED) { hdr = TR_ID(STR_PAIRED_DEVICES); ico = "bluetooth"; }
    else if (g_screen == SCR_BT_NEW) { hdr = TR_ID(STR_NEW_DEVICES); ico = "bluetooth"; }
    else if (g_screen == SCR_BT_FORGET) { hdr = TR_ID(STR_FORGET_DEVICES); ico = "trash-2"; }

    bool is_split_list = (g_screen == SCR_MUSIC_MENU || g_screen == SCR_EQ || g_screen == SCR_EXTRAS || g_screen == SCR_SETTINGS || g_screen == SCR_SETUP_LANG);
    if (is_split_list) {
        gfx_draw_ipod_pane(240 + ox);
    }
    draw_header(hdr, ico, st);

    int total = current_list_count();
    if (total == 0) {
        gfx_fill_round_rect(24 + ox, 110, UI_W - 48, 120, 34, COL_SURFACE);
        const char *msg = (g_screen == SCR_BT_NEW && inni_bt_is_scanning())
                          ? TR_ID(STR_SCANNING_FOR_BLUETOOTH_DEVICES)
                          : (g_screen == SCR_VIDEOS ? TR_ID(STR_NO_VIDEOS_FOUND)
                                                    : TR_ID(STR_NOTHING_HERE_YET));
        int mw = gfx_text_width(msg, 23.0f, UI_FONT_SEMIBOLD);
        gfx_draw_text((UI_W - mw) / 2 + ox, 154, msg, 23.0f, UI_FONT_SEMIBOLD, COL_TEXT_DIM);
        return;
    }

    int *q_buf = NULL;
    int q_n = 0;
    if (g_screen == SCR_QUEUE && st->queue_len > 0) {
        q_buf = malloc(sizeof(int) * (size_t)st->queue_len);
        if (q_buf) q_n = player_get_queue(q_buf, st->queue_len);
    }

    bool is_two_line = (g_screen == SCR_SONGS ||
                        (g_screen == SCR_FILTERED_SONGS && !g_filter_is_album) ||
                        g_screen == SCR_QUEUE ||
                        g_screen == SCR_ALBUMS || g_screen == SCR_ARTIST_ALBUMS ||
                        g_screen == SCR_PLAYLISTS || g_screen == SCR_FAV_RATINGS || g_screen == SCR_VIDEOS ||
                        g_screen == SCR_GENRES || g_screen == SCR_SMART_MIXES ||
                        g_screen == SCR_BT_PAIRED || g_screen == SCR_BT_NEW || g_screen == SCR_BT_FORGET);
    bool has_search_top = (g_screen == SCR_FILTERED_SONGS && g_filter_is_search);
    /* Exact zero-peek geometry:
     * - Two-line lists: 6 x 55px = 330px (y=30..360 exact)
     * - Settings: 7 x 36px = 252px (y=30..282 exact, bottom hint band 282..360)
     * - Single-line lists: 10 x 33px = 330px (y=30..360 exact) */
    int visible = is_two_line ? 4 : 9;
    int top_y   = 30;
    int list_h  = UI_H - top_y;
    if (g_list_sel < g_list_scroll) g_list_scroll = g_list_sel;
    if (g_list_sel >= g_list_scroll + visible) g_list_scroll = g_list_sel - visible + 1;
    if (g_list_scroll < 0) g_list_scroll = 0;

    int x = ox;
    int w = is_split_list ? 240 : UI_W;

    int first_idx = g_list_scroll;
    int last_idx = first_idx + visible;
    if (last_idx > total) last_idx = total;

    gfx_set_clip_y(30, UI_H);
    uint64_t tnow = now_ms();
    for (int idx = first_idx; idx < last_idx; idx++) {
        int rel = idx - g_list_scroll;
        int y = top_y + (rel * list_h) / visible;
        int y_next = top_y + ((rel + 1) * list_h) / visible;
        int row_h = y_next - y;
        if (y + row_h <= 30 || y >= UI_H) continue;
        bool sel = (idx == g_list_sel);
        float t = item_pill_get((int)g_screen, idx, sel, tnow);
        (void)t;
        if (sel) {
            draw_ipod_sel_bar(x, y, w, row_h);
        } else if (is_two_line) {
            gfx_fill_rect(x, y + row_h - 1, w, 1, 0xFFDEDFDEU);
        }
        gfx_set_marquee_active(sel);

        if (g_screen == SCR_SONGS || g_screen == SCR_FILTERED_SONGS || g_screen == SCR_QUEUE) {
            uint32_t fg = sel ? COL_SEL_TEXT : COL_TEXT;
            uint32_t sub_fg = sel ? COL_SEL_TEXT : COL_TEXT_DIM;
            if (has_search_top && idx == 0) {
                gfx_draw_text(x + 14, is_two_line ? (y + (row_h - 32) / 2) : (y + 1), TR_ID(STR_SEARCH), 32.0f, UI_FONT_SEMIBOLD, fg);
                if (sel) gfx_draw_ipod_chevron(x + w - 22, y + (row_h - 17) / 2, 0xFFFFFFFFU);
            } else {
            int row_idx = has_search_top ? (idx - 1) : idx;
            int ti = (g_screen == SCR_SONGS) ? row_idx :
                     (g_screen == SCR_FILTERED_SONGS) ? g_filter_indices[row_idx] :
                     (row_idx < q_n ? q_buf[row_idx] : 0);
            const struct ipod_track *tr = &g_db.tracks[ti];
            bool is_cur = (g_screen == SCR_QUEUE) ? (row_idx == st->queue_pos)
                                                  : (st->has_track && st->track_idx == ti);
            int text_x = x + 14;
            if (g_screen == SCR_FILTERED_SONGS && g_filter_is_album) {
                bool alb_has_tnums = false;
                for (int k = 0; k < g_filter_count; k++) {
                    if (g_db.tracks[g_filter_indices[k]].track_num > 0) { alb_has_tnums = true; break; }
                }
                if (alb_has_tnums) {
                    if (tr->track_num > 0) {
                        char tnum[16];
                        snprintf(tnum, sizeof(tnum), "%u", (unsigned)tr->track_num);
                        int nw = gfx_text_width(tnum, 24.0f, UI_FONT_SEMIBOLD);
                        gfx_draw_text(x + 8 + (32 - nw) / 2, y + 6, tnum, 24.0f, UI_FONT_SEMIBOLD, fg);
                    }
                    text_x = x + 48;
                }
                int right_pad = is_cur ? 96 : 78;
                int text_w = w - (text_x - x) - right_pad;
                gfx_draw_text_ellipsize(text_x, y + 1, text_w, tr->title, 32.0f, UI_FONT_SEMIBOLD, fg);
                if (is_cur) {
                    gfx_draw_bitmap_tinted("volume_left", x + w - 30, y + (row_h - 24) / 2, fg);
                }
                if (tr->duration_ms > 0) {
                    char dstr[16];
                    format_mmss(tr->duration_ms, dstr, sizeof(dstr));
                    int dw = gfx_text_width(dstr, 21.0f, UI_FONT_SEMIBOLD);
                    gfx_draw_text(x + w - (is_cur ? 40 : 16) - dw, y + 7, dstr, 21.0f, UI_FONT_SEMIBOLD, sub_fg);
                }
            } else {
                text_x = x + 14;
                int right_pad = is_cur ? 106 : 84;
                int text_w = w - (text_x - x) - right_pad;
                gfx_draw_text_ellipsize(text_x, y + 10, text_w, tr->title, 32.0f, UI_FONT_SEMIBOLD, fg);
                gfx_draw_text_ellipsize(text_x, y + 48, text_w, tr->artist, 24.0f, UI_FONT_REGULAR, sub_fg);
                if (is_cur) {
                    gfx_draw_bitmap_tinted("volume_left", x + w - 30, y + (row_h - 24) / 2, fg);
                }
                if (tr->duration_ms > 0) {
                    char dstr[16];
                    format_mmss(tr->duration_ms, dstr, sizeof(dstr));
                    int dw = gfx_text_width(dstr, 21.0f, UI_FONT_SEMIBOLD);
                    gfx_draw_text(x + w - (is_cur ? 40 : 18) - dw, y + 29, dstr, 21.0f, UI_FONT_SEMIBOLD, sub_fg);
                }
            }
            }
        } else if (g_screen == SCR_ARTISTS) {
            uint32_t fg = sel ? COL_SEL_TEXT : COL_TEXT;
            const struct ipod_group *g = &g_db.artists[idx];
            bool is_cur = (st && st->has_track && st->track_idx >= 0 && st->track_idx < g_db.track_count &&
                           strcasecmp(g_db.tracks[st->track_idx].artist[0] ? g_db.tracks[st->track_idx].artist : "Unknown Artist", g->name) == 0);
            gfx_draw_text_ellipsize(x + 12, y + 1, w - (is_cur ? 62 : 40), g->name, 32.0f, UI_FONT_SEMIBOLD, fg);
            if (is_cur) gfx_draw_bitmap_tinted("volume_left", x + w - (sel ? 48 : 30), y + (row_h - 24) / 2, fg);
            if (sel) gfx_draw_ipod_chevron(x + w - 20, y + 9, 0xFFFFFFFFU);
        } else if (g_screen == SCR_ALBUMS || g_screen == SCR_ARTIST_ALBUMS) {
            uint32_t fg = sel ? COL_SEL_TEXT : COL_TEXT;
            uint32_t sub_fg = sel ? COL_SEL_TEXT : COL_TEXT_DIM;
            const struct ipod_group *g = g_screen == SCR_ARTIST_ALBUMS
                ? &g_artist_album_groups[idx] : &g_db.albums[idx];
            bool is_cur = (st && st->has_track && st->track_idx >= 0 && st->track_idx < g_db.track_count &&
                           strcasecmp(g_db.tracks[st->track_idx].album[0] ? g_db.tracks[st->track_idx].album : "Unknown Album", g->name) == 0);
            int text_x = x + 14;
            char sub[96] = "";
            if ((g_screen == SCR_ALBUMS || g_screen == SCR_ARTIST_ALBUMS) &&
                g->first_track_idx >= 0 && g->first_track_idx < g_db.track_count) {
                const struct ipod_track *ft = &g_db.tracks[g->first_track_idx];
                const struct art_bitmap *art = album_art_get_for_track(ft);
                if (art) {
                    gfx_blit_rgb565_squircle(x, y, row_h, row_h, 0, art->rgb565, art->w, art->h);
                    text_x = x + row_h + 12;
                }
                if (g->is_compilation || ft->is_compilation)
                    snprintf(sub, sizeof(sub), "%s", TR("Various Artists", "여러 아티스트"));
                else if (ft->artist[0])
                    snprintf(sub, sizeof(sub), "%s", ft->artist);
            }
            int text_w = w - (text_x - x) - (is_cur ? 56 : 34);
            gfx_draw_text_ellipsize(text_x, y + 10, text_w, g->name, 32.0f, UI_FONT_SEMIBOLD, fg);
            if (!sub[0])
                format_count(sub, sizeof(sub), g->track_count, "Song", "Songs", "%d곡");
            gfx_draw_text_ellipsize(text_x, y + 48, text_w, sub, 24.0f, UI_FONT_REGULAR, sub_fg);
            if (is_cur) gfx_draw_bitmap_tinted("volume_left", x + w - (sel ? 50 : 30), y + (row_h - 24) / 2, fg);
            if (sel) gfx_draw_ipod_chevron(x + w - 22, y + (row_h - 17) / 2, 0xFFFFFFFFU);
        } else if (g_screen == SCR_PLAYLISTS) {
            uint32_t fg = sel ? COL_SEL_TEXT : COL_TEXT;
            uint32_t sub_fg = sel ? COL_SEL_TEXT : COL_TEXT_DIM;
            const struct ipod_playlist *pl = &g_db.playlists[idx];
            gfx_draw_text_ellipsize(x + 14, y + 10, w - 48, pl->name, 32.0f, UI_FONT_SEMIBOLD, fg);
            char sub[32];
            format_count(sub, sizeof(sub), pl->track_count, "Song", "Songs", "%d곡");
            gfx_draw_text(x + 14, y + 48, sub, 24.0f, UI_FONT_REGULAR, sub_fg);
            if (sel) gfx_draw_ipod_chevron(x + w - 22, y + (row_h - 17) / 2, 0xFFFFFFFFU);
        } else if (g_screen == SCR_FAV_RATINGS) {
            uint32_t fg = sel ? COL_SEL_TEXT : COL_TEXT;
            uint32_t sub_fg = sel ? COL_SEL_TEXT : COL_TEXT_DIM;
            gfx_draw_text_ellipsize(x + 14, y + 10, w - 48, fav_rating_cat_label(idx), 32.0f, UI_FONT_SEMIBOLD, fg);
            char sub[32];
            format_count(sub, sizeof(sub), count_fav_rating_cat(idx), "Song", "Songs", "%d곡");
            gfx_draw_text(x + 14, y + 48, sub, 24.0f, UI_FONT_REGULAR, sub_fg);
            if (sel) gfx_draw_ipod_chevron(x + w - 22, y + (row_h - 17) / 2, 0xFFFFFFFFU);
        } else if (g_screen == SCR_PHOTO_ALBUMS) {
            uint32_t fg = sel ? COL_SEL_TEXT : COL_TEXT;
            const char *aname = (idx == 0) ? TR("All Photos", "모든 사진") : photos_album_name(idx - 1);
            gfx_draw_text_ellipsize(x + 14, y + (row_h - 32) / 2, w - 48, aname, 30.0f, UI_FONT_SEMIBOLD, fg);
            if (sel) gfx_draw_ipod_chevron(x + w - 22, y + (row_h - 17) / 2, 0xFFFFFFFFU);
        } else if (g_screen == SCR_VIDEOS_MENU) {
            uint32_t fg = sel ? COL_SEL_TEXT : COL_TEXT;
            const char *vlabels[4] = {
                TR("Movies", "영화"),
                TR("TV Shows", "TV 프로그램"),
                TR("Music Videos", "뮤직 비디오"),
                TR("All Videos", "모든 동영상")
            };
            int vi_idx = (idx >= 0 && idx < 4) ? idx : 3;
            gfx_draw_text_ellipsize(x + 14, y + (row_h - 32) / 2, w - 48, vlabels[vi_idx], 30.0f, UI_FONT_SEMIBOLD, fg);
            if (sel) gfx_draw_ipod_chevron(x + w - 22, y + (row_h - 17) / 2, 0xFFFFFFFFU);
        } else if (g_screen == SCR_VIDEOS) {
            uint32_t fg = sel ? COL_SEL_TEXT : COL_TEXT;
            uint32_t sub_fg = sel ? COL_SEL_TEXT : COL_TEXT_DIM;
            const struct video_item *vi = videos_get(idx);
            if (vi) {
                struct ipod_track vt;
                memset(&vt, 0, sizeof(vt));
                vt.fs_path = vi->path;
                vt.rb_path = vi->rb_path;
                vt.artist = "";
                vt.album = "";
                const struct art_bitmap *vthumb = album_art_get_for_track(&vt);
                if (vthumb) {
                    gfx_blit_rgb565_squircle(x, y, row_h, row_h, 0, vthumb->rgb565, vthumb->w, vthumb->h);
                } else {
                    gfx_fill_rect(x, y, row_h, row_h, 0xFF101010U);
                    gfx_draw_icon("film", x + (row_h - 28) / 2, y + (row_h - 28) / 2, 28, 0xFF707478U);
                }
                int text_x = x + row_h + 12;
                int text_w = w - (text_x - x) - 34;
                gfx_draw_text_ellipsize(text_x, y + 10, text_w, vi->title, 32.0f, UI_FONT_SEMIBOLD, fg);
                char sub[128] = "";
                if (vi->duration_ms > 0) {
                    uint32_t sec = vi->duration_ms / 1000;
                    if (sec >= 3600)
                        snprintf(sub, sizeof(sub), "%u:%02u:%02u", sec / 3600, (sec % 3600) / 60, sec % 60);
                    else
                        format_mmss(vi->duration_ms, sub, sizeof(sub));
                } else if (vi->category == VID_CAT_TVSHOW && vi->tv_show[0]) {
                    if (vi->season > 0 || vi->episode > 0)
                        snprintf(sub, sizeof(sub), "%s  S%02dE%02d", vi->tv_show, vi->season, vi->episode);
                    else
                        snprintf(sub, sizeof(sub), "%s", vi->tv_show);
                } else if (vi->category == VID_CAT_MOVIE) {
                    snprintf(sub, sizeof(sub), "%s", TR_ID(STR_MOVIE));
                } else if (vi->category == VID_CAT_MUSICVID) {
                    snprintf(sub, sizeof(sub), "%s", TR_ID(STR_MUSIC_VIDEO));
                } else {
                    snprintf(sub, sizeof(sub), "%s", TR_ID(STR_VIDEOS));
                }
                gfx_draw_text_ellipsize(text_x, y + 48, text_w, sub, 24.0f, UI_FONT_REGULAR, sub_fg);
                if (sel) gfx_draw_ipod_chevron(x + w - 22, y + (row_h - 17) / 2, 0xFFFFFFFFU);
            }
        } else if (g_screen == SCR_BT_PAIRED || g_screen == SCR_BT_NEW || g_screen == SCR_BT_FORGET) {
            const struct inni_bt_device *dev = &g_bt_devs[idx];
            const char *name = dev->name[0] ? dev->name : TR_ID(STR_UNKNOWN_DEVICE);
            gfx_draw_icon(g_screen == SCR_BT_FORGET ? "trash-2" : "bluetooth",
                          x + 14, y + 14, 22, g_screen == SCR_BT_FORGET ? COL_DANGER : (sel ? COL_SEL_TEXT : COL_TEXT));
            gfx_draw_text_ellipsize(x + 48, y + 3, w - 166, name, 22.0f, UI_FONT_SEMIBOLD, sel ? COL_SEL_TEXT : COL_TEXT);
            char sub[48];
            snprintf(sub, sizeof(sub), "%02X:%02X:%02X:%02X:%02X:%02X",
                     dev->bdaddr[5], dev->bdaddr[4], dev->bdaddr[3],
                     dev->bdaddr[2], dev->bdaddr[1], dev->bdaddr[0]);
            gfx_draw_text(x + 48, y + 29, sub, 15.5f, UI_FONT_REGULAR, sel ? COL_SEL_TEXT : COL_TEXT_DIM);

            const char *badge = (g_screen == SCR_BT_FORGET) ? TR_ID(STR_FORGET)
                              : (dev->connected ? TR_ID(STR_DISCONNECT) : TR_ID(STR_CONNECT));
            uint32_t bcol = (g_screen == SCR_BT_FORGET) ? COL_DANGER
                          : (dev->connected ? COL_WARN : COL_ACCENT);
            uint32_t bfg  = (g_screen == SCR_BT_FORGET) ? 0xFFFFFFFFU
                          : (dev->connected ? COL_TEXT : COL_ACCENT_TEXT);
            int bw = gfx_text_width(badge, 19.5f, UI_FONT_SEMIBOLD) + 26;
            gfx_fill_round_rect(x + w - 14 - bw, y + 15, bw, 38, 19, bcol);
            gfx_draw_text(x + w - 14 - bw + 13, y + 21, badge, 19.5f, UI_FONT_SEMIBOLD, bfg);
        } else if (g_screen == SCR_WALLPAPER || g_screen == SCR_FONT_PICKER) {
            const struct wp_entry *we = &g_wp_items[idx];
            const char *wic = we->is_clear ? "trash-2" :
                              (we->is_album_art ? "disc-3" :
                               (we->is_dir ? "folder" : (g_screen == SCR_FONT_PICKER ? "type" : "image")));
            uint32_t wcol = we->is_clear ? COL_DANGER : COL_TEXT;
            gfx_draw_icon(wic, x + 14, y + 20, 28, wcol);
            gfx_draw_text_ellipsize(x + 52, y + 19, w - 110, we->name, 24.5f, UI_FONT_SEMIBOLD, wcol);
            if (we->is_album_art)
                draw_toggle_switch((int)g_screen, idx, x, y, w, row_h, g_wp_album_art != 0, sel);
            else if (we->is_dir)
                gfx_draw_icon("chevron-right", x + w - 36, y + 22, 24, COL_TEXT);
        } else if (g_screen == SCR_SETUP_LANG) {
            static const char * const l_names[2] = { "English", "한국어" };
            uint32_t fg = sel ? 0xFFFFFFFFU : 0xFF000000U;
            gfx_draw_text_ellipsize(x + 12, y + 1, w - 34, l_names[idx], 32.0f, UI_FONT_SEMIBOLD, fg);
        } else if (g_screen == SCR_MUSIC_MENU) {
            static const char * const m_en[10] = {
                "Cover Flow", "Playlists", "Artists", "Albums", "Songs",
                "Genres", "Years", "Audiobooks", "Ratings", "Search"
            };
            static const char * const m_ko[10] = {
                "커버 플로우", "재생목록", "아티스트", "앨범", "노래",
                "장르", "연도", "오디오북", "별점", "검색"
            };
            int ids[10];
            int mc = pear_music_menu_items(ids);
            int mid = (idx >= 0 && idx < mc) ? ids[idx] : 0;
            uint32_t fg = sel ? 0xFFFFFFFFU : 0xFF000000U;
            gfx_draw_text_ellipsize(x + 10, y + 1, w - 34, TR(m_en[mid], m_ko[mid]),
                                    32.0f, UI_FONT_SEMIBOLD, fg);
            if (sel) gfx_draw_ipod_chevron(x + w - 19, y + 9, 0xFFFFFFFFU);
        } else if (g_screen == SCR_SETUP_LANG) {
        g_lang = (g_list_sel == 1) ? 1 : 0;
        gfx_set_korean_font(g_lang == 1);
        pear_set_korean(g_lang == 1);
        save_meui_prefs();
        mkdir("/mnt/sdcard/.pear", 0777);
        FILE *sf = fopen("/mnt/sdcard/.pear/setup_done", "w");
        if (sf) { fprintf(sf, "1\n"); fclose(sf); }
        if (g_nav_depth > 0) pop_screen();
        else push_screen(SCR_HOME);
    } else if (g_screen == SCR_EQ) {
            uint32_t fg = sel ? 0xFFFFFFFFU : 0xFF000000U;
            gfx_draw_text_ellipsize(x + 10, y + 1, w - 36, pear_eq_preset_name(idx),
                                    32.0f, UI_FONT_SEMIBOLD, fg);
            if (idx == g_eq_preset)
                gfx_draw_bitmap(sel ? "check_white" : "check_blue", x + w - 26, y + 9);
        } else if (g_screen == SCR_EXTRAS) {
            static const char * const e_en[6] = {
                "Clock", "Calendar", "FM Radio", "Voice Recorder", "Books", "Screen Lock"
            };
            static const char * const e_ko[6] = {
                "시계", "달력", "FM 라디오", "음성 녹음", "전자책", "화면 잠금"
            };
            uint32_t fg = sel ? 0xFFFFFFFFU : 0xFF000000U;
            gfx_draw_text_ellipsize(x + 10, y + 1, w - 34, TR(e_en[idx], e_ko[idx]),
                                    32.0f, UI_FONT_SEMIBOLD, fg);
            if (sel) gfx_draw_ipod_chevron(x + w - 19, y + 9, 0xFFFFFFFFU);
        } else if (g_screen == SCR_BOOKS) {
            uint32_t fg = sel ? 0xFFFFFFFFU : 0xFF000000U;
            gfx_set_marquee_active(sel);
            gfx_draw_text_ellipsize(x + 10, y + 1, w - 34, g_books[idx].name,
                                    32.0f, UI_FONT_SEMIBOLD, fg);
            gfx_set_marquee_active(false);
            if (sel) gfx_draw_ipod_chevron(x + w - 19, y + 9, 0xFFFFFFFFU);
        } else if (g_screen == SCR_GENRES) {
            uint32_t fg = sel ? 0xFFFFFFFFU : 0xFF000000U;
            uint32_t sub_fg = sel ? 0xFFFFFFFFU : COL_TEXT_DIM;
            bool is_cur = (st && st->has_track && st->track_idx >= 0 && st->track_idx < g_db.track_count &&
                           strcasecmp((g_db.tracks[st->track_idx].genre && g_db.tracks[st->track_idx].genre[0])
                                          ? g_db.tracks[st->track_idx].genre : "Unknown Genre",
                                      g_genres[idx].name) == 0);
            gfx_set_marquee_active(sel);
            gfx_draw_text_ellipsize(x + 14, y + 10, w - (is_cur ? 70 : 48), g_genres[idx].name,
                                    32.0f, UI_FONT_SEMIBOLD, fg);
            gfx_set_marquee_active(false);
            char sub[32];
            format_count(sub, sizeof(sub), g_genres[idx].track_count, "Song", "Songs", "%d곡");
            gfx_draw_text(x + 14, y + 48, sub, 24.0f, UI_FONT_REGULAR, sub_fg);
            if (is_cur) gfx_draw_bitmap_tinted("volume_left", x + w - (sel ? 50 : 30), y + (row_h - 24) / 2, fg);
            if (sel) gfx_draw_ipod_chevron(x + w - 22, y + (row_h - 17) / 2, 0xFFFFFFFFU);
        } else if (g_screen == SCR_YEARS) {
            uint32_t fg = sel ? 0xFFFFFFFFU : 0xFF000000U;
            bool is_cur = (st && st->has_track && st->track_idx >= 0 && st->track_idx < g_db.track_count &&
                           g_db.tracks[st->track_idx].year == g_years[idx].year);
            gfx_set_marquee_active(sel);
            gfx_draw_text_ellipsize(x + 10, y + 1, w - (is_cur ? 58 : 34), g_years[idx].label,
                                    32.0f, UI_FONT_SEMIBOLD, fg);
            gfx_set_marquee_active(false);
            if (is_cur) gfx_draw_bitmap_tinted("volume_left", x + w - (sel ? 48 : 30), y + (row_h - 24) / 2, fg);
            if (sel) gfx_draw_ipod_chevron(x + w - 19, y + 9, 0xFFFFFFFFU);
        } else if (g_screen == SCR_CAT_ARTISTS) {
            uint32_t fg = sel ? 0xFFFFFFFFU : 0xFF000000U;
            const char *lbl = (idx == 0) ? TR("All Albums", "모든 앨범") : g_cat_artists[idx - 1];
            bool is_cur = (idx > 0 && st && st->has_track && st->track_idx >= 0 && st->track_idx < g_db.track_count &&
                           strcasecmp(g_db.tracks[st->track_idx].artist[0] ? g_db.tracks[st->track_idx].artist : "Unknown Artist", lbl) == 0);
            gfx_set_marquee_active(sel);
            gfx_draw_text_ellipsize(x + 10, y + 1, w - (is_cur ? 58 : 34), lbl,
                                    32.0f, UI_FONT_SEMIBOLD, fg);
            gfx_set_marquee_active(false);
            if (is_cur) gfx_draw_bitmap_tinted("volume_left", x + w - (sel ? 48 : 30), y + (row_h - 24) / 2, fg);
            if (sel) gfx_draw_ipod_chevron(x + w - 19, y + 9, 0xFFFFFFFFU);
        } else if (g_screen == SCR_SMART_MIXES) {
            const struct pear_smart_mix *m = &g_smart_mixes[idx];
            uint32_t fg = sel ? 0xFFFFFFFFU : 0xFF000000U;
            uint32_t sub_fg = sel ? 0xFFE8F0F8U : 0xFF6B6D6BU;
            gfx_draw_icon("sparkles", x + 12, y + 15, 22, sel ? 0xFFFFFFFFU : 0xFF3186D6U);
            gfx_draw_text_ellipsize(x + 44, y + 4, w - 68, m->name, 21.0f, UI_FONT_SEMIBOLD, fg);
            char sub[96];
            snprintf(sub, sizeof(sub), "%s (%d)", m->subtitle, m->count);
            gfx_draw_text_ellipsize(x + 44, y + 30, w - 68, sub, 15.5f, UI_FONT_REGULAR, sub_fg);
            if (sel) gfx_draw_ipod_chevron(x + w - 20, y + 19, 0xFFFFFFFFU);
        } else if (g_screen == SCR_HISTORY) {
            int plays = pear_history_total_plays();
            char hbuf[96];
            snprintf(hbuf, sizeof(hbuf), "Total Logged Plays: %d (Library: %d tracks)", plays, g_db.track_count);
            gfx_draw_text_ellipsize(x + 14, y + 7, w - 28, hbuf, 19.5f, UI_FONT_SEMIBOLD, sel ? 0xFFFFFFFFU : 0xFF000000U);
        } else if (g_screen == SCR_THEMES) {
            uint32_t fg = sel ? COL_SEL_TEXT : COL_TEXT;
            uint32_t sub_fg = sel ? COL_SEL_TEXT : COL_TEXT_DIM;
            if (idx < 3) {
                const char *lbl = (idx == 0) ? TR("Now Playing Boxes", "재생 정보 박스")
                                : (idx == 1) ? TR("Menu Blur", "메뉴 블러 효과")
                                             : TR("Cover Tilt & Reflect", "커버 기울기 및 반사");
                const char *tico = (idx == 0) ? "layout-grid" : (idx == 1) ? "sparkles" : "disc-3";
                bool tval = (idx == 0) ? g_np_info_boxes : (idx == 1) ? g_menu_blur : g_cover_tilt_reflect;
                gfx_draw_icon(tico, x + 12, y + 10, 24, fg);
                gfx_draw_text_ellipsize(x + 44, y + 11, w - 120, lbl, 19.0f, UI_FONT_SEMIBOLD, fg);
                draw_toggle_switch(SCR_THEMES, idx, x, y, w, row_h, tval, sel);
            } else {
                int tidx = idx - 3;
                const struct inni_theme_entry *te = &g_theme_list[tidx];
                bool is_cur = (!g_inni_theme.loaded && tidx == 0) ||
                              (g_inni_theme.loaded && strcmp(g_inni_theme.dir_path, te->dir_path) == 0);
                gfx_draw_icon("images", x + 12, y + 10, 24, fg);
                gfx_set_marquee_active(sel);
                gfx_draw_text_ellipsize(x + 44, y + (te->author[0] ? 4 : 11), w - 98,
                                        te->name, 19.0f, UI_FONT_SEMIBOLD, fg);
                gfx_set_marquee_active(false);
                if (te->author[0])
                    gfx_draw_text_ellipsize(x + 44, y + 24, w - 98, te->author, 14.5f, UI_FONT_REGULAR, sub_fg);
                if (is_cur)
                    gfx_draw_icon("check", x + w - 46, y + 11, 22, sel ? COL_SEL_TEXT : COL_ACCENT);
            }
        } else if (g_screen == SCR_SETTINGS || g_screen == SCR_ADVANCED_SETTINGS || g_screen == SCR_HOLD_SETTINGS || g_screen == SCR_BT_MENU) {
            const char *lbl = "";
            char val[48] = "";
            const char *sico = "settings";
            bool is_toggle = false;
            bool toggle_val = false;
            bool is_danger = false;

            if (g_screen == SCR_SETTINGS) {
                switch (idx) {
                    case 0: lbl = TR("About", "정보"); sico = "disc-3"; break;
                    case 1:
                        lbl = TR_ID(STR_SHUFFLE);
                        snprintf(val, sizeof(val), "%s",
                                 st->shuffle_mode == SHUFFLE_ALBUMS ? TR("Albums", "앨범")
                                 : (st->shuffle_mode == SHUFFLE_SONGS ? TR("Songs", "노래") : TR_ID(STR_OFF)));
                        sico = "shuffle";
                        break;
                    case 2:
                        lbl = TR_ID(STR_REPEAT);
                        snprintf(val, sizeof(val), "%s",
                                 st->repeat == REPEAT_ONE ? TR_ID(STR_ONE)
                                 : (st->repeat == REPEAT_ALL ? TR_ID(STR_ALL) : TR_ID(STR_OFF)));
                        sico = st->repeat == REPEAT_ONE ? "repeat-1" : "repeat";
                        break;
                    case 3: lbl = TR("EQ", "이퀄라이저"); snprintf(val, sizeof(val), "%s", pear_eq_preset_name(g_eq_preset)); sico = "sliders"; break;
                    case 4:
                        lbl = TR("Backlight", "백라이트");
                        if (g_screen_timeout_sec == 0) snprintf(val, sizeof(val), "On");
                        else snprintf(val, sizeof(val), "%ds", g_screen_timeout_sec);
                        sico = "clock";
                        break;
                    case 5: lbl = TR_ID(STR_BRIGHTNESS); snprintf(val, sizeof(val), "%d%%", g_brightness); sico = "sun"; break;
                    case 6: lbl = TR("Battery %", "배터리 %"); is_toggle = true; toggle_val = (g_bat_pct_in_bar != 0); sico = "sun"; break;
                    case 7: lbl = TR("Time in Title", "상단 시계"); is_toggle = true; toggle_val = (g_time_in_title != 0); sico = "clock"; break;
                    case 8: lbl = TR_ID(STR_BLUETOOTH); sico = "bluetooth"; break;
                    case 9: lbl = TR_ID(STR_LANGUAGE); snprintf(val, sizeof(val), "%s", TR_ID(STR_LANG_VALUE)); sico = "globe"; break;
                    case 10: lbl = TR_ID(STR_ADVANCED); sico = "sliders"; break;
                }
            } else if (g_screen == SCR_BT_MENU) {
                switch (idx) {
                    case 0:
                        lbl = TR_ID(STR_BLUETOOTH_2);
                        is_toggle = true; toggle_val = inni_bt_is_enabled();
                        sico = "bluetooth";
                        break;
                    case 1:
                        lbl = TR_ID(STR_RECEIVER_MODE);
                        is_toggle = true; toggle_val = inni_bt_is_receiver_mode();
                        sico = "radio";
                        break;
                    case 2:
                        lbl = TR_ID(STR_PAIRED_DEVICES);
                        sico = "bluetooth-connected";
                        break;
                    case 3:
                        lbl = TR_ID(STR_NEW_DEVICES);
                        sico = "refresh-cw";
                        break;
                    case 4:
                        lbl = TR_ID(STR_FORGET_DEVICES);
                        sico = "trash-2";
                        is_danger = true;
                        break;
                }
            } else {
                switch (idx) {
                    case 0:
                        lbl = TR_ID(STR_SAFE_VOLUME);
                        is_toggle = true; toggle_val = (g_safe_vol_enabled != 0);
                        sico = "volume-2";
                        break;
                    case 1:
                        lbl = TR_ID(STR_MUSIC_SOURCE);
                        snprintf(val, sizeof(val), "%s", g_use_ipod_db ? "iPod DB" : TR_ID(STR_FILES));
                        sico = "hard-drive";
                        break;
                    case 2:
                        lbl = TR_ID(STR_SCREEN_TIMEOUT);
                        if (g_screen_timeout_sec == 0) snprintf(val, sizeof(val), "%s", TR_ID(STR_NEVER));
                        else snprintf(val, sizeof(val), "%ds", g_screen_timeout_sec);
                        sico = "clock";
                        break;
                    case 3:
                        lbl = TR_ID(STR_VOLUME_STEP);
                        snprintf(val, sizeof(val), "%d%%", g_vol_step);
                        sico = "volume-2";
                        break;
                    case 4:
                        lbl = TR_ID(STR_SEEK_STEP);
                        snprintf(val, sizeof(val), "%ds", g_seek_sec);
                        sico = "skip-forward";
                        break;
                    case 5:
                        lbl = TR_ID(STR_FONT);
                        sico = "type";
                        break;
                    case 6:
                        lbl = TR_ID(STR_RESCAN_LIBRARY);
                        sico = "refresh-cw";
                        break;
                    case 7:
                        lbl = TR_ID(STR_SYSTEM_SETTINGS);
                        sico = "sliders";
                        break;
                    case 8:
                        lbl = TR("Hold Mode", "홀드 모드");
                        snprintf(val, sizeof(val), "%s", g_hold_enabled ? TR("On", "켜짐") : TR("Off", "꺼짐"));
                        sico = "lock";
                        break;
                    case 9:
                        lbl = TR("Show Years", "연도 표시");
                        is_toggle = true; toggle_val = (g_show_years != 0);
                        sico = "calendar";
                        break;
                    case 10:
                        lbl = TR("Show Ratings", "별점 표시");
                        is_toggle = true; toggle_val = (g_show_ratings != 0);
                        sico = "heart";
                        break;
                }
            }
            if (g_screen == SCR_HOLD_SETTINGS) {
                switch (idx) {
                    case 0:
                        lbl = TR("Hold Mode (2x MENU)", "홀드 모드 (MENU 두 번)");
                        is_toggle = true; toggle_val = (g_hold_enabled != 0);
                        sico = "lock";
                        break;
                    case 1:
                        lbl = TR("Screen-Off Playback Keys", "화면 꺼짐 재생 키");
                        is_toggle = true; toggle_val = (g_screen_off_media_keys != 0);
                        sico = "play";
                        break;
                }
            }

            /* Classic 7G Settings rows (matches settings.png):
             * Bold black label at x+12, right-aligned blue value (#1F75D4, white when selected),
             * white chevron on submenu rows when selected, NO leading row icons. */
            (void)sico;
            uint32_t fg = is_danger ? COL_DANGER : (sel ? 0xFFFFFFFFU : 0xFF000000U);
            int val_w = 0;
            const char *val_str = NULL;
            if (is_toggle) {
                val_str = toggle_val ? TR("On", "켜짐") : TR("Off", "꺼짐");
            } else if (val[0]) {
                val_str = val;
            }
            if (val_str) {
                val_w = gfx_text_width(val_str, 25.5f, UI_FONT_SEMIBOLD);
                gfx_draw_text(x + w - 14 - val_w, y + (row_h - 25) / 2, val_str, 25.5f, UI_FONT_SEMIBOLD,
                              sel ? 0xFFFFFFFFU : 0xFF1F75D4U);
            } else if (sel) {
                gfx_draw_ipod_chevron(x + w - 20, y + (row_h - 17) / 2, 0xFFFFFFFFU);
            }
            gfx_draw_text_ellipsize(x + 12, y + 1,
                                    w - 30 - (val_w > 0 ? val_w + 12 : 16),
                                    lbl, 32.0f, UI_FONT_SEMIBOLD, fg);
        }
    }
    gfx_reset_clip();
    if (g_screen == SCR_SETUP_LANG) {
        /* Real iPod Classic 7G Language Setup right pane: faint multilingual greetings + bold Welcome */
        int rx = 240 + ox, rw = UI_W - 240, rx_c = rx + rw / 2;
        gfx_draw_text(rx + 22, 46, "Bienvenue", 30.0f, UI_FONT_REGULAR, 0x48FFFFFFU);
        gfx_draw_text(rx + 128, 102, "Hola", 32.0f, UI_FONT_REGULAR, 0x40FFFFFFU);
        gfx_draw_text(rx + 88, 256, "Willkommen", 28.0f, UI_FONT_REGULAR, 0x44FFFFFFU);
        const char *wtxt = (g_list_sel == 1) ? "환영합니다" : "Welcome";
        gfx_set_korean_font(g_list_sel == 1);
        int ww = gfx_text_width(wtxt, 40.0f, UI_FONT_SEMIBOLD);
        gfx_draw_text(rx_c - ww / 2, 166, wtxt, 40.0f, UI_FONT_SEMIBOLD, 0xFFFFFFFFU);
        gfx_draw_ipod_pane_shadow(rx);
    } else if (g_screen == SCR_MUSIC_MENU) {
        render_music_slideshow_pane(ox);
    } else if (g_screen == SCR_SETUP_LANG) {
        g_lang = (g_list_sel == 1) ? 1 : 0;
        gfx_set_korean_font(g_lang == 1);
        pear_set_korean(g_lang == 1);
        save_meui_prefs();
        mkdir("/mnt/sdcard/.pear", 0777);
        FILE *sf = fopen("/mnt/sdcard/.pear/setup_done", "w");
        if (sf) { fprintf(sf, "1\n"); fclose(sf); }
        if (g_nav_depth > 0) pop_screen();
        else push_screen(SCR_HOME);
    } else if (g_screen == SCR_EQ) {
        pear_render_eq_pane(ox, g_list_sel);
    } else if (g_screen == SCR_EXTRAS) {
        uint64_t sw_now = g_sw_accum_ms + (g_sw_running ? (now_ms() - g_sw_start_ms) : 0);
        pear_render_extras_pane(ox, g_list_sel, sw_now, g_sw_running);
    } else if (g_screen == SCR_SETTINGS) {
        /* Dual-pane Settings right pane: settings_logo + translated description */
        static const char * const k_hints_en[11] = {
            "View capacity, songs, battery and system info.",
            "Play songs in random order or in list order.",
            "Repeat the current song or all songs.",
            "Choose an equalizer preset.",
            "Set how long the screen stays on.",
            "Adjust the screen backlight brightness.",
            "Show battery percentage in the title bar.",
            "Show the clock in the title bar.",
            "Manage Bluetooth audio devices.",
            "Choose display language.",
            "Hold mode, music source, and system settings."
        };
        static const char * const k_hints_ko[11] = {
            "용량, 노래, 배터리 및 시스템 정보를 확인합니다.",
            "노래를 무작위 또는 순서대로 재생합니다.",
            "현재 노래 또는 전체 노래를 반복합니다.",
            "이퀄라이저 프리셋을 선택합니다.",
            "화면이 켜져 있는 시간을 설정합니다.",
            "화면 백라이트 밝기를 조절합니다.",
            "상단 바에 배터리 잔량을 표시합니다.",
            "상단 바에 시계를 표시합니다.",
            "블루투스 오디오 기기를 관리합니다.",
            "표시 언어를 선택합니다.",
            "홀드 모드, 음악 소스 및 시스템 설정."
        };
        int si = g_list_sel;
        if (si < 0) si = 0;
        if (si >= 11) si = 10;
        int rx = 240 + ox, rw = UI_W - 240, rx_c = rx + rw / 2;
        gfx_draw_bitmap("settings_logo", rx + (rw - 99) / 2, 72);
        const char *hint = TR(k_hints_en[si], k_hints_ko[si]);
        int hw = gfx_text_width(hint, 20.0f, UI_FONT_SEMIBOLD);
        int hx = (hw < rw - 24) ? (rx_c - hw / 2) : (rx + 12);
        gfx_draw_text_ellipsize(hx, 212, rw - 24, hint, 20.0f, UI_FONT_SEMIBOLD, 0xFFFFFFFFU);
        gfx_draw_ipod_pane_shadow(rx);
    } else {
        gfx_draw_scrollbar(UI_W - 6, top_y, list_h, g_list_scroll_anim, visible, total);
    }
    free(q_buf);
}

static void draw_np_segmented_selector(int ox, int by, const char *icon_name, int icon_frame, int icon_frames,
                                       const char * const opts[3], int active_idx)
{
    if (icon_frames > 1)
        gfx_draw_bitmap_frame(icon_name, 52 + ox, by + 2, icon_frame, icon_frames);
    else
        gfx_draw_bitmap(icon_name, 52 + ox, by + 2);

    int sx = 96 + ox, sy = by - 7, sw = 324, sh = 40;
    int seg_w = sw / 3;
    gfx_fill_round_rect(sx - 1, sy - 1, sw + 2, sh + 2, 7, 0xFFB0B6BEU);
    gfx_fill_vgrad(sx, sy, sw, sh, 0xFFE6E9EEU, 0xFFCFD5DDU);
    for (int i = 0; i < 3; i++) {
        int bx0 = sx + i * seg_w;
        if (i > 0) gfx_fill_rect(bx0, sy + 1, 1, sh - 2, 0xFFB8BEC6U);
        bool sel = (i == active_idx);
        if (sel)
            gfx_fill_vgrad(bx0 + 1, sy + 1, seg_w - 2, sh - 2, 0xFFFFFFFFU, 0xFFEDF0F4U);
        int tw = gfx_text_width(opts[i], 25.0f, UI_FONT_SEMIBOLD);
        gfx_draw_text(bx0 + (seg_w - tw) / 2, sy + 6, opts[i], 25.0f, UI_FONT_SEMIBOLD,
                      sel ? 0xFF1680DBU : 0xFF2C2F33U);
    }
}

static void draw_np_bottom_mode(const struct player_status *st, const struct ipod_track *tr, int mode, int ox)
{
    int by = 308;
    if (mode == 2) {
        int rating_10 = (tr->rating + 5) / 10;
        gfx_draw_ipod_stars((UI_W - 162) / 2 + ox, by - 6, rating_10, true);
    } else if (mode == 3) {
        static const char * const s_opts[3] = { "Off", "Songs", "Albums" };
        draw_np_segmented_selector(ox, by, "shuffle_icon", 0, 1, s_opts, (int)st->shuffle_mode);
    } else if (mode == 4) {
        static const char * const r_opts[3] = { "Off", "One", "All" };
        int r_sel = (st->repeat == REPEAT_ONE) ? 1 : ((st->repeat == REPEAT_ALL) ? 2 : 0);
        draw_np_segmented_selector(ox, by, "repeat_icon", (r_sel == 1) ? 1 : 0, 4, r_opts, r_sel);
    } else {
        /* Progress (0) or Scrubber (1) */
        int bx = 66 + ox, bw = 348;
        char t_cur[16], t_rem[16];
        format_mmss(st->pos_ms, t_cur, sizeof(t_cur));
        uint32_t rem_ms = (st->dur_ms > st->pos_ms) ? (st->dur_ms - st->pos_ms) : 0;
        char t_rem_raw[16];
        format_mmss(rem_ms, t_rem_raw, sizeof(t_rem_raw));
        snprintf(t_rem, sizeof(t_rem), "-%s", t_rem_raw);

        int cw = gfx_text_width(t_cur, 26.0f, UI_FONT_SEMIBOLD);
        gfx_draw_text(bx - 10 - cw, by - 4, t_cur, 26.0f, UI_FONT_SEMIBOLD, 0xFF000000U);

        float ratio = (st->dur_ms > 0) ? ((float)st->pos_ms / (float)st->dur_ms) : 0.0f;
        gfx_draw_ipod_np_bar(bx, by, bw, ratio, (mode == 1), true);

        gfx_draw_text(bx + bw + 10, by - 4, t_rem, 26.0f, UI_FONT_SEMIBOLD, 0xFF000000U);
    }
}

static void render_np_bottom_strip(const struct player_status *st, const struct ipod_track *tr, int ox)
{
    int by = 308;
    if (now_ms() < g_vol_hud_until_ms) {
        int bx = 66 + ox, bw = 348;
        gfx_draw_bitmap("volume_left", 36 + ox, by - 3);
        gfx_draw_ipod_np_bar(bx, by, bw, (float)st->volume_pct / 100.0f, false, true);
        gfx_draw_bitmap("volume_right", 422 + ox, by - 5);
        return;
    }
    uint64_t el = (g_np_bar_anim_ms > 0) ? (now_ms() - g_np_bar_anim_ms) : 9999ULL;
    if (el < 230ULL && !inni_a11y_reduce_motion()) {
        float t = (float)el / 230.0f;
        float inv = 1.0f - t;
        float ease = 1.0f - inv * inv * inv;
        int shift = (int)roundf(ease * (float)UI_W);
        gfx_set_clip_y(294, UI_H);
        draw_np_bottom_mode(st, tr, g_np_prev_mode, ox - shift);
        draw_np_bottom_mode(st, tr, g_np_view_mode, ox + UI_W - shift);
        gfx_reset_clip();
    } else {
        draw_np_bottom_mode(st, tr, g_np_view_mode, ox);
    }
}

/* =========================================================================
 * Now Playing Screen
 * ========================================================================= */
static void render_now_playing(const struct player_status *st, int ox)
{
    gfx_set_text_shadow(false);
    if (g_cf_to_np_active && !inni_a11y_reduce_motion()) {
        uint64_t el = now_ms() - g_cf_to_np_start_ms;
        if (el < 440ULL && st && st->has_track && st->track_idx >= 0 && st->track_idx < g_db.track_count) {
            const struct ipod_track *tr = &g_db.tracks[st->track_idx];
            const struct art_bitmap *art = album_art_get_for_track(tr);
            gfx_clear(0xFFFFFFFFU);
            draw_header(TR_ID(STR_NOW_PLAYING), "play", st);

            /* Simultaneous flip + glide from Cover Flow center (240, 158, 184) -> Now Playing (116, 152, 204) */
            float p = (float)el / 440.0f;
            if (p > 1.0f) p = 1.0f;
            float inv = 1.0f - p;
            float ease = 1.0f - inv * inv * inv;
            float cur_cx = 240.0f + (116.0f - 240.0f) * ease;
            float cur_cy = 158.0f + (152.0f - 158.0f) * ease;
            float cur_sz = 184.0f + (204.0f - 184.0f) * ease;

            if (p < 0.5f) {
                float back_t = 1.0f - p * 2.0f; /* 1 -> 0 */
                const struct ipod_group *alb = (g_cf_to_np_album_idx >= 0 && g_cf_to_np_album_idx < g_db.album_count)
                    ? &g_db.albums[g_cf_to_np_album_idx] : NULL;
                if (alb) {
                    int full_w = 384, cy = 38, ch = UI_H - cy, full_x = (UI_W - full_w) / 2;
                    int ox_shift = (int)roundf(cur_cx - 240.0f) + ox;
                    gfx_cf_back_begin();
                    render_cf_tracklist_card(full_x, cy, full_w, ch, alb, tr->artist);
                    gfx_cf_back_end_flip3d(full_x, cy, full_w, ch, back_t, ox_shift);
                }
            } else {
                float p2 = (p - 0.5f) * 2.0f; /* 0 -> 1 */
                float f_e = 1.0f - p2;        /* 1 -> 0 */
                float fscale = cosf(f_e * 1.5707963f);
                if (fscale < 0.03f) fscale = 0.03f;
                int cw = (int)roundf(cur_sz * fscale);
                int ch = (int)roundf(cur_sz);
                if (cw < 2) cw = 2;
                int dx = (int)roundf(cur_cx) - cw / 2 + ox;
                int dy = (int)roundf(cur_cy) - ch / 2;
                if (art) {
                    gfx_blit_rgb565_tilt_reflect_amt(dx, dy, cw, ch, art->rgb565, art->w, art->h, p2);
                } else {
                    gfx_draw_bitmap("note_pane", dx + (cw - 147) / 2, dy + (ch - 162) / 2);
                }
            }
            return;
        }
        g_cf_to_np_active = false;
    }
    if (inni_bt_is_receiver_mode()) {
        uint8_t rx_status = 0;
        uint32_t rx_pos = 0, rx_dur = 0;
        inni_bt_get_receiver_play_info(&rx_status, &rx_pos, &rx_dur);
        bool rx_conn = inni_bt_is_connected();
        bool rx_playing = (rx_status == 1 || rx_status == 3 || rx_status == 4);

        const char *hdr_title = TR_ID(STR_BT_RECEIVER);
        const char *hdr_ico = "bluetooth";
        if (rx_conn) {
            if (g_media_seek_fired && (g_media_held_btn == INNI_BTN_LEFT || g_media_held_btn == INNI_BTN_RIGHT)) {
                hdr_title = TR_ID(STR_SEEKING);
                hdr_ico = (g_media_held_btn == INNI_BTN_RIGHT) ? "chevron-right" : "chevron-left";
            } else if (rx_playing) {
                hdr_title = TR_ID(STR_PLAYING);
                hdr_ico = "play";
            } else {
                hdr_title = TR_ID(STR_PAUSED);
                hdr_ico = "pause";
            }
        }
        draw_header(hdr_title, hdr_ico, st);

        if (!rx_conn) {
            gfx_set_text_shadow(gfx_has_wallpaper() && g_bg_blur_anim < 0.5f);
            gfx_fill_round_rect((UI_W - 84) / 2 + ox, 98, 84, 84, 26, COL_SURFACE_HI);
            gfx_draw_icon("bluetooth", (UI_W - 44) / 2 + ox, 118, 44, COL_ACCENT);
            const char *msg = TR_ID(STR_BT_RECEIVER_WAITING);
            int mw = gfx_text_width(msg, 24.0f, UI_FONT_SEMIBOLD);
            gfx_draw_text((UI_W - mw) / 2 + ox, 200, msg, 24.0f, UI_FONT_SEMIBOLD, COL_TEXT);
            const char *hint = TR_ID(STR_BT_RECEIVER_HOLD_EXIT);
            int hw = gfx_text_width(hint, 19.5f, UI_FONT_REGULAR);
            gfx_draw_text((UI_W - hw) / 2 + ox, 238, hint, 19.5f, UI_FONT_REGULAR, COL_TEXT_MUTED);
            gfx_set_text_shadow(false);
            return;
        }

        char rx_title[128] = "", rx_artist[128] = "", rx_album[128] = "";
        inni_bt_get_receiver_metadata(rx_title, sizeof(rx_title),
                                    rx_artist, sizeof(rx_artist),
                                    rx_album, sizeof(rx_album));
        const char *dev_name = inni_bt_get_connected_name();
        if (!rx_title[0])
            snprintf(rx_title, sizeof(rx_title), "%s",
                     (dev_name && dev_name[0]) ? dev_name : TR_ID(STR_BT_RECEIVER));

        int ax = 26 + ox, ay = 94, asz = 168;
        const struct art_bitmap *art = album_art_get_for_file(INNI_BT_RECEIVER_ART_PATH,
                                                              inni_bt_receiver_art_generation());
        if (art) {
            gfx_blit_rgb565_squircle(ax, ay, asz, asz, 28, art->rgb565, art->w, art->h);
        } else {
            gfx_fill_round_rect(ax, ay, asz, asz, 32, COL_SURFACE_HI);
            gfx_draw_icon("bluetooth", ax + (asz - 64) / 2, ay + (asz - 64) / 2, 64, COL_ACCENT);
        }
        int tx = ax + asz + 16;
        int tw = (12 + ox + UI_W - 24) - 16 - tx;

        gfx_set_text_shadow(gfx_has_wallpaper() && g_bg_blur_anim < 0.5f);
        const char *src_lbl = (dev_name && dev_name[0]) ? dev_name : TR_ID(STR_BT_RECEIVER);
        gfx_draw_text_ellipsize(tx, 112, tw, src_lbl, 21.5f, UI_FONT_SEMIBOLD, COL_TEXT_MUTED);
        gfx_draw_text_ellipsize(tx, 144, tw, rx_title, 30.0f, UI_FONT_SEMIBOLD, COL_TEXT);
        if (rx_artist[0])
            gfx_draw_text_ellipsize(tx, 184, tw, rx_artist, 24.5f, UI_FONT_REGULAR, COL_TEXT_DIM);
        if (rx_album[0])
            gfx_draw_text_ellipsize(tx, 218, tw, rx_album, 21.5f, UI_FONT_REGULAR, COL_TEXT_MUTED);

        int bx = 26 + ox, by = 294, bw = UI_W - 52, bh = 18;
        if (now_ms() < g_vol_hud_until_ms) {
            gfx_fill_round_rect(bx, by, bw, bh, 9, COL_SURFACE_HI);
            int vw = (bw * st->volume_pct) / 100;
            uint32_t vcol = (st->volume_pct > SAFE_VOL_LIMIT) ? COL_DANGER : COL_SUCCESS;
            if (vw > 0) gfx_fill_round_rect(bx, by, vw < 18 ? 18 : vw, bh, 9, vcol);
            char vstr[32];
            snprintf(vstr, sizeof(vstr), "%s %d%%", TR_ID(STR_VOLUME), st->volume_pct);
            gfx_draw_icon("volume-2", bx, by + 24, 24, vcol);
            gfx_draw_text(bx + 30, by + 23, vstr, 22.5f, UI_FONT_SEMIBOLD, COL_TEXT);
        } else if (rx_dur > 0) {
            if (rx_pos > rx_dur) rx_pos = rx_dur;
            gfx_fill_round_rect(bx, by, bw, bh, 9, COL_SURFACE_HI);
            int fill_w = (int)(((uint64_t)rx_pos * (uint64_t)bw) / rx_dur);
            if (fill_w > bw) fill_w = bw;
            if (fill_w > 0) gfx_fill_round_rect(bx, by, fill_w < 18 ? 18 : fill_w, bh, 9, COL_ACCENT);

            char t_cur[16], t_rem[16], rem_lbl[20];
            format_mmss(rx_pos, t_cur, sizeof(t_cur));
            uint32_t rem = (rx_dur > rx_pos) ? (rx_dur - rx_pos) : 0;
            format_mmss(rem, t_rem, sizeof(t_rem));
            snprintf(rem_lbl, sizeof(rem_lbl), "-%s", t_rem);

            gfx_draw_text(bx, by + 24, t_cur, 22.5f, UI_FONT_SEMIBOLD, COL_TEXT);
            int rw = gfx_text_width(rem_lbl, 22.5f, UI_FONT_SEMIBOLD);
            gfx_draw_text(bx + bw - rw, by + 24, rem_lbl, 22.5f, UI_FONT_SEMIBOLD, COL_TEXT_DIM);
        } else {
            const char *hint = TR_ID(STR_BT_RECEIVER_HOLD_EXIT);
            int hw = gfx_text_width(hint, 19.5f, UI_FONT_REGULAR);
            gfx_draw_text((UI_W - hw) / 2 + ox, by + 18, hint, 19.5f, UI_FONT_REGULAR, COL_TEXT_MUTED);
        }
        gfx_set_text_shadow(false);
        return;
    }

    const char *hdr_title = TR_ID(STR_NOW_PLAYING);
    const char *hdr_ico = active_status_icon(st);
    draw_header(hdr_title, hdr_ico, st);

    if (!st->has_track || st->track_idx < 0 || st->track_idx >= g_db.track_count) {
        gfx_set_text_shadow(gfx_has_wallpaper() && g_bg_blur_anim < 0.5f);
        const char *msg = TR_ID(STR_PICK_A_SONG_TO_START_LISTENING);
        int mw = gfx_text_width(msg, 24.0f, UI_FONT_SEMIBOLD);
        gfx_draw_text((UI_W - mw) / 2 + ox, 158, msg, 24.0f, UI_FONT_SEMIBOLD, COL_TEXT_DIM);
        gfx_set_text_shadow(false);
        return;
    }

    const struct ipod_track *tr = &g_db.tracks[st->track_idx];
    if (g_show_lyrics) {
        lyrics_load_for_file(&g_lyrics, st->track_idx, tr->fs_path);
        gfx_set_text_shadow(gfx_has_wallpaper() && g_bg_blur_anim < 0.5f);

        int lx = 26 + ox, lw = UI_W - 52;
        gfx_draw_text_ellipsize(lx, 74, lw, tr->title, 20.5f, UI_FONT_SEMIBOLD, COL_TEXT_MUTED);

        if (g_lyrics.count <= 0) {
            const char *msg = TR("No lyrics found", "가사가 없습니다");
            gfx_draw_text(lx, 168, msg, 24.0f, UI_FONT_SEMIBOLD, COL_TEXT_DIM);
        } else {
            static float s_lyrics_anim = 0.0f;
            static int   s_lyrics_track = -1;
            int cur = lyrics_active_index(&g_lyrics, lyrics_sync_pos_ms(st), st->dur_ms);
            if (s_lyrics_track != st->track_idx || inni_a11y_reduce_motion()) {
                s_lyrics_track = st->track_idx;
                s_lyrics_anim = (float)cur;
            } else {
                float diff = (float)cur - s_lyrics_anim;
                if (fabsf(diff) < 0.01f) s_lyrics_anim = (float)cur;
                else s_lyrics_anim += diff * 0.22f;
            }
            int first_i = (int)floorf(s_lyrics_anim) - 2;
            int last_i  = (int)ceilf(s_lyrics_anim) + 3;
            if (first_i < 0) first_i = 0;
            if (last_i >= g_lyrics.count) last_i = g_lyrics.count - 1;
            gfx_set_clip_y(98, 274);
            for (int idx = first_i; idx <= last_i; idx++) {
                const char *line = g_lyrics.lines[idx].text;
                if (!line || !line[0]) line = " • • • ";
                float delta = (float)idx - s_lyrics_anim;
                float dist = fabsf(delta);
                int y = 148 + (int)roundf(delta * 42.0f);
                if (y < 68 || y > 274) continue;
                bool active = (dist < 0.35f);
                int weight = active ? UI_FONT_SEMIBOLD : UI_FONT_REGULAR;
                uint32_t base = active ? COL_ACCENT : COL_TEXT;
                uint32_t a8 = active ? 255U : 128U;
                uint32_t col = (base & 0x00FFFFFFU) | (a8 << 24);
                gfx_draw_text_ellipsize(lx, y, lw, line, 26.5f, weight, col);
            }
            gfx_reset_clip();
        }
    } else {
        /* Exact Apple iPod Classic 7G Now Playing */
        const struct art_bitmap *art = album_art_get_for_track(tr);
        int ax = 14 + ox, ay = 50, aw = 204, ah = 204;
        if (art) {
            gfx_blit_rgb565_tilt_reflect(ax, ay, aw, ah, art->rgb565, art->w, art->h);
        } else {
            gfx_draw_bitmap("note_pane", ax + (aw - 147) / 2, ay + (ah - 162) / 2);
        }

        /* Top-right Repeat & Shuffle bitmap signs (#313031) directly under the 30px title bar */
        int mode_y = 38;
        if (st->repeat != REPEAT_OFF) {
            gfx_draw_bitmap_frame("repeat_icon", 436 + ox, mode_y, st->repeat == REPEAT_ONE ? 1 : 0, 4);
            if (st->shuffle)
                gfx_draw_bitmap("shuffle_icon", 402 + ox, mode_y);
        } else if (st->shuffle) {
            gfx_draw_bitmap("shuffle_icon", 442 + ox, mode_y);
        }

        /* Metadata column */
        int tx = 240 + ox, tw = 226;
        gfx_set_text_shadow(false);
        gfx_draw_text_ellipsize(tx, 94, tw, tr->title, 34.0f, UI_FONT_SEMIBOLD, 0xFF000000U);
        gfx_draw_text_ellipsize(tx, 130, tw, tr->artist[0] ? tr->artist : TR("Unknown Artist", "알 수 없는 아티스트"), 28.0f, UI_FONT_SEMIBOLD, 0xFF393C39U);
        gfx_draw_text_ellipsize(tx, 158, tw, tr->album[0] ? tr->album : TR("Unknown Album", "알 수 없는 앨범"), 28.0f, UI_FONT_SEMIBOLD, 0xFF393C39U);

        /* Small rating stars bitmap (#525552) beside cover */
        int rating_10 = (tr->rating + 5) / 10; /* 0..10 half-stars */
        if (rating_10 > 0)
            gfx_draw_ipod_stars(tx, 188, rating_10, false);

        char cnt[40];
        if (g_lang == 1)
            snprintf(cnt, sizeof(cnt), "%d 중 %d", st->queue_len, st->queue_pos + 1);
        else
            snprintf(cnt, sizeof(cnt), "%d of %d", st->queue_pos + 1, st->queue_len);
        gfx_draw_text(tx, 210, cnt, 26.0f, UI_FONT_SEMIBOLD, 0xFF393C39U);

        if (st->ab_state > 0)
            gfx_draw_text(tx, 240, (st->ab_state == 1) ? "A- Loop" : "A-B Loop", 20.0f, UI_FONT_SEMIBOLD, 0xFF3186D6U);
    }

    /* Classic 7G Bottom Strip (y = 308): 230ms left-push between Progress / Scrubber / Rating / Shuffle / Repeat */
    render_np_bottom_strip(st, tr, ox);
    gfx_set_text_shadow(false);
}

/* =========================================================================
 * Modals & Full Frame Renderer
 * ========================================================================= */
static void render_vol_warn_modal(float anim)
{
    gfx_reset_clip();
    gfx_set_text_shadow(false);

    float ease = 1.0f - (1.0f - anim) * (1.0f - anim) * (1.0f - anim);
    int y_off = inni_a11y_reduce_motion() ? 0 : (int)roundf((1.0f - ease) * 28.0f);
    int mw = 440, mh = 256;
    int mx = (UI_W - mw) / 2, my = (UI_H - mh) / 2 + y_off;
    gfx_fill_round_rect(mx, my, mw, mh, 34, COL_MODAL_BG);

    gfx_fill_round_rect(mx + 20, my + 18, 52, 52, 18, COL_DANGER);
    gfx_draw_icon("volume-2", mx + 32, my + 30, 28, 0xFFFFFFFFU);

    gfx_draw_text_ellipsize(mx + 84, my + 20, mw - 104,
                            TR_ID(STR_HIGH_VOLUME_WARNING),
                            26.0f, UI_FONT_SEMIBOLD, COL_DANGER);
    gfx_draw_text_ellipsize(mx + 84, my + 52, mw - 104,
                            TR_ID(STR_ABOVE_60_DB_SAFE_LIMIT),
                            21.0f, UI_FONT_REGULAR, COL_TEXT_DIM);

    gfx_draw_text_ellipsize(mx + 22, my + 92, mw - 44,
                            TR_ID(STR_LISTENING_AT_HIGH_VOLUME_MAY_HARM_YOUR),
                            22.0f, UI_FONT_REGULAR, COL_TEXT);
    gfx_draw_text_ellipsize(mx + 22, my + 122, mw - 44,
                            TR_ID(STR_HEARING_RAISE_VOLUME_ANYWAY),
                            22.0f, UI_FONT_REGULAR, COL_TEXT);

    int bw = (mw - 56) / 2, bh = 56;
    int by = my + mh - bh - 20;
    int bx0 = mx + 20, bx1 = bx0 + bw + 16;

    uint32_t mbg = COL_MODAL_BG;
    int m_luma = (((mbg >> 16) & 0xFF) * 299 + ((mbg >> 8) & 0xFF) * 587 + (mbg & 0xFF) * 114) / 1000;
    uint32_t unsel_pill = (m_luma < 128) ? 0x22FFFFFFU : 0x16000000U;
    uint32_t unsel_text = (m_luma < 128) ? 0xFFE8EEF8U : 0xFF1A1F2BU;

    gfx_fill_round_rect(bx0, by, bw, bh, bh / 2, g_vol_warn_sel == 0 ? COL_SEL_BG : unsel_pill);
    if (g_vol_warn_sel == 0) gfx_stroke_round_rect(bx0, by, bw, bh, bh / 2, 2, COL_BORDER_HI);
    const char *no_lbl = TR_ID(STR_NO);
    int nw = gfx_text_width(no_lbl, 24.0f, UI_FONT_SEMIBOLD);
    gfx_draw_text(bx0 + (bw - nw) / 2, by + 14, no_lbl, 24.0f, UI_FONT_SEMIBOLD,
                  g_vol_warn_sel == 0 ? COL_SEL_TEXT : unsel_text);

    gfx_fill_round_rect(bx1, by, bw, bh, bh / 2, g_vol_warn_sel == 1 ? COL_DANGER : unsel_pill);
    if (g_vol_warn_sel == 1) gfx_stroke_round_rect(bx1, by, bw, bh, bh / 2, 2, COL_BORDER_HI);
    const char *yes_lbl = TR_ID(STR_YES);
    int yw = gfx_text_width(yes_lbl, 24.0f, UI_FONT_SEMIBOLD);
    gfx_draw_text(bx1 + (bw - yw) / 2, by + 14, yes_lbl, 24.0f, UI_FONT_SEMIBOLD,
                  g_vol_warn_sel == 1 ? 0xFFFFFFFFU : unsel_text);
}

static int dd_option_count(enum meui_dd_kind kind)
{
    switch (kind) {
        case DD_REPEAT:    return 3;
        case DD_LANG:      return 2;
        case DD_SOURCE:    return 2;
        case DD_TIMEOUT:   return 5;
        case DD_VOL_STEP:  return 4;
        case DD_SEEK_STEP: return 4;
    }
    return 0;
}

static int dd_current_index(enum meui_dd_kind kind, const struct player_status *st)
{
    switch (kind) {
        case DD_REPEAT:
            if (!st) return 0;
            return (st->repeat == REPEAT_ONE) ? 1 : (st->repeat == REPEAT_ALL ? 2 : 0);
        case DD_LANG:
            return g_lang ? 1 : 0;
        case DD_SOURCE:
            return g_use_ipod_db ? 0 : 1;
        case DD_TIMEOUT: {
            static const int ts[5] = { 15, 30, 60, 120, 0 };
            for (int i = 0; i < 5; i++) if (ts[i] == g_screen_timeout_sec) return i;
            return 1;
        }
        case DD_VOL_STEP: {
            static const int vs[4] = { 1, 2, 5, 10 };
            for (int i = 0; i < 4; i++) if (vs[i] == g_vol_step) return i;
            return 2;
        }
        case DD_SEEK_STEP: {
            static const int ss[4] = { 5, 10, 15, 30 };
            for (int i = 0; i < 4; i++) if (ss[i] == g_seek_sec) return i;
            return 1;
        }
    }
    return 0;
}

static void dd_format_option(enum meui_dd_kind kind, int idx, char *buf, size_t len)
{
    switch (kind) {
        case DD_REPEAT:
            snprintf(buf, len, "%s",
                     idx == 1 ? TR_ID(STR_ONE) : (idx == 2 ? TR_ID(STR_ALL) : TR_ID(STR_OFF)));
            break;
        case DD_LANG:
            snprintf(buf, len, "%s", idx == 1 ? "한국어" : "English");
            break;
        case DD_SOURCE:
            snprintf(buf, len, "%s", idx == 0 ? "iPod DB" : TR_ID(STR_FILES));
            break;
        case DD_TIMEOUT: {
            static const int ts[5] = { 15, 30, 60, 120, 0 };
            if (ts[idx] == 0) snprintf(buf, len, "%s", TR_ID(STR_NEVER));
            else snprintf(buf, len, "%ds", ts[idx]);
            break;
        }
        case DD_VOL_STEP: {
            static const int vs[4] = { 1, 2, 5, 10 };
            snprintf(buf, len, "%d%%", vs[idx]);
            break;
        }
        case DD_SEEK_STEP: {
            static const int ss[4] = { 5, 10, 15, 30 };
            snprintf(buf, len, "%ds", ss[idx]);
            break;
        }
    }
}

static void open_dropdown(enum meui_dd_kind kind, const struct player_status *st)
{
    g_dd_kind = kind;
    g_dd_sel = dd_current_index(kind, st);
    g_dd_open = true;
}

static void apply_dropdown_selection(void)
{
    int idx = g_dd_sel;
    g_dd_open = false;
    switch (g_dd_kind) {
        case DD_REPEAT: {
            enum repeat_mode rm = (idx == 1) ? REPEAT_ONE : (idx == 2 ? REPEAT_ALL : REPEAT_OFF);
            player_set_repeat(rm);
            break;
        }
        case DD_LANG:
            g_lang = (idx == 1) ? 1 : 0;
            gfx_set_korean_font(g_lang == 1);
            pear_set_korean(g_lang == 1);
            save_meui_prefs();
            break;
        case DD_SOURCE: {
            int next_db = (idx == 0) ? 1 : 0;
            if (next_db != g_use_ipod_db) {
                g_use_ipod_db = next_db;
                inni_usb_set_ipod_mode(g_use_ipod_db != 0);
                save_meui_prefs();
                reload_library();
                show_toast(g_use_ipod_db ? TR_ID(STR_SWITCHED_TO_IPOD_DB)
                                         : TR_ID(STR_SWITCHED_TO_FILES), 1200);
            }
            break;
        }
        case DD_TIMEOUT: {
            static const int ts[5] = { 15, 30, 60, 120, 0 };
            if (idx >= 0 && idx < 5) { g_screen_timeout_sec = ts[idx]; save_meui_prefs(); }
            break;
        }
        case DD_VOL_STEP: {
            static const int vs[4] = { 1, 2, 5, 10 };
            if (idx >= 0 && idx < 4) { g_vol_step = vs[idx]; save_meui_prefs(); }
            break;
        }
        case DD_SEEK_STEP: {
            static const int ss[4] = { 5, 10, 15, 30 };
            if (idx >= 0 && idx < 4) { g_seek_sec = ss[idx]; save_meui_prefs(); }
            break;
        }
    }
}

static void render_settings_modals(const struct player_status *st, int kind, float anim)
{
    (void)anim;
    gfx_reset_clip();
    gfx_set_text_shadow(false);
    if (kind == 4) {
        /* Authentic Apple iPod Classic 7G full-screen Brightness screen */
        gfx_fill_vgrad(0, 0, UI_W, UI_H, 0xFF425264U, 0xFF1C242EU);
        gfx_fill_vgrad(0, 0, UI_W, 29, 0xFF5A6878U, 0xFF28323EU);
        gfx_fill_rect(0, 29, UI_W, 1, 0xFF141A22U);
        gfx_draw_text(10, 4, TR_ID(STR_BRIGHTNESS), 21.0f, UI_FONT_SEMIBOLD, 0xFFFFFFFFU);
        gfx_draw_battery_icon_mono(UI_W - 46, 5, g_cached_bat_pct, g_cached_bat_chg, 0xFFFFFFFFU);

        char vbuf[24];
        snprintf(vbuf, sizeof(vbuf), "%d%%", g_brightness);
        int vw = gfx_text_width(vbuf, 32.0f, UI_FONT_SEMIBOLD);
        gfx_draw_text((UI_W - vw) / 2, 118, vbuf, 32.0f, UI_FONT_SEMIBOLD, 0xFFFFFFFFU);

        /* Recessed Classic 7G glossy Aqua bar centered */
        gfx_fill_round_rect(48, 168, UI_W - 96, 68, 12, 0x33000000U);
        gfx_draw_ipod_np_bar((UI_W - 318) / 2, 184, 318, g_slider_anim_ratio, false, false);
    }

    if (kind == 5) {
        /* Authentic Apple iPod Classic 7G full-screen white option list (ZERO MeUI modals) */
        const char *title = TR_ID(STR_REPEAT);
        if (g_dd_kind == DD_LANG) title = TR_ID(STR_LANGUAGE);
        else if (g_dd_kind == DD_SOURCE) title = TR_ID(STR_MUSIC_SOURCE);
        else if (g_dd_kind == DD_TIMEOUT) title = TR_ID(STR_SCREEN_TIMEOUT);
        else if (g_dd_kind == DD_VOL_STEP) title = TR_ID(STR_VOLUME_STEP);
        else if (g_dd_kind == DD_SEEK_STEP) title = TR_ID(STR_SEEK_STEP);

        gfx_clear(0xFFFFFFFFU);
        draw_header(title, NULL, st);

        int n = dd_option_count(g_dd_kind);
        int cur = dd_current_index(g_dd_kind, st);
        int rh = 33, vis = 10, top_y = 30;
        int scroll = 0;
        if (g_dd_sel >= vis) scroll = g_dd_sel - vis + 1;
        if (scroll > n - vis) scroll = n - vis;
        if (scroll < 0) scroll = 0;

        for (int i = 0; i < n && i < vis; i++) {
            int oi = scroll + i;
            int ry = top_y + i * rh;
            bool sel = (oi == g_dd_sel);
            if (sel) draw_ipod_sel_bar(0, ry, UI_W, rh);
            char lbl[48];
            dd_format_option(g_dd_kind, oi, lbl, sizeof(lbl));
            gfx_draw_text_ellipsize(12, ry + 2, UI_W - 48, lbl,
                                    28.0f, UI_FONT_SEMIBOLD, sel ? 0xFFFFFFFFU : 0xFF000000U);
            if (oi == cur)
                gfx_draw_bitmap(sel ? "check_white" : "check_blue", UI_W - 30, ry + 7);
        }
    }
}

static void render_context_menu(const struct player_status *st, float anim)
{
    (void)anim;
    if (g_ctx_track_idx < 0 || g_ctx_track_idx >= g_db.track_count) return;
    const struct ipod_track *tr = &g_db.tracks[g_ctx_track_idx];
    int n_items = ctx_item_count();

    /* Classic 7G full-screen song menu (matches song-menu.png) */
    gfx_reset_clip();
    gfx_set_text_shadow(false);
    gfx_clear(0xFFFFFFFFU);
    draw_header(tr->title[0] ? tr->title : "Options", active_status_icon(st), st);

    int rh = 33, visible = 10;
    int top_y = 30;
    if (g_ctx_sel < g_ctx_scroll) g_ctx_scroll = g_ctx_sel;
    if (g_ctx_sel >= g_ctx_scroll + visible) g_ctx_scroll = g_ctx_sel - visible + 1;
    if (g_ctx_scroll < 0) g_ctx_scroll = 0;
    int max_sc = n_items - visible;
    if (max_sc < 0) max_sc = 0;
    if (g_ctx_scroll > max_sc) g_ctx_scroll = max_sc;

    char shuf_en[32], shuf_ko[32], rep_en[32], rep_ko[32];
    bool shuf = st ? st->shuffle : false;
    enum repeat_mode rep = st ? st->repeat : REPEAT_ALL;
    snprintf(shuf_en, sizeof(shuf_en), "Shuffle: %s", shuf ? "ON" : "OFF");
    snprintf(shuf_ko, sizeof(shuf_ko), "%s: %s", STR_CTX_SHUFFLE_KO, shuf ? STR_CTX_ON_KO : STR_CTX_OFF_KO);
    const char *rn_en = (rep == REPEAT_OFF) ? "Off" : (rep == REPEAT_ONE) ? "One" : "All";
    const char *rn_ko = (rep == REPEAT_OFF) ? STR_CTX_REPEAT_OFF_KO : (rep == REPEAT_ONE) ? STR_CTX_REPEAT_ONE_KO : STR_CTX_REPEAT_ALL_KO;
    snprintf(rep_en, sizeof(rep_en), "Repeat: %s", rn_en);
    snprintf(rep_ko, sizeof(rep_ko), "%s: %s", STR_CTX_REPEAT_KO, rn_ko);

    char rate_en[32], rate_ko[32];
    int cur_stars = (tr->rating + 10) / 20;
    if (cur_stars < 0) cur_stars = 0;
    if (cur_stars > 5) cur_stars = 5;
    if (cur_stars > 0) {
        snprintf(rate_en, sizeof(rate_en), "Rating: %d / 5", cur_stars);
        snprintf(rate_ko, sizeof(rate_ko), "별점: %d / 5", cur_stars);
    } else {
        snprintf(rate_en, sizeof(rate_en), "Rating: None");
        snprintf(rate_ko, sizeof(rate_ko), "별점: 없음");
    }

    char lyr_en[32], lyr_ko[32], ab_en[40], ab_ko[48];
    snprintf(lyr_en, sizeof(lyr_en), "Lyrics: %s", g_show_lyrics ? "ON" : "OFF");
    snprintf(lyr_ko, sizeof(lyr_ko), "가사: %s", g_show_lyrics ? STR_CTX_ON_KO : STR_CTX_OFF_KO);
    int ab_st = st ? st->ab_state : 0;
    if (ab_st == 0) {
        snprintf(ab_en, sizeof(ab_en), "A-B Loop: Set A");
        snprintf(ab_ko, sizeof(ab_ko), "구간 반복: A 지정");
    } else if (ab_st == 1) {
        snprintf(ab_en, sizeof(ab_en), "A-B Loop: Set B");
        snprintf(ab_ko, sizeof(ab_ko), "구간 반복: B 지정");
    } else {
        snprintf(ab_en, sizeof(ab_en), "A-B Loop: Clear");
        snprintf(ab_ko, sizeof(ab_ko), "구간 반복: 해제");
    }

    const char *labels_en[11] = {
        "Play Next", "Add to Queue", "View Queue", "Add to Playlist...",
        rate_en, "Go to Album", "Go to Artist", shuf_en, rep_en, lyr_en, ab_en
    };
    const char *labels_ko[11] = {
        STR_CTX_PLAY_NEXT_KO, STR_CTX_ADD_QUEUE_KO, STR_CTX_VIEW_QUEUE_KO, STR_CTX_ADD_PL_KO,
        rate_ko, STR_CTX_GOTO_ALBUM_KO, "아티스트로 이동", shuf_ko, rep_ko, lyr_ko, ab_ko
    };
    const char *q_en[6] = {
        "Remove from Queue", "Move Up", "Move Down", "Play Now",
        rate_en, "Clear Queue"
    };
    const char *q_ko[6] = {
        STR_CTX_REM_QUEUE_KO, STR_CTX_MOVE_UP_KO, STR_CTX_MOVE_DOWN_KO, STR_CTX_PLAY_NOW_KO,
        rate_ko, STR_CTX_CLEAR_QUEUE_KO
    };
    const char **use_en = g_ctx_from_queue ? q_en : labels_en;
    const char **use_ko = g_ctx_from_queue ? q_ko : labels_ko;

    int list_h = visible * rh;
    int rw = (n_items > visible) ? (UI_W - 14) : UI_W;
    gfx_set_clip_y(top_y, top_y + list_h);
    for (int i = 0; i < n_items; i++) {
        int y = top_y + (int)roundf(((float)i - g_ctx_scroll_anim) * (float)rh);
        if (y + rh <= top_y || y >= top_y + list_h) continue;
        bool sel = (i == g_ctx_sel);
        if (sel)
            draw_ipod_sel_bar(0, y, rw, rh);
        uint32_t fg = sel ? 0xFFFFFFFFU : 0xFF000000U;
        gfx_draw_text_ellipsize(12, y + 2, rw - 28, TR(use_en[i], use_ko[i]),
                                28.0f, UI_FONT_SEMIBOLD, fg);
    }
    gfx_reset_clip();
    if (n_items > visible)
        gfx_draw_scrollbar(UI_W - 6, top_y + 2, list_h - 4, g_ctx_scroll_anim, visible, n_items);
}

static void render_toast(void)
{
    uint64_t now = now_ms();
    if (!g_toast[0] || now >= g_toast_until_ms) return;
    gfx_reset_clip();
    gfx_set_text_shadow(false);

    uint64_t el = now - g_toast_start_ms;
    uint64_t total = (uint64_t)g_toast_dur_ms;
    float t = 1.0f;
    if (el < 180ULL) t = (float)el / 180.0f;
    else if (total > 180ULL && el > total - 180ULL) t = (float)(total - el) / 180.0f;
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    float ease = 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t);

    int tw = gfx_text_width(g_toast, 23.0f, UI_FONT_SEMIBOLD);
    int pw = tw + 44;
    if (pw > UI_W - 24) pw = UI_W - 24;
    int px = (UI_W - pw) / 2;
    int slide = inni_a11y_reduce_motion() ? 0 : (int)roundf((1.0f - ease) * 32.0f);
    int py = UI_H - 60 + slide;
    uint32_t bg = (COL_MODAL_BG & 0x00FFFFFFU) | ((uint32_t)roundf(ease * 245.0f) << 24);
    uint32_t fg = (COL_TEXT & 0x00FFFFFFU) | ((uint32_t)roundf(ease * 255.0f) << 24);
    gfx_fill_round_rect(px, py, pw, 48, 24, bg);
    gfx_draw_text_ellipsize(px + 22, py + 11, pw - 44, g_toast, 23.0f, UI_FONT_SEMIBOLD, fg);
}

static bool ci_contains(const char *hay, const char *needle)
{
    if (!needle || !*needle) return true;
    if (!hay || !*hay) return false;
    size_t nlen = strlen(needle);
    for (const char *p = hay; *p; p++) {
        size_t k = 0;
        while (k < nlen && p[k]) {
            char a = p[k], b = needle[k];
            if (a >= 'A' && a <= 'Z') a += 32;
            if (b >= 'A' && b <= 'Z') b += 32;
            if (a != b) break;
            k++;
        }
        if (k == nlen) return true;
    }
    return false;
}

static void execute_search_query(void)
{
    hime_commit(&g_search_ime, g_search_buf);
    g_search_len = (int)strlen(g_search_buf);
    if (g_search_len == 0) {
        show_toast(TR_ID(STR_TYPE_A_SEARCH_TERM), 1100);
        return;
    }
    reset_filter_list();
    g_filter_is_search = true;
    for (int i = 0; i < g_db.track_count; i++) {
        if (ci_contains(g_db.tracks[i].title, g_search_buf) ||
            ci_contains(g_db.tracks[i].artist, g_search_buf) ||
            ci_contains(g_db.tracks[i].album, g_search_buf)) {
            push_filter_index(i);
        }
    }
    if (g_filter_count == 0) {
        show_toast(TR_ID(STR_NO_MATCHES_FOUND), 1200);
        return;
    }
    snprintf(g_filter_title, sizeof(g_filter_title), TR("Search Results: %d", "검색 결과: %d"), g_filter_count);
    push_screen(SCR_FILTERED_SONGS);
}

static void meui_osk_draw_key(int x, int y, int w, int h, bool sel,
                              const char *lbl, const char *icon, uint32_t icon_col)
{
    uint32_t bg = sel ? COL_SEL_BG : COL_KEY_BG;
    gfx_fill_round_rect(x, y, w, h, 10, bg);
    if (sel)
        gfx_stroke_round_rect(x, y, w, h, 10, 3, COL_BORDER_HI);
    if (icon) {
        gfx_draw_icon(icon, x + (w - 20) / 2, y + (h - 20) / 2, 20,
                      sel ? COL_SEL_TEXT : icon_col);
    } else if (lbl && lbl[0]) {
        float fsz = (strlen(lbl) > 2) ? 18.0f : 25.0f;
        int tw = gfx_text_width(lbl, fsz, UI_FONT_REGULAR);
        int ty = y + ((fsz < 20.0f) ? 11 : 7);
        gfx_draw_text(x + (w - tw) / 2, ty, lbl, fsz, UI_FONT_REGULAR,
                      sel ? COL_SEL_TEXT : COL_TEXT);
    }
}

static int meui_search_row_len(int row)
{
    struct inni_kbd_config kcfg;
    inni_kbd_get(&kcfg);
    int n = 0;
    if (row == 0 || row == 1) {
        inni_kbd_row_keys_lang(kcfg.layout, g_search_lang, g_search_page, g_search_shift, row, &n);
        return n;
    }
    if (row == 2) {
        inni_kbd_row_keys_lang(kcfg.layout, g_search_lang, g_search_page, g_search_shift, 2, &n);
        return n + 2;
    }
    return (inni_kbd_enabled_count(kcfg.enabled_langs_mask) > 1) ? 6 : 5;
}

static void meui_draw_wrapped_text(int tx, int y0, int line0_w, int full_w,
                                   const char *buf, int len, int cursor,
                                   const char *placeholder)
{
    if (len <= 0) {
        gfx_draw_text(tx, y0, placeholder, 25.0f, UI_FONT_REGULAR, COL_TEXT_MUTED);
        gfx_fill_rect(tx, y0, 2, 28, COL_TEXT);
        return;
    }

    int line_start[32], line_end[32];
    int nlines = 0;
    int pos = 0;
    while (pos < len && nlines < 32) {
        int max_w = (nlines == 0) ? line0_w : full_w;
        int ls = pos, le = pos, cur_w = 0;
        while (pos < len) {
            int next = pos + 1;
            while (next < len && ((unsigned char)buf[next] & 0xC0) == 0x80) next++;
            char ch[8];
            int cl = next - pos;
            if (cl > 7) cl = 7;
            memcpy(ch, buf + pos, (size_t)cl);
            ch[cl] = '\0';
            int cw = gfx_text_width(ch, 25.0f, UI_FONT_REGULAR);
            if (cur_w + cw > max_w && le > ls) break;
            cur_w += cw;
            pos = next;
            le = pos;
        }
        if (le == ls) {
            int next = pos + 1;
            while (next < len && ((unsigned char)buf[next] & 0xC0) == 0x80) next++;
            le = pos = next;
        }
        line_start[nlines] = ls;
        line_end[nlines] = le;
        nlines++;
    }

    int cur_line = nlines - 1;
    for (int i = 0; i < nlines; i++) {
        if (cursor <= line_end[i]) { cur_line = i; break; }
    }
    int vis_start = (cur_line >= 3) ? (cur_line - 2) : 0;
    static const int k_line_y[3] = { 20, 56, 90 };

    for (int vr = 0; vr < 3; vr++) {
        int li = vis_start + vr;
        if (li >= nlines) break;
        char lbuf[128];
        int ll = line_end[li] - line_start[li];
        if (ll >= (int)sizeof(lbuf)) ll = (int)sizeof(lbuf) - 1;
        memcpy(lbuf, buf + line_start[li], (size_t)ll);
        lbuf[ll] = '\0';
        gfx_draw_text(tx, k_line_y[vr], lbuf, 25.0f, UI_FONT_REGULAR, COL_TEXT);

        if (li == cur_line) {
            int c_off = cursor - line_start[li];
            if (c_off < 0) c_off = 0;
            if (c_off > ll) c_off = ll;
            lbuf[c_off] = '\0';
            int cx = gfx_text_width(lbuf, 25.0f, UI_FONT_REGULAR);
            gfx_fill_rect(tx + cx + 1, k_line_y[vr], 2, 28, COL_TEXT);
        }
    }
}

static void render_search_screen(const struct player_status *st, int ox)
{
    gfx_set_text_shadow(false);
    gfx_fill_rect(ox, 0, UI_W, UI_H, 0xFFFFFFFFU);

    /* Count live matching results for header title ("Search Results: N") */
    int match_cnt = 0;
    if (g_search_len > 0) {
        for (int i = 0; i < g_db.track_count; i++) {
            const struct ipod_track *tr = &g_db.tracks[i];
            if ((tr->title && strcasestr(tr->title, g_search_buf)) ||
                (tr->artist && strcasestr(tr->artist, g_search_buf)) ||
                (tr->album && strcasestr(tr->album, g_search_buf))) {
                match_cnt++;
            }
        }
    }
    char hdr_buf[64];
    if (g_search_len > 0)
        snprintf(hdr_buf, sizeof(hdr_buf), TR("Search Results: %d", "검색 결과: %d"), match_cnt);
    else
        snprintf(hdr_buf, sizeof(hdr_buf), "%s", TR("Search", "검색"));
    draw_header(hdr_buf, "search", st);

    /* Classic iPod first Search row (y = 30..112): blue-tinted magnifying glass tile + "Search" / "Results for: ..." */
    gfx_fill_rect(ox, 30, 82, 82, 0xFFD6E2EEU);
    gfx_draw_icon("search", ox + 21, 51, 40, 0xFF6A87A6U);
    gfx_draw_text_ellipsize(ox + 96, 38, UI_W - 110, TR("Search", "검색"), 32.0f, UI_FONT_SEMIBOLD, 0xFF000000U);
    char sub[160];
    if (g_search_len > 0)
        snprintf(sub, sizeof(sub), TR("Results for: %s", "검색어: %s"), g_search_buf);
    else
        snprintf(sub, sizeof(sub), "%s", TR("Results for:", "검색어를 입력하세요"));
    gfx_draw_text_ellipsize(ox + 96, 76, UI_W - 110, sub, 22.0f, UI_FONT_REGULAR, 0xFF666666U);
    gfx_fill_rect(ox, 112, UI_W, 1, 0xFFDEDFDEU);

    /* Bottom sheet (borderless, topLeft/topRight radius 30) */
    float ease = 1.0f - (1.0f - g_search_anim) * (1.0f - g_search_anim) * (1.0f - g_search_anim);
    int y_slide = inni_a11y_reduce_motion() ? 0 : (int)roundf((1.0f - ease) * 232.0f);
    int sy = 128 + y_slide;
    gfx_fill_round_rect_corners(ox, sy, UI_W, 232, 30, 30, 0, 0, COL_SURFACE);

    struct inni_kbd_config kcfg;
    inni_kbd_get(&kcfg);
    bool has_globe = (inni_kbd_enabled_count(kcfg.enabled_langs_mask) > 1);

    int kw = 39, gap = 6, kh = 42;
    int n0 = 0;
    const char *const *r0 = inni_kbd_row_keys_lang(kcfg.layout, g_search_lang, g_search_page, g_search_shift, 0, &n0);
    int x0 = ox + (UI_W - (n0 * kw + (n0 - 1) * gap)) / 2;
    int y0 = sy + 16;
    for (int c = 0; c < n0; c++)
        meui_osk_draw_key(x0 + c * (kw + gap), y0, kw, kh, (g_search_row == 0 && g_search_col == c), r0[c], NULL, COL_TEXT);

    int n1 = 0;
    const char *const *r1 = inni_kbd_row_keys_lang(kcfg.layout, g_search_lang, g_search_page, g_search_shift, 1, &n1);
    int x1 = ox + (UI_W - (n1 * kw + (n1 - 1) * gap)) / 2;
    int y1 = y0 + kh + 10;
    for (int c = 0; c < n1; c++)
        meui_osk_draw_key(x1 + c * (kw + gap), y1, kw, kh, (g_search_row == 1 && g_search_col == c), r1[c], NULL, COL_TEXT);

    int n2 = 0;
    const char *const *r2 = inni_kbd_row_keys_lang(kcfg.layout, g_search_lang, g_search_page, g_search_shift, 2, &n2);
    int x2 = x0;
    int y2 = y1 + kh + 10;
    /* Shift key ALWAYS keeps the Shift icon */
    {
        bool sh_sel = (g_search_row == 2 && g_search_col == 0);
        uint32_t sh_bg = sh_sel ? COL_SEL_BG : (g_search_shift > 0 ? COL_ACCENT : COL_KEY_BG);
        gfx_fill_round_rect(x2, y2, 50, kh, 10, sh_bg);
        if (sh_sel) gfx_stroke_round_rect(x2, y2, 50, kh, 10, 3, COL_BORDER_HI);
        uint32_t sh_fg = sh_sel ? COL_SEL_TEXT : (g_search_shift > 0 ? COL_ACCENT_TEXT : COL_TEXT);
        bool locked = (g_search_page == 0 && g_search_shift == 2);
        gfx_draw_icon("arrow-big-up", x2 + (50 - 20) / 2, y2 + (locked ? 7 : 11), 20, sh_fg);
        if (locked)
            gfx_fill_rect(x2 + 17, y2 + 31, 16, 2, sh_fg);
    }
    int r2_mid_w = n2 * kw + (n2 - 1) * gap;
    int cx = ox + (UI_W - r2_mid_w) / 2;
    for (int c = 0; c < n2; c++) {
        meui_osk_draw_key(cx, y2, kw, kh, (g_search_row == 2 && g_search_col == c + 1), r2[c], NULL, COL_TEXT);
        cx += kw + gap;
    }
    meui_osk_draw_key(x0 + (n0 * kw + (n0 - 1) * gap) - 50, y2, 50, kh, (g_search_row == 2 && g_search_col == n2 + 1), NULL, "delete", COL_TEXT);

    int y3 = y2 + kh + 10;
    int x3 = ox + 20;
    const char *mode_lbl = (g_search_page == 1) ? inni_kbd_lang_short(g_search_lang) : "123";
    if (has_globe) {
        int r3_w[6]          = { 42, 50, 30, 30, 177, 81 };
        const char *r3_ic[6] = { "globe", NULL, "chevron-left", "chevron-right", NULL, "corner-down-left" };
        const char *r3_lb[6] = { NULL, mode_lbl, NULL, NULL, " ", NULL };
        for (int c = 0; c < 6; c++) {
            meui_osk_draw_key(x3, y3, r3_w[c], kh, (g_search_row == 3 && g_search_col == c), r3_lb[c], r3_ic[c], COL_TEXT);
            x3 += r3_w[c] + gap;
        }
    } else {
        int r3_w[5]          = { 50, 30, 30, 225, 81 };
        const char *r3_ic[5] = { NULL, "chevron-left", "chevron-right", NULL, "corner-down-left" };
        const char *r3_lb[5] = { mode_lbl, NULL, NULL, " ", NULL };
        for (int c = 0; c < 5; c++) {
            meui_osk_draw_key(x3, y3, r3_w[c], kh, (g_search_row == 3 && g_search_col == c), r3_lb[c], r3_ic[c], COL_TEXT);
            x3 += r3_w[c] + gap;
        }
    }
}

static void open_playlist_picker(int track_idx)
{
    g_pl_pick_track_idx = track_idx;
    g_pl_pick_sel = 0;
    g_pl_pick_scroll = 0;
    g_pl_pick_count = 0;

    bool has_fav = false;
    DIR *d = opendir("/mnt/sdcard/Playlists");
    if (d) {
        struct dirent *de;
        while ((de = readdir(d)) != NULL && g_pl_pick_count < PL_PICK_MAX - 1) {
            if (de->d_name[0] == '.') continue;
            size_t nl = strlen(de->d_name);
            bool is_m3u = (nl >= 4 && strcasecmp(de->d_name + nl - 4, ".m3u") == 0);
            bool is_m3u8 = (nl >= 5 && strcasecmp(de->d_name + nl - 5, ".m3u8") == 0);
            if (!is_m3u && !is_m3u8) continue;
            snprintf(g_pl_pick_paths[g_pl_pick_count], sizeof(g_pl_pick_paths[0]),
                     "/mnt/sdcard/Playlists/%s", de->d_name);
            snprintf(g_pl_pick_names[g_pl_pick_count], sizeof(g_pl_pick_names[0]), "%s", de->d_name);
            char *dot = strrchr(g_pl_pick_names[g_pl_pick_count], '.');
            if (dot) *dot = '\0';
            if (strcasecmp(de->d_name, "MeUI_Favorites.m3u") == 0) has_fav = true;
            g_pl_pick_count++;
        }
        closedir(d);
    }
    if (!has_fav && g_pl_pick_count < PL_PICK_MAX) {
        snprintf(g_pl_pick_names[g_pl_pick_count], sizeof(g_pl_pick_names[0]), "MeUI_Favorites");
        snprintf(g_pl_pick_paths[g_pl_pick_count], sizeof(g_pl_pick_paths[0]),
                 "/mnt/sdcard/Playlists/MeUI_Favorites.m3u");
        g_pl_pick_count++;
    }
    g_pl_pick_open = (g_pl_pick_count > 0);
}

static void render_playlist_picker(float anim)
{
    (void)anim;
    if (g_pl_pick_count <= 0) return;
    /* Full-screen Classic 7G playlist picker (no MeUI modal) */
    gfx_reset_clip();
    gfx_set_text_shadow(false);
    gfx_clear(0xFFFFFFFFU);
    draw_header(TR_ID(STR_ADD_TO_PLAYLIST), NULL, NULL);

    int visible = 10, rh = 33, top_y = 30;
    if (g_pl_pick_sel < g_pl_pick_scroll) g_pl_pick_scroll = g_pl_pick_sel;
    if (g_pl_pick_sel >= g_pl_pick_scroll + visible) g_pl_pick_scroll = g_pl_pick_sel - visible + 1;
    if (g_pl_pick_scroll < 0) g_pl_pick_scroll = 0;

    int rw = (g_pl_pick_count > visible) ? (UI_W - 14) : UI_W;
    gfx_set_clip_y(top_y, UI_H);
    for (int i = g_pl_pick_scroll; i < g_pl_pick_count && i < g_pl_pick_scroll + visible; i++) {
        int y = top_y + (i - g_pl_pick_scroll) * rh;
        bool sel = (i == g_pl_pick_sel);
        if (sel) draw_ipod_sel_bar(0, y, rw, rh);
        gfx_draw_text_ellipsize(12, y + 2, rw - 28, g_pl_pick_names[i],
                                28.0f, UI_FONT_SEMIBOLD, sel ? 0xFFFFFFFFU : 0xFF000000U);
    }
    gfx_reset_clip();
    if (g_pl_pick_count > visible)
        gfx_draw_scrollbar(UI_W - 6, top_y + 2, UI_H - top_y - 4, (float)g_pl_pick_scroll, visible, g_pl_pick_count);
}

static void execute_playlist_pick(void)
{
    int ti = g_pl_pick_track_idx;
    int sel = g_pl_pick_sel;
    g_pl_pick_open = false;
    if (ti < 0 || ti >= g_db.track_count || sel < 0 || sel >= g_pl_pick_count) return;
    mkdir("/mnt/sdcard/Playlists", 0777);
    FILE *f = fopen(g_pl_pick_paths[sel], "a");
    if (f) {
        fprintf(f, "%s\n", g_db.tracks[ti].fs_path);
        fclose(f);
        char msg[128];
        snprintf(msg, sizeof(msg), "%s %s", TR_ID(STR_ADDED_TO), g_pl_pick_names[sel]);
        show_toast(msg, 1300);
    } else {
        show_toast(TR_ID(STR_FAILED_TO_SAVE_PLAYLIST), 1300);
    }
}

static void render_photos_grid(const struct player_status *st, int ox)
{
    (void)st;
    gfx_reset_clip();
    gfx_fill_rect(ox, 0, UI_W, UI_H, 0xFF000000U);
    gfx_fill_vgrad(ox, 0, UI_W, 30, 0xFF3E4652U, 0xFF1E242CU);
    int cur_alb = photos_current_album();
    const char *ptitle = (cur_alb >= 0) ? photos_album_name(cur_alb) : TR("All Photos", "모든 사진");
    if (!ptitle || !ptitle[0]) ptitle = TR("All Photos", "모든 사진");
    int ptw = gfx_text_width(ptitle, 22.0f, UI_FONT_SEMIBOLD);
    gfx_draw_text((UI_W - ptw) / 2 + ox, 3, ptitle, 22.0f, UI_FONT_SEMIBOLD, 0xFFFFFFFFU);
    gfx_draw_battery_icon_mono(UI_W - 46 + ox, 5, g_cached_bat_pct, g_cached_bat_chg, 0xFFFFFFFFU);
    int total = photos_count();
    /* Sub-header bar: "N Photos" on left, selected filename on right */
    gfx_fill_rect(ox, 30, UI_W, 30, 0xFF282E36U);
    char pcnt[40];
    format_count(pcnt, sizeof(pcnt), total, "Photo", "Photos", "사진 %d장");
    gfx_draw_text(10 + ox, 34, pcnt, 20.0f, UI_FONT_REGULAR, 0xFFD8DEE8U);
    const struct photo_item *cur_pi = (total > 0) ? photos_get(g_list_sel) : NULL;
    if (cur_pi && cur_pi->name[0]) {
        int nw = gfx_text_width(cur_pi->name, 20.0f, UI_FONT_REGULAR);
        if (nw > 260) nw = 260;
        gfx_draw_text_ellipsize(UI_W - 10 - nw + ox, 34, 260, cur_pi->name, 20.0f, UI_FONT_REGULAR, 0xFFD8DEE8U);
    }
    if (total == 0) {
        const char *msg = TR_ID(STR_NO_PHOTOS_IN_PHOTOS);
        int mw = gfx_text_width(msg, 23.0f, UI_FONT_SEMIBOLD);
        gfx_draw_text((UI_W - mw) / 2 + ox, 170, msg, 23.0f, UI_FONT_SEMIBOLD, 0xFF9AA2ACU);
        return;
    }

    int cols = 5, visible_rows = 3;
    int total_rows = (total + cols - 1) / cols;
    int sel_row = g_list_sel / cols;
    if (sel_row < g_list_scroll) g_list_scroll = sel_row;
    if (sel_row >= g_list_scroll + visible_rows) g_list_scroll = sel_row - visible_rows + 1;
    if (g_list_scroll < 0) g_list_scroll = 0;

    int cw = 96, ch = 100;
    int top_y = 60, left_x = ox;

    gfx_set_clip_y(60, UI_H);
    int first_row = g_list_scroll;
    int first_idx = first_row * cols;
    int last_idx = (first_row + visible_rows) * cols;
    if (last_idx > total) last_idx = total;
    for (int i = first_idx; i < last_idx; i++) {
        int r = i / cols;
        int c = i % cols;
        int x = left_x + c * cw;
        int y = top_y + (r - g_list_scroll) * ch;
        bool sel = (i == g_list_sel);

        const struct photo_bitmap *tb = photos_get_thumb(i);
        if (tb && tb->rgb565) {
            gfx_blit_rgb565_squircle(x + 2, y + 2, cw - 4, ch - 4, 0, tb->rgb565, tb->w, tb->h);
        } else {
            gfx_fill_rect(x + 2, y + 2, cw - 4, ch - 4, 0xFF1A1E24U);
            gfx_draw_icon("images", x + (cw - 28) / 2, y + (ch - 28) / 2, 28, 0xFF6A727EU);
        }
        if (sel) {
            /* Authentic iPod Classic bright yellow selection frame */
            uint32_t yc = 0xFFF4D058U;
            gfx_fill_rect(x + 1, y + 1, cw - 2, 3, yc);
            gfx_fill_rect(x + 1, y + ch - 4, cw - 2, 3, yc);
            gfx_fill_rect(x + 1, y + 1, 3, ch - 2, yc);
            gfx_fill_rect(x + cw - 4, y + 1, 3, ch - 2, yc);
        }
    }
    gfx_reset_clip();
    (void)total_rows;
}

static void render_photo_view(void)
{
    gfx_reset_clip();
    const struct photo_bitmap *fbmp = photos_get_full(g_photo_idx);
    if (fbmp && fbmp->rgb565) {
        gfx_blit_rgb565_fit_zoom(fbmp->rgb565, fbmp->w, fbmp->h, g_photo_zoom);
    } else {
        gfx_clear(0xFF000000U);
        const char *msg = TR_ID(STR_CANNOT_LOAD_PHOTO);
        int mw = gfx_text_width(msg, 24.0f, UI_FONT_SEMIBOLD);
        gfx_draw_text((UI_W - mw) / 2, 164, msg, 24.0f, UI_FONT_SEMIBOLD, 0xFFFFFFFFU);
    }
    if (now_ms() < g_photo_zoom_hud_ms) {
        char zbuf[24];
        snprintf(zbuf, sizeof(zbuf), "%.2fx", g_photo_zoom);
        int zw = gfx_text_width(zbuf, 20.0f, UI_FONT_SEMIBOLD) + 46;
        gfx_fill_round_rect(UI_W - zw - 12, 12, zw, 36, 18, 0xB018181BU);
        gfx_draw_icon(g_photo_zoom > 1.01f ? "zoom-in" : "zoom-out", UI_W - zw - 2, 20, 20, 0xFFFFFFFFU);
        gfx_draw_text(UI_W - zw + 24, 18, zbuf, 20.0f, UI_FONT_SEMIBOLD, 0xFFFFFFFFU);
    }
    if (g_photo_slideshow) {
        gfx_fill_round_rect(12, 12, 36, 36, 18, 0xB018181BU);
        gfx_draw_icon("play", 20, 20, 20, 0xFF69E484U);
    }
}

static uint64_t g_video_hud_until_ms = 0;
static uint16_t g_video_fb[480 * 360];

static void render_video_play(const struct player_status *st)
{
    gfx_reset_clip();
    if (video_player_copy_frame(g_video_fb)) {
        gfx_blit_rgb565_fit_zoom(g_video_fb, 480, 360, 1.0f);
    } else {
        gfx_clear(0xFF000000U);
    }

    struct video_playback_status vs;
    video_player_get_status(&vs);
    uint64_t tnow = now_ms();
    bool show_vol = (tnow < g_vol_hud_until_ms);
    bool show_hud = (!vs.playing || tnow < g_video_hud_until_ms || show_vol);
    if (!show_hud)
        return;

    /* Authentic iPod Classic 7G Video OSD: full-width dark translucent top & bottom bars */
    gfx_fill_rect(0, 0, UI_W, 36, 0xB80A0C10U);
    int vtw = gfx_text_width(vs.title, 22.0f, UI_FONT_SEMIBOLD);
    if (vtw > UI_W - 140) vtw = UI_W - 140;
    gfx_draw_text_ellipsize((UI_W - vtw) / 2, 5, UI_W - 140, vs.title, 22.0f, UI_FONT_SEMIBOLD, 0xFFFFFFFFU);
    gfx_draw_icon(vs.playing ? "play" : "pause", UI_W - 76, 8, 20, 0xFFFFFFFFU);
    gfx_draw_battery_icon_mono(UI_W - 48, 8, g_cached_bat_pct, g_cached_bat_chg, 0xFFFFFFFFU);

    gfx_fill_rect(0, UI_H - 52, UI_W, 52, 0xB80A0C10U);
    if (show_vol && st) {
        gfx_draw_bitmap_tinted("volume_left", 24, UI_H - 35, 0xFFFFFFFFU);
        int bx = 58, by = UI_H - 35, bw = UI_W - 116, bh = 18;
        gfx_fill_rect(bx, by, bw, bh, 0xFFFFFFFFU);
        int vw = (bw * st->volume_pct) / 100;
        if (vw > 0) gfx_fill_rect(bx, by, vw, bh, 0xFF2FA8FFU);
        gfx_draw_bitmap_tinted("volume_right", UI_W - 48, UI_H - 35, 0xFFFFFFFFU);
    } else {
        char t_cur[16], t_rem[20];
        uint32_t pos_s = (uint32_t)(vs.pos_ms > 0 ? vs.pos_ms : 0);
        uint32_t dur_s = (uint32_t)(vs.dur_ms > 0 ? vs.dur_ms : 0);
        uint32_t rem_s = (dur_s > pos_s) ? (dur_s - pos_s) : 0;
        format_mmss(pos_s, t_cur, sizeof(t_cur));
        char rem_raw[16];
        format_mmss(rem_s, rem_raw, sizeof(rem_raw));
        snprintf(t_rem, sizeof(t_rem), "-%s", rem_raw);
        gfx_draw_text(14, UI_H - 37, t_cur, 20.0f, UI_FONT_SEMIBOLD, 0xFFFFFFFFU);
        int rw = gfx_text_width(t_rem, 20.0f, UI_FONT_SEMIBOLD);
        gfx_draw_text(UI_W - 14 - rw, UI_H - 37, t_rem, 20.0f, UI_FONT_SEMIBOLD, 0xFFFFFFFFU);
        int bx = 78, by = UI_H - 34, bw = UI_W - 156, bh = 16;
        gfx_fill_rect(bx, by, bw, bh, 0xFFFFFFFFU);
        int fill_w = (vs.dur_ms > 0) ? (int)((vs.pos_ms * (int64_t)bw) / vs.dur_ms) : 0;
        if (fill_w < 0) fill_w = 0;
        if (fill_w > bw) fill_w = bw;
        if (fill_w > 0) gfx_fill_rect(bx, by, fill_w, bh, 0xFF2FA8FFU);
    }
}

static void render_fm_radio(const struct player_status *st, int ox)
{
    (void)st;
    gfx_set_text_shadow(false);
    /* Classic 7G FM Radio backdrop: dark title bar (0..32), radial blue-grey metallic
     * ground (33..297), metallic bevel (298..305), dark dial band (306..359) */
    gfx_draw_bitmap("radio_backdrop", ox, 0);

    /* Dark title bar: centered "Radio" in #D6D3D6 + radio/pause glyph + outline battery */
    const uint32_t bar_ink = 0xFFD6D3D6U;
    const char *title = TR("Radio", "라디오");
    int tw = gfx_text_width(title, 22.0f, UI_FONT_SEMIBOLD);
    gfx_draw_text(ox + (UI_W - tw) / 2, 5, title, 22.0f, UI_FONT_SEMIBOLD, bar_ink);

    gfx_draw_bitmap_frame("radio_status", ox + 393, 4, g_fm_muted ? 1 : 0, 2);
    int bpct = inni_battery_percent();
    int bframe = (bpct <= 12) ? 0 : (bpct <= 37) ? 1 : (bpct <= 62) ? 2 : (bpct <= 87) ? 3 : 4;
    gfx_draw_bitmap_frame("radio_battery", ox + 435, 8, bframe, 5);

    /* Large centered frequency + "MHz" on the same baseline, with mirror reflection */
    uint32_t freq_col = g_fm_muted ? 0xFFAAB4BEU : 0xFFFFFFFFU;
    uint32_t unit_col = g_fm_muted ? 0xFF9AA4AEU : 0xFFE6ECF2U;
    char digits[16];
    snprintf(digits, sizeof(digits), "%d.%d",
             g_fm_freq_hz / 1000000, (g_fm_freq_hz / 100000) % 10);
    const char *mhz = "MHz";
    float dig_sz = 104.0f;
    float unit_sz = 38.0f;
    int wd = gfx_text_width(digits, dig_sz, UI_FONT_SEMIBOLD);
    int wu = gfx_text_width(mhz, unit_sz, UI_FONT_SEMIBOLD);
    int gap = 6;
    int fx = ox + (UI_W - (wd + gap + wu)) / 2;
    int fy = 86;
    int y_foot = fy + 82;

    gfx_draw_text(fx, fy, digits, dig_sz, UI_FONT_SEMIBOLD, freq_col);
    gfx_draw_text(fx + wd + gap, y_foot - 32, mhz, unit_sz, UI_FONT_SEMIBOLD, unit_col);
    gfx_draw_radio_reflection(ox, fx - 6, y_foot, wd + gap + wu + 12, 46,
                              freq_col & 0x00FFFFFFU, g_fm_muted ? 44 : 80);

    /* Subtle stereo / RSSI / muted readout below the reflection */
    char sub[64];
    if (g_fm_muted) {
        snprintf(sub, sizeof(sub), "%s", TR_ID(STR_FM_MUTED));
    } else {
        snprintf(sub, sizeof(sub), "%s  •  RSSI %d%%",
                 g_fm_stereo ? TR_ID(STR_FM_STEREO) : TR_ID(STR_FM_MONO), g_fm_rssi);
    }
    int sw = gfx_text_width(sub, 18.0f, UI_FONT_REGULAR);
    gfx_draw_text(ox + (UI_W - sw) / 2, 248, sub, 18.0f, UI_FONT_REGULAR, 0xFFD0DAE4U);

    /* Bottom dark dial band (y = 306..359): Classic 7G dial_7g scaled 1.5x */
    const int band_y = 306;
    const int x_lo = ox + 28;
    const int x_hi = ox + UI_W - 28;
    const int lo_mhz = 88;
    const int hi_mhz = 108;

    /* Dotted horizontal horizon line at band_y + 20 */
    for (int px = x_lo; px <= x_hi; px += 3) {
        gfx_fill_rect(px, band_y + 19, 1, 2, 0xFF686A68U);
    }

    /* Ticks every 1 MHz (88..108): even MHz tall (15px) + numbered below, odd MHz short (6px) */
    for (int m = lo_mhz; m <= hi_mhz; m++) {
        int tx = x_lo + (m - lo_mhz) * (x_hi - x_lo) / (hi_mhz - lo_mhz);
        if ((m % 2) == 0) {
            gfx_fill_rect(tx, band_y + 13, 2, 15, 0xFFCCCCCCU);
            char lbl[8];
            snprintf(lbl, sizeof(lbl), "%d", m);
            int lw = gfx_text_width(lbl, 16.0f, UI_FONT_SEMIBOLD);
            gfx_draw_text(tx - lw / 2 + 1, band_y + 31, lbl, 16.0f, UI_FONT_SEMIBOLD, 0xFFCCCCCCU);
        } else {
            gfx_fill_rect(tx, band_y + 17, 1, 6, 0xFF969896U);
        }
    }

    /* Golden-orange Classic 7G tuning needle (3px wide, full band height) */
    float norm = (float)(g_fm_freq_hz - lo_mhz * 1000000) / (float)((hi_mhz - lo_mhz) * 1000000);
    if (norm < 0.0f) norm = 0.0f;
    if (norm > 1.0f) norm = 1.0f;
    int nx = x_lo + (int)roundf(norm * (float)(x_hi - x_lo));
    int nh = UI_H - band_y;
    static const int knots_y[4] = { 0, 9, 41, 53 };
    static const uint32_t knots_l[4] = { 0x6A4E10U, 0x9D7219U, 0xFFC82FU, 0xECBA2BU };
    static const uint32_t knots_r[4] = { 0x3E2F07U, 0x5A440EU, 0xBA9122U, 0xB18A21U };
    for (int dy = 0; dy < nh; dy++) {
        int k = 0;
        while (k < 2 && dy >= knots_y[k + 1]) k++;
        int span = knots_y[k + 1] - knots_y[k];
        int t = (span > 0) ? ((dy - knots_y[k]) * 256 / span) : 0;
        if (t < 0) t = 0;
        if (t > 256) t = 256;
        uint32_t cl = 0xFF000000U, cr = 0xFF000000U;
        for (int ch = 0; ch < 3; ch++) {
            int sh = 16 - 8 * ch;
            int al = (int)((knots_l[k] >> sh) & 0xFF), bl = (int)((knots_l[k + 1] >> sh) & 0xFF);
            int ar = (int)((knots_r[k] >> sh) & 0xFF), br = (int)((knots_r[k + 1] >> sh) & 0xFF);
            cl |= (uint32_t)((al * (256 - t) + bl * t + 128) >> 8) << sh;
            cr |= (uint32_t)((ar * (256 - t) + br * t + 128) >> 8) << sh;
        }
        gfx_fill_rect(nx - 1, band_y + dy, 2, 1, cl);
        gfx_fill_rect(nx + 1, band_y + dy, 1, 1, cr);
    }
}

static void render_voice_rec(const struct player_status *st, int ox)
{
    gfx_set_text_shadow(false);
    gfx_fill_rect(ox, 30, UI_W, UI_H - 30, 0xFFECEEF0U);
    draw_header(TR("Voice Memos", "음성 메모"), "mic", st);

    /* Large centered HH:MM:SS timer matching classic iPod recorder */
    uint32_t sec = g_vrec_bytes / 192000U;
    uint32_t hh = sec / 3600U;
    uint32_t mm = (sec / 60U) % 60U;
    uint32_t ss = sec % 60U;
    char tstr[32];
    snprintf(tstr, sizeof(tstr), "%02u:%02u:%02u", hh, mm, ss);
    int tw = gfx_text_width(tstr, 64.0f, UI_FONT_REGULAR);
    int tx = ox + (UI_W - tw) / 2;
    if (g_vrec_active && !g_vrec_paused) {
        gfx_fill_round_rect(tx - 28, 122, 16, 16, 8, 0xFFD93025U);
    }
    gfx_draw_text(tx, 98, tstr, 64.0f, UI_FONT_REGULAR, 0xFF111111U);

    /* Bottom 2 full-width iPod Classic action rows: Record / Cancel */
    int y0 = 288, rh = 36;
    gfx_fill_rect(ox, y0 - 1, UI_W, 1, 0xFFB8BCC0U);
    draw_ipod_sel_bar(ox, y0, UI_W, rh);
    const char *act_lbl = g_vrec_active ? TR("Stop and Save", "정지 및 저장")
                                        : TR("Record", "녹음");
    gfx_draw_text_ellipsize(ox + 14, y0 + 1, UI_W - 48, act_lbl, 32.0f, UI_FONT_SEMIBOLD, 0xFFFFFFFFU);
    gfx_draw_ipod_chevron(ox + UI_W - 22, y0 + 9, 0xFFFFFFFFU);

    int y1 = y0 + rh;
    gfx_fill_rect(ox, y1, UI_W, rh, 0xFFFFFFFFU);
    gfx_fill_rect(ox, y1, UI_W, 1, 0xFFDEDFDEU);
    gfx_draw_text_ellipsize(ox + 14, y1 + 1, UI_W - 48, TR("Cancel", "취소"), 32.0f, UI_FONT_SEMIBOLD, 0xFF000000U);
    gfx_draw_ipod_chevron(ox + UI_W - 22, y1 + 9, 0xFF000000U);
}

static void render_current_frame(const struct player_status *st)
{
    gfx_set_korean_font(g_lang == 1);
    pear_set_korean(g_lang == 1);
    gfx_refresh_a11y_palette();
    gfx_marquee_begin_frame();
    if (g_screen == SCR_VIDEO_PLAY && !g_usb_active) {
        render_video_play(st);
        render_toast();
        gfx_present();
        return;
    }
    if (g_screen == SCR_PHOTO_VIEW && !g_usb_active) {
        render_photo_view();
        render_toast();
        gfx_present();
        return;
    }
    gfx_draw_wallpaper(g_bg_blur_anim);
    if (g_usb_active) {
        render_usb_screen();
    } else {
        int ox = 0;
        bool on_home = (g_screen == SCR_HOME);
        if (g_inni_theme.loaded && on_home != g_inni_last_on_home) {
            g_inni_last_on_home = on_home;
            inni_theme_switch_backdrop(&g_inni_theme, on_home);
        }
        if (g_screen == SCR_HOME) render_home(st, ox);
        else if (g_screen == SCR_COVERFLOW) render_coverflow(st, ox);
        else if (g_screen == SCR_PHOTOS) render_photos_grid(st, ox);
        else if (g_screen == SCR_NOW_PLAYING) render_now_playing(st, ox);
        else if (g_screen == SCR_FM_RADIO) render_fm_radio(st, ox);
        else if (g_screen == SCR_VOICE_REC) render_voice_rec(st, ox);
        else if (g_screen == SCR_BOOK_READ) {
            gfx_fill_rect(ox, 0, UI_W, UI_H, 0xFFFFFFFFU);
            draw_header(g_book_cur_title, "book-open", st);
            int top_y = 38;
            int line_h = 26;
            int vis = (UI_H - top_y - 22) / line_h;
            if (vis < 1) vis = 1;
            if (g_book_scroll < 0) g_book_scroll = 0;
            if (g_book_scroll > g_book_line_count - vis && g_book_line_count > vis)
                g_book_scroll = g_book_line_count - vis;
            char lbuf[256];
            for (int r = 0; r < vis && (g_book_scroll + r) < g_book_line_count; r++) {
                int li = g_book_scroll + r;
                int len = g_book_line_lens[li];
                if (len > (int)sizeof(lbuf) - 1) len = (int)sizeof(lbuf) - 1;
                memcpy(lbuf, g_book_lines[li], (size_t)len);
                lbuf[len] = '\0';
                gfx_draw_text(14 + ox, top_y + r * line_h, lbuf, 20.0f, UI_FONT_REGULAR, 0xFF111111U);
            }
            if (g_book_line_count > 0) {
                char pstr[32];
                int pct = ((g_book_scroll + vis) * 100) / g_book_line_count;
                if (pct > 100) pct = 100;
                snprintf(pstr, sizeof(pstr), "%d%%", pct);
                int pw = gfx_text_width(pstr, 15.0f, UI_FONT_SEMIBOLD);
                gfx_draw_text(UI_W - 14 - pw + ox, UI_H - 20, pstr, 15.0f, UI_FONT_SEMIBOLD, 0xFF666666U);
            }
            gfx_draw_scrollbar(UI_W - 6, top_y, vis * line_h, (float)g_book_scroll, vis, g_book_line_count);
        }
        else if (g_screen == SCR_SEARCH) render_search_screen(st, ox);
        else if (g_screen == SCR_ABOUT) pear_render_about_screen(ox, g_about_card, &g_db, photos_count(), g_cached_bat_pct, g_cached_bat_chg);
        else render_list_screen(st, ox);

        render_abc_badge();
        if (g_ctx_open) {
            render_context_menu(st, 1.0f);
        } else if (g_pl_pick_open) {
            render_playlist_picker(1.0f);
        } else if (g_slider_open) {
            render_settings_modals(st, 4, 1.0f);
        } else if (g_dd_open) {
            render_settings_modals(st, 5, 1.0f);
        } else if (g_vol_warn_open) {
            gfx_fill_rect(0, 0, UI_W, UI_H, 0x64000000U);
            render_vol_warn_modal(1.0f);
        }
    }
    render_toast();
        if (g_trans_dir != 0 && !inni_a11y_reduce_motion()) {
            uint64_t _tn = now_ms(); uint64_t el = (_tn >= g_trans_start_ms) ? (_tn - g_trans_start_ms) : 0;
            if (el >= PEAR_TRANS_MS) {
                g_trans_dir = 0;
            } else {
                gfx_trans_composite((float)el / (float)PEAR_TRANS_MS, g_trans_dir, g_trans_kind);
            }
        }
    gfx_present();
}

static void execute_context_action(const struct player_status *st)
{
    int ti = g_ctx_track_idx;
    bool from_q = g_ctx_from_queue;
    int qpos = g_ctx_queue_pos;
    g_ctx_open = false;
    if (ti < 0 || ti >= g_db.track_count) return;
    const struct ipod_track *tr = &g_db.tracks[ti];

    if (from_q) {
        if (g_ctx_sel == 0) {
            player_remove_queue_pos(qpos);
            int total = current_list_count();
            if (g_list_sel >= total) g_list_sel = total > 0 ? total - 1 : 0;
            show_toast(TR_ID(STR_REMOVED_FROM_QUEUE), 1200);
        } else if (g_ctx_sel == 1) {
            if (qpos > 0) {
                player_move_queue_pos(qpos, qpos - 1);
                g_list_sel = qpos - 1;
            }
        } else if (g_ctx_sel == 2) {
            if (st && qpos + 1 < st->queue_len) {
                player_move_queue_pos(qpos, qpos + 1);
                g_list_sel = qpos + 1;
            }
        } else if (g_ctx_sel == 3) {
            player_jump_queue_pos(qpos);
        } else if (g_ctx_sel == 4) {
            int cur_stars = (g_db.tracks[ti].rating + 10) / 20;
            int next_stars = (cur_stars + 1) % 6;
            g_db.tracks[ti].rating = (uint8_t)(next_stars * 20);
            inni_ipod_native_record_rating(tr->rb_path, next_stars * 2);
            char tmsg[32];
            if (next_stars > 0)
                snprintf(tmsg, sizeof(tmsg), TR("Rated %d / 5", "별점 %d / 5"), next_stars);
            else
                snprintf(tmsg, sizeof(tmsg), "%s", TR("Rating Cleared", "별점 삭제됨"));
            show_toast(tmsg, 1200);
        } else if (g_ctx_sel == 5) {
            player_stop();
            g_list_sel = 0;
            g_list_scroll = 0;
            g_list_scroll_anim = 0.0f;
            show_toast(TR_ID(STR_QUEUE_CLEARED), 1200);
        }
        return;
    }

    if (g_ctx_sel == 0) {
        player_play_next(ti);
        show_toast(TR_ID(STR_ADDED_TO_PLAY_NEXT), 1200);
    } else if (g_ctx_sel == 1) {
        player_add_to_queue(ti);
        show_toast(TR_ID(STR_ADDED_TO_QUEUE), 1200);
    } else if (g_ctx_sel == 2) {
        push_screen(SCR_QUEUE);
    } else if (g_ctx_sel == 3) {
        open_playlist_picker(ti);
    } else if (g_ctx_sel == 4) {
        int cur_stars = (g_db.tracks[ti].rating + 10) / 20;
        int next_stars = (cur_stars + 1) % 6;
        g_db.tracks[ti].rating = (uint8_t)(next_stars * 20);
        inni_ipod_native_record_rating(tr->rb_path, next_stars * 2);
        char tmsg[32];
        if (next_stars > 0)
            snprintf(tmsg, sizeof(tmsg), TR("Rated %d / 5", "별점 %d / 5"), next_stars);
        else
            snprintf(tmsg, sizeof(tmsg), "%s", TR("Rating Cleared", "별점 삭제됨"));
        show_toast(tmsg, 1200);
    } else if (g_ctx_sel == 5) {
        const char *alb = tr->album[0] ? tr->album : "Unknown Album";
        open_album_tracks(alb);
    } else if (g_ctx_sel == 6) {
        const char *art = tr->artist[0] ? tr->artist : "Unknown Artist";
        if (build_artist_album_list(art))
            push_screen(SCR_ARTIST_ALBUMS);
    } else if (g_ctx_sel == 7) {
        bool ns = st ? !st->shuffle : true;
        player_set_shuffle(ns);
        show_toast(ns ? TR_ID(STR_SHUFFLE_ON) : TR_ID(STR_SHUFFLE_OFF), 1200);
    } else if (g_ctx_sel == 8) {
        enum repeat_mode nr = (enum repeat_mode)(((st ? st->repeat : REPEAT_ALL) + 1) % 3);
        player_set_repeat(nr);
        show_toast(nr == REPEAT_OFF ? TR_ID(STR_REPEAT_OFF)
                 : (nr == REPEAT_ONE ? TR_ID(STR_REPEAT_ONE)
                                     : TR_ID(STR_REPEAT_ALL)), 1200);
    } else if (g_ctx_sel == 9) {
        g_show_lyrics = !g_show_lyrics;
        show_toast(g_show_lyrics ? TR("Lyrics ON", "가사 켜짐") : TR("Lyrics OFF", "가사 꺼짐"), 1200);
    } else if (g_ctx_sel == 10) {
        int prev_ab = st ? st->ab_state : 0;
        player_ab_toggle();
        if (prev_ab == 0)
            show_toast(TR("A Point Set", "A 지점 지정됨"), 1200);
        else if (prev_ab == 1)
            show_toast(TR("A-B Loop ON", "구간 반복 켜짐"), 1200);
        else
            show_toast(TR("A-B Loop Cleared", "구간 반복 해제됨"), 1200);
    }
}

/* =========================================================================
 * Input Handling
 * ========================================================================= */
static void start_shuffle_all(void)
{
    if (g_db.track_count <= 0) return;
    player_set_shuffle(true);
    play_all_tracks(rand() % g_db.track_count);
    save_resume_state();
    push_screen(SCR_NOW_PLAYING);
}

static void handle_short_select(const struct player_status *st)
{
    if (g_vol_warn_open) {
        g_vol_warn_open = false;
        if (g_vol_warn_sel == 1) {
            g_safe_vol_acked = true;
            player_adjust_volume(g_vol_warn_pending_delta > 0 ? g_vol_warn_pending_delta : g_vol_step);
            g_vol_hud_until_ms = now_ms() + 1500;
            save_resume_state();
        }
        return;
    }

    if (g_slider_open) { g_slider_open = false; save_meui_prefs(); return; }
    if (g_dd_open) { apply_dropdown_selection(); return; }
    if (g_pl_pick_open) { execute_playlist_pick(); return; }
    if (g_ctx_open) { execute_context_action(st); return; }

    if (g_screen == SCR_VIDEO_PLAY) {
        video_player_toggle_pause();
        g_video_hud_until_ms = now_ms() + 2500;
        return;
    }

    if (g_screen == SCR_ABOUT) {
        g_about_card = (g_about_card + 1) % 3;
        return;
    }

    if (g_screen == SCR_NOW_PLAYING) {
        if (inni_bt_is_receiver_mode())
            return;
        /* Now Playing SELECT carousel: Progress -> Scrubber -> Rating -> Shuffle -> Repeat (Lyrics via Context Menu) */
        g_np_prev_mode = g_np_view_mode;
        g_np_view_mode = (g_np_view_mode + 1) % 5;
        g_np_bar_anim_ms = now_ms();
        return;
    }

    if (g_screen == SCR_SEARCH) {
        struct inni_kbd_config kcfg;
        inni_kbd_get(&kcfg);
        bool has_globe = (inni_kbd_enabled_count(kcfg.enabled_langs_mask) > 1);
        if (g_search_row == 0 || g_search_row == 1) {
            int n = 0;
            const char *const *rk = inni_kbd_row_keys_lang(kcfg.layout, g_search_lang, g_search_page, g_search_shift, g_search_row, &n);
            if (g_search_col >= 0 && g_search_col < n) {
                const char *s = rk[g_search_col];
                if (g_search_cursor == g_search_len) {
                    hime_input_key(&g_search_ime, s, g_search_buf, sizeof(g_search_buf));
                    g_search_len = (int)strlen(g_search_buf);
                    g_search_cursor = g_search_len;
                } else {
                    hime_commit(&g_search_ime, g_search_buf);
                    g_search_len = (int)strlen(g_search_buf);
                    int sl = (int)strlen(s);
                    if (g_search_len + sl < (int)sizeof(g_search_buf)) {
                        memmove(g_search_buf + g_search_cursor + sl, g_search_buf + g_search_cursor, (size_t)(g_search_len - g_search_cursor + 1));
                        memcpy(g_search_buf + g_search_cursor, s, (size_t)sl);
                        g_search_cursor += sl;
                        g_search_len += sl;
                    }
                }
                if (g_search_page == 0 && g_search_shift == 1) g_search_shift = 0;
            }
        } else if (g_search_row == 2) {
            int n = 0;
            const char *const *rk = inni_kbd_row_keys_lang(kcfg.layout, g_search_lang, g_search_page, g_search_shift, 2, &n);
            if (g_search_col == 0) {
                hime_commit(&g_search_ime, g_search_buf);
                g_search_len = (int)strlen(g_search_buf);
                if (g_search_cursor > g_search_len) g_search_cursor = g_search_len;
                if (g_search_page == 1)
                    g_search_shift = g_search_shift ? 0 : 1;
                else
                    g_search_shift = (g_search_shift + 1) % 3;
            } else if (g_search_col == n + 1) {
                if (g_search_cursor == g_search_len) {
                    hime_backspace(&g_search_ime, g_search_buf);
                    g_search_len = (int)strlen(g_search_buf);
                    g_search_cursor = g_search_len;
                } else if (g_search_cursor > 0) {
                    hime_commit(&g_search_ime, g_search_buf);
                    g_search_len = (int)strlen(g_search_buf);
                    int prev = g_search_cursor - 1;
                    while (prev > 0 && ((unsigned char)g_search_buf[prev] & 0xC0) == 0x80) prev--;
                    memmove(g_search_buf + prev, g_search_buf + g_search_cursor, (size_t)(g_search_len - g_search_cursor + 1));
                    g_search_len -= (g_search_cursor - prev);
                    g_search_cursor = prev;
                }
            } else if (g_search_col >= 1 && g_search_col <= n) {
                const char *s = rk[g_search_col - 1];
                if (g_search_cursor == g_search_len) {
                    hime_input_key(&g_search_ime, s, g_search_buf, sizeof(g_search_buf));
                    g_search_len = (int)strlen(g_search_buf);
                    g_search_cursor = g_search_len;
                } else {
                    hime_commit(&g_search_ime, g_search_buf);
                    g_search_len = (int)strlen(g_search_buf);
                    int sl = (int)strlen(s);
                    if (g_search_len + sl < (int)sizeof(g_search_buf)) {
                        memmove(g_search_buf + g_search_cursor + sl, g_search_buf + g_search_cursor, (size_t)(g_search_len - g_search_cursor + 1));
                        memcpy(g_search_buf + g_search_cursor, s, (size_t)sl);
                        g_search_cursor += sl;
                        g_search_len += sl;
                    }
                }
                if (g_search_page == 0 && g_search_shift == 1) g_search_shift = 0;
            }
        } else if (g_search_row == 3) {
            int adj_col = has_globe ? g_search_col : (g_search_col + 1);
            if (adj_col == 0) {
                hime_commit(&g_search_ime, g_search_buf);
                g_search_len = (int)strlen(g_search_buf);
                g_search_cursor = g_search_len;
                g_search_lang = inni_kbd_next_enabled_lang(kcfg.enabled_langs_mask, g_search_lang);
                g_search_page = 0;
                g_search_shift = 0;
            } else if (adj_col == 1) {
                hime_commit(&g_search_ime, g_search_buf);
                g_search_len = (int)strlen(g_search_buf);
                g_search_page = g_search_page ? 0 : 1;
                g_search_shift = 0;
            } else if (adj_col == 2) {
                hime_commit(&g_search_ime, g_search_buf);
                g_search_len = (int)strlen(g_search_buf);
                if (g_search_cursor > 0) {
                    g_search_cursor--;
                    while (g_search_cursor > 0 && ((unsigned char)g_search_buf[g_search_cursor] & 0xC0) == 0x80)
                        g_search_cursor--;
                }
            } else if (adj_col == 3) {
                hime_commit(&g_search_ime, g_search_buf);
                g_search_len = (int)strlen(g_search_buf);
                if (g_search_cursor < g_search_len) {
                    g_search_cursor++;
                    while (g_search_cursor < g_search_len && ((unsigned char)g_search_buf[g_search_cursor] & 0xC0) == 0x80)
                        g_search_cursor++;
                }
            } else if (adj_col == 4) {
                hime_commit(&g_search_ime, g_search_buf);
                g_search_len = (int)strlen(g_search_buf);
                if (g_search_len < (int)sizeof(g_search_buf) - 1) {
                    memmove(g_search_buf + g_search_cursor + 1, g_search_buf + g_search_cursor, (size_t)(g_search_len - g_search_cursor + 1));
                    g_search_buf[g_search_cursor++] = ' ';
                    g_search_len++;
                }
            } else if (adj_col == 5) {
                execute_search_query();
            }
        }
        return;
    }

    if (g_screen == SCR_HOME) {
        if (g_home_sel == 0) push_screen(SCR_MUSIC_MENU);
        else if (g_home_sel == 1) {
            videos_scan();
            if (g_use_ipod_db) {
                push_screen(SCR_VIDEOS_MENU);
            } else {
                videos_set_category_filter(-1);
                push_screen(SCR_VIDEOS);
            }
        }
        else if (g_home_sel == 2) {
            photos_scan();
            if (photos_album_count() > 0) {
                push_screen(SCR_PHOTO_ALBUMS);
            } else {
                photos_select_album(-1);
                push_screen(SCR_PHOTOS);
            }
        }
        else if (g_home_sel == 3) open_audiobooks();
        else if (g_home_sel == 4) { push_screen(SCR_EXTRAS); }
        else if (g_home_sel == 5) { push_screen(SCR_SETTINGS); }
        else if (g_home_sel == 6) {
            if (inni_bt_is_receiver_mode()) inni_bt_set_receiver_mode(false);
            start_shuffle_all();
        }
        else if (g_home_sel == 7) push_screen(SCR_NOW_PLAYING);
        return;
    }

    if (g_screen == SCR_VOICE_REC) {
        if (g_vrec_active)
            vrec_stop(true);
        else
            vrec_start();
        return;
    }

    if (g_screen == SCR_FM_RADIO) {
        int found = inni_fm_seek(g_fm_freq_hz, true);
        if (found >= 87500000 && found <= 108000000) {
            g_fm_freq_hz = found;
        } else {
            g_fm_freq_hz += 100000;
            if (g_fm_freq_hz > 108000000) g_fm_freq_hz = 87500000;
            inni_fm_tune(g_fm_freq_hz);
        }
        g_fm_rssi = inni_fm_get_rssi();
        g_fm_stereo = inni_fm_is_stereo();
        return;
    }

    int total = current_list_count();
    if (total <= 0) return;

    if (g_screen == SCR_PHOTO_ALBUMS) {
        photos_select_album(g_list_sel == 0 ? -1 : (g_list_sel - 1));
        push_screen(SCR_PHOTOS);
    } else if (g_screen == SCR_VIDEOS_MENU) {
        if (g_list_sel == 0) videos_set_category_filter(VID_CAT_MOVIE);
        else if (g_list_sel == 1) videos_set_category_filter(VID_CAT_TVSHOW);
        else if (g_list_sel == 2) videos_set_category_filter(VID_CAT_MUSICVID);
        else videos_set_category_filter(-1);
        push_screen(SCR_VIDEOS);
    } else if (g_screen == SCR_PHOTOS) {
        g_photo_idx = g_list_sel;
        g_photo_zoom = 1.0f;
        g_photo_slideshow = false;
        push_screen(SCR_PHOTO_VIEW);
    } else if (g_screen == SCR_VIDEOS) {
        const struct video_item *vi = videos_get(g_list_sel);
        if (vi) {
            player_pause();
            player_wait_audio_closed(200);
            if (inni_bt_is_receiver_mode()) inni_bt_set_receiver_mode(false);
            if (video_player_open(vi, st ? st->volume_pct : 70)) {
                g_video_hud_until_ms = now_ms() + 2500;
                push_screen(SCR_VIDEO_PLAY);
            } else {
                show_toast(TR_ID(STR_CANNOT_PLAY_VIDEO), 1800);
            }
        }
    } else if (g_screen == SCR_COVERFLOW) {
        if (!g_cf_flipped) {
            g_cf_last_sel = g_list_sel;
            const char *aname = g_db.albums[cf_album_at(g_list_sel)].name;
            reset_filter_list();
            g_filter_is_album = true;
            for (int i = 0; i < g_db.track_count; i++) {
                if (strcmp(g_db.tracks[i].album, aname) == 0)
                    push_filter_index(i);
            }
            if (g_filter_count > 1)
                qsort(g_filter_indices, (size_t)g_filter_count, sizeof(int), cmp_filter_track_num);
            g_cf_track_sel = 0;
            g_cf_flipped = true;
        } else if (g_filter_count > 0) {
            if (inni_bt_is_receiver_mode()) inni_bt_set_receiver_mode(false);
            player_play_queue(g_filter_indices, g_filter_count, g_cf_track_sel);
            save_resume_state();
            g_cf_flipped = false;
            g_cf_flip_anim = 0.0f;
            g_cf_to_np_album_idx = cf_album_at(g_list_sel);
            g_cf_to_np_active = !inni_a11y_reduce_motion();
            g_cf_to_np_start_ms = now_ms();
            push_screen(SCR_NOW_PLAYING);
            g_trans_dir = 0;
        }
    } else if (g_screen == SCR_ALBUMS) {
        open_album_tracks(g_db.albums[g_list_sel].name);
    } else if (g_screen == SCR_ARTIST_ALBUMS) {
        open_artist_album_tracks(g_artist_album_groups[g_list_sel].name);
    } else if (g_screen == SCR_SONGS) {
        if (inni_bt_is_receiver_mode()) inni_bt_set_receiver_mode(false);
        play_all_tracks(g_list_sel);
        save_resume_state();
        push_screen(SCR_NOW_PLAYING);
    } else if (g_screen == SCR_FILTERED_SONGS) {
        if (g_filter_is_search && g_list_sel == 0) {
            pop_screen();
            return;
        }
        if (inni_bt_is_receiver_mode()) inni_bt_set_receiver_mode(false);
        int ridx = g_filter_is_search ? (g_list_sel - 1) : g_list_sel;
        int ti = g_filter_indices[ridx];
        player_play_queue(g_filter_indices, g_filter_count, ridx);
        if (ti >= 0 && ti < g_db.track_count &&
            ab_is_audiobook(g_db.tracks[ti].fs_path, g_db.tracks[ti].genre)) {
            uint32_t bm = ab_load_bookmark(g_db.tracks[ti].fs_path);
            if (bm > 2000) player_seek_delta_ms((int32_t)bm);
        }
        save_resume_state();
        push_screen(SCR_NOW_PLAYING);
    } else if (g_screen == SCR_QUEUE) {
        if (inni_bt_is_receiver_mode()) inni_bt_set_receiver_mode(false);
        player_jump_queue_pos(g_list_sel);
        save_resume_state();
        push_screen(SCR_NOW_PLAYING);
    } else if (g_screen == SCR_ARTISTS) {
        const char *name = g_db.artists[g_list_sel].name;
        if (build_artist_album_list(name)) {
            push_screen(SCR_ARTIST_ALBUMS);
        } else {
            show_toast(TR("Unable to load artist albums", "아티스트 앨범을 불러올 수 없습니다"), 1600);
        }
    } else if (g_screen == SCR_PLAYLISTS) {
        const struct ipod_playlist *pl = &g_db.playlists[g_list_sel];
        snprintf(g_filter_title, sizeof(g_filter_title), "%s", pl->name);
        reset_filter_list();
        for (int i = 0; i < pl->track_count; i++)
            push_filter_index(pl->track_indices[i]);
        push_screen(SCR_FILTERED_SONGS);
    } else if (g_screen == SCR_FAV_RATINGS) {
        build_cat_artists(3, fav_rating_cat_label(g_list_sel), 0, g_list_sel);
        push_screen(SCR_CAT_ARTISTS);
    } else if (g_screen == SCR_WALLPAPER || g_screen == SCR_FONT_PICKER) {
        if (g_list_sel >= 0 && g_list_sel < g_wp_count) {
            const struct wp_entry *we = &g_wp_items[g_list_sel];
            if (we->is_clear) {
                if (g_screen == SCR_FONT_PICKER) {
                    gfx_reset_default_font();
                    show_toast(TR_ID(STR_DEFAULT_FONT_RESTORED), 1200);
                } else {
                    g_wp_album_art = 0;
                    g_last_wp_art_track = -2;
                    save_meui_prefs();
                    gfx_clear_wallpaper();
                    show_toast(TR_ID(STR_WALLPAPER_CLEARED), 1200);
                }
                pop_screen();
            } else if (we->is_album_art) {
                g_wp_album_art = g_wp_album_art ? 0 : 1;
                save_meui_prefs();
                if (g_wp_album_art) {
                    g_last_wp_art_track = -2;
                    sync_album_art_wallpaper(st, true);
                    show_toast(TR_ID(STR_ALBUM_ART_WALLPAPER_ON), 1400);
                    pop_screen();
                } else {
                    gfx_clear_wallpaper();
                    show_toast(TR_ID(STR_ALBUM_ART_WALLPAPER_OFF), 1200);
                }
            } else if (we->is_dir) {
                scan_picker_dir(we->path, g_screen == SCR_FONT_PICKER);
                g_list_sel = 0; g_list_scroll = 0; g_list_scroll_anim = 0.0f;
                item_pill_clear_scope((int)g_screen);
            } else if (g_screen == SCR_FONT_PICKER) {
                if (gfx_set_custom_font(we->path)) {
                    show_toast(TR_ID(STR_FONT_APPLIED), 1400);
                    pop_screen();
                } else {
                    show_toast(TR_ID(STR_FAILED_TO_LOAD_FONT), 1400);
                }
            } else {
                show_toast(TR_ID(STR_APPLYING_WALLPAPER), 1000);
                render_current_frame(st);
                if (gfx_set_wallpaper_from_image(we->path)) {
                    g_wp_album_art = 0;
                    save_meui_prefs();
                    show_toast(TR_ID(STR_WALLPAPER_APPLIED), 1400);
                    pop_screen();
                } else {
                    show_toast(TR_ID(STR_FAILED_TO_LOAD_IMAGE), 1400);
                }
            }
        }
    } else if (g_screen == SCR_MUSIC_MENU) {
        int ids[10];
        int mc = pear_music_menu_items(ids);
        int mid = (g_list_sel >= 0 && g_list_sel < mc) ? ids[g_list_sel] : -1;
        if (mid == 0) { g_cf_flipped = false; push_screen(SCR_COVERFLOW); }
        else if (mid == 1) push_screen(SCR_PLAYLISTS);
        else if (mid == 2) push_screen(SCR_ARTISTS);
        else if (mid == 3) push_screen(SCR_ALBUMS);
        else if (mid == 4) push_screen(SCR_SONGS);
        else if (mid == 5) { genres_rebuild(&g_db); push_screen(SCR_GENRES); }
        else if (mid == 6) { years_rebuild(&g_db); push_screen(SCR_YEARS); }
        else if (mid == 7) open_audiobooks();
        else if (mid == 8) push_screen(SCR_FAV_RATINGS);
        else if (mid == 9) {
            struct inni_kbd_config kcfg;
            inni_kbd_get(&kcfg);
            g_search_len = 0; g_search_cursor = 0; g_search_buf[0] = '\0';
            g_search_lang = inni_kbd_first_enabled_lang(kcfg.enabled_langs_mask);
            g_search_page = 0;
            g_search_shift = 0;
            g_search_row = 0; g_search_col = 0;
            g_search_anim = inni_a11y_reduce_motion() ? 1.0f : 0.0f;
            hime_reset(&g_search_ime);
            push_screen(SCR_SEARCH);
        }
    } else if (g_screen == SCR_SETUP_LANG) {
        g_lang = (g_list_sel == 1) ? 1 : 0;
        gfx_set_korean_font(g_lang == 1);
        pear_set_korean(g_lang == 1);
        save_meui_prefs();
        mkdir("/mnt/sdcard/.pear", 0777);
        FILE *sf = fopen("/mnt/sdcard/.pear/setup_done", "w");
        if (sf) { fprintf(sf, "1\n"); fclose(sf); }
        if (g_nav_depth > 0) pop_screen();
        else push_screen(SCR_HOME);
    } else if (g_screen == SCR_EQ) {
        g_eq_preset = g_list_sel;
        if (g_eq_preset < 0 || g_eq_preset >= PEAR_EQ_COUNT) g_eq_preset = 0;
        player_set_eq_bands(g_pear_eq_presets[g_eq_preset].bands);
        pop_screen();
    } else if (g_screen == SCR_EXTRAS) {
        if (g_list_sel == 2) {
            fm_enter();
            push_screen(SCR_FM_RADIO);
        } else if (g_list_sel == 3) {
            fm_exit();
            player_pause();
            push_screen(SCR_VOICE_REC);
        } else if (g_list_sel == 4) {
            book_scan();
            push_screen(SCR_BOOKS);
        } else if (g_list_sel == 5) {
            g_hold_active = true;
        }
    } else if (g_screen == SCR_BOOKS) {
        if (book_open(g_list_sel, 42))
            push_screen(SCR_BOOK_READ);
    } else if (g_screen == SCR_GENRES) {
        if (g_list_sel >= 0 && g_list_sel < g_genre_count) {
            build_cat_artists(1, g_genres[g_list_sel].name, 0, 0);
            push_screen(SCR_CAT_ARTISTS);
        }
    } else if (g_screen == SCR_YEARS) {
        if (g_list_sel >= 0 && g_list_sel < g_year_count) {
            build_cat_artists(2, g_years[g_list_sel].label, g_years[g_list_sel].year, 0);
            push_screen(SCR_CAT_ARTISTS);
        }
    } else if (g_screen == SCR_CAT_ARTISTS) {
        if (g_list_sel == 0) {
            if (build_filtered_album_list(g_cat_mode, g_cat_label, g_cat_year, g_cat_rating))
                push_screen(SCR_ARTIST_ALBUMS);
        } else if (g_list_sel >= 1 && g_list_sel <= g_cat_artist_count) {
            if (build_artist_album_list(g_cat_artists[g_list_sel - 1]))
                push_screen(SCR_ARTIST_ALBUMS);
        }
    } else if (g_screen == SCR_SMART_MIXES) {
        int *idxs = malloc(sizeof(int) * (size_t)(g_db.track_count > 0 ? g_db.track_count : 1));
        if (idxs) {
            int cnt = pear_smart_mix_collect(&g_db, g_list_sel, idxs, g_db.track_count);
            if (cnt > 0) {
                if (inni_bt_is_receiver_mode()) inni_bt_set_receiver_mode(false);
                player_set_shuffle(true);
                player_play_queue(idxs, cnt, rand() % cnt);
                save_resume_state();
                push_screen(SCR_NOW_PLAYING);
            }
            free(idxs);
        }
    } else if (g_screen == SCR_SETTINGS) {
        switch (g_list_sel) {
            case 0: g_about_card = 0; push_screen(SCR_ABOUT); break;
            case 1: {
                enum shuffle_mode next_sm = (st->shuffle_mode == SHUFFLE_OFF) ? SHUFFLE_SONGS
                                          : (st->shuffle_mode == SHUFFLE_SONGS ? SHUFFLE_ALBUMS : SHUFFLE_OFF);
                player_set_shuffle_mode(next_sm);
                break;
            }
            case 2: open_dropdown(DD_REPEAT, st); break;
            case 3: push_screen(SCR_EQ); g_list_sel = g_eq_preset; break;
            case 4: open_dropdown(DD_TIMEOUT, st); break;
            case 5: g_slider_orig = g_brightness; g_slider_open = true; break;
            case 6: g_bat_pct_in_bar = g_bat_pct_in_bar ? 0 : 1; break;
            case 7: g_time_in_title = g_time_in_title ? 0 : 1; break;
            case 8: push_screen(SCR_BT_MENU); break;
            case 9: push_screen(SCR_SETUP_LANG); g_list_sel = g_lang; break;
            case 10: push_screen(SCR_ADVANCED_SETTINGS); break;
        }
    } else if (g_screen == SCR_BT_MENU) {
        switch (g_list_sel) {
            case 0:
                inni_bt_set_enabled(!inni_bt_is_enabled());
                show_toast(inni_bt_is_enabled() ? TR_ID(STR_BLUETOOTH_ON)
                                              : TR_ID(STR_BLUETOOTH_OFF), 1200);
                break;
            case 1: {
                bool next_rx = !inni_bt_is_receiver_mode();
                if (next_rx && st->playing) player_pause();
                inni_bt_set_receiver_mode(next_rx);
                show_toast(next_rx ? TR_ID(STR_BT_RECEIVER_MODE_ON)
                                   : TR_ID(STR_BT_RECEIVER_MODE_OFF), 1200);
                break;
            }
            case 2: push_screen(SCR_BT_PAIRED); break;
            case 3: push_screen(SCR_BT_NEW); break;
            case 4: push_screen(SCR_BT_FORGET); break;
        }
    } else if (g_screen == SCR_BT_PAIRED || g_screen == SCR_BT_NEW) {
        if (g_list_sel >= 0 && g_list_sel < g_bt_dev_count) {
            const struct inni_bt_device *dev = &g_bt_devs[g_list_sel];
            if (dev->connected) {
                inni_bt_disconnect();
                show_toast(TR_ID(STR_DISCONNECTING), 1200);
            } else {
                bt_connect_best_codec(dev->bdaddr);
                show_toast(TR_ID(STR_CONNECTING), 1500);
            }
        }
    } else if (g_screen == SCR_BT_FORGET) {
        if (g_list_sel >= 0 && g_list_sel < g_bt_dev_count) {
            inni_bt_forget_device(g_bt_devs[g_list_sel].bdaddr);
            refresh_bt_sublist();
            show_toast(TR_ID(STR_DEVICE_FORGOTTEN), 1200);
        }
    } else if (g_screen == SCR_ADVANCED_SETTINGS) {
        switch (g_list_sel) {
            case 0:
                g_safe_vol_enabled = g_safe_vol_enabled ? 0 : 1;
                g_safe_vol_acked = false;
                save_meui_prefs();
                break;
            case 1: open_dropdown(DD_SOURCE, st); break;
            case 2: open_dropdown(DD_TIMEOUT, st); break;
            case 3: open_dropdown(DD_VOL_STEP, st); break;
            case 4: open_dropdown(DD_SEEK_STEP, st); break;
            case 5: scan_picker_dir("/mnt/sdcard", true); push_screen(SCR_FONT_PICKER); break;
            case 6: reload_library(); show_toast(TR_ID(STR_LIBRARY_REFRESHED), 1200); break;
            case 7: launch_system_settings(); break;
            case 8: push_screen(SCR_HOLD_SETTINGS); break;
            case 9:
                g_show_years = g_show_years ? 0 : 1;
                save_meui_prefs();
                break;
            case 10:
                g_show_ratings = g_show_ratings ? 0 : 1;
                save_meui_prefs();
                break;
        }
    } else if (g_screen == SCR_HOLD_SETTINGS) {
        if (g_list_sel == 0) {
            g_hold_enabled = g_hold_enabled ? 0 : 1;
            if (!g_hold_enabled) g_hold_active = false;
            save_meui_prefs();
        } else if (g_list_sel == 1) {
            g_screen_off_media_keys = g_screen_off_media_keys ? 0 : 1;
            save_meui_prefs();
        }
    }
}

static bool meui_wheel_allow_wrap(int cur, int total, int dir, int tag);

static void handle_non_select_button(uint32_t btn, int ev_value)
{
    /* Photo Full View controls: clickwheel = zoom, Menu = back, Prev/Next = photo, Play = 1m slideshow */
    if (g_screen == SCR_VIDEO_PLAY && !g_ctx_open && !g_pl_pick_open && !g_vol_warn_open) {
        if (ev_value < 1) return;
        if (btn == INNI_BTN_SELECT || btn == INNI_BTN_MENU)
        g_abc_active = false;
    if (btn == INNI_BTN_MENU) {
            video_player_close();
            pop_screen();
        } else if (btn == INNI_BTN_PLAY) {
            video_player_toggle_pause();
            g_video_hud_until_ms = now_ms() + 2500;
        } else if (btn == INNI_BTN_RIGHT) {
            video_player_seek_delta_ms((int64_t)g_seek_sec * 1000LL);
            g_video_hud_until_ms = now_ms() + 2500;
        } else if (btn == INNI_BTN_LEFT) {
            video_player_seek_delta_ms(-(int64_t)g_seek_sec * 1000LL);
            g_video_hud_until_ms = now_ms() + 2500;
        } else if (btn == INNI_BTN_SCROLL_FWD) {
            request_volume_delta(g_vol_step);
            struct player_status vst; player_get_status(&vst);
            video_player_set_volume(vst.volume_pct);
            g_video_hud_until_ms = now_ms() + 2500;
        } else if (btn == INNI_BTN_SCROLL_BACK) {
            request_volume_delta(-g_vol_step);
            struct player_status vst; player_get_status(&vst);
            video_player_set_volume(vst.volume_pct);
            g_video_hud_until_ms = now_ms() + 2500;
        }
        return;
    }

    if (g_screen == SCR_PHOTO_VIEW && !g_ctx_open && !g_pl_pick_open && !g_vol_warn_open) {
        if (ev_value < 1) return;
        int pcnt = photos_count();
        if (btn == INNI_BTN_SELECT || btn == INNI_BTN_MENU)
        g_abc_active = false;
    if (btn == INNI_BTN_MENU) {
            g_photo_slideshow = false;
            pop_screen();
        } else if (btn == INNI_BTN_SCROLL_FWD) {
            g_photo_zoom += 0.25f;
            if (g_photo_zoom > 4.0f) g_photo_zoom = 4.0f;
            g_photo_zoom_hud_ms = now_ms() + 1200;
        } else if (btn == INNI_BTN_SCROLL_BACK) {
            g_photo_zoom -= 0.25f;
            if (g_photo_zoom < 1.0f) g_photo_zoom = 1.0f;
            g_photo_zoom_hud_ms = now_ms() + 1200;
        } else if (btn == INNI_BTN_RIGHT && pcnt > 0) {
            g_photo_idx = (g_photo_idx + 1) % pcnt;
            g_photo_zoom = 1.0f;
            g_photo_slide_ms = now_ms();
        } else if (btn == INNI_BTN_LEFT && pcnt > 0) {
            g_photo_idx = (g_photo_idx + pcnt - 1) % pcnt;
            g_photo_zoom = 1.0f;
            g_photo_slide_ms = now_ms();
        } else if (btn == INNI_BTN_PLAY && pcnt > 0) {
            g_photo_slideshow = !g_photo_slideshow;
            g_photo_slide_ms = now_ms();
            show_toast(g_photo_slideshow ? TR_ID(STR_SLIDESHOW_ON_60S)
                                         : TR_ID(STR_SLIDESHOW_OFF), 1200);
        }
        return;
    }

    /* Search Keyboard: Figma keyboard navigation */
    if (g_screen == SCR_SEARCH && !g_ctx_open && !g_vol_warn_open) {
        if (ev_value < 1) return;
        if (btn == INNI_BTN_SELECT || btn == INNI_BTN_MENU)
            g_abc_active = false;
        int rlen = meui_search_row_len(g_search_row);
        if (btn == INNI_BTN_MENU) {
            pop_screen();
        } else if (btn == INNI_BTN_PLAY) {
            execute_search_query();
        } else if (btn == INNI_BTN_SCROLL_FWD) {
            g_search_row = (g_search_row + 1) % 4;
            int nl = meui_search_row_len(g_search_row);
            if (g_search_col >= nl) g_search_col = nl - 1;
        } else if (btn == INNI_BTN_SCROLL_BACK) {
            g_search_row = (g_search_row + 3) % 4;
            int nl = meui_search_row_len(g_search_row);
            if (g_search_col >= nl) g_search_col = nl - 1;
        } else if (btn == INNI_BTN_RIGHT) {
            g_search_col = (g_search_col + 1) % rlen;
        } else if (btn == INNI_BTN_LEFT) {
            g_search_col = (g_search_col + rlen - 1) % rlen;
        }
        return;
    }

    if (g_screen == SCR_BOOK_READ) {
        if (ev_value < 1) return;
        int vis = (UI_H - 38 - 22) / 26;
        if (vis < 1) vis = 1;
        if (btn == INNI_BTN_MENU) {
            book_close();
            pop_screen();
        } else if (btn == INNI_BTN_SCROLL_FWD) {
            g_book_scroll += 3;
            if (g_book_scroll > g_book_line_count - vis) g_book_scroll = g_book_line_count - vis;
            if (g_book_scroll < 0) g_book_scroll = 0;
        } else if (btn == INNI_BTN_SCROLL_BACK) {
            g_book_scroll -= 3;
            if (g_book_scroll < 0) g_book_scroll = 0;
        } else if (btn == INNI_BTN_RIGHT || btn == INNI_BTN_SELECT) {
            g_book_scroll += vis;
            if (g_book_scroll > g_book_line_count - vis) g_book_scroll = g_book_line_count - vis;
            if (g_book_scroll < 0) g_book_scroll = 0;
        } else if (btn == INNI_BTN_LEFT) {
            g_book_scroll -= vis;
            if (g_book_scroll < 0) g_book_scroll = 0;
        }
        return;
    }

    /* Voice Recorder screen intercepts Play (pause/resume), Wheel (mic gain), Select (start/stop), Menu (save & exit) */
    if (g_screen == SCR_VOICE_REC) {
        if (ev_value < 1) return;
        if (btn == INNI_BTN_MENU) {
            vrec_stop(true);
            pop_screen();
        } else if (btn == INNI_BTN_PLAY) {
            if (g_vrec_active)
                g_vrec_paused = !g_vrec_paused;
        } else if (btn == INNI_BTN_SCROLL_FWD) {
            if (g_vrec_gain_db < 30) g_vrec_gain_db += 6;
            if (g_vrec_active) inni_audio_set_recording_pga_db(g_vrec_gain_db);
        } else if (btn == INNI_BTN_SCROLL_BACK) {
            if (g_vrec_gain_db > 0) g_vrec_gain_db -= 6;
            if (g_vrec_active) inni_audio_set_recording_pga_db(g_vrec_gain_db);
        } else if (btn == INNI_BTN_SELECT) {
            struct player_status pst;
            player_get_status(&pst);
            handle_short_select(&pst);
        }
        return;
    }

    /* FM Radio screen intercepts Play (mute), Left/Right (tune), Wheel (volume), Menu (exit) */
    if (g_screen == SCR_FM_RADIO) {
        if (ev_value < 1) return;
        if (btn == INNI_BTN_MENU) {
            fm_exit();
            pop_screen();
        } else if (btn == INNI_BTN_PLAY) {
            g_fm_muted = !g_fm_muted;
            inni_fm_set_mute(g_fm_muted);
        } else if (btn == INNI_BTN_LEFT || btn == INNI_BTN_RIGHT) {
            g_fm_freq_hz += (btn == INNI_BTN_RIGHT) ? 100000 : -100000;
            if (g_fm_freq_hz > 108000000) g_fm_freq_hz = 87500000;
            if (g_fm_freq_hz < 87500000)  g_fm_freq_hz = 108000000;
            inni_fm_tune(g_fm_freq_hz);
            g_fm_rssi = inni_fm_get_rssi();
            g_fm_stereo = inni_fm_is_stereo();
        } else if (btn == INNI_BTN_SCROLL_FWD) {
            request_volume_delta(g_vol_step);
        } else if (btn == INNI_BTN_SCROLL_BACK) {
            request_volume_delta(-g_vol_step);
        } else if (btn == INNI_BTN_SELECT) {
            struct player_status pst;
            player_get_status(&pst);
            handle_short_select(&pst);
        }
        return;
    }

    /* Global Media Controls: Prev/Next & Play/Pause ALWAYS control media on every other page */
    if (btn == INNI_BTN_PLAY) {
        if (ev_value == 1) {
            g_play_held = true;
            g_play_hold_fired = false;
            g_play_press_ms = now_ms();
        } else if (ev_value == 0) {
            if (g_play_held && !g_play_hold_fired) {
                trigger_play_pause();
            }
            g_play_held = false;
        }
        return;
    }
    if (btn == INNI_BTN_LEFT || btn == INNI_BTN_RIGHT) {
        if (ev_value == 1) {
            g_media_held_btn = btn;
            g_media_seek_fired = false;
            g_media_press_ms = now_ms();
            g_media_last_seek_ms = g_media_press_ms;
        } else if (ev_value == 0) {
            if (g_media_held_btn == btn && !g_media_seek_fired) {
                if (inni_bt_is_receiver_mode()) {
                    inni_bt_receiver_send_control(btn == INNI_BTN_RIGHT
                                                ? INNI_BT_RECEIVER_NEXT
                                                : INNI_BT_RECEIVER_PREVIOUS);
                } else {
                    if (btn == INNI_BTN_RIGHT) player_next();
                    else player_prev();
                    save_resume_state();
                }
            }
            g_media_held_btn = INNI_BTN_NONE;
            g_media_seek_fired = false;
        }
        return;
    }

    if (ev_value < 1)
        return;

    if (g_vol_warn_open) {
        if (btn == INNI_BTN_MENU) g_vol_warn_open = false;
        else if (btn == INNI_BTN_SCROLL_BACK) g_vol_warn_sel = 0;
        else if (btn == INNI_BTN_SCROLL_FWD) g_vol_warn_sel = 1;
        return;
    }

    if (g_slider_open) {
        if (btn == INNI_BTN_SELECT || btn == INNI_BTN_MENU)
        g_abc_active = false;
    if (btn == INNI_BTN_MENU) {
            g_brightness = g_slider_orig;
            inni_backlight_set_percent(g_brightness);
            g_slider_open = false;
        } else if (btn == INNI_BTN_SCROLL_FWD || btn == INNI_BTN_RIGHT) {
            g_brightness += 5;
            if (g_brightness > 100) g_brightness = 100;
            inni_backlight_set_percent(g_brightness);
        } else if (btn == INNI_BTN_SCROLL_BACK || btn == INNI_BTN_LEFT) {
            g_brightness -= 5;
            if (g_brightness < 1) g_brightness = 1;
            inni_backlight_set_percent(g_brightness);
        }
        return;
    }

    if (g_dd_open) {
        int n = dd_option_count(g_dd_kind);
        if (btn == INNI_BTN_MENU) g_dd_open = false;
        else if (btn == INNI_BTN_SCROLL_FWD && n > 0) g_dd_sel = (g_dd_sel + 1) % n;
        else if (btn == INNI_BTN_SCROLL_BACK && n > 0) g_dd_sel = (g_dd_sel + n - 1) % n;
        return;
    }

    if (g_pl_pick_open) {
        if (btn == INNI_BTN_MENU) g_pl_pick_open = false;
        else if (btn == INNI_BTN_SCROLL_FWD && g_pl_pick_count > 0) g_pl_pick_sel = (g_pl_pick_sel + 1) % g_pl_pick_count;
        else if (btn == INNI_BTN_SCROLL_BACK && g_pl_pick_count > 0) g_pl_pick_sel = (g_pl_pick_sel + g_pl_pick_count - 1) % g_pl_pick_count;
        return;
    }

    if (g_ctx_open) {
        int n_ctx = ctx_item_count();
        if (btn == INNI_BTN_MENU) g_ctx_open = false;
        else if (btn == INNI_BTN_SCROLL_FWD) g_ctx_sel = (g_ctx_sel + 1) % n_ctx;
        else if (btn == INNI_BTN_SCROLL_BACK) g_ctx_sel = (g_ctx_sel + n_ctx - 1) % n_ctx;
        return;
    }

    if (g_screen == SCR_ABOUT) {
        if (btn == INNI_BTN_MENU) pop_screen();
        else if (btn == INNI_BTN_SCROLL_FWD) g_about_card = (g_about_card + 1) % 3; else if (btn == INNI_BTN_SCROLL_BACK) g_about_card = (g_about_card + 2) % 3;
        return;
    }

    if (g_screen == SCR_COVERFLOW && g_cf_flipped) {
        if (btn == INNI_BTN_MENU) { g_cf_flipped = false; return; }
        if (g_filter_count > 0) {
            if (btn == INNI_BTN_SCROLL_FWD) { if (g_cf_track_sel < g_filter_count - 1) g_cf_track_sel++; }
            else if (btn == INNI_BTN_SCROLL_BACK) { if (g_cf_track_sel > 0) g_cf_track_sel--; }
        }
        return;
    }

    if (g_screen == SCR_NOW_PLAYING) {
        if (btn == INNI_BTN_MENU) { g_np_view_mode = 0; g_show_lyrics = false; pop_screen(); }
        else if (g_np_view_mode == 1) {
            /* Scrubber: 1s per tick with wheel acceleration */
            if (btn == INNI_BTN_SCROLL_FWD || btn == INNI_BTN_SCROLL_BACK) {
                static uint64_t s_last_scrub_ms = 0;
                static int s_scrub_streak = 0;
                static int s_scrub_dir = 0;
                int dir = (btn == INNI_BTN_SCROLL_FWD) ? 1 : -1;
                uint64_t now = now_ms();
                if (dir == s_scrub_dir && (now - s_last_scrub_ms) < 280) {
                    s_scrub_streak++;
                } else {
                    s_scrub_streak = 0;
                    s_scrub_dir = dir;
                }
                s_last_scrub_ms = now;
                int step_sec = 1;
                if (s_scrub_streak >= 16) step_sec = 10;
                else if (s_scrub_streak >= 10) step_sec = 5;
                else if (s_scrub_streak >= 5) step_sec = 2;
                player_seek_delta_ms(dir * step_sec * 1000);
            }
        } else if (g_np_view_mode == 2) {
            /* Star Rating */
            struct player_status pst;
            player_get_status(&pst);
            if (pst.has_track && pst.track_idx >= 0 && pst.track_idx < g_db.track_count) {
                int r = (int)g_db.tracks[pst.track_idx].rating;
                if (btn == INNI_BTN_SCROLL_FWD) r += 10;
                else if (btn == INNI_BTN_SCROLL_BACK) r -= 10;
                if (r < 0) r = 0;
                if (r > 100) r = 100;
                g_db.tracks[pst.track_idx].rating = (uint8_t)r;
            }
        } else if (g_np_view_mode == 3) {
            /* Shuffle selector (Off | Songs | Albums): wheel changes mode immediately */
            struct player_status pst;
            player_get_status(&pst);
            int cur = (int)pst.shuffle_mode;
            int next = cur + ((btn == INNI_BTN_SCROLL_FWD) ? 1 : ((btn == INNI_BTN_SCROLL_BACK) ? -1 : 0));
            if (next < 0) next = 0;
            if (next > 2) next = 2;
            if (next != cur) {
                pear_play_click();
                player_set_shuffle_mode((enum shuffle_mode)next);
            }
        } else if (g_np_view_mode == 4) {
            /* Repeat selector (Off | One | All): wheel changes mode immediately */
            struct player_status pst;
            player_get_status(&pst);
            int cur = (pst.repeat == REPEAT_ONE) ? 1 : ((pst.repeat == REPEAT_ALL) ? 2 : 0);
            int next = cur + ((btn == INNI_BTN_SCROLL_FWD) ? 1 : ((btn == INNI_BTN_SCROLL_BACK) ? -1 : 0));
            if (next < 0) next = 0;
            if (next > 2) next = 2;
            if (next != cur) {
                pear_play_click();
                enum repeat_mode rm = (next == 1) ? REPEAT_ONE : ((next == 2) ? REPEAT_ALL : REPEAT_OFF);
                player_set_repeat(rm);
            }
        } else {
            if (btn == INNI_BTN_SCROLL_FWD) request_volume_delta(g_vol_step);
            else if (btn == INNI_BTN_SCROLL_BACK) request_volume_delta(-g_vol_step);
        }
        return;
    }

    if (g_screen == SCR_HOME) {
        if (btn == INNI_BTN_SCROLL_FWD || btn == INNI_BTN_SCROLL_BACK) {
            int dir = (btn == INNI_BTN_SCROLL_FWD) ? 1 : -1;
            int next = g_home_sel + dir;
            if (next < 0) next = 0;
            else if (next >= NUM_HOME_ITEMS) next = NUM_HOME_ITEMS - 1;
            if (next != g_home_sel) {
                pear_play_click();
                g_home_sel = next;
            }
        }
        return;
    }

    if (btn == INNI_BTN_SELECT || btn == INNI_BTN_MENU)
        g_abc_active = false;
    if (btn == INNI_BTN_MENU) {
        pop_screen();
        return;
    }

    int total = current_list_count();
    if (total <= 0) return;

    if (btn == INNI_BTN_SCROLL_FWD || btn == INNI_BTN_SCROLL_BACK) {
        int dir = (btn == INNI_BTN_SCROLL_FWD) ? 1 : -1;
        uint64_t tnow = now_ms();
        bool smooth = inni_wheel_pads_is_enabled();
        uint64_t fast_win_ms = 95;
        uint64_t elapsed_ms = tnow - g_scroll_last_ms;
        bool same_dir = dir == g_scroll_last_dir && g_scroll_last_ms != 0;
        bool fast_by_velocity = smooth && inni_wheel_pads_is_fast_scroll();
        if (!smooth && same_dir && elapsed_ms <= fast_win_ms)
            g_scroll_fast_streak++;
        else if (!smooth)
            g_scroll_fast_streak = 1;
        else
            g_scroll_fast_streak = 0;
        g_scroll_last_dir = dir;
        g_scroll_last_ms = tnow;

        static int s_abc_div = 0;
        static uint64_t s_abc_ignore_until_ms = 0;
        if (!g_abc_active || !same_dir) s_abc_div = 0;
        int abc_thresh = 12;
        bool want_abc = screen_is_abc_sortable(g_screen) && total >= 20 &&
            (g_abc_active ||
             (smooth ? fast_by_velocity : g_scroll_fast_streak >= abc_thresh));
        if (want_abc && !g_abc_active) {
            int step = (total > 64) ? (total / 64) : 1;
            int prev = -1, transitions = 0, inversions = 0, distinct = 0;
            char tmp_l[8];
            for (int i = 0; i < total; i += step) {
                int b = meui_abc_bucket(list_item_sort_name(i), tmp_l, sizeof(tmp_l));
                if (prev >= 0 && b != prev) {
                    transitions++;
                    if (b < prev) inversions++;
                    else distinct++;
                } else if (prev < 0) {
                    distinct = 1;
                }
                prev = b;
            }
            if (distinct < 3 || (inversions > 1 && inversions * 10 > transitions))
                want_abc = false;
        }
        if (want_abc) {
            bool was_active = g_abc_active;
            g_abc_active = true;
            g_abc_until_ms = tnow + 800;
            if (!was_active) {
                /* On activation: show current letter and ignore leftover activation spin inputs */
                meui_abc_bucket(list_item_sort_name(g_list_sel), g_abc_label, sizeof(g_abc_label));
                s_abc_div = 0;
                s_abc_ignore_until_ms = tnow + 80;
                inni_wheel_pads_flush_pending();
                return;
            }
            if (tnow < s_abc_ignore_until_ms)
                return;
            if (smooth) {
                int div = inni_wheel_pads_abc_step_divider();
                if (++s_abc_div < div) return;
                s_abc_div = 0;
            }
            bool allow_wrap = meui_wheel_allow_wrap(g_list_sel, total, dir, (int)g_screen);
            char cur_l[8] = "";
            int cur_b = meui_abc_bucket(list_item_sort_name(g_list_sel), cur_l, sizeof(cur_l));
            int next_idx = g_list_sel;
            for (int step = 1; step < total; step++) {
                int cand = g_list_sel + dir * step;
                if (cand < 0 || cand >= total) {
                    if (!allow_wrap) {
                        next_idx = (dir < 0) ? 0 : (total - 1);
                        break;
                    }
                    cand = (cand + total) % total;
                }
                char cl[8] = "";
                int cb = meui_abc_bucket(list_item_sort_name(cand), cl, sizeof(cl));
                if (cb != cur_b) {
                    next_idx = cand;
                    snprintf(g_abc_label, sizeof(g_abc_label), "%s", cl);
                    break;
                }
            }
            g_list_sel = next_idx;
            if (g_screen == SCR_COVERFLOW) {
                g_list_scroll = g_list_sel;
                g_list_scroll_anim = (float)g_list_sel;
            }
            if (!g_abc_label[0])
                meui_abc_bucket(list_item_sort_name(g_list_sel), g_abc_label, sizeof(g_abc_label));
        } else {
            bool allow_wrap = meui_wheel_allow_wrap(g_list_sel, total, dir, (int)g_screen);
            int accel = 1;
            if (!smooth && total >= 12 && g_scroll_fast_streak >= 4) {
                if (g_scroll_fast_streak >= 12) accel = (total >= 200) ? 8 : 5;
                else if (g_scroll_fast_streak >= 8) accel = 3;
                else accel = 2;
            }
            if (accel == 1) {
                int next = g_list_sel + dir;
                if (next < 0) next = 0;
                else if (next >= total) next = total - 1;
                if (next != g_list_sel) {
                    pear_play_click();
                    g_list_sel = next;
                }
            } else {
                int next = g_list_sel + dir * accel;
                if (next < 0) next = 0;
                else if (next >= total) next = total - 1;
                if (next != g_list_sel) {
                    pear_play_click();
                    g_list_sel = next;
                }
            }
        }
    }
}

static bool meui_wheel_allow_wrap(int cur, int total, int dir, int tag)
{
    if (total <= 1 || !inni_wheel_pads_is_enabled())
        return true;

    static uint32_t s_wrap_gen = 0;
    static int      s_wrap_tag = -1;
    static bool     s_can_wrap_start = false;
    static bool     s_can_wrap_end = false;

    uint32_t tgen = inni_wheel_pads_get_touch_gen();
    if (tgen != s_wrap_gen || tag != s_wrap_tag) {
        s_wrap_gen = tgen;
        s_wrap_tag = tag;
        s_can_wrap_start = (cur == 0);
        s_can_wrap_end = (cur >= total - 1);
    }

    bool allowed = false;
    if (dir < 0 && cur == 0)
        allowed = s_can_wrap_start;
    else if (dir > 0 && cur >= total - 1)
        allowed = s_can_wrap_end;

    s_can_wrap_start = false;
    s_can_wrap_end = false;
    return allowed;
}

static void on_signal(int sig) { (void)sig; g_should_exit = true; }

static void meui_publish_mod_track(const char *ev, const struct ipod_track *t, uint32_t pos_ms, bool playing)
{
    if (!t) return;
    struct inni_mod_track mt;
    memset(&mt, 0, sizeof(mt));
    snprintf(mt.title, sizeof(mt.title), "%s", t->title ? t->title : "");
    snprintf(mt.artist, sizeof(mt.artist), "%s", t->artist ? t->artist : "");
    snprintf(mt.album, sizeof(mt.album), "%s", t->album ? t->album : "");
    snprintf(mt.path, sizeof(mt.path), "%s", t->fs_path ? t->fs_path : "");
    mt.duration_ms = t->duration_ms;
    mt.position_ms = pos_ms;
    mt.track_num = t->track_num;
    mt.playing = playing;
    inni_mod_publish_track(ev, &mt);
}

int main(void)
{
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);

    inni_init();
    inni_pmic_tune_accdet_debounce();
    apply_base_low_power();
    init_bluetooth_callbacks();
    gfx_init();
    {
        char saved_theme[256] = "";
        /* Pear is a pure iPod Classic 7G UI — do not load external Innioasis themes */
        (void)saved_theme;
    }
    album_art_init();
    photos_init();
    videos_init();
    load_prefs();
    gfx_set_korean_font(g_lang == 1);
    pear_set_korean(g_lang == 1);
    if (access("/mnt/sdcard/.pear/setup_done", F_OK) != 0) {
        g_screen = SCR_SETUP_LANG;
        g_list_sel = g_lang;
    }
    inni_backlight_set_percent(g_brightness);
    {
        struct inni_wheel_config wcfg;
        inni_wheel_reload_config();
        inni_wheel_get_config(&wcfg);
        if (wcfg.smooth_enabled && inni_wheel_pads_available())
            inni_wheel_pads_set_enabled(true);
    }

    ipod_db_init(&g_db);
    load_library_with_ui(true);
    player_init(&g_db);
    load_resume_state();
    inni_mod_ensure_daemon();
    inni_mod_init("meui");

    bool dirty = true;
    uint32_t last_sec = 0xFFFFFFFFU;
    int  last_min = -1;
    bool last_playing = false;
    bool last_has_track = false;
    int  last_track_idx = -1;
    int  last_bat_pct = -1;
    bool last_bat_chg = false;
    bool last_bt_conn = false;
    bool last_bt_en = false;
    int  last_bt_cnt = -1;
    int  last_mod_vol = -1;
    uint32_t mod_played_ms = 0;
    uint64_t mod_last_acc_ms = now_ms();
    bool mod_scrobbled = false;

    uint64_t last_hw_poll_ms = 0;
    uint64_t last_resume_save_ms = now_ms();
    g_last_activity_ms = now_ms();
    g_usb_was_online = inni_power_usb_data_online();
    g_jack_was_inserted = inni_jack_is_inserted();
    g_cached_bat_pct = inni_battery_percent();
    g_cached_bat_chg = inni_battery_is_charging();
    g_cached_bt_conn = inni_bt_is_connected();

    while (!g_should_exit) {
        if (inni_mod_is_screen_taken()) {
            inni_mod_ack_takeover();
            while (inni_mod_is_screen_taken() && !g_should_exit)
                usleep(40000);
            struct inni_input_event fl;
            while (inni_input_poll(&fl, 0) > 0) {}
            dirty = true;
            continue;
        }
        uint64_t tnow = now_ms();

        /* 0. Monitor USB, Headphone Jack, Battery & Bluetooth Status (every 1000ms for low power) */
        if (tnow - last_hw_poll_ms >= 1000) {
            last_hw_poll_ms = tnow;

            static bool s_vbus_was_online = false;
            bool vbus_now = inni_power_usb_online();
            if (vbus_now && !s_vbus_was_online && g_screen_off) {
                struct player_status pst;
                player_get_status(&pst);
                exit_screen_off(&pst);
                dirty = true;
            }
            s_vbus_was_online = vbus_now;

            bool usb_now = inni_power_usb_data_online();
            if (usb_now && !g_usb_was_online && !inni_usb_is_serial_active()) {
                g_usb_charge_only = false;
                enter_usb_mode();
                dirty = true;
            } else if (!usb_now) {
                g_usb_charge_only = false;
                if (g_usb_active) {
                    exit_usb_mode(false);
                    dirty = true;
                }
            } else if (g_usb_active && inni_usb_check_host_ejected()) {
                exit_usb_mode(true);
                dirty = true;
            }
            g_usb_was_online = usb_now;

            bool jack_now = inni_jack_is_inserted();
            if (g_jack_was_inserted && !jack_now) {
                inni_audio_on_jack_unplug();
                if (!inni_bt_is_connected()) {
                    struct player_status pst;
                    player_get_status(&pst);
                    if (pst.playing) {
                        player_pause();
                        save_resume_state();
                        show_toast(TR_ID(STR_HEADPHONES_UNPLUGGED), 1600);
                        dirty = true;
                    }
                    g_safe_vol_acked = false;
                }
            } else if (!g_jack_was_inserted && jack_now) {
                inni_audio_on_jack_settled();
            }
            g_jack_was_inserted = jack_now;

            bool bt_conn = false;
            char bt_name[64] = "";
            if (inni_bt_poll_connection_notify(&bt_conn, bt_name, sizeof(bt_name))) {
                char msg[96];
                if (bt_conn) {
                    if (bt_name[0])
                        snprintf(msg, sizeof(msg), "%s: %s", TR_ID(STR_BT_CONNECTED), bt_name);
                    else
                        snprintf(msg, sizeof(msg), "%s", TR_ID(STR_BLUETOOTH_CONNECTED));
                    show_toast(msg, 2000);
                } else {
                    player_pause();
                    save_resume_state();
                    show_toast(TR_ID(STR_BLUETOOTH_DISCONNECTED), 2000);
                }
                g_bt_ev_connected = 0;
                g_bt_ev_disconnected = 0;
                dirty = true;
            } else if (g_bt_ev_connected) {
                g_bt_ev_connected = 0;
                const char *bn = inni_bt_get_connected_name();
                char msg[96];
                if (bn && bn[0])
                    snprintf(msg, sizeof(msg), "%s: %s", TR_ID(STR_BT_CONNECTED), bn);
                else
                    snprintf(msg, sizeof(msg), "%s", TR_ID(STR_BLUETOOTH_CONNECTED));
                show_toast(msg, 2000);
                dirty = true;
            } else if (g_bt_ev_disconnected) {
                g_bt_ev_disconnected = 0;
                player_pause();
                save_resume_state();
                show_toast(TR_ID(STR_BLUETOOTH_DISCONNECTED), 2000);
                dirty = true;
            }

            /* Live status change detection (skip UI-only sysfs reads when screen is off) */
            if (!g_screen_off) {
                int  bp = inni_battery_percent();
                bool bc = inni_battery_is_charging();
                bool btc = inni_bt_is_connected();
                bool bte = inni_bt_is_enabled();
                g_cached_bat_pct = bp;
                g_cached_bat_chg = bc;
                g_cached_bt_conn = btc;
                if (bp != last_bat_pct || bc != last_bat_chg || btc != last_bt_conn || bte != last_bt_en) {
                    last_bat_pct = bp;
                    last_bat_chg = bc;
                    last_bt_conn = btc;
                    last_bt_en = bte;
                    dirty = true;
                }
                if (g_screen == SCR_BT_NEW || g_screen == SCR_BT_PAIRED || g_screen == SCR_BT_FORGET) {
                    refresh_bt_sublist();
                    if (g_bt_dev_count != last_bt_cnt) {
                        last_bt_cnt = g_bt_dev_count;
                        dirty = true;
                    }
                }
            }
        }

        /* Process Bluetooth AVRCP Controls */
        if (g_bt_avrcp_op != 0 && !g_usb_active) {
            uint8_t op = g_bt_avrcp_op;
            g_bt_avrcp_op = 0;
            if (op == 0x44) {
                struct player_status pst; player_get_status(&pst);
                if (!pst.playing) trigger_play_pause();
            } else if (op == 0x46 || op == 0x45) {
                player_pause(); save_resume_state();
            } else if (op == 0x4B) {
                player_next(); save_resume_state();
            } else if (op == 0x4C) {
                player_prev(); save_resume_state();
            } else if (op == 0x41) {
                request_volume_delta(g_vol_step);
            } else if (op == 0x42) {
                request_volume_delta(-g_vol_step);
            }
            dirty = true;
        }

        /* Resolve pending MFB multi-click */
        if (g_mfb_clicks > 0 && (now_ms() - g_mfb_last_ms >= 450)) {
            int clicks = g_mfb_clicks;
            g_mfb_clicks = 0;
            if (!g_usb_active) {
                if (clicks == 1) trigger_play_pause();
                else if (clicks == 2) { player_next(); save_resume_state(); }
                else if (clicks >= 3) { player_prev(); save_resume_state(); }
                dirty = true;
            }
        }

        struct player_status st;
        player_get_status(&st);

        /* Detect Play/Pause or Track changes immediately */
        if (st.playing != last_playing || st.has_track != last_has_track || st.track_idx != last_track_idx) {
            bool prev_playing = last_playing;
            int  prev_track_idx = last_track_idx;
            last_playing = st.playing;
            last_has_track = st.has_track;
            last_track_idx = st.track_idx;
            dirty = true;

            /* Publish track lifecycle events to Nugget Modules daemon */
            if (st.track_idx != prev_track_idx) {
                if (prev_track_idx >= 0 && prev_track_idx < g_db.track_count && !mod_scrobbled) {
                    const struct ipod_track *pt = &g_db.tracks[prev_track_idx];
                    uint32_t pdur = pt->duration_ms / 1000;
                    uint32_t pplay = mod_played_ms / 1000;
                    if (pdur >= 30 && (pplay >= pdur / 2 || pplay >= 240)) {
                        meui_publish_mod_track("track.complete", pt, mod_played_ms, false);
                    }
                }
                mod_played_ms = 0;
                mod_scrobbled = false;
                mod_last_acc_ms = tnow;
                if (st.has_track && st.track_idx >= 0 && st.track_idx < g_db.track_count && st.playing) {
                    meui_publish_mod_track("track.start", &g_db.tracks[st.track_idx], st.pos_ms, true);
                }
            } else if (st.has_track && st.track_idx >= 0 && st.track_idx < g_db.track_count && st.playing != prev_playing) {
                meui_publish_mod_track(st.playing ? "track.resume" : "track.pause",
                                       &g_db.tracks[st.track_idx], st.pos_ms, st.playing);
                mod_last_acc_ms = tnow;
            }
            if (g_wp_album_art) {
                if (g_screen_off)
                    g_wp_art_deferred = true;
                else
                    sync_album_art_wallpaper(&st, true);
            }
            if (g_screen_off) {
                bool keep_awake = st.playing || player_is_rx_active();
                if (!keep_awake)
                    player_wait_audio_closed(200);
                bool bt_stream = keep_awake && inni_bt_a2dp_is_streaming();
                inni_cpu_set_screen_off_clamp(!bt_stream);
                invalidate_cpu_cache();
                if (bt_stream)
                    update_cpu_power_state(false, true);
                inni_power_set_idle_sleep(!keep_awake);
            }
        }
        if (g_vol_save_pending && tnow >= g_vol_save_at_ms) {
            g_vol_save_pending = false;
            save_resume_state();
        }
        if (g_wp_album_art && !g_screen_off && g_last_wp_art_track == -2) {
            sync_album_art_wallpaper(&st, false);
            dirty = true;
        }

        /* Periodic resume-position save while playing (every 3 min to keep MicroSD asleep) */
        if (st.playing && (tnow - last_resume_save_ms >= 180000)) {
            last_resume_save_ms = tnow;
            save_resume_state();
        }

        /* Module bus: accumulate played time for track.complete & poll incoming module commands */
        if (st.playing && st.has_track && st.track_idx >= 0 && st.track_idx < g_db.track_count) {
            if (tnow - mod_last_acc_ms >= 1000) {
                uint32_t dt = (uint32_t)(tnow - mod_last_acc_ms);
                if (dt > 5000) dt = 1000;
                mod_played_ms += dt;
                mod_last_acc_ms = tnow;
                if (!mod_scrobbled) {
                    const struct ipod_track *ct = &g_db.tracks[st.track_idx];
                    uint32_t dur_s = ct->duration_ms / 1000;
                    uint32_t play_s = mod_played_ms / 1000;
                    if (dur_s >= 30 && (play_s >= dur_s / 2 || play_s >= 240)) {
                        mod_scrobbled = true;
                        meui_publish_mod_track("track.complete", ct, mod_played_ms, true);
                    }
                }
            }
        } else {
            mod_last_acc_ms = tnow;
        }
        if (st.volume_pct != last_mod_vol) {
            if (last_mod_vol >= 0)
                inni_mod_publish_int("volume.change", "value", st.volume_pct);
            last_mod_vol = st.volume_pct;
        }
        {
            struct inni_mod_cmd mcmd;
            while (inni_mod_poll_cmd(&mcmd)) {
                if (strcmp(mcmd.cmd, "play") == 0)         { player_play(); dirty = true; }
                else if (strcmp(mcmd.cmd, "pause") == 0)   { player_pause(); dirty = true; }
                else if (strcmp(mcmd.cmd, "toggle") == 0)  { player_toggle_pause(); dirty = true; }
                else if (strcmp(mcmd.cmd, "next") == 0)    { player_next(); dirty = true; }
                else if (strcmp(mcmd.cmd, "prev") == 0)    { player_prev(); dirty = true; }
                else if (strcmp(mcmd.cmd, "seek") == 0)    { player_seek_delta_ms(mcmd.ival); dirty = true; }
                else if (strcmp(mcmd.cmd, "volume") == 0)  { player_set_volume(mcmd.ival); dirty = true; }
                else if (strcmp(mcmd.cmd, "set_shuffle") == 0) { player_set_shuffle(mcmd.ival != 0); dirty = true; }
                else if (strcmp(mcmd.cmd, "set_repeat") == 0 && mcmd.ival >= 0 && mcmd.ival <= 2) {
                    player_set_repeat((enum repeat_mode)mcmd.ival); dirty = true;
                }
                else if (strcmp(mcmd.cmd, "set_theme") == 0) {
                    bool want_dark = (strcasecmp(mcmd.arg, "dark") == 0 ||
                                      strcasecmp(mcmd.arg, "night") == 0 ||
                                      strcmp(mcmd.arg, "1") == 0 || mcmd.ival != 0);
                    g_dark_mode = want_dark ? 1 : 0;
                    gfx_set_dark_mode(want_dark);
                    inni_mod_publish_kv("theme.change", "theme", want_dark ? "dark" : "light");
                    dirty = true;
                }
                else if (strcmp(mcmd.cmd, "set_wallpaper") == 0) {
                    if (!mcmd.arg[0] || strcasecmp(mcmd.arg, "clear") == 0)
                        gfx_clear_wallpaper();
                    else
                        gfx_set_wallpaper_from_image(mcmd.arg);
                    dirty = true;
                }
                else if (strcmp(mcmd.cmd, "set_font") == 0) {
                    if (!mcmd.arg[0] || strcasecmp(mcmd.arg, "default") == 0)
                        gfx_reset_default_font();
                    else
                        gfx_set_custom_font(mcmd.arg);
                    dirty = true;
                }
                else if (strcmp(mcmd.cmd, "set_brightness") == 0) {
                    int b = mcmd.ival;
                    if (b < 1) b = 1;
                    if (b > 100) b = 100;
                    g_brightness = b;
                    if (!g_screen_off) inni_backlight_set_percent(g_brightness);
                    inni_mod_publish_int("brightness.change", "value", g_brightness);
                    dirty = true;
                }
                else if (strcmp(mcmd.cmd, "sleep") == 0)   { enter_screen_off(); dirty = true; }
                else if (strcmp(mcmd.cmd, "wake") == 0)    { exit_screen_off(&st); dirty = true; }
                else if (strcmp(mcmd.cmd, "play_playlist") == 0 && mcmd.arg[0]) {
                    for (int pi = 0; pi < g_db.playlist_count; pi++) {
                        if (strcasecmp(g_db.playlists[pi].name, mcmd.arg) == 0 &&
                            g_db.playlists[pi].track_count > 0) {
                            player_play_queue(g_db.playlists[pi].track_indices,
                                              g_db.playlists[pi].track_count, 0);
                            dirty = true;
                            break;
                        }
                    }
                }
                else if (strcmp(mcmd.cmd, "takeover.acquire") == 0 && strcmp(mcmd.arg, "audio") == 0) {
                    player_pause();
                    player_wait_audio_closed(200);
                    dirty = true;
                }
                else if (strcmp(mcmd.cmd, "toast") == 0 && mcmd.arg[0]) { show_toast(mcmd.arg, 1800); dirty = true; }
            }
        }

        float target_blur = (g_screen == SCR_NOW_PLAYING && g_show_lyrics) ? 1.0f :
                            ((!g_menu_blur || g_screen == SCR_HOME || g_screen == SCR_NOW_PLAYING) ? 0.0f : 1.0f);
        bool home_art_anim = (!g_screen_off && !g_usb_active &&
                              ((g_screen == SCR_HOME && (g_pane_anim_kind != 0 || (g_home_sel >= 0 && g_home_sel <= 2))) ||
                               (g_screen == SCR_MUSIC_MENU && g_db.album_count > 0)));
        float modal_target = (g_ctx_open || g_pl_pick_open || g_vol_warn_open || g_slider_open || g_dd_open) ? 1.0f : 0.0f;
        float slider_target = (float)(g_brightness - 1) / 99.0f;
        if (g_screen_enter_ms == 0) g_screen_enter_ms = tnow;
        if (g_screen == SCR_NOW_PLAYING && g_np_view_mode != 0 &&
            tnow >= g_last_activity_ms && (tnow - g_last_activity_ms) >= 10000ULL) {
            g_np_prev_mode = g_np_view_mode;
            g_np_view_mode = 0;
            g_np_bar_anim_ms = tnow;
            dirty = true;
        }
        float title_clock_target = (g_time_in_title && (tnow - g_last_activity_ms >= 10000ULL)) ? 1.0f : 0.0f;
        float cf_flip_target = g_cf_flipped ? 1.0f : 0.0f;
        bool anim_pending = (g_trans_dir != 0 ||
                             home_art_anim ||
                             (g_screen == SCR_HOME && (g_pane_anim_kind != 0 || (g_home_sel >= 0 && g_home_sel <= 2))) ||
                             fabsf(g_title_clock_alpha - title_clock_target) > 0.01f ||
                             (g_screen == SCR_NOW_PLAYING && g_cf_to_np_active) ||
                             (g_screen == SCR_NOW_PLAYING && g_np_bar_anim_ms > 0 && (tnow - g_np_bar_anim_ms) < 230ULL) ||
                             (g_screen == SCR_COVERFLOW && (fabsf(g_cf_flip_anim - cf_flip_target) > 0.0005f || (g_cf_art_pending && (tnow - g_last_activity_ms) >= 220ULL))) ||
                             fabsf(g_bg_blur_anim - target_blur) > 0.02f ||
                             fabsf(g_home_scroll_anim - (float)g_home_scroll) > 0.02f ||
                             fabsf(g_list_scroll_anim - (float)g_list_scroll) > 0.02f ||
                             fabsf(g_modal_anim - modal_target) > 0.02f ||
                             (g_slider_open && fabsf(g_slider_anim_ratio - slider_target) > 0.01f) ||
                             (g_screen == SCR_SEARCH && g_search_anim < 0.99f) ||
                             toast_anim_active() ||
                             (g_ctx_open && fabsf(g_ctx_scroll_anim - (float)g_ctx_scroll) > 0.02f) ||
                             item_pill_any_active() || sw_anim_any_active() || gfx_wallpaper_is_fading() || gfx_marquee_needs_redraw() || gfx_scrollbar_anim_active());

        bool ui_burst = (!g_screen_off && (anim_pending || (tnow - g_last_activity_ms) < 1200));
        if (!g_screen_off || (inni_bt_a2dp_is_streaming() && (st.playing || player_is_rx_active())))
            update_cpu_power_state(ui_burst, inni_bt_a2dp_is_streaming());

        static uint64_t last_frame_start_ms = 0;
        int wait_ms;
        if (g_screen == SCR_VIDEO_PLAY && video_player_is_active()) {
            struct video_playback_status vs;
            video_player_get_status(&vs);
            if (vs.playing && !vs.eof) {
                g_last_activity_ms = tnow;
                uint64_t since_f = (last_frame_start_ms > 0 && tnow >= last_frame_start_ms) ? (tnow - last_frame_start_ms) : 16;
                wait_ms = (since_f < 12) ? (int)(12 - since_f) : 0;
                dirty = true;
            } else {
                wait_ms = 500;
            }
        } else if (g_mfb_clicks > 0 || g_menu_pending)
            wait_ms = 25;
        else if (g_screen_off)
            wait_ms = (st.playing || player_is_rx_active() || inni_fm_is_powered()) ? 1000 : 5000;
        else if (dirty)
            wait_ms = 0;
        else if (anim_pending) {
            uint64_t since_f = (last_frame_start_ms > 0 && tnow >= last_frame_start_ms) ? (tnow - last_frame_start_ms) : 16;
            wait_ms = (since_f < 12) ? (int)(12 - since_f) : 0;
        }
        else if (g_sel_held && !g_sel_long_fired)
            wait_ms = 50;
        else if (st.playing && g_screen == SCR_NOW_PLAYING && g_show_lyrics && g_lyrics.count > 0)
            wait_ms = 50;
        else if (st.playing && g_screen == SCR_NOW_PLAYING)
            wait_ms = 500;
        else
            wait_ms = 1000;

        if (!g_screen_off && g_screen == SCR_COVERFLOW && g_cf_art_pending &&
            tnow >= g_last_activity_ms && (tnow - g_last_activity_ms) < 220ULL) {
            int rem = (int)(220ULL - (tnow - g_last_activity_ms)) + 5;
            if (rem < wait_ms) wait_ms = rem;
        }
        if (!g_screen_off && g_abc_active && g_abc_until_ms > tnow) {
            int rem = (int)(g_abc_until_ms - tnow);
            if (rem < wait_ms) wait_ms = rem;
        }
        if (!g_screen_off && g_time_in_title && tnow >= g_last_activity_ms && (tnow - g_last_activity_ms) < 10000ULL) {
            int rem = (int)(10000ULL - (tnow - g_last_activity_ms)) + 10;
            if (rem < wait_ms) wait_ms = rem;
        }

        /* 1. Poll & drain ALL pending input events */
        struct inni_input_event ev;
        if (inni_input_poll(&ev, wait_ms) > 0) {
            do {
                if (ev.button == INNI_BTN_HEADSET_MFB) {
                    if (ev.value == 1 && !g_usb_active) {
                        g_mfb_clicks++;
                        g_mfb_last_ms = now_ms();
                    }
                    continue;
                }
                if (ev.button == INNI_BTN_HEADSET_LONG) {
                    if (ev.value == 1 && !g_usb_active) {
                        g_mfb_clicks = 0;
                        struct player_status pst;
                        player_get_status(&pst);
                        bool next_shuf = !pst.shuffle;
                        player_set_shuffle(next_shuf);
                        show_toast(next_shuf ? TR_ID(STR_SHUFFLE_ON)
                                             : TR_ID(STR_SHUFFLE_OFF), 1200);
                        save_resume_state();
                        dirty = true;
                    }
                    continue;
                }

                if (g_screen_off) {
                    if (g_hold_enabled && ev.button == INNI_BTN_MENU && ev.value == 1) {
                        uint64_t now = now_ms();
                        if (g_menu_last_ms != 0 && (now - g_menu_last_ms) <= 200) {
                            g_menu_last_ms = 0;
                            g_menu_pending = false;
                            g_hold_active = !g_hold_active;
                            inni_vibrate(g_hold_active ? 25 : 15);
                            if (!g_hold_active) {
                                player_get_status(&st);
                                exit_screen_off(&st);
                            }
                            continue;
                        }
                        g_menu_last_ms = now;
                    }
                    if (g_hold_active) {
                        if (ev.button == INNI_BTN_SELECT &&
                            (boot_now_ms() - g_screen_off_entered_ms) >= 400ULL) {
                            player_get_status(&st);
                            exit_screen_off(&st);
                            if (ev.value != 0)
                                g_wake_swallow_select = true;
                            dirty = true;
                        }
                        continue;
                    }
                    if (g_screen_off_media_keys && ev.value == 1) {
                        if (ev.button == INNI_BTN_PLAY) {
                            trigger_play_pause();
                            continue;
                        } else if (ev.button == INNI_BTN_RIGHT) {
                            if (inni_bt_is_receiver_mode()) inni_bt_receiver_send_control(INNI_BT_RECEIVER_NEXT);
                            else { player_next(); save_resume_state(); }
                            continue;
                        } else if (ev.button == INNI_BTN_LEFT) {
                            if (inni_bt_is_receiver_mode()) inni_bt_receiver_send_control(INNI_BT_RECEIVER_PREVIOUS);
                            else { player_prev(); save_resume_state(); }
                            continue;
                        }
                    }
                    if (ev.button != INNI_BTN_NONE &&
                        (ev.value == 1 || ev.button == INNI_BTN_SELECT) &&
                        ev.button != INNI_BTN_SCROLL_FWD && ev.button != INNI_BTN_SCROLL_BACK &&
                        (boot_now_ms() - g_screen_off_entered_ms) >= 400ULL) {
                        player_get_status(&st);
                        exit_screen_off(&st);
                        if (ev.button == INNI_BTN_SELECT && ev.value != 0)
                            g_wake_swallow_select = true;
                        dirty = false;
                    }
                    continue;
                }

                if (ev.button != INNI_BTN_NONE)
                    g_last_activity_ms = now_ms();

                if (g_wake_swallow_select && ev.button == INNI_BTN_SELECT) {
                    if (ev.value == 0) g_wake_swallow_select = false;
                    continue;
                }

                if (g_usb_active) {
                    if (ev.value == 1 && ev.button != INNI_BTN_NONE &&
                        ev.button != INNI_BTN_SCROLL_FWD && ev.button != INNI_BTN_SCROLL_BACK) {
                        exit_usb_mode(true);
                        dirty = true;
                    }
                    continue;
                }

                if (g_hold_enabled && ev.button == INNI_BTN_MENU && ev.value == 1) {
                    uint64_t now = now_ms();
                    if (g_menu_pending && (now - g_menu_last_ms) <= 200) {
                        g_menu_pending = false;
                        g_menu_last_ms = 0;
                        g_hold_active = !g_hold_active;
                        inni_vibrate(g_hold_active ? 25 : 15);
                        dirty = true;
                        continue;
                    }
                    g_menu_pending = true;
                    g_menu_last_ms = now;
                    continue;
                }
                if (g_hold_active)
                    continue;

                if (ev.button == INNI_BTN_SELECT) {
                    if (ev.value == 1) {
                        g_sel_held = true;
                        g_sel_long_fired = false;
                        g_sel_press_ms = now_ms();
                    } else if (ev.value == 0) {
                        if (g_sel_held && !g_sel_long_fired) {
                            handle_short_select(&st);
                            dirty = true;
                        }
                        g_sel_held = false;
                    }
                } else if (ev.button != INNI_BTN_NONE) {
                    handle_non_select_button(ev.button, ev.value);
                    dirty = true;
                }
            } while (inni_input_poll(&ev, 0) > 0);
        }

        /* Detect resume from kernel mem suspend and also ensure idle mem suspend
         * is entered if playback paused/ended while the screen was already off. */
        if (g_screen_off) {
            bool mem_resumed = false;
            struct timespec rt, mt;
            if (clock_gettime(CLOCK_REALTIME, &rt) == 0 &&
                clock_gettime(CLOCK_MONOTONIC, &mt) == 0) {
                int64_t delta_ns =
                    ((int64_t)rt.tv_sec - (int64_t)mt.tv_sec) * 1000000000LL +
                    ((int64_t)rt.tv_nsec - (int64_t)mt.tv_nsec);
                if (g_sleep_have_prev_delta && (delta_ns - g_sleep_prev_delta_ns) > 200000000LL) {
                    mem_resumed = true;
                }
                g_sleep_prev_delta_ns = delta_ns;
                g_sleep_have_prev_delta = true;
            }
            if (mem_resumed) {
                /* Hold wakelock & disable autosleep BEFORE checking debounce/IRQs so
                 * kernel pm_autosleep cannot re-suspend mid-wake. */
                inni_power_set_idle_sleep(false);
                bool woke = false;
                uint32_t woke_btn = INNI_BTN_NONE;
                uint64_t dl_start = now_ms();
                for (;;) {
                    uint64_t elapsed = now_ms() - dl_start;
                    int rem = 150 - (int)elapsed;
                    if (rem <= 0) break;
                    struct inni_input_event wev;
                    if (inni_input_poll(&wev, rem) > 0 &&
                        wev.button != INNI_BTN_NONE) {
                        woke = true;
                        woke_btn = wev.button;
                        break;
                    }
                }
                if (!woke && g_sleep_have_wake_irqs) {
                    unsigned long cur_irqs = inni_input_read_wake_irq_count();
                    if (cur_irqs != g_sleep_prev_wake_irqs) {
                        g_sleep_prev_wake_irqs = cur_irqs;
                        woke = true;
                        woke_btn = INNI_BTN_SELECT;
                    }
                }
                if (woke && (!g_hold_active || woke_btn == INNI_BTN_SELECT)) {
                    player_get_status(&st);
                    exit_screen_off(&st);
                    if (woke_btn == INNI_BTN_SELECT)
                        g_wake_swallow_select = true;
                    dirty = g_hold_active;
                }
            } else {
                g_sleep_prev_wake_irqs = inni_input_read_wake_irq_count();
                g_sleep_have_wake_irqs = true;
            }
            if (g_screen_off && !g_usb_active) {
                player_get_status(&st);
                if (!st.playing && !player_is_rx_active() && !inni_fm_is_powered()) {
                    if (mem_resumed || !inni_power_is_mem_suspended()) {
                        player_wait_audio_closed(500);
                        inni_cpu_set_screen_off_clamp(true);
                        invalidate_cpu_cache();
                        capture_pre_sleep_baseline();
                        inni_power_set_idle_sleep(true);
                    }
                }
            }
        }

        /* Hold Play/Pause (>= 1000ms) -> Stop playback (refresh tnow AFTER poll to avoid uint64 underflow!) */
        tnow = now_ms();
        if (!g_screen_off && !g_usb_active && g_play_held && !g_play_hold_fired &&
            tnow >= g_play_press_ms && (tnow - g_play_press_ms >= 1000)) {
            if (inni_bt_is_receiver_mode()) {
                inni_bt_set_receiver_mode(false);
                show_toast(TR_ID(STR_BT_RECEIVER_MODE_OFF), 1200);
            } else {
                player_stop();
            }
            g_play_hold_fired = true;
            inni_vibrate(25);
            dirty = true;
        }

        /* Hold Prev/Next (>= 450ms) to seek -5s / +5s */
        if (!g_screen_off && !g_usb_active &&
            (g_media_held_btn == INNI_BTN_LEFT || g_media_held_btn == INNI_BTN_RIGHT) &&
            tnow >= g_media_press_ms && (tnow - g_media_press_ms >= 450)) {
            if (!g_media_seek_fired || (tnow >= g_media_last_seek_ms && tnow - g_media_last_seek_ms >= 300)) {
                if (inni_bt_is_receiver_mode()) {
                    inni_bt_receiver_send_control(g_media_held_btn == INNI_BTN_RIGHT
                                                ? INNI_BT_RECEIVER_SEEK_FORWARD
                                                : INNI_BT_RECEIVER_SEEK_BACKWARD);
                } else {
                    int delta_ms = (g_media_held_btn == INNI_BTN_RIGHT) ? 5000 : -5000;
                    player_seek_delta_ms(delta_ms);
                }
                g_media_seek_fired = true;
                g_media_last_seek_ms = tnow;
                dirty = true;
            }
        }

        /* 2. Screen Timeout check */
        if (g_menu_pending && (tnow - g_menu_last_ms) > 200) {
            g_menu_pending = false;
            if (!g_hold_active && !g_screen_off) {
                handle_non_select_button(INNI_BTN_MENU, 1);
                dirty = true;
            }
        }
        if (st.has_track && st.playing && st.track_idx >= 0 && st.track_idx < g_db.track_count &&
            st.track_idx != g_last_logged_track) {
            g_last_logged_track = st.track_idx;
            pear_history_record(&g_db.tracks[st.track_idx]);
        }

        if (g_screen == SCR_VOICE_REC && g_vrec_active) {
            g_last_activity_ms = tnow;
            dirty = true;
        }
        if (g_screen == SCR_NOW_PLAYING && g_show_lyrics && g_lyrics.count > 0) {
            g_last_activity_ms = tnow;
            static int s_last_lyric_idx = -2;
            static uint64_t s_lyric_anim_until = 0;
            int lcur = lyrics_active_index(&g_lyrics, lyrics_sync_pos_ms(&st), st.dur_ms);
            if (lcur != s_last_lyric_idx) {
                s_last_lyric_idx = lcur;
                s_lyric_anim_until = tnow + 450;
                dirty = true;
            } else if (tnow < s_lyric_anim_until) {
                dirty = true;
            }
        }
        if (!g_screen_off && !g_usb_active && g_screen_timeout_sec > 0 &&
            tnow >= g_last_activity_ms &&
            (tnow - g_last_activity_ms >= (uint64_t)g_screen_timeout_sec * 1000ULL)) {
            enter_screen_off();
            continue;
        }

        if (g_screen_off)
            continue;

        /* Keep ABC badge visible while finger is on pad; clear 0.8s after release */
        if (g_abc_active) {
            if (inni_wheel_pads_is_enabled() && inni_wheel_pads_read_mask() > 0) {
                g_abc_until_ms = tnow + 800;
            } else if (tnow >= g_abc_until_ms) {
                g_abc_active = false;
                dirty = true;
            }
        }

        /* 3. Press-and-hold on Select (Center) for Context Menu in Now Playing, Song Lists & Queue */
        if (!g_usb_active && !g_vol_warn_open && g_sel_held && !g_sel_long_fired && !g_ctx_open &&
            tnow >= g_sel_press_ms && (tnow - g_sel_press_ms >= (uint64_t)inni_a11y_long_press_ms())) {
            int ti = -1;
            bool from_np = false;
            bool from_q = (g_screen == SCR_QUEUE);
            int q_pos = -1;
            if (g_screen == SCR_NOW_PLAYING && st.has_track && st.track_idx >= 0 && st.track_idx < g_db.track_count) {
                ti = st.track_idx;
                from_np = true;
            } else if (g_screen == SCR_SONGS || g_screen == SCR_FILTERED_SONGS || g_screen == SCR_QUEUE) {
                int total = current_list_count();
                bool has_shuf = (g_screen == SCR_SONGS && g_db.track_count > 0) ||
                                (g_screen == SCR_FILTERED_SONGS && g_filter_count > 0);
                if (g_list_sel >= 0 && g_list_sel < total && !(has_shuf && g_list_sel == 0)) {
                    int ridx = has_shuf ? (g_list_sel - 1) : g_list_sel;
                    if (g_screen == SCR_SONGS && ridx >= 0 && ridx < g_db.track_count) {
                        ti = ridx;
                    } else if (g_screen == SCR_FILTERED_SONGS && ridx >= 0 && ridx < g_filter_count) {
                        ti = g_filter_indices[ridx];
                    } else if (g_screen == SCR_QUEUE) {
                        int *qb = malloc(sizeof(int) * (size_t)total);
                        if (qb) {
                            int qn = player_get_queue(qb, total);
                            if (g_list_sel < qn) { ti = qb[g_list_sel]; q_pos = g_list_sel; }
                            free(qb);
                        }
                    }
                }
            } else if (g_screen == SCR_COVERFLOW && g_cf_flipped &&
                       g_cf_track_sel >= 0 && g_cf_track_sel < g_filter_count) {
                ti = g_filter_indices[g_cf_track_sel];
            }
            if (ti >= 0) {
                g_ctx_track_idx = ti;
                g_ctx_sel = 0;
                g_ctx_scroll = 0;
                g_ctx_scroll_anim = 0.0f;
                g_ctx_from_np = from_np;
                g_ctx_from_queue = from_q;
                g_ctx_queue_pos = q_pos;
                g_ctx_open = true;
                g_sel_long_fired = true;
                inni_vibrate(18);
                dirty = true;
            }
        }

        /* 4. Advance smooth scroll, 0.4s pill corner-radius morph & screen transition animations */
        tnow = now_ms();
        static uint64_t s_anim_prev_ms = 0;
        float dt_sec = 0.016667f;
        if (s_anim_prev_ms > 0 && tnow >= s_anim_prev_ms) {
            uint64_t dms = tnow - s_anim_prev_ms;
            if (dms == 0) dt_sec = 0.001f;
            else if (dms > 50) dt_sec = 0.050f;
            else dt_sec = (float)dms * 0.001f;
        }
        s_anim_prev_ms = tnow;

        bool animating = false;
        /* Always update toggle switches & pills so controls visually respond in Reduce Motion */
        if (item_pill_update_all(tnow)) animating = true;
        if (sw_anim_update_all(tnow)) animating = true;
        if (g_screen == SCR_NOW_PLAYING && g_cf_to_np_active) animating = true;
        if (g_screen == SCR_COVERFLOW && g_cf_art_pending && (tnow - g_last_activity_ms) >= 220ULL) animating = true;
        if (inni_a11y_reduce_motion()) {
            g_trans_x = 0.0f;
            g_home_scroll_anim = (float)g_home_scroll;
            g_bg_blur_anim = target_blur;
            g_list_scroll_anim = (float)g_list_scroll;
            g_ctx_scroll_anim = (float)g_ctx_scroll;
        } else {
            float k_scroll = anim_damp(0.28f, dt_sec);
            float k_modal  = anim_damp(0.26f, dt_sec);
            float k_slider = anim_damp(0.32f, dt_sec);
            if (home_art_anim) {
                update_art_pan(tnow);
                animating = true;
            }
            if (g_trans_dir != 0) {
                if (tnow >= g_trans_start_ms && (tnow - g_trans_start_ms) >= PEAR_TRANS_MS) {
                    g_trans_dir = 0;
                } else {
                    animating = true;
                }
            }
            if (g_screen == SCR_NOW_PLAYING && g_np_bar_anim_ms > 0) {
                if (tnow >= g_np_bar_anim_ms && (tnow - g_np_bar_anim_ms) >= 230ULL) {
                    g_np_bar_anim_ms = 0;
                    animating = true; /* final settled frame */
                } else {
                    animating = true;
                }
            }
            /* Crisp iPod Classic 7G row stepping (no mushy float lerp on lists; keep smooth Cover Flow) */
            g_home_scroll_anim = (float)g_home_scroll;
            g_ctx_scroll_anim = (float)g_ctx_scroll;
            /* Smooth crossfade between screen title and clock on 2s idle / instant return on user interaction */
            float tcdiff = title_clock_target - g_title_clock_alpha;
            if (fabsf(tcdiff) > 0.01f) {
                float step_tc = 4.8f * dt_sec;
                if (fabsf(tcdiff) <= step_tc) g_title_clock_alpha = title_clock_target;
                else g_title_clock_alpha += (tcdiff > 0.0f ? step_tc : -step_tc);
                animating = true;
            } else {
                g_title_clock_alpha = title_clock_target;
            }
            if (g_screen == SCR_COVERFLOW) {
                float fdiff = (g_cf_flipped ? 1.0f : 0.0f) - g_cf_flip_anim;
                if (fabsf(fdiff) > 0.01f) {
                    float step_f = 5.4f * dt_sec;
                    if (fabsf(fdiff) <= step_f) g_cf_flip_anim = g_cf_flipped ? 1.0f : 0.0f;
                    else g_cf_flip_anim += (fdiff > 0.0f ? step_f : -step_f);
                    animating = true;
                } else {
                    g_cf_flip_anim = g_cf_flipped ? 1.0f : 0.0f;
                }
                float ldiff = (float)g_list_scroll - g_list_scroll_anim;
                if (fabsf(ldiff) > 0.015f) {
                    g_list_scroll_anim += ldiff * k_scroll;
                    animating = true;
                } else {
                    g_list_scroll_anim = (float)g_list_scroll;
                }
            } else {
                g_list_scroll_anim = (float)g_list_scroll;
            }
            if (g_screen == SCR_HOME && g_home_sel == 0 && g_db.album_count > 0)
                animating = true;
            float mdiff = modal_target - g_modal_anim;
            if (fabsf(mdiff) > 0.02f) {
                g_modal_anim += mdiff * k_modal;
                animating = true;
            } else {
                g_modal_anim = modal_target;
            }
            float sdiff = slider_target - g_slider_anim_ratio;
            if (fabsf(sdiff) > 0.008f) {
                g_slider_anim_ratio += sdiff * k_slider;
                animating = true;
            } else {
                g_slider_anim_ratio = slider_target;
            }
            if (g_screen == SCR_SEARCH && g_search_anim < 0.99f) {
                g_search_anim += (1.0f - g_search_anim) * k_modal;
                if (g_search_anim > 0.985f) g_search_anim = 1.0f;
                animating = true;
            }
        }
        if (inni_a11y_reduce_motion()) {
            g_modal_anim = modal_target;
            g_slider_anim_ratio = slider_target;
            if (g_screen == SCR_SEARCH) g_search_anim = 1.0f;
        }
        if (gfx_marquee_needs_redraw() || toast_anim_active())
            animating = true;

        /* Photo Slideshow 1-minute (60000 ms) auto-advance */
        if (g_screen == SCR_PHOTO_VIEW && g_photo_slideshow && !g_screen_off && !g_usb_active) {
            int pcnt = photos_count();
            if (pcnt > 0 && tnow >= g_photo_slide_ms && (tnow - g_photo_slide_ms >= 60000ULL)) {
                g_photo_idx = (g_photo_idx + 1) % pcnt;
                g_photo_zoom = 1.0f;
                g_photo_slide_ms = tnow;
                dirty = true;
            }
        }

        /* 5. Live clock & playback progress updates */
        if (g_screen == SCR_NOW_PLAYING && inni_bt_is_receiver_mode()) {
            static uint64_t last_rx_poll_ms = 0;
            static char last_rx_title[128] = "";
            static char last_rx_artist[128] = "";
            static char last_rx_album[128] = "";
            static uint8_t last_rx_status = 0xFF;
            static uint32_t last_rx_sec = 0xFFFFFFFFu;
            static uint32_t last_rx_dur = 0xFFFFFFFFu;
            static uint32_t last_rx_art_gen = 0xFFFFFFFFu;
            if (tnow - last_rx_poll_ms >= 250) {
                last_rx_poll_ms = tnow;
                char rt[128], ra[128], rb[128];
                uint8_t rs = 0;
                uint32_t rp = 0, rd = 0;
                inni_bt_get_receiver_metadata(rt, sizeof(rt), ra, sizeof(ra), rb, sizeof(rb));
                inni_bt_get_receiver_play_info(&rs, &rp, &rd);
                uint32_t rsec = rp / 1000;
                uint32_t rgen = inni_bt_receiver_art_generation();
                if (strcmp(rt, last_rx_title) != 0 ||
                    strcmp(ra, last_rx_artist) != 0 ||
                    strcmp(rb, last_rx_album) != 0 ||
                    rs != last_rx_status || rsec != last_rx_sec ||
                    rd != last_rx_dur || rgen != last_rx_art_gen) {
                    snprintf(last_rx_title, sizeof(last_rx_title), "%s", rt);
                    snprintf(last_rx_artist, sizeof(last_rx_artist), "%s", ra);
                    snprintf(last_rx_album, sizeof(last_rx_album), "%s", rb);
                    last_rx_status = rs;
                    last_rx_sec = rsec;
                    last_rx_dur = rd;
                    last_rx_art_gen = rgen;
                    dirty = true;
                }
            }
        } else if (g_screen == SCR_NOW_PLAYING && st.playing) {
            uint32_t cur_sec = st.pos_ms / 1000;
            if (cur_sec != last_sec) {
                last_sec = cur_sec;
                dirty = true;
            }
        }
        time_t wt = (time_t)inni_rtc_get_time();
        struct tm *wtm = localtime(&wt);
        if (wtm && wtm->tm_min != last_min) {
            last_min = wtm->tm_min;
            dirty = true;
        }

        /* Event-driven HUD/toast expiry: redraw once when overlay hides instead of 60 FPS while visible */
        static bool last_hud_visible = false;
        bool hud_visible = (tnow < g_vol_hud_until_ms || tnow < g_toast_until_ms ||
                            (g_screen == SCR_PHOTO_VIEW && tnow < g_photo_zoom_hud_ms));
        if (hud_visible != last_hud_visible) {
            last_hud_visible = hud_visible;
            dirty = true;
        }

        if (dirty || animating) {
            last_frame_start_ms = now_ms();
            player_get_status(&st);
            render_current_frame(&st);
            dirty = false;
        }
    }

    save_resume_state();
    vrec_stop(false);
    fm_exit();
    if (g_usb_active) inni_usb_detach_mass_storage();
    album_art_shutdown();
    photos_shutdown();
    videos_shutdown();
    player_shutdown();
    inni_mod_shutdown();
    ipod_db_free(&g_db);
    free(g_filter_indices);
    free(g_artist_album_groups);
    free(g_fav_flags);
    gfx_shutdown();
    inni_shutdown();
    return 0;
}
