#include "library.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
static library_t library;
static void touch(const char *root,const char *name) {
    char path[512]; snprintf(path,sizeof(path),"%s/%s",root,name);
    FILE *f=fopen(path,"wb"); assert(f); fclose(f);
}
int main(void) {
    char root[]="/tmp/retroamp-test-XXXXXX"; assert(mkdtemp(root));
    char sub[512]; snprintf(sub,sizeof(sub),"%s/Album",root); assert(mkdir(sub,0700)==0);
    touch(root,"z.MP3"); touch(root,"a.mp3"); touch(root,"ignore.txt"); touch(root,"._junk.mp3"); touch(sub,"song.mp3"); touch(root,"zz.wav");
    assert(library_scan(&library,root)==0); assert(library.count==4);
    assert(strcmp(track_name(&library.tracks[0]),"a.mp3")==0);
    assert(strcmp(track_name(&library.tracks[1]),"song.mp3")==0);
    assert(track_next(0,0,1,0,0)==-1);
    assert(track_next(-1,3,1,0,0)==0);
    assert(track_next(0,3,-1,0,0)==2);
    assert(track_next(2,3,1,0,0)==0);
    assert(track_next(0,1,1,1,31)==0);
    for(unsigned i=0;i<100;i++) assert(track_next(1,3,1,1,i)!=1);
    for(int i=0;i<260;i++) { char name[32]; snprintf(name,sizeof(name),"track%03d.mp3",i); touch(root,name); }
    assert(library_scan(&library,root)==0); assert(library.count==TRACK_LIMIT); assert(library.truncated);
    assert(library_scan(&library,"/this-path-does-not-exist")==-1); assert(library.count==0);
    puts("PASS: scan, nesting, extension filter, sorting, capacity, missing card, navigation, shuffle");
}
