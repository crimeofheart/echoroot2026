#ifndef AUDIO_H
#define AUDIO_H
#include <stddef.h>
#include <limits.h>
int       music_open(unsigned rate, unsigned channels);
int       music_write(const void *data, size_t len);
long long music_queued_us(void);
void      music_close(void);
long long music_prime_us(void);
long long music_ahead_us(void);
#define MUSIC_UNSTEERED LLONG_MIN
long long music_steered_us(void);
/* apply the configured playback channel (stereo/left/right/mono) to normalized stereo PCM */
void sendspin_apply_channel(int16_t *pcm, size_t frames);
#endif
