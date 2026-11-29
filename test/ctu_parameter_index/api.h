#ifndef CTU_PARAMETER_INDEX_API_H
#define CTU_PARAMETER_INDEX_API_H

/* sink: unconditionally writes through p[i]. */
void leaf(int *p, int i);

/* relay: forwards the buffer unchanged and adds one to the index. */
void relay(int n, int *p);

#endif
