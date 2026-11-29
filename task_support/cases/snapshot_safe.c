int printf(const char *, ...);
int write(int, const void *, unsigned long);
struct sigaction { void (*sa_handler)(int); void (*sa_sigaction)(int, void *, void *); int sa_flags; };
int sigaction(int, const struct sigaction *, struct sigaction *);
static void unsafe_handler(int n) { (void)printf("%d", n); }
static void safe_handler(int n) { (void)n; (void)write(2, "x", 1); }
void install(void) { struct sigaction sa = {0}; sa.sa_handler = safe_handler; sa.sa_flags=0; (void)sigaction(2,&sa,0); sa.sa_handler=unsafe_handler; }
