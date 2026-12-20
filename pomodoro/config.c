#include "config.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

app_config conf;

/* bg, card, accent, accent2, text, muted */
const uint32_t theme_colors[THEME_COUNT][6] = {
    {0x14100F, 0x241A17, 0xFF6B4A, 0x2E8B7A, 0xFFF0E6, 0x9A857B}, /* 番茄红 */
    {0x0E1512, 0x18261F, 0x4CAF7D, 0x3B7A57, 0xE8F5EC, 0x86A894}, /* 森林绿 */
    {0x0C1218, 0x16222E, 0x4A9EE8, 0x2E6E8B, 0xE6F1F8, 0x86A4B8}, /* 海洋蓝 */
    {0x120E18, 0x20182A, 0xA76BE8, 0x6B4A8B, 0xF0E6F8, 0xA48CB8}, /* 紫罗兰 */
};

const char *conf_path(void) { return CONF_PATH; }

static int get_int_value(const char *line, const char *key, int *out)
{
    size_t n = strlen(key);
    if (strncmp(line, key, n) != 0 || line[n] != '=')
        return -1;
    char *end;
    long v = strtol(line + n + 1, &end, 10);
    if (end == line + n + 1)
        return -1;
    *out = (int)v;
    return 0;
}

void conf_load(void)
{
    /* 默认值 */
    conf.lang = LANG_ZH;
    conf.theme = THEME_TOMATO;
    conf.anim = 1;
    conf.focus_min = 25;
    conf.short_min = 5;
    conf.long_min = 15;

    FILE *fp = fopen(CONF_PATH, "r");
    if (!fp)
        return;
    char line[128];
    int v;
    while (fgets(line, sizeof(line), fp)) {
        line[strcspn(line, "\r\n")] = 0;
        if (get_int_value(line, "lang", &v) == 0)
            conf.lang = (v == 1) ? LANG_EN : LANG_ZH;
        else if (get_int_value(line, "theme", &v) == 0)
            conf.theme = (v >= 0 && v < THEME_COUNT) ? (app_theme)v : THEME_TOMATO;
        else if (get_int_value(line, "anim", &v) == 0)
            conf.anim = v ? 1 : 0;
        else if (get_int_value(line, "focus", &v) == 0 && v >= 1 && v <= 180)
            conf.focus_min = (unsigned int)v;
        else if (get_int_value(line, "short", &v) == 0 && v >= 1 && v <= 180)
            conf.short_min = (unsigned int)v;
        else if (get_int_value(line, "long", &v) == 0 && v >= 1 && v <= 180)
            conf.long_min = (unsigned int)v;
    }
    fclose(fp);
}

void conf_save(void)
{
    FILE *fp = fopen(CONF_PATH, "w");
    if (!fp)
        return;
    fprintf(fp, "lang=%d\ntheme=%d\nanim=%d\nfocus=%u\nshort=%u\nlong=%u\n",
            (int)conf.lang, (int)conf.theme, conf.anim,
            conf.focus_min, conf.short_min, conf.long_min);
    fclose(fp);
}

int records_load(focus_record *records, int capacity)
{
    if (!records || capacity <= 0)
        return 0;
    FILE *fp = fopen(RECORD_PATH, "r");
    if (!fp)
        return 0;
    char line[128];
    int count = 0;
    /* 跳过表头 */
    if (fgets(line, sizeof(line), fp)) {
        /* noop */
    }
    while (count < capacity && fgets(line, sizeof(line), fp)) {
        long long when;
        unsigned int minutes;
        if (sscanf(line, "%lld,%u", &when, &minutes) == 2 && minutes > 0) {
            records[count].when = (int64_t)when;
            records[count].minutes = minutes;
            ++count;
        }
    }
    fclose(fp);
    return count;
}

void records_append(unsigned int minutes)
{
    if (minutes == 0)
        return;
    FILE *fp = fopen(RECORD_PATH, "a");
    if (!fp)
        return;
    /* 第一次写入时补表头 */
    struct stat st;
    if (stat(RECORD_PATH, &st) == 0 && st.st_size == 0)
        fputs("when,minutes\n", fp);
    fprintf(fp, "%lld,%u\n", (long long)time(NULL), minutes);
    fclose(fp);
}

bool records_export(void)
{
    /* 导出为带 UTF-8 BOM 的 CSV，中文表头、可读日期，Excel 直接打开不乱码 */
    const char *src = RECORD_PATH;
    const char *dst = "/tmp/sdcard/apps/pomodoro_v1_0/focus_report.csv";
    FILE *fi = fopen(src, "r"); /* 不存在时视为无记录，仍导出空表 */
    FILE *fo = fopen(dst, "w");
    if (!fo) {
        if (fi) fclose(fi);
        return false;
    }
    fwrite("\xEF\xBB\xBF", 1, 3, fo); /* UTF-8 BOM */
    fputs("日期,时间,专注分钟\n", fo);

    if (fi) {
        char line[128];
        if (fgets(line, sizeof(line), fi)) { /* 跳过原表头 */
            /* noop */
        }
        while (fgets(line, sizeof(line), fi)) {
            long long when;
            unsigned int minutes;
            if (sscanf(line, "%lld,%u", &when, &minutes) != 2)
                continue;
            time_t t = (time_t)when;
            struct tm tm;
            localtime_r(&t, &tm);
            fprintf(fo, "%04d-%02d-%02d,%02d:%02d,%u\n",
                    tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday,
                    tm.tm_hour, tm.tm_min, minutes);
        }
        fclose(fi);
    }
    fclose(fo);
    return true;
}
