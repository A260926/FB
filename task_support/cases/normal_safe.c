int printf(const char *, ...);
int write(int, const void *, unsigned long);
void (*signal(int, void (*)(int)))(int);
static void unsafe_leaf(void) { (void)printf("hello"); }
static void safe_leaf(void) { (void)write(2,"x",1); }
static void invoke(void (*cb)(void)) { cb(); }
static void handler(int n) { (void)n; invoke(safe_leaf); }
void install(void) { invoke(unsafe_leaf); (void)signal(2,handler); }
