/* PulseAudio playback for the Sendspin music stream (a separate stream; Pulse mixes it with voice). */
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <pulse/simple.h>
#include <pulse/error.h>
#include <pulse/def.h>
#include <time.h>

#include "../sat.h"
#include "audio.h"

static pa_simple *pa;
static unsigned pa_rate = 48000;
static int pa_ch = 2;
static long long t0_us, written_bytes;

static long long now_us(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000000 + ts.tv_nsec / 1000;
}

/* What was written but has not played yet, paced at the stream's own rate (as audio_mixer.c
 * does).  pa_simple_get_latency would also include Pulse's sink latency and never drops below
 * the configured tlength, which makes the player wait forever. */
static long long queued_us(void)
{
    if (!pa || !t0_us)
        return 0;
    long long bps = (long long)pa_rate * pa_ch * 2;
    long long q = written_bytes * 1000000 / bps - (now_us() - t0_us);
    if (q <= 0) {
        t0_us = 0;
        written_bytes = 0;
        return 0;
    }
    return q;
}

int music_open(unsigned rate, unsigned channels)
{
    pa_sample_spec spec;
    pa_buffer_attr attr;
    int err = 0;

    if (pa)
        music_close();
    pa_rate = rate;
    t0_us = 0;
    written_bytes = 0;
    pa_ch = channels;
    memset(&spec, 0, sizeof spec);
    spec.format = PA_SAMPLE_S16LE;
    spec.rate = rate;
    spec.channels = (uint8_t)channels;
    attr.maxlength = (uint32_t)-1;
    attr.tlength = (uint32_t)pa_usec_to_bytes(200 * 1000, &spec);
    attr.prebuf = (uint32_t)pa_usec_to_bytes(30 * 1000, &spec);
    attr.minreq = (uint32_t)-1;
    attr.fragsize = (uint32_t)-1;
    pa = pa_simple_new(cfg.pulse_server[0] ? cfg.pulse_server : NULL, "echo-satellite",
                       PA_STREAM_PLAYBACK, cfg.pulse_sink[0] ? cfg.pulse_sink : NULL,
                       "sendspin", &spec, NULL, &attr, &err);
    if (!pa) {
        logw("sendspin: cannot open PulseAudio stream: %s", pa_strerror(err));
        return -1;
    }
    return 0;
}

int music_write(const void *data, size_t len)
{
    int err = 0;
    if (!pa)
        return -1;
    /* whole output frames */
    len -= len % (size_t)(pa_ch * 2);
    if (!len)
        return 0;
    queued_us();
    if (pa_simple_write(pa, data, len, &err) < 0) {
        logw("sendspin: PulseAudio write failed: %s", pa_strerror(err));
        pa_simple_free(pa);
        pa = NULL;
        return -1;
    }
    if (!t0_us)
        t0_us = now_us();
    written_bytes += (long long)len;
    return 0;
}

long long music_queued_us(void) { return queued_us(); }

long long music_ahead_us(void) { return queued_us(); }
long long music_prime_us(void) { return 0; }
long long music_steered_us(void) { return MUSIC_UNSTEERED; }

void music_close(void)
{
    int err = 0;
    if (!pa)
        return;
    pa_simple_drain(pa, &err);
    pa_simple_free(pa);
    pa = NULL;
    t0_us = 0;
    written_bytes = 0;
}
