#pragma once
#include <stddef.h>
#define TRACK_LIMIT 256
#define TRACK_PATH 384
typedef struct { char path[TRACK_PATH]; } track_t;
typedef struct { track_t tracks[TRACK_LIMIT]; size_t count; int truncated; } library_t;
int library_scan(library_t *lib, const char *root);
const char *track_name(const track_t *track);
int track_next(int current, int count, int direction, int shuffle, unsigned random);
