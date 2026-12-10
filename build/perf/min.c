#include <stdlib.h>
#include <stdio.h>
int main(int argc, char **argv)
{
    if (argc > 1 && argv[1][0] == 'm') {
        void *p = malloc(16);
        free(p);
    }
    printf("hi\n");
    return 0;
}
