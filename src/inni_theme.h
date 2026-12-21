#ifndef MYLUNCH_INNI_THEME_H
#define MYLUNCH_INNI_THEME_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define INNI_THEME_MAX 64
#define INNI_HOME_ICON_MAX 16

struct inni_theme_img {
    uint32_t *argb;
    int       w;
    int       h;
};

struct inni_theme_entry {
    char name[96];
    char author[64];
    char dir_path[256];
};

struct inni_theme_active {
    bool     loaded;
    char     name[96];
    char     dir_path[256];
    char     desktop_wp[320];
    char     global_wp[320];
    char     font_path[320];

    bool     has_text_col;
    uint32_t text_col;
    bool     has_sel_text_col;
    uint32_t sel_text_col;
    bool     has_sel_bg_col;
    uint32_t sel_bg_col;
    bool     has_item_bg_col;
    uint32_t item_bg_col;
    bool     has_menu_bg_col;
    uint32_t menu_bg_col;
    bool     has_progress_col;
    uint32_t progress_col;
    bool     has_progress_bg_col;
    uint32_t progress_bg_col;
    bool     has_status_bg_col;
    uint32_t status_bg_col;
    bool     has_dialog_bg_col;
    uint32_t dialog_bg_col;
    bool     has_dialog_text_col;
    uint32_t dialog_text_col;
    bool     has_dialog_opt_text_col;
    uint32_t dialog_opt_text_col;
    bool     has_dialog_opt_sel_text_col;
    uint32_t dialog_opt_sel_text_col;

    struct inni_theme_img desktop_mask;
    struct inni_theme_img setting_mask;
    struct inni_theme_img item_bg_img;
    struct inni_theme_img item_sel_bg_img;
    struct inni_theme_img item_arrow_img;
    struct inni_theme_img dialog_opt_bg_img;
    struct inni_theme_img dialog_opt_sel_bg_img;
    struct inni_theme_img home_icons[INNI_HOME_ICON_MAX];
    struct inni_theme_img setting_icons[12];

    /* statusConfig icons */
    struct inni_theme_img st_playing;
    struct inni_theme_img st_pause;
    struct inni_theme_img st_stop;
    struct inni_theme_img st_fm;
    struct inni_theme_img st_bt_conn;
    struct inni_theme_img st_bt_disc;
    struct inni_theme_img st_battery[4];
    struct inni_theme_img st_battery_chg[4];
};

int  inni_theme_scan(struct inni_theme_entry *out, int max_count);
bool inni_theme_load(const char *theme_dir, struct inni_theme_active *out);
void inni_theme_apply(const struct inni_theme_active *th, bool on_home);
void inni_theme_switch_backdrop(const struct inni_theme_active *th, bool on_home);
void inni_theme_reset_default(struct inni_theme_active *th);
void inni_theme_free_assets(struct inni_theme_active *th);
void inni_theme_save_choice(const char *theme_dir);
bool inni_theme_load_saved_choice(char *dir_out, size_t sz);

#endif /* MYLUNCH_INNI_THEME_H */
