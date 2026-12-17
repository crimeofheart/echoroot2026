#ifndef STATEFILE_H
#define STATEFILE_H
#include <stddef.h>
#include <sys/types.h>
int statefile_write(const char *path, mode_t mode, const void *data, size_t len);
#endif
