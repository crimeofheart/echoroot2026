#ifndef TLS_H
#define TLS_H
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>
struct tls;
static inline ssize_t tls_read(struct tls *t, char *buf, size_t n, int ms) { (void)t; (void)buf; (void)n; (void)ms; return -1; }
static inline ssize_t tls_write(struct tls *t, const void *buf, size_t n, int ms) { (void)t; (void)buf; (void)n; (void)ms; return -1; }
static inline struct tls *tls_open(int fd, const char *host, int verify, uint64_t deadline, void *cb, char *err, size_t cap) { (void)fd; (void)host; (void)verify; (void)deadline; (void)cb; if (err && cap) err[0] = 0; return NULL; }
static inline void tls_free(struct tls *t) { (void)t; }
static inline uint64_t tls_now_ms(void) { return 0; }
#endif
