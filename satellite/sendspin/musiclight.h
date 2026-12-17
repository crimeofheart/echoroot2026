#ifndef MUSICLIGHT_H
#define MUSICLIGHT_H
#include <stddef.h>
#include <stdint.h>
static inline void musiclight_feed(const int16_t *pcm, size_t frames, int channels, unsigned rate, long long delay_us)
{ (void)pcm; (void)frames; (void)channels; (void)rate; (void)delay_us; }
#endif
