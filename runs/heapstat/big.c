#include <stdlib.h>
#include <stdio.h>
#include <string.h>
int main(void) {
    void *a = calloc(1000000, 1);   /* 1 MB */
    memset(a, 1, 1000000);
    void *b = calloc(500000, 1);    /* 0.5 MB */
    memset(b, 2, 500000);
    printf("sink %d %d\n", ((char*)a)[0], ((char*)b)[0]);
    free(a);
    free(b);
    return 0;
}
