int printf(const char *, ...);
void (*signal(int, void (*)(int)))(int);
static void unsafe_leaf(void) { (void)printf("hello"); }
static void invoke(void (*cb)(void)) { cb(); }
static void handler(int n) { (void)n; invoke(unsafe_leaf); }
void install(void) { (void)signal(2, handler); }
