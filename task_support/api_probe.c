#include "visibility.h"
#include "item.h"
#include "config.h"
#include <stdio.h>
int main(void) {
    Visibility *v=visibility_create(); if(!v)return 1;
    Map m;map_alloc(&m,-1,0,-1,15);
    uint64_t t=visibility_ticket(v);if(!t)return 2;
    visibility_invalidate(v,0,0,t);
    VisibilitySnapshot *s=visibility_build(&m,0,0,t);if(!s)return 3;
    map_free(&m);
    if(visibility_publish(v,s)!=1)return 4;
    VisibilityChunk c={0,0,1};unsigned char visible=0;
    visibility_collect(v,&c,1,1,20,1,&visible);
    if(visible!=1)return 5;
    visibility_remove(v,0,0);visibility_destroy(v);
    puts("API_CONSUMER_OK");return 0;
}
