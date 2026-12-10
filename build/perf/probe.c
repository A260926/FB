#include <stdlib.h>
#include <stdio.h>
int main(int argc, char **argv)
{
    int n = argc > 1 ? atoi(argv[1]) : 0;
    void **ps = calloc(n ? n : 1, sizeof(void *));
    for (int i = 0; i < n; ++i) ps[i] = malloc(32);
    for (int i = 0; i < n; ++i) free(ps[i]);
    free(ps);
    return 0;
}
