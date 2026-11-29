#include <stdlib.h>
void *helix_malloc(int size) { return size < 0 ? NULL : malloc((size_t)size); }
void helix_free(void *p) { free(p); }
