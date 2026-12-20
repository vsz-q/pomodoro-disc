#include "audio.h"

#include <pcm.h>

#include <errno.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SAMPLE_RATE 48000U
#define CHANNELS 2U
#define NOTE_MS 180U
#define NOTE_COUNT 3U
#define NOTE_FRAMES (SAMPLE_RATE * NOTE_MS / 1000U)
#define BREAK_LEVEL 0.32

static const unsigned int note_hz[NOTE_COUNT] = {880U, 1109U, 1319U};
static struct pcm *pcm;

/*
 * 固件已验证的交接音量是衰减码 72（约 100%）。这里把百分比映射到
 * 72..255，数值越大越安静，左右声道写同一个值。
 */
static unsigned int attenuation_from_percent(unsigned int percent)
{
    if (percent > 100U)
        percent = 100U;
    return 72U + (100U - percent) * 183U / 100U;
}

int pomodoro_audio_set_volume(disc_hw_audio *session, unsigned int volume_percent)
{
    unsigned int attenuation = attenuation_from_percent(volume_percent);
    int result = disc_hw_audio_set_attenuation(session, attenuation, attenuation);
    if (result != 0)
        fprintf(stderr, "Set attenuation: %s\n", strerror(-result));
    return result == 0 ? 0 : -1;
}

int pomodoro_audio_init(disc_hw_audio **session, unsigned int volume_percent)
{
    if (!session)
        return -1;

    int result = disc_hw_audio_open(session, SAMPLE_RATE);
    if (result != 0) {
        fprintf(stderr, "Open DAC: %s\n", strerror(-result));
        return -1;
    }

    struct pcm_config config = {
        .channels = CHANNELS,
        .rate = SAMPLE_RATE,
        .period_size = SAMPLE_RATE / 50U,
        .period_count = 4U,
        .format = PCM_FORMAT_S32_LE,
        .start_threshold = 1,
    };

    pcm = pcm_open(DISC_HW_PCM_CARD, DISC_HW_PCM_DEVICE, PCM_OUT, &config);
    if (!pcm || !pcm_is_ready(pcm)) {
        fprintf(stderr, "Open PCM hw:%d,%d: %s\n", DISC_HW_PCM_CARD,
                DISC_HW_PCM_DEVICE, pcm ? pcm_get_error(pcm) : "out of memory");
        if (pcm)
            pcm_close(pcm);
        pcm = NULL;
        disc_hw_audio_close(*session);
        *session = NULL;
        return -1;
    }

    if (pomodoro_audio_set_volume(*session, volume_percent) != 0) {
        pcm_close(pcm);
        pcm = NULL;
        disc_hw_audio_close(*session);
        *session = NULL;
        return -1;
    }

    result = disc_hw_audio_set_mute(*session, 0);
    if (result != 0) {
        fprintf(stderr, "Unmute DAC: %s\n", strerror(-result));
        pcm_close(pcm);
        pcm = NULL;
        disc_hw_audio_close(*session);
        *session = NULL;
        return -1;
    }
    return 0;
}

int pomodoro_audio_chime(void)
{
    if (!pcm)
        return -1;

    unsigned int total_frames = NOTE_FRAMES * NOTE_COUNT;
    size_t sample_count = (size_t)total_frames * CHANNELS;
    int32_t *samples = calloc(sample_count, sizeof(*samples));
    if (!samples)
        return -1;

    for (unsigned int note = 0; note < NOTE_COUNT; ++note) {
        for (unsigned int frame = 0; frame < NOTE_FRAMES; ++frame) {
            double seconds = (double)frame / SAMPLE_RATE;
            double envelope = sin(M_PI * (double)frame / NOTE_FRAMES);
            double tone = sin(2.0 * M_PI * note_hz[note] * seconds);
            int32_t sample = (int32_t)(BREAK_LEVEL * INT32_MAX * envelope * tone);
            size_t index = ((size_t)note * NOTE_FRAMES + frame) * CHANNELS;
            samples[index] = sample;
            samples[index + 1U] = sample;
        }
    }

    unsigned int written_frames = 0U;
    int result = 0;
    while (written_frames < total_frames) {
        int written = pcm_writei(pcm, samples + (size_t)written_frames * CHANNELS,
                                 total_frames - written_frames);
        if (written < 0) {
            fprintf(stderr, "PCM write: %s\n", pcm_get_error(pcm));
            result = -1;
            break;
        }
        /* tinyalsa 1.1.1 首次阻塞写成功会返回 0，表示整块已经提交。 */
        if (written == 0)
            break;
        if ((unsigned int)written > total_frames - written_frames) {
            result = -1;
            break;
        }
        written_frames += (unsigned int)written;
    }

    if (result == 0 && pcm_drain(pcm) < 0) {
        fprintf(stderr, "PCM drain: %s\n", pcm_get_error(pcm));
        result = -1;
    }
    if (pcm_stop(pcm) < 0)
        result = -1;

    free(samples);
    return result;
}

void pomodoro_audio_exit(disc_hw_audio *session)
{
    /* 顺序固定：先关闭 PCM，再释放 DAC 会话。 */
    if (pcm) {
        pcm_close(pcm);
        pcm = NULL;
    }
    if (session)
        disc_hw_audio_close(session);
}
