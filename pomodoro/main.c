#include "audio.h"
#include "config.h"
#include "disc_hw.h"
#include "version.h"
#include "lvgl/lvgl.h"
#include "fbdev.h"
#include "evdev.h"

#include <errno.h>
#include <fcntl.h>
#include <getopt.h>
#include <glob.h>
#include <limits.h>
#include <linux/fb.h>
#include <linux/input.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdbool.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#define SCREEN_SIZE 360
#define TOUCH_NAME "cst816t"
#define DEFAULT_FOCUS_MIN 25U
#define DEFAULT_SHORT_MIN 5U
#define DEFAULT_LONG_MIN 15U
#define LONG_BREAK_EVERY 4U
#define TOAST_MS 1400U

typedef enum {
    MODE_FOCUS = 0,
    MODE_SHORT,
    MODE_LONG,
} timer_mode;

typedef enum {
    STATE_IDLE = 0,
    STATE_RUNNING,
    STATE_PAUSED,
} timer_state;

static lv_color_t pixels[SCREEN_SIZE * SCREEN_SIZE];

static struct {
    timer_mode mode;
    timer_state state;
    unsigned int remaining;
    unsigned int rounds;
    unsigned int volume;
    unsigned int saved_brightness;
    uint32_t last_tick;
    uint32_t toast_until;
    bool exiting;
    bool audio_enabled;
    bool audio_ready;
    bool screen_off;
    disc_hw_audio *audio;
} app;

static lv_obj_t *time_label;
static lv_obj_t *mode_label;
static lv_obj_t *round_label;
static lv_obj_t *progress_bar;
static lv_obj_t *start_btn_label;
static lv_obj_t *mode_btn_label;
static lv_obj_t *toast_label;
static lv_obj_t *main_panel;
static lv_obj_t *more_panel;
static lv_obj_t *dur_labels[3];
static lv_font_t *zh_font;
static lv_font_t *zh_font_big;
static bool show_settings;
static bool show_more;
static int more_tab; /* 0=设置, 1=记录 */

#define ZH_FONT_PATH "/usr/project/config/fonts/SourceHanSans-Regular.ttc"

static inline const char *tr(const char *zh, const char *en)
{
    return conf.lang == LANG_ZH ? zh : en;
}

/* 当前主题色 */
static inline uint32_t tc(int slot) { return theme_colors[conf.theme][slot]; }

#define COLOR_BG       tc(T_BG)
#define COLOR_CARD     tc(T_CARD)
#define COLOR_ACCENT   tc(T_ACCENT)
#define COLOR_ACCENT2  tc(T_ACCENT2)
#define COLOR_TEXT     tc(T_TEXT)
#define COLOR_MUTED    tc(T_MUTED)

static uint32_t monotonic_ms(void)
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint32_t)((uint64_t)now.tv_sec * 1000U + (uint64_t)now.tv_nsec / 1000000U);
}

static unsigned int duration_seconds(void)
{
    switch (app.mode) {
    case MODE_FOCUS:
        return conf.focus_min * 60U;
    case MODE_SHORT:
        return conf.short_min * 60U;
    case MODE_LONG:
        return conf.long_min * 60U;
    default:
        return conf.focus_min * 60U;
    }
}

static const char *mode_name(timer_mode mode)
{
    switch (mode) {
    case MODE_FOCUS:
        return tr("专注", "FOCUS");
    case MODE_SHORT:
        return tr("短休息", "SHORT BREAK");
    case MODE_LONG:
        return tr("长休息", "LONG BREAK");
    default:
        return tr("专注", "FOCUS");
    }
}

static void apply_font(lv_obj_t *obj, bool big)
{
    if (conf.lang == LANG_EN) {
        lv_obj_set_style_text_font(obj, big ? &lv_font_montserrat_24
                                            : &lv_font_montserrat_14, 0);
    } else if (zh_font) {
        lv_obj_set_style_text_font(obj, big ? zh_font_big : zh_font, 0);
    }
}

/* 动画回调：对象透明度（toast 淡入） */
static void anim_opa_cb(void *obj, int32_t v)
{
    lv_obj_set_style_opa((lv_obj_t *)obj, (lv_opa_t)v, 0);
}

/* 动画回调：文字颜色渐变（倒计时呼吸，用红绿通道插值） */
static void anim_color_cb(void *obj, int32_t v)
{
    /* v: 0..255，在主题 accent 与 text 之间插值 */
    uint32_t a = COLOR_ACCENT, b = COLOR_TEXT;
    int ar = (a >> 16) & 0xFF, ag = (a >> 8) & 0xFF, ab = a & 0xFF;
    int br = (b >> 16) & 0xFF, bg = (b >> 8) & 0xFF, bb = b & 0xFF;
    int r = ar + (br - ar) * v / 255;
    int g = ag + (bg - ag) * v / 255;
    int bl = ab + (bb - ab) * v / 255;
    lv_obj_set_style_text_color((lv_obj_t *)obj,
                                lv_color_hex((uint32_t)((r << 16) | (g << 8) | bl)), 0);
}

static void toast_fade_in(lv_obj_t *obj)
{
    if (!conf.anim) {
        lv_obj_set_style_opa(obj, LV_OPA_80, 0);
        return;
    }
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, obj);
    lv_anim_set_exec_cb(&a, anim_opa_cb);
    lv_anim_set_values(&a, 0, LV_OPA_80);
    lv_anim_set_time(&a, 200);
    lv_anim_start(&a);
}

/* 倒计时数字的呼吸动画：文字在主题色与高亮色间缓慢循环 */
static void time_breath(lv_obj_t *obj)
{
    lv_anim_del(obj, NULL); /* 先清掉可能的旧动画 */
    if (!conf.anim) {
        lv_obj_set_style_text_color(obj, lv_color_hex(COLOR_TEXT), 0);
        return;
    }
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, obj);
    lv_anim_set_exec_cb(&a, anim_color_cb);
    lv_anim_set_values(&a, 0, 255);
    lv_anim_set_time(&a, 1200);
    lv_anim_set_playback_time(&a, 1200);
    lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
    lv_anim_start(&a);
}

static void show_toast(const char *text)
{
    lv_label_set_text(toast_label, text);
    lv_obj_clear_flag(toast_label, LV_OBJ_FLAG_HIDDEN);
    toast_fade_in(toast_label);
    app.toast_until = monotonic_ms() + TOAST_MS;
}

static void update_ui(void)
{
    unsigned int total = duration_seconds();
    if (app.remaining > total)
        app.remaining = total;

    lv_label_set_text_fmt(time_label, "%02u:%02u", app.remaining / 60U,
                          app.remaining % 60U);
    lv_label_set_text(mode_label, mode_name(app.mode));
    lv_label_set_text_fmt(round_label, tr("已完成 %u 轮", "Completed %u"),
                          app.rounds);
    lv_bar_set_range(progress_bar, 0, (int32_t)total);
    lv_bar_set_value(progress_bar, (int32_t)(total - app.remaining),
                     conf.anim ? LV_ANIM_ON : LV_ANIM_OFF);
    lv_label_set_text(start_btn_label,
                      app.state == STATE_RUNNING
                          ? (tr("暂停", "PAUSE"))
                          : (tr("开始", "START")));
    lv_label_set_text(mode_btn_label, mode_name(app.mode));
}

static void set_mode(timer_mode mode)
{
    app.mode = mode;
    app.state = STATE_IDLE;
    app.remaining = duration_seconds();
    update_ui();
}

static void complete_timer(void)
{
    if (app.audio_ready && pomodoro_audio_chime() != 0)
        show_toast(tr("音频错误", "Audio error"));

    if (app.mode == MODE_FOCUS) {
        ++app.rounds;
        records_append(conf.focus_min); /* 记录一次完成的专注 */
        if (app.rounds % LONG_BREAK_EVERY == 0U) {
            set_mode(MODE_LONG);
            show_toast(tr("长休息", "LONG BREAK"));
        } else {
            set_mode(MODE_SHORT);
            show_toast(tr("短休息", "SHORT BREAK"));
        }
    } else {
        set_mode(MODE_FOCUS);
        show_toast(tr("专注", "FOCUS"));
    }
}

static void start_pause_event(lv_event_t *event)
{
    (void)event;
    if (app.state == STATE_RUNNING) {
        app.state = STATE_PAUSED;
        show_toast(tr("已暂停", "PAUSED"));
    } else {
        app.state = STATE_RUNNING;
        app.last_tick = monotonic_ms();
        show_toast(tr("计时中", "RUNNING"));
    }
    update_ui();
}

static void reset_event(lv_event_t *event)
{
    (void)event;
    app.state = STATE_IDLE;
    app.remaining = duration_seconds();
    update_ui();
    show_toast(tr("已重置", "RESET"));
}

static void mode_event(lv_event_t *event)
{
    (void)event;
    set_mode((timer_mode)((app.mode + 1U) % 3U));
    show_toast(mode_name(app.mode));
}

static void exit_event(lv_event_t *event)
{
    (void)event;
    app.exiting = true;
}

static unsigned int minutes_of(timer_mode mode)
{
    switch (mode) {
    case MODE_FOCUS: return conf.focus_min;
    case MODE_SHORT: return conf.short_min;
    default: return conf.long_min;
    }
}

static void set_minutes_of(timer_mode mode, unsigned int value)
{
    if (value < 1U) value = 1U;
    if (value > 180U) value = 180U;
    switch (mode) {
    case MODE_FOCUS: conf.focus_min = value; break;
    case MODE_SHORT: conf.short_min = value; break;
    default: conf.long_min = value; break;
    }
    if (mode == app.mode) {
        app.state = STATE_IDLE;
        app.remaining = duration_seconds();
        update_ui();
    }
    lv_label_set_text_fmt(dur_labels[mode], "%u", minutes_of(mode));
}

/* user_data 编码：mode<<8 | 方向(1=加, 0xFF=减) */
static void adjust_event(lv_event_t *event)
{
    intptr_t data = (intptr_t)event->user_data;
    timer_mode mode = (timer_mode)(data >> 8);
    int dir = ((data & 0xFF) == 0xFF) ? -1 : 1;
    long value = (long)minutes_of(mode) + dir;
    set_minutes_of(mode, (unsigned int)value);
}

static void show_panel_more(bool on);

static void more_open_event(lv_event_t *event)
{
    (void)event;
    show_panel_more(true);
}

static void show_panel(bool settings)
{
    (void)settings; /* 兼容旧调用：统一回主界面 */
    show_panel_more(false);
}

static void show_panel_more(bool on)
{
    show_more = on;
    show_settings = on;
    if (!main_panel || !more_panel)
        return;
    if (on) {
        lv_obj_add_flag(main_panel, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(more_panel, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_clear_flag(main_panel, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(more_panel, LV_OBJ_FLAG_HIDDEN);
    }
}

static void create_ui(void); /* 前置声明：配置变更后面板重建 */

static void rebuild_ui(void)
{
    /* 重建界面以刷新全部文案/配色，并保持当前所在页面 */
    bool was_more = show_more;
    if (toast_label) { lv_obj_del(toast_label); toast_label = NULL; }
    lv_obj_clean(lv_scr_act());
    create_ui();
    if (was_more) show_panel_more(true);
}

static void language_event(lv_event_t *event)
{
    (void)event;
    conf.lang = (conf.lang == LANG_ZH) ? LANG_EN : LANG_ZH;
    conf_save();
    rebuild_ui();
}

static void tab_event(lv_event_t *event)
{
    more_tab = (int)(intptr_t)event->user_data;
    rebuild_ui();
}

static void theme_event(lv_event_t *event)
{
    (void)event;
    conf.theme = (app_theme)(((int)conf.theme + 1) % THEME_COUNT);
    conf_save();
    rebuild_ui();
}

static void anim_event(lv_event_t *event)
{
    (void)event;
    conf.anim = conf.anim ? 0 : 1;
    conf_save();
    rebuild_ui();
}

/* 更多页手势：左右滑动退出 */
static void more_gesture_event(lv_event_t *event)
{
    (void)event;
    lv_dir_t dir = lv_indev_get_gesture_dir(lv_indev_get_act());
    if (dir == LV_DIR_LEFT || dir == LV_DIR_RIGHT)
        show_panel_more(false);
}

static void export_event(lv_event_t *event)
{
    (void)event;
    bool ok = records_export();
    show_toast(ok ? tr("已导出 focus_report.csv", "Exported focus_report.csv")
                  : tr("导出失败", "Export failed"));
}

static lv_obj_t *make_button(lv_obj_t *parent, const char *text,
                             lv_coord_t w, lv_coord_t h, uint32_t color,
                             lv_event_cb_t callback, void *user_data)
{
    lv_obj_t *button = lv_btn_create(parent);
    lv_obj_set_size(button, w, h);
    lv_obj_set_style_bg_color(button, lv_color_hex(color), 0);
    lv_obj_set_style_bg_color(button, lv_color_hex(color), LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(button, h / 2, 0);
    lv_obj_set_style_border_width(button, 0, 0);
    lv_obj_set_style_shadow_width(button, 0, 0);
    lv_obj_t *label = lv_label_create(button);
    lv_label_set_text(label, text);
    lv_obj_set_style_text_color(label, lv_color_hex(COLOR_TEXT), 0);
    apply_font(label, false);
    lv_obj_center(label);
    lv_obj_add_event_cb(button, callback, LV_EVENT_CLICKED, user_data);
    return button;
}

static void create_ui(void)
{
    if (toast_label) { lv_obj_del(toast_label); toast_label = NULL; }
    lv_obj_t *screen = lv_scr_act();
    lv_obj_set_style_bg_color(screen, lv_color_hex(COLOR_BG), 0);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);

    /* ===== 主面板 ===== */
    main_panel = lv_obj_create(screen);
    lv_obj_set_size(main_panel, 320, 320);
    lv_obj_center(main_panel);
    lv_obj_set_style_bg_opa(main_panel, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(main_panel, 0, 0);
    lv_obj_set_style_pad_all(main_panel, 0, 0);
    lv_obj_clear_flag(main_panel, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *title = lv_label_create(main_panel);
    lv_label_set_text(title, tr("番茄钟", "POMODORO"));
    lv_obj_set_style_text_color(title, lv_color_hex(COLOR_ACCENT), 0);
    apply_font(title, false);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 22);

    mode_label = lv_label_create(main_panel);
    lv_label_set_text(mode_label, "");
    lv_obj_set_style_text_color(mode_label, lv_color_hex(COLOR_TEXT), 0);
    apply_font(mode_label, false);
    lv_obj_align(mode_label, LV_ALIGN_TOP_MID, 0, 54);

    time_label = lv_label_create(main_panel);
    lv_label_set_text(time_label, "25:00");
    lv_obj_set_style_text_color(time_label, lv_color_hex(COLOR_TEXT), 0);
    lv_obj_set_style_text_font(time_label, &lv_font_montserrat_48, 0);
    lv_obj_align(time_label, LV_ALIGN_TOP_MID, 0, 90);
    time_breath(time_label);

    progress_bar = lv_bar_create(main_panel);
    lv_obj_set_size(progress_bar, 220, 10);
    lv_obj_align(progress_bar, LV_ALIGN_TOP_MID, 0, 160);
    lv_obj_set_style_bg_color(progress_bar, lv_color_hex(COLOR_CARD), LV_PART_MAIN);
    lv_obj_set_style_radius(progress_bar, 5, LV_PART_MAIN);
    lv_obj_set_style_bg_color(progress_bar, lv_color_hex(COLOR_ACCENT), LV_PART_INDICATOR);
    lv_obj_set_style_radius(progress_bar, 5, LV_PART_INDICATOR);

    round_label = lv_label_create(main_panel);
    lv_label_set_text(round_label, "");
    lv_obj_set_style_text_color(round_label, lv_color_hex(COLOR_MUTED), 0);
    apply_font(round_label, false);
    lv_obj_align(round_label, LV_ALIGN_TOP_MID, 0, 180);

    lv_obj_t *start = make_button(main_panel, tr("开始", "START"),
                                  130, 46, COLOR_ACCENT, start_pause_event, NULL);
    lv_obj_align(start, LV_ALIGN_TOP_MID, -70, 214);
    start_btn_label = lv_obj_get_child(start, 0);
    lv_obj_t *reset = make_button(main_panel, tr("重置", "RESET"),
                                  84, 46, COLOR_CARD, reset_event, NULL);
    lv_obj_align(reset, LV_ALIGN_TOP_MID, 87, 214);

    lv_obj_t *mode_button = make_button(main_panel, "", 84, 42, COLOR_CARD,
                                        mode_event, NULL);
    lv_obj_align(mode_button, LV_ALIGN_TOP_MID, -88, 270);
    mode_btn_label = lv_obj_get_child(mode_button, 0);
    lv_obj_t *more = make_button(main_panel, tr("更多", "MORE"),
                                 84, 42, COLOR_CARD, more_open_event, NULL);
    lv_obj_align(more, LV_ALIGN_TOP_MID, 0, 270);
    lv_obj_t *exit = make_button(main_panel, tr("退出", "EXIT"),
                                 84, 42, COLOR_CARD, exit_event, NULL);
    lv_obj_align(exit, LV_ALIGN_TOP_MID, 88, 270);

    /* ===== 更多页：两个 tab（设置 / 记录） ===== */
    more_panel = lv_obj_create(screen);
    lv_obj_set_size(more_panel, 320, 320);
    lv_obj_center(more_panel);
    lv_obj_set_style_bg_color(more_panel, lv_color_hex(COLOR_BG), 0);
    lv_obj_set_style_bg_opa(more_panel, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(more_panel, 0, 0);
    lv_obj_set_style_pad_all(more_panel, 0, 0);
    lv_obj_clear_flag(more_panel, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(more_panel, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_event_cb(more_panel, more_gesture_event, LV_EVENT_GESTURE, NULL);

    /* 标题（下移，避开圆屏顶部裁切区） */
    lv_obj_t *mtitle = lv_label_create(more_panel);
    char title_buf[48];
    snprintf(title_buf, sizeof(title_buf), "%s v%s", tr("更多", "MORE"), POMODORO_VERSION);
    lv_label_set_text(mtitle, title_buf);
    lv_obj_set_style_text_color(mtitle, lv_color_hex(COLOR_ACCENT), 0);
    apply_font(mtitle, false);
    lv_obj_align(mtitle, LV_ALIGN_TOP_MID, 0, 20);

    /* 两个 tab 按钮 */
    lv_obj_t *tab_set = make_button(more_panel, tr("设置", "Settings"),
                                    120, 34,
                                    more_tab == 0 ? COLOR_ACCENT : COLOR_CARD,
                                    tab_event, (void *)(intptr_t)0);
    lv_obj_align(tab_set, LV_ALIGN_TOP_MID, -62, 70);
    lv_obj_t *tab_rec = make_button(more_panel, tr("记录", "Records"),
                                    120, 34,
                                    more_tab == 1 ? COLOR_ACCENT : COLOR_CARD,
                                    tab_event, (void *)(intptr_t)1);
    lv_obj_align(tab_rec, LV_ALIGN_TOP_MID, 62, 70);

    if (more_tab == 0) {
        lv_obj_t *dur_title = lv_label_create(more_panel);
        lv_label_set_text(dur_title, tr("时长（分钟）", "Duration (min)"));
        lv_obj_set_style_text_color(dur_title, lv_color_hex(COLOR_MUTED), 0);
        apply_font(dur_title, false);
        lv_obj_align(dur_title, LV_ALIGN_TOP_MID, 0, 112);

        const char *dur_names[3] = {
            tr("专注", "FOCUS"), tr("短休", "SHORT"), tr("长休", "LONG")
        };
        for (int i = 0; i < 3; i++) {
            lv_coord_t y = 128 + i * 30;
            lv_obj_t *name = lv_label_create(more_panel);
            lv_label_set_text(name, dur_names[i]);
            lv_obj_set_style_text_color(name, lv_color_hex(COLOR_TEXT), 0);
            apply_font(name, false);
            lv_obj_align(name, LV_ALIGN_TOP_LEFT, 52, y + 5);
            lv_obj_t *minus = make_button(more_panel, "−", 32, 32, COLOR_CARD,
                                          adjust_event, (void *)(intptr_t)((i << 8) | 0xFF));
            lv_obj_align(minus, LV_ALIGN_TOP_LEFT, 112, y);
            dur_labels[i] = lv_label_create(more_panel);
            lv_label_set_text_fmt(dur_labels[i], "%u", minutes_of((timer_mode)i));
            lv_obj_set_style_text_color(dur_labels[i], lv_color_hex(COLOR_TEXT), 0);
            lv_obj_set_style_text_font(dur_labels[i], &lv_font_montserrat_24, 0);
            lv_obj_align(dur_labels[i], LV_ALIGN_TOP_LEFT, 150, y + 2);
            lv_obj_t *plus = make_button(more_panel, "+", 32, 32, COLOR_CARD,
                                         adjust_event, (void *)(intptr_t)((i << 8) | 0x01));
            lv_obj_align(plus, LV_ALIGN_TOP_LEFT, 190, y);
        }

        lv_obj_t *lang_btn = make_button(more_panel,
            conf.lang == LANG_ZH ? tr("语言：中文", "Lang: ZH")
                                 : tr("语言：EN", "Lang: EN"),
            120, 36, COLOR_CARD, language_event, NULL);
        lv_obj_align(lang_btn, LV_ALIGN_TOP_MID, -62, 230);
        lv_obj_t *theme_btn = make_button(more_panel,
            tr("配色", "Theme"), 120, 36, COLOR_CARD, theme_event, NULL);
        lv_obj_align(theme_btn, LV_ALIGN_TOP_MID, 62, 230);

        lv_obj_t *anim_btn = make_button(more_panel,
            conf.anim ? tr("动画：开", "Anim: ON")
                      : tr("动画：关", "Anim: OFF"),
            200, 36, COLOR_CARD, anim_event, NULL);
        lv_obj_align(anim_btn, LV_ALIGN_TOP_MID, 0, 274);
    } else {
        lv_obj_t *rec_title = lv_label_create(more_panel);
        lv_label_set_text(rec_title, tr("最近专注记录", "Recent focus"));
        lv_obj_set_style_text_color(rec_title, lv_color_hex(COLOR_MUTED), 0);
        apply_font(rec_title, false);
        lv_obj_align(rec_title, LV_ALIGN_TOP_MID, 0, 112);

        focus_record recs[5];
        int n = records_load(recs, 5);
        char recbuf[256];
        if (n == 0) {
            snprintf(recbuf, sizeof(recbuf), "%s", tr("暂无记录", "No records yet"));
        } else {
            size_t off = 0;
            for (int i = n - 1; i >= 0; --i) {
                struct tm tm;
                time_t t = (time_t)recs[i].when;
                localtime_r(&t, &tm);
                int k = snprintf(recbuf + off, sizeof(recbuf) - off,
                                 "%02d/%02d %02d:%02d  %u min\n",
                                 tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min,
                                 recs[i].minutes);
                if (k <= 0 || off + (size_t)k >= sizeof(recbuf)) break;
                off += (size_t)k;
            }
            recbuf[off] = 0;
        }
        lv_obj_t *rec_label = lv_label_create(more_panel);
        lv_label_set_text(rec_label, recbuf);
        lv_obj_set_style_text_color(rec_label, lv_color_hex(COLOR_TEXT), 0);
        apply_font(rec_label, false);
        lv_obj_align(rec_label, LV_ALIGN_TOP_MID, 0, 134);

        lv_obj_t *export_btn = make_button(more_panel,
            tr("导出记录到TF卡", "Export to TF card"),
            210, 42, COLOR_ACCENT, export_event, NULL);
        lv_obj_align(export_btn, LV_ALIGN_TOP_MID, 0, 210);
    }

    /* 版本 + 作者（居中偏下，圆屏安全区） */
    lv_obj_t *about = lv_label_create(more_panel);
    lv_label_set_text(about, tr("左右滑动退出  ·  by qfc", "Swipe to exit  ·  by qfc"));
    lv_obj_set_style_text_color(about, lv_color_hex(COLOR_MUTED), 0);
    apply_font(about, false);
    lv_obj_align(about, LV_ALIGN_TOP_MID, 0, 42);

    /* 返回按钮：底部中间，圆屏安全区内，清晰可点 */

    show_settings = false;
    show_more = false;
    lv_obj_add_flag(more_panel, LV_OBJ_FLAG_HIDDEN);


    /* 全局 toast */
    toast_label = lv_label_create(lv_layer_top());
    lv_obj_align(toast_label, LV_ALIGN_BOTTOM_MID, 0, -18);
    lv_obj_set_style_bg_color(toast_label, lv_color_hex(COLOR_CARD), 0);
    lv_obj_set_style_bg_opa(toast_label, LV_OPA_80, 0);
    lv_obj_set_style_text_color(toast_label, lv_color_hex(COLOR_TEXT), 0);
    lv_obj_set_style_pad_all(toast_label, 6, 0);
    lv_obj_set_style_radius(toast_label, 12, 0);
    apply_font(toast_label, false);
    lv_obj_add_flag(toast_label, LV_OBJ_FLAG_HIDDEN);

    update_ui();
}
static bool open_touch(const char *path)
{
    if (path)
        return evdev_set_file(path);

    glob_t devices = {0};
    bool opened = false;
    if (glob("/dev/input/event*", 0, NULL, &devices) == 0) {
        for (size_t i = 0; i < devices.gl_pathc; ++i) {
            int fd = open(devices.gl_pathv[i], O_RDONLY | O_CLOEXEC);
            if (fd < 0)
                continue;
            char name[64] = {0};
            int result = ioctl(fd, EVIOCGNAME(sizeof(name) - 1), name);
            close(fd);
            if (result > 0 && strcmp(name, TOUCH_NAME) == 0) {
                opened = evdev_set_file(devices.gl_pathv[i]);
                break;
            }
        }
    }
    globfree(&devices);
    return opened;
}

static void read_touch(lv_indev_drv_t *driver, lv_indev_data_t *data)
{
    data->continue_reading = evdev_read(driver, data);
}

static void toggle_screen(void)
{
    if (app.screen_off) {
        unsigned int brightness = app.saved_brightness ? app.saved_brightness : 60U;
        if (disc_hw_screen_set(brightness) == 0)
            disc_hw_touch_set_awake(1);
        app.screen_off = false;
        return;
    }

    unsigned int brightness = 0;
    if (disc_hw_backlight_get(&brightness) == 0 && brightness > 0)
        app.saved_brightness = brightness;
    disc_hw_touch_set_awake(0);
    disc_hw_screen_set(0);
    app.screen_off = true;
}

static void change_volume(int direction)
{
    int volume = (int)app.volume + direction * 10;
    if (volume < 0)
        volume = 0;
    if (volume > 100)
        volume = 100;
    app.volume = (unsigned int)volume;
    if (app.audio_ready && app.audio)
        pomodoro_audio_set_volume(app.audio, app.volume);

    char text[32];
    snprintf(text, sizeof(text), tr("音量 %u%%", "VOL %u%%"),
             app.volume);
    show_toast(text);
}

static void poll_keys(int keys_fd)
{
    if (keys_fd < 0)
        return;
    struct pollfd descriptor = {.fd = keys_fd, .events = POLLIN};
    if (poll(&descriptor, 1, 0) <= 0 || !(descriptor.revents & POLLIN))
        return;

    unsigned int code = 0;
    int value = 0;
    while (disc_hw_keys_read(keys_fd, &code, &value) == 1) {
        if (value == 0)
            continue;
        switch (disc_hw_key_from_code(code)) {
        case DISC_HW_KEY_POWER:
            if (value == 1)
                toggle_screen();
            break;
        case DISC_HW_KEY_PLAY:
            if (value == 1) {
                if (show_settings)
                    show_panel(false);
                else
                    start_pause_event(NULL);
            }
            break;
        case DISC_HW_KEY_VOLUME_UP:
            change_volume(1);
            break;
        case DISC_HW_KEY_VOLUME_DOWN:
            change_volume(-1);
            break;
        default:
            break;
        }
    }
}

typedef struct {
    pthread_t thread;
    atomic_bool finished;
    disc_hw_audio *session;
    unsigned int volume;
} audio_startup;

static void *start_audio(void *argument)
{
    audio_startup *startup = argument;
    disc_hw_audio *session = NULL;
    if (pomodoro_audio_init(&session, startup->volume) == 0)
        startup->session = session;
    atomic_store(&startup->finished, true);
    return NULL;
}

static int run_ui(const char *touch_path)
{
    int result = -1;
    int keys_fd = -1;
    audio_startup startup = {.volume = app.volume};
    bool audio_starting = false;
    struct fb_var_screeninfo original;

    int framebuffer = open("/dev/fb0", O_RDWR | O_CLOEXEC);
    if (framebuffer < 0) {
        perror("open /dev/fb0");
        return -1;
    }
    if (ioctl(framebuffer, FBIOGET_VSCREENINFO, &original) < 0) {
        perror("FBIOGET_VSCREENINFO");
        close(framebuffer);
        return -1;
    }
    if (original.xres != SCREEN_SIZE || original.yres != SCREEN_SIZE ||
        original.bits_per_pixel != 32 ||
        original.yres_virtual < 2U * SCREEN_SIZE) {
        fprintf(stderr, "Expected a 360x360 32-bit framebuffer with two pages\n");
        close(framebuffer);
        return -1;
    }
    if (!open_touch(touch_path)) {
        fprintf(stderr, "Cannot open touch device: %s\n",
                touch_path ? touch_path : TOUCH_NAME);
        close(framebuffer);
        return -1;
    }

    lv_init();

    /* 加载固件自带思源黑体以支持中文，失败则回退到内置英文字体 */
    if (access(ZH_FONT_PATH, R_OK) == 0) {
        lv_ft_info_t font = {.name = ZH_FONT_PATH, .weight = 20};
        if (lv_ft_font_init(&font))
            zh_font = font.font;
        lv_ft_info_t font_big = {.name = ZH_FONT_PATH, .weight = 28};
        if (lv_ft_font_init(&font_big))
            zh_font_big = font_big.font;
    }

    fbdev_init();
    if (!fbdev_is_ready())
        goto cleanup;

    lv_disp_draw_buf_t draw_buffer;
    lv_disp_draw_buf_init(&draw_buffer, pixels, NULL,
                          SCREEN_SIZE * SCREEN_SIZE);
    lv_disp_drv_t display;
    lv_disp_drv_init(&display);
    display.draw_buf = &draw_buffer;
    display.flush_cb = fbdev_flush;
    display.hor_res = SCREEN_SIZE;
    display.ver_res = SCREEN_SIZE;
    display.rotated = LV_DISP_ROT_180;
    display.sw_rotate = 1;
    if (!lv_disp_drv_register(&display))
        goto cleanup;

    lv_indev_drv_t touch;
    lv_indev_drv_init(&touch);
    touch.type = LV_INDEV_TYPE_POINTER;
    touch.read_cb = read_touch;
    if (!lv_indev_drv_register(&touch))
        goto cleanup;

    create_ui();
    lv_refr_now(NULL);

    if (app.audio_enabled && !app.exiting) {
        if (pthread_create(&startup.thread, NULL, start_audio, &startup) == 0)
            audio_starting = true;
        else
            show_toast("Audio error");
    }
    keys_fd = disc_hw_keys_open();

    uint32_t previous = monotonic_ms();
    while (!app.exiting && fbdev_is_ready()) {
        uint32_t now = monotonic_ms();
        lv_tick_inc(now - previous);
        previous = now;

        if (audio_starting && atomic_load(&startup.finished)) {
            pthread_join(startup.thread, NULL);
            app.audio = startup.session;
            app.audio_ready = app.audio != NULL;
            if (!app.audio_ready)
                show_toast("Audio error");
            audio_starting = false;
        }

        if (app.state == STATE_RUNNING) {
            uint32_t elapsed = (now - app.last_tick) / 1000U;
            if (elapsed > 0U) {
                app.last_tick += elapsed * 1000U;
                if (elapsed >= app.remaining) {
                    app.remaining = 0U;
                    complete_timer();
                } else {
                    app.remaining -= elapsed;
                    update_ui();
                }
            }
        }

        if (!lv_obj_has_flag(toast_label, LV_OBJ_FLAG_HIDDEN) &&
            now >= app.toast_until)
            lv_obj_add_flag(toast_label, LV_OBJ_FLAG_HIDDEN);

        poll_keys(keys_fd);
        if (!app.screen_off)
            lv_timer_handler();
        usleep(5000);
    }
    result = fbdev_is_ready() ? 0 : -1;

cleanup:
    if (audio_starting)
        pthread_join(startup.thread, NULL);
    if (keys_fd >= 0)
        close(keys_fd);
    if (app.screen_off) {
        disc_hw_touch_set_awake(1);
        disc_hw_screen_set(app.saved_brightness ? app.saved_brightness : 60U);
    }
    pomodoro_audio_exit(app.audio);
    app.audio = NULL;
    if (zh_font) { lv_ft_font_destroy(zh_font); zh_font = NULL; }
    if (zh_font_big) { lv_ft_font_destroy(zh_font_big); zh_font_big = NULL; }
    evdev_close();
    fbdev_exit();
    if (ioctl(framebuffer, FBIOPAN_DISPLAY, &original) < 0) {
        perror("restore framebuffer page");
        result = -1;
    }
    close(framebuffer);
    return result;
}

static int parse_number(const char *text, unsigned int *value)
{
    if (*text < '0' || *text > '9')
        return -1;
    char *end;
    errno = 0;
    unsigned long parsed = strtoul(text, &end, 10);
    if (*end || errno == ERANGE || parsed > UINT_MAX)
        return -1;
    *value = (unsigned int)parsed;
    return 0;
}

static void usage(FILE *stream)
{
    fputs("Usage: pomodoro_v1_0 [--no-audio | --audio-test] [--touch /dev/input/eventN]\n"
          "                    [--focus-min N] [--short-min N] [--long-min N]\n"
          "       pomodoro_v1_0 --help\n",
          stream);
}

static void request_exit(int signal_number)
{
    (void)signal_number;
    app.exiting = true;
}

int main(int argc, char **argv)
{
    static const struct option options[] = {
        {"no-audio", no_argument, NULL, 'n'},
        {"audio-test", no_argument, NULL, 'a'},
        {"touch", required_argument, NULL, 't'},
        {"focus-min", required_argument, NULL, 'f'},
        {"short-min", required_argument, NULL, 's'},
        {"long-min", required_argument, NULL, 'l'},
        {"help", no_argument, NULL, 'h'},
        {0},
    };

    bool audio_test = false;
    const char *touch_path = NULL;
    unsigned int focus_min = DEFAULT_FOCUS_MIN;
    unsigned int short_min = DEFAULT_SHORT_MIN;
    unsigned int long_min = DEFAULT_LONG_MIN;
    int option;

    app.volume = 60U;
    app.saved_brightness = 60U;
    app.audio_enabled = true;
    conf_load();

    while ((option = getopt_long(argc, argv, "", options, NULL)) != -1) {
        switch (option) {
        case 'n':
            app.audio_enabled = false;
            break;
        case 'a':
            audio_test = true;
            break;
        case 't':
            touch_path = optarg;
            break;
        case 'f':
            if (parse_number(optarg, &focus_min) < 0)
                goto invalid;
            break;
        case 's':
            if (parse_number(optarg, &short_min) < 0)
                goto invalid;
            break;
        case 'l':
            if (parse_number(optarg, &long_min) < 0)
                goto invalid;
            break;
        case 'h':
            usage(stdout);
            return EXIT_SUCCESS;
        default:
            goto invalid;
        }
    }
    if (optind != argc || (audio_test && (!app.audio_enabled || touch_path)))
        goto invalid;
    if (focus_min == 0 || short_min == 0 || long_min == 0 ||
        focus_min > 180 || short_min > 180 || long_min > 180)
        goto invalid;

    conf.focus_min = focus_min;
    conf.short_min = short_min;
    conf.long_min = long_min;
    app.mode = MODE_FOCUS;
    app.state = STATE_IDLE;
    app.remaining = conf.focus_min * 60U;

    struct sigaction action = {.sa_handler = request_exit};
    sigemptyset(&action.sa_mask);
    if (sigaction(SIGINT, &action, NULL) < 0 ||
        sigaction(SIGTERM, &action, NULL) < 0) {
        perror("sigaction");
        return EXIT_FAILURE;
    }

    if (audio_test) {
        disc_hw_audio *session = NULL;
        if (pomodoro_audio_init(&session, app.volume) != 0)
            return EXIT_FAILURE;
        int result = pomodoro_audio_chime();
        pomodoro_audio_exit(session);
        return result == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
    }

    int result = run_ui(touch_path);
    return result == 0 ? EXIT_SUCCESS : EXIT_FAILURE;

invalid:
    usage(stderr);
    return 2;
}
