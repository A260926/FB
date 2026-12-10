#include <stdlib.h>
#include <stdio.h>
int main(void) {
    volatile int sink = 0;
    void *p = malloc(100);
    ((char *)p)[0] = 7;
    void *q = calloc(4, 8);
    ((char *)q)[0] = 9;
    sink += ((char *)p)[0] + ((char *)q)[0];
    free(p);
    free(q);
    printf("done %d\n", (int)sink);
    return 0;
}
