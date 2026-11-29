int printf(const char *, ...);
void (*signal(int, void (*)(int)))(int);
static void handler(int n) { (void)printf("%d", n); }
void install(void) { (void)signal(2, handler); }
