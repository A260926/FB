#include <stdlib.h>
#include <stdio.h>
#include <unistd.h>
int main(void) {
    void *p = calloc(200000, 1);   /* ~200 KB, stays allocated */
    ((char*)p)[0] = 3;
    printf("allocated, sleeping\n");
    fflush(stdout);
    sleep(2);
    printf("done %d\n", ((char*)p)[0]);
    free(p);
    return 0;
}
