void *malloc(unsigned long);
void free(void *);
void normal(void) { void *p=malloc(8); free(p); }
