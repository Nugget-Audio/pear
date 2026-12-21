#ifndef PEAR_FEATURES_H
#define PEAR_FEATURES_H

#include <stdbool.h>
#include <stdint.h>
#include "ipod_db.h"
#include "audio_player.h"

/* ============================================================================
 * Classic 7G EQ Presets (18 Apple iPod presets + 10-band visual curves)
 * ============================================================================ */
#define PEAR_EQ_COUNT 18

struct pear_eq_preset {
    const char *name;
    const char *name_ko;
    int8_t      bands[10]; /* 1..10 bar height for Classic 7G 10-band EQ graphic */
};

extern const struct pear_eq_preset g_pear_eq_presets[PEAR_EQ_COUNT];
void pear_set_korean(bool ko);
const char *pear_eq_preset_name(int idx);

/* ============================================================================
 * Listening History (logged to /mnt/sdcard/.pear/history.log)
 * ============================================================================ */
void pear_history_record(const struct ipod_track *tr);
int  pear_history_total_plays(void);
int  pear_history_play_count_for_path(const char *fs_path);

/* ============================================================================
 * Smart Mixes (Forgotten Favorites, Never Played, Top Rated, Genres, Decades)
 * ============================================================================ */
#define PEAR_MAX_MIXES 12

struct pear_smart_mix {
    char name[64];
    char subtitle[64];
    int  count;
    int  preview_tracks[4]; /* up to 4 track indices for 2x2 collage */
};

int pear_smart_mixes_build(const struct ipod_db *db, struct pear_smart_mix *out, int max_mixes);
int pear_smart_mix_collect(const struct ipod_db *db, int mix_idx, int *out_indices, int max_out);

/* ============================================================================
 * Storage info for Settings right-pane disk bar & About cards
 * ============================================================================ */
void pear_get_storage_gb(float *total_gb, float *used_gb, float *free_gb);

/* ============================================================================
 * Renderers for Classic 7G Screens (About, EQ, Extras, Control Center)
 * ============================================================================ */
void pear_render_eq_pane(int ox, int eq_idx);
void pear_render_about_screen(int ox, int card_idx, const struct ipod_db *db,
                              int photo_count, int bat_pct, bool bat_chg);
void pear_render_extras_pane(int ox, int extras_sel, uint64_t sw_ms, bool sw_running);
void pear_play_click(void);

#endif /* PEAR_FEATURES_H */
