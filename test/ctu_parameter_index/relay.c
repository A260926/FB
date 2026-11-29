#include "api.h"

/* Swap the argument order and shift the index by a constant while forwarding. */
void relay(int n, int *p)
{
    leaf(p, n + 1);
}
