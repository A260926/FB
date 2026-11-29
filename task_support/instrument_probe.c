static int read_second(int *p) { return p[1]; }
int task_guard_probe(void) { int a[3]={10,21,30}; return read_second(a)*2; }
