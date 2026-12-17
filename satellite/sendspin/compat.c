/* Shims between the ported Sendspin player and echo-satellite. */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <math.h>

#include "../sat.h"
#include "core.h"
#include "board.h"
#include "statefile.h"
#include "duck.h"
#include "settings.h"
#include "logread.h"

const struct board board = { "Echo", 0 };
pthread_mutex_t core_lock = PTHREAD_MUTEX_INITIALIZER;
const char *core_name = "Echo";

static void log_line(int prio, const char *fmt, va_list ap)
{
    char buf[512];
    vsnprintf(buf, sizeof buf, fmt, ap);
    size_t n = strlen(buf);
    while (n && (buf[n - 1] == '\n' || buf[n - 1] == '\r'))
        buf[--n] = 0;
    logmsg(prio, "%s", buf);
}

void sendspin_logf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int debug = !strncmp(fmt, "sendspin: sync ", 15);
    log_line(debug ? LOG_DEBUG_ : LOG_INFO_, fmt, ap);
    va_end(ap);
}

void log_private(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    log_line(LOG_INFO_, fmt, ap);
    va_end(ap);
}

int log_on(int level) { (void)level; return log_level <= LOG_DEBUG_; }

int music_register(const struct music_source *s) { (void)s; return 0; }
void core_music(int source, int on) { (void)source; (void)on; }
int core_volume(void) { return sat_volume_get(); }
void core_set_volume(int percent) { sat_volume_set(percent); }
int duck_active(void) { return sat_duck_active(); }
float settings_duck_gain(void)
{
    return (float)pow(10.0, -(double)cfg.sendspin_duck_gain_db / 20.0);
}

int statefile_write(const char *path, mode_t mode, const void *data, size_t len)
{
    char tmp[300];
    snprintf(tmp, sizeof tmp, "%s.tmp.%d", path, (int)getpid());
    int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, mode);
    if (fd < 0)
        return -1;
    const char *p = data;
    size_t left = len;
    int rc = 0;
    while (left) {
        ssize_t w = write(fd, p, left);
        if (w < 0) {
            if (errno == EINTR) continue;
            rc = -1;
            break;
        }
        p += w;
        left -= (size_t)w;
    }
    if (!rc && fchmod(fd, mode) < 0)
        rc = -1;
    if (!rc && fsync(fd) < 0 && errno != EINVAL && errno != EROFS)
        rc = -1;
    if (close(fd) < 0)
        rc = -1;
    if (!rc && rename(tmp, path) < 0)
        rc = -1;
    if (rc)
        unlink(tmp);
    return rc;
}

void sendspin_apply_channel(int16_t *pcm, size_t frames)
{
    const char *ch = cfg.sendspin_channel;
    if (!strcmp(ch, "left")) {
        for (size_t i = 0; i < frames; i++)
            pcm[2 * i + 1] = pcm[2 * i];
    } else if (!strcmp(ch, "right")) {
        for (size_t i = 0; i < frames; i++)
            pcm[2 * i] = pcm[2 * i + 1];
    } else if (!strcmp(ch, "mono")) {
        for (size_t i = 0; i < frames; i++) {
            int32_t v = ((int32_t)pcm[2 * i] + pcm[2 * i + 1]) / 2;
            pcm[2 * i] = pcm[2 * i + 1] = (int16_t)v;
        }
    }
}
