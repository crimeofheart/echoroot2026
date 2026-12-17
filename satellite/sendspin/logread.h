/* Sendspin logging shim: routes the ported player's messages through echo-satellite's logger. */
#ifndef LOGREAD_H
#define LOGREAD_H
#include <stdarg.h>
#define LOG_MUSIC 0
void sendspin_logf(const char *fmt, ...);
void log_private(const char *fmt, ...);
int log_on(int level);
#define LOGT(level, ...) sendspin_logf(__VA_ARGS__)
#define LOGT_PRIVATE(level, ...) sendspin_logf(__VA_ARGS__)
#endif
