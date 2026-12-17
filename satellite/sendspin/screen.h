#ifndef SCREEN_H
#define SCREEN_H
#include <stddef.h>
static inline int screen_present(void) { return 0; }
static inline void screen_music_meta(const char *a, const char *b, const char *c) { (void)a; (void)b; (void)c; }
static inline void screen_music_progress(int a, long long b, long long c, int d) { (void)a; (void)b; (void)c; (void)d; }
static inline void screen_music_controller(int a, int b, const char *c, const char *d, int e) { (void)a; (void)b; (void)c; (void)d; (void)e; }
static inline void screen_music_art(const void *a, size_t b) { (void)a; (void)b; }
static inline void screen_music_gone(void) {}
#endif
