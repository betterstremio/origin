#ifndef SB_TIZEN_ALTERNATE_AUDIO_H
#define SB_TIZEN_ALTERNATE_AUDIO_H

int tizen_audio_source_available(void);
int tizen_audio_source_start(const char *url);
void tizen_audio_source_stop(void);
/* 0 original, 1 opening, 2 playing, -1 returned to original after failure. */
int tizen_audio_source_status(void);
int tizen_audio_source_failed(void);
void tizen_audio_source_sync(int delayMs);

#endif
