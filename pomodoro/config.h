#ifndef POMODORO_CONFIG_H
#define POMODORO_CONFIG_H

#include <stdbool.h>
#include <stdint.h>

typedef enum { LANG_ZH = 0, LANG_EN } app_lang;

/* 主题配色索引 */
#define THEME_COUNT 4
typedef enum {
    THEME_TOMATO = 0,  /* 番茄红（默认） */
    THEME_FOREST,      /* 森林绿 */
    THEME_OCEAN,       /* 海洋蓝 */
    THEME_VIOLET,      /* 紫罗兰 */
} app_theme;

/* 旋转：0=180°（默认，与系统一致），1=90° */
typedef struct {
    app_lang lang;
    app_theme theme;
    int rotate90;        /* 0/1 */
    uint8_t bg_opa;      /* 背景图透明度 0..255，0=不用背景 */
    unsigned int focus_min;
    unsigned int short_min;
    unsigned int long_min;
} app_config;

extern app_config conf;

/* 主题颜色：每个 theme = {bg, card, accent, accent2, text, muted} */
extern const uint32_t theme_colors[THEME_COUNT][6];
#define T_BG 0
#define T_CARD 1
#define T_ACCENT 2
#define T_ACCENT2 3
#define T_TEXT 4
#define T_MUTED 5

/* 配置读写 */
void conf_load(void);
void conf_save(void);
const char *conf_path(void);

/* 路径 */
#define CONF_PATH   "/usr/data/fiio/pomodoro.conf"
#define RECORD_PATH "/tmp/sdcard/apps/pomodoro_v1_0/records.csv"
#define BG_PATH     "D:/tmp/sdcard/apps/pomodoro_v1_0/bg.png"
#define BG_FS_PATH  "/tmp/sdcard/apps/pomodoro_v1_0/bg.png"

/* 专注记录：一条记录 = 完成时刻(epoch 秒) + 专注分钟数 */
typedef struct {
    int64_t when;        /* epoch seconds */
    unsigned int minutes;
} focus_record;

/* 读取最近 count 条记录（从旧到新），返回实际条数；records 容量由调用方保证 */
int records_load(focus_record *records, int capacity);
/* 追加一条专注记录到 TF 卡 CSV */
void records_append(unsigned int minutes);
/* 导出记录到 TF 卡（已在 records.csv，此函数额外生成带表头的副本） */
bool records_export(void);

#endif
