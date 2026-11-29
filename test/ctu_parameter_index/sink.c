#include "api.h"

/* Index is an int parameter, so the access is only meaningful in context. */
void leaf(int *p, int i)
{
    p[i] = 1;
}
