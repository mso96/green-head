#include "library.h"
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
const char *track_name(const track_t *track) {
    const char *slash = strrchr(track->path, '/');
    return slash ? slash + 1 : track->path;
}
static int compare(const void *a, const void *b) {
    return strcasecmp(((const track_t *)a)->path, ((const track_t *)b)->path);
}
static int scan(library_t *lib, const char *root, unsigned depth) {
    DIR *dir = opendir(root);
    if (!dir) return -1;
    struct dirent *entry;
    while ((entry = readdir(dir))) {
        if (entry->d_name[0] == '.') continue;
        char path[TRACK_PATH];
        int length = snprintf(path, sizeof(path), "%s/%s", root, entry->d_name);
        if (length < 0 || (size_t)length >= sizeof(path)) { lib->truncated=1; continue; }
        struct stat st;
        if (stat(path, &st)) continue;
        if (S_ISDIR(st.st_mode)) { if (depth < 5) scan(lib,path,depth+1); else lib->truncated=1; }
        else if (S_ISREG(st.st_mode)) {
            const char *ext = strrchr(path, '.');
            if (!ext || (strcasecmp(ext,".mp3") && strcasecmp(ext,".wav"))) continue;
            if (lib->count == TRACK_LIMIT) { lib->truncated=1; break; }
            strcpy(lib->tracks[lib->count++].path,path);
        }
    }
    closedir(dir);
    return 0;
}
int library_scan(library_t *lib, const char *root) {
    lib->count=0; lib->truncated=0;
    int result=scan(lib,root,0);
    qsort(lib->tracks,lib->count,sizeof(track_t),compare);
    return result;
}
int track_next(int current, int count, int direction, int shuffle, unsigned random) {
    if (count <= 0) return -1;
    if (current < 0 || current >= count) return 0;
    if (shuffle && count > 1) return (current+1+random%(count-1))%count;
    return (current + (direction < 0 ? count-1 : 1))%count;
}
