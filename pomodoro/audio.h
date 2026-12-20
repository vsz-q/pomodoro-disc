#ifndef POMODORO_AUDIO_H
#define POMODORO_AUDIO_H

#include "disc_hw.h"

int pomodoro_audio_init(disc_hw_audio **session, unsigned int volume_percent);
int pomodoro_audio_set_volume(disc_hw_audio *session, unsigned int volume_percent);
int pomodoro_audio_chime(void);
void pomodoro_audio_exit(disc_hw_audio *session);

#endif
