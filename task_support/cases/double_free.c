void *malloc(unsigned long);
void free(void *);
void broken(void) { void *p=malloc(8); free(p); free(p); }
