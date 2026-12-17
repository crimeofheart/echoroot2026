#ifndef CORE_H
#define CORE_H
#include <pthread.h>
#ifndef VERSION
#define VERSION "0.1.0"
#endif
extern pthread_mutex_t core_lock;
extern const char *core_name;
struct music_source {
    const char *id;
    void (*pause)(void);
    int  (*stop)(void);
    int  (*button)(int resume);
    int  (*skip)(int dir);
    void (*volume_changed)(int percent);
    void (*unyield)(void);
};
int  music_register(const struct music_source *s);
void core_music(int source, int on);
int  core_volume(void);
void core_set_volume(int percent);
float sat_digital_gain(void);
#endif
