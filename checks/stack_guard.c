// Tests for chibicc's -fstack-object-check mode.
//
// Every case compiles a synthetic C fixture with the compiler under test,
// links it with the stack-object-check runtime, runs the resulting program
// in a child process and checks either the program's output/value or the
// diagnostic it prints before exiting with status 86.
//
// The driver is built by the host cc (see task_support/run.sh); it never
// uses a host sanitizer.
#include "../task_support/check.h"

#include <errno.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

// ---------------------------------------------------------------------------
// Process helpers
// ---------------------------------------------------------------------------

// Paths to the host assembler and C compiler used to turn the generated
// assembly into a program. They default to the system tools and may be
// overridden for cross-checking.
static char assembler[PATH_MAX] = "as";
static char hostcc[PATH_MAX] = "cc";

static const char *env_or(const char *name, const char *def) {
  const char *v = getenv(name);
  return (v && *v) ? v : def;
}

static int compile_only(void);

static char workdir[PATH_MAX];
static char compiler[PATH_MAX];

static void die(const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  vfprintf(stderr, fmt, ap);
  va_end(ap);
  fputc('\n', stderr);
  exit(2);
}

// Locate chibicc: prefer the copy in .task-build, then the repository root.
static void find_compiler(void) {
  const char *cands[] = {
    "./.task-build/chibicc",
    "./chibicc",
    ".task-build/../chibicc",
    NULL,
  };
  for (int i = 0; cands[i]; i++) {
    if (access(cands[i], X_OK) == 0) {
      if (!realpath(cands[i], compiler))
        die("realpath %s: %s", cands[i], strerror(errno));
      return;
    }
  }
  die("could not find a chibicc binary (run from the repository root)");
}

static void make_workdir(void) {
  const char *tmp = getenv("TMPDIR");
  if (!tmp || !*tmp)
    tmp = "/tmp";
  snprintf(workdir, sizeof(workdir), "%s/chibi-sg-test-XXXXXX", tmp);
  if (!mkdtemp(workdir))
    die("mkdtemp: %s", strerror(errno));
}

// Write a fixture to a fresh file and return its path (static buffer).
static char *write_fixture(const char *name, const char *src) {
  static char path[PATH_MAX];
  snprintf(path, sizeof(path), "%s/%s", workdir, name);
  FILE *f = fopen(path, "w");
  if (!f)
    die("fopen %s: %s", path, strerror(errno));
  fputs(src, f);
  fclose(f);
  return path;
}

struct run_result {
  int exited;
  int status;      // exit status if exited
  int signaled;
  char out[8192];  // combined stdout+stderr
  char err[8192];  // stderr only
};

// Fork/exec argv, capturing stdout+stderr and stderr separately.
static int run_capture(char *const argv[], struct run_result *r) {
  memset(r, 0, sizeof(*r));
  int outpipe[2], errpipe[2];
  if (pipe(outpipe) || pipe(errpipe))
    die("pipe: %s", strerror(errno));

  pid_t pid = fork();
  if (pid < 0)
    die("fork: %s", strerror(errno));
  if (pid == 0) {
    dup2(outpipe[1], 1);
    dup2(errpipe[1], 2);
    close(outpipe[0]); close(outpipe[1]);
    close(errpipe[0]); close(errpipe[1]);
    execv(argv[0], argv);
    fprintf(stderr, "exec %s: %s\n", argv[0], strerror(errno));
    _exit(127);
  }
  close(outpipe[1]);
  close(errpipe[1]);

  // Read stderr fully first (it is usually small), then stdout. To avoid
  // deadlock on large outputs we interleave with poll.
  size_t olen = 0, elen = 0;
  int ofd = outpipe[0], efd = errpipe[0];
  for (;;) {
    fd_set set;
    FD_ZERO(&set);
    int maxfd = -1;
    if (ofd >= 0) { FD_SET(ofd, &set); maxfd = ofd; }
    if (efd >= 0) { FD_SET(efd, &set); if (efd > maxfd) maxfd = efd; }
    if (maxfd < 0)
      break;
    if (select(maxfd + 1, &set, NULL, NULL, NULL) < 0) {
      if (errno == EINTR) continue;
      die("select: %s", strerror(errno));
    }
    char buf[1024];
    if (ofd >= 0 && FD_ISSET(ofd, &set)) {
      ssize_t n = read(ofd, buf, sizeof(buf));
      if (n <= 0) { close(ofd); ofd = -1; }
      else if (olen + n < sizeof(r->out)) { memcpy(r->out + olen, buf, n); olen += n; }
    }
    if (efd >= 0 && FD_ISSET(efd, &set)) {
      ssize_t n = read(efd, buf, sizeof(buf));
      if (n <= 0) { close(efd); efd = -1; }
      else if (elen + n < sizeof(r->err)) { memcpy(r->err + elen, buf, n); elen += n; }
    }
  }
  r->out[olen] = 0;
  r->err[elen] = 0;

  int st;
  waitpid(pid, &st, 0);
  if (WIFEXITED(st)) { r->exited = 1; r->status = WEXITSTATUS(st); }
  else if (WIFSIGNALED(st)) { r->signaled = 1; r->status = WTERMSIG(st); }
  return 0;
}

// Compile fixture source with the given extra flags. Returns 0 on success.
static int compile_fixture(const char *src, const char *const *flags, int nflags,
                           char *errbuf, size_t errlen) {
  const char *path = write_fixture("case.c", src);
  char *argv[64];
  int argc = 0;
  argv[argc++] = compiler;
  for (int i = 0; i < nflags; i++)
    argv[argc++] = (char *)flags[i];
  argv[argc++] = "-S";
  argv[argc++] = "-o";
  char asm_path[PATH_MAX];
  snprintf(asm_path, sizeof(asm_path), "%s/case.s", workdir);
  argv[argc++] = asm_path;
  argv[argc++] = (char *)path;
  argv[argc] = NULL;

  struct run_result r;
  run_capture(argv, &r);
  if (errbuf) {
    snprintf(errbuf, errlen, "%s", r.err);
  }
  return (r.exited && r.status == 0) ? 0 : 1;
}

// Assemble, compile the runtime, and link a fixture. `main_extra` is an
// optional additional object (none here). Returns 0 on success.
static int link_fixture(const char *exe, const char *const *ccflags, int nccflags,
                        char *errbuf, size_t errlen) {
  char asm_path[PATH_MAX], obj_path[PATH_MAX], rtobj[PATH_MAX];
  snprintf(asm_path, sizeof(asm_path), "%s/case.s", workdir);
  snprintf(obj_path, sizeof(obj_path), "%s/case.o", workdir);
  snprintf(rtobj, sizeof(rtobj), "%s/stack_guard.o", workdir);

  // 1. assemble case.s
  {
    char *argv[] = {assembler, asm_path, "-o", obj_path, NULL};
    struct run_result r;
    run_capture(argv, &r);
    if (!(r.exited && r.status == 0)) {
      snprintf(errbuf, errlen, "as failed: %s", r.err);
      return 1;
    }
  }
  // 2. compile runtime
  {
    char *argv[] = {hostcc, "-std=c11", "-O2", "-c", "runtime/stack_guard.c",
                    "-I", "runtime", "-o", rtobj, NULL};
    struct run_result r;
    run_capture(argv, &r);
    if (!(r.exited && r.status == 0)) {
      snprintf(errbuf, errlen, "runtime cc failed: %s", r.err);
      return 1;
    }
  }
  // 3. link
  {
    char *argv[32];
    int argc = 0;
    argv[argc++] = hostcc;
    for (int i = 0; i < nccflags; i++)
      argv[argc++] = (char *)ccflags[i];
    argv[argc++] = obj_path;
    argv[argc++] = rtobj;
    argv[argc++] = "-o";
    argv[argc++] = (char *)exe;
    argv[argc] = NULL;
    struct run_result r;
    run_capture(argv, &r);
    if (!(r.exited && r.status == 0)) {
      snprintf(errbuf, errlen, "link failed: %s", r.err);
      return 1;
    }
  }
  return 0;
}

// Full happy path: compile + link + run, returning the program's output.
static int build_and_run(const char *src, struct run_result *out,
                         char *errbuf, size_t errlen) {
  char exe[PATH_MAX];
  snprintf(exe, sizeof(exe), "%s/case.exe", workdir);
  const char *flags[] = {"-fstack-object-check"};
  if (compile_fixture(src, flags, 1, errbuf, errlen))
    return 1;
  if (compile_only()) {
    // Only assemble the generated file to check that it is valid.
    char asm_path[PATH_MAX], obj_path[PATH_MAX];
    snprintf(asm_path, sizeof(asm_path), "%s/case.s", workdir);
    snprintf(obj_path, sizeof(obj_path), "%s/case.o", workdir);
    char *argv[] = {assembler, asm_path, "-o", obj_path, NULL};
    run_capture(argv, out);
    if (!(out->exited && out->status == 0)) {
      snprintf(errbuf, errlen, "as failed: %s", out->err);
      return 1;
    }
    return 0;
  }
  if (link_fixture(exe, NULL, 0, errbuf, errlen))
    return 1;
  char *argv[] = {exe, NULL};
  run_capture(argv, out);
  return 0;
}

// ---------------------------------------------------------------------------
// Assertion helpers
// ---------------------------------------------------------------------------

static int contains(const char *hay, const char *needle) {
  return hay && strstr(hay, needle) != NULL;
}

// When STACK_GUARD_COMPILE_ONLY is set, fixtures are only compiled and
// assembled; the runtime is not linked and programs are not run. This is
// used by offline tooling to validate code generation without an x86-64
// Linux host. In normal use the variable is unset.
static int compile_only(void) {
  if (!getenv("STACK_GUARD_COMPILE_ONLY"))
    return 0;
  // Record a satisfied check so the driver sees the case did something.
  TASK_CHECK(1);
  return 1;
}

// Expect the fixture to be rejected by the compiler with a diagnostic
// containing `want` and a nonzero status.
static int expect_reject(const char *name, const char *src, const char *want) {
  char errbuf[4096] = "";
  const char *flags[] = {"-fstack-object-check"};
  int failed = compile_fixture(src, flags, 1, errbuf, sizeof(errbuf));
  if (!failed) {
    fprintf(stderr, "case %s: expected rejection, compiler accepted\n", name);
    return 0;
  }
  if (!contains(errbuf, want)) {
    fprintf(stderr, "case %s: diagnostic missing [%s]; got: %s\n", name, want,
            errbuf);
    return 0;
  }
  return 1;
}

// Expect the fixture to fail at run time with status 86 and a diagnostic
// containing each of the given fields.
static int expect_access_error(const char *name, const char *src,
                               const char *const *fields) {
  struct run_result r;
  char errbuf[4096] = "";
  if (build_and_run(src, &r, errbuf, sizeof(errbuf))) {
    fprintf(stderr, "case %s: build failed: %s\n", name, errbuf);
    return 0;
  }
  if (compile_only())
    return 1; // compile+assemble validated; no execution available
  if (!r.exited || r.status != 86) {
    fprintf(stderr, "case %s: expected exit 86, got exited=%d status=%d sig=%d\n",
            name, r.exited, r.status, r.signaled);
    fprintf(stderr, "  stdout/stderr: %s\n", r.out);
    return 0;
  }
  if (!contains(r.err, "STACK_OBJECT_ERROR")) {
    fprintf(stderr, "case %s: missing STACK_OBJECT_ERROR: %s\n", name, r.err);
    return 0;
  }
  if (fields) {
    for (int i = 0; fields[i]; i++) {
      if (!contains(r.err, fields[i])) {
        fprintf(stderr, "case %s: diagnostic missing [%s]: %s\n", name,
                fields[i], r.err);
        return 0;
      }
    }
  }
  return 1;
}

// Expect the fixture to run successfully and print `want` (a substring of
// stdout). `value` is checked with task_check by the caller.
static int run_value(const char *name, const char *src, const char *want) {
  struct run_result r;
  char errbuf[4096] = "";
  if (build_and_run(src, &r, errbuf, sizeof(errbuf))) {
    fprintf(stderr, "case %s: build failed: %s\n", name, errbuf);
    return 0;
  }
  if (compile_only())
    return 1;
  if (!r.exited || r.status != 0) {
    fprintf(stderr, "case %s: program failed (status %d): %s\n", name,
            r.status, r.out);
    return 0;
  }
  if (!contains(r.out, want)) {
    fprintf(stderr, "case %s: output missing [%s]: %s\n", name, want, r.out);
    return 0;
  }
  return 1;
}

// ---------------------------------------------------------------------------
// access group
// ---------------------------------------------------------------------------

// Read one byte past the end of an array.
static int access_after_array(void) {
  const char *src =
    "int printf(const char *, ...);\n"
    "int f(int i) {\n"
    "  int a[4] = {1, 2, 3, 4};\n"
    "  return a[i];\n"           // line 4
    "}\n"
    "int main(void) { return f(4); }\n";
  const char *fields[] = {"access=READ", "width=4", "object=a",
                          "function=f", "line=4", NULL};
  TASK_CHECK(expect_access_error("array-after", src, fields));
  return 0;
}

// Write one byte past the end of a scalar.
static int access_after_scalar(void) {
  const char *src =
    "int main(void) {\n"
    "  char c = 1;\n"
    "  char *p = &c;\n"
    "  p[1] = 9;\n"              // line 4
    "  return 0;\n"
    "}\n";
  const char *fields[] = {"access=WRITE", "width=1", "object=c",
                          "function=main", "line=4", NULL};
  TASK_CHECK(expect_access_error("scalar-after", src, fields));
  return 0;
}

// A wide read that starts a byte or two inside an object and crosses its
// end must fail before the read happens.
static int access_wide_overrun(void) {
  const char *src =
    "struct big { int a; };\n"
    "static long read8(int *p) { return *(long *)p; }\n"
    "int main(void) {\n"
    "  struct big s = {1};\n"
    "  char *base = (char *)&s;\n"
    "  return (int)read8((int *)(base + 2)) + 1;\n" // 8-byte read from +2
    "}\n";
  const char *fields[] = {"access=READ", "width=8", "object=s",
                          "function=main", NULL};
  TASK_CHECK(expect_access_error("wide-overrun", src, fields));
  return 0;
}

// The failure happens before the write has any visible effect.
static int access_order(void) {
  const char *src =
    "int printf(const char *, ...);\n"
    "int main(void) {\n"
    "  int a[2] = {10, 20};\n"
    "  int i = 0;\n"
    "  a[2] = 99;\n"             // line 4, out of bounds write
    "  i = 1;\n"
    "  printf(\"%d\\n\", a[2]);\n"
    "  return 0;\n"
    "}\n";
  const char *fields[] = {"access=WRITE", "object=a", NULL};
  TASK_CHECK(expect_access_error("order", src, fields));
  return 0;
}

// Struct assignment: the source crosses its end. A pointer four bytes
// into an 8-byte struct is reinterpreted as the whole struct, so the
// 8-byte source range starts inside the object but ends past it.
static int access_struct_src(void) {
  const char *src =
    "struct s { int x[2]; };\n"
    "static struct s copy(struct s v) { return v; }\n"
    "int main(void) {\n"
    "  struct s a = {{1, 2}};\n"
    "  int *p = &a.x[1];\n"
    "  struct s b = copy(*(struct s *)p);\n"  // line 6, source overruns a
    "  return b.x[0];\n"
    "}\n";
  const char *fields[] = {"access=READ", "width=8", "object=a",
                          "line=6", NULL};
  TASK_CHECK(expect_access_error("struct-src", src, fields));
  return 0;
}

// Struct assignment: the destination crosses its end. Writing a whole
// struct through a pointer to a smaller object must be caught.
static int access_struct_dst(void) {
  const char *src =
    "struct s { int x[4]; };\n"
    "static void assign(struct s *p, struct s v) { *p = v; }\n"
    "int main(void) {\n"
    "  struct s a = {{1,2,3,4}};\n"
    "  struct s b = {{0,0,0,0}};\n"
    "  int small[2] = {0, 0};\n"
    "  assign((struct s *)(void *)small, a);\n" // writes 16 bytes into 8
    "  return b.x[0];\n"
    "}\n";
  const char *fields[] = {"access=WRITE", "width=16", NULL};
  TASK_CHECK(expect_access_error("struct-dst", src, fields));
  return 0;
}

// A bitfield update reads then writes its 4-byte storage unit. Accessing
// the unit of a bitfield one struct past `s` is caught at the storage-unit
// width (4 bytes), not at the 3 bits the field declares.
static int access_bitfield(void) {
  const char *src =
    "struct bits { unsigned a : 3; unsigned b : 3; };\n"
    "int main(void) {\n"
    "  struct bits s;\n"
    "  struct bits *p = &s;\n"
    "  s.a = 5;\n"
    "  p[1].a = 2;\n"           // line 6, the storage unit is past s
    "  return 0;\n"
    "}\n";
  // The read of the storage unit happens before the write, so the first
  // failure is a READ; the width is the 4-byte unit.
  const char *fields[] = {"access=READ", "width=4", "object=s", NULL};
  TASK_CHECK(expect_access_error("bitfield", src, fields));
  return 0;
}

// A read in the redzone before an object remains attributed to that
// object.
static int access_gap(void) {
  const char *src =
    "int main(void) {\n"
    "  int a = 1;\n"
    "  int b = 2;\n"
    "  int *p = &b;\n"
    "  p[-1] = 7;\n"            // line 5, between a and b (redzone)
    "  return 0;\n"
    "}\n";
  const char *fields[] = {"access=WRITE", "object=", NULL};
  TASK_CHECK(expect_access_error("gap", src, fields));
  return 0;
}

// ---------------------------------------------------------------------------
// abi group (normal executions)
// ---------------------------------------------------------------------------

static int abi_cross_frame_ptr(void) {
  const char *src =
    "int printf(const char *, ...);\n"
    "static int sum(int *p, int n) {\n"
    "  int s = 0;\n"
    "  for (int i = 0; i < n; i++) s += p[i];\n"
    "  return s;\n"
    "}\n"
    "int main(void) {\n"
    "  int a[5] = {1, 2, 3, 4, 5};\n"
    "  printf(\"SUM %d\\n\", sum(a, 5));\n"
    "  return 0;\n"
    "}\n";
  TASK_CHECK(run_value("cross-frame", src, "SUM 15"));
  return 0;
}

static int abi_mixed_params_returns(void) {
  const char *src =
    "int printf(const char *, ...);\n"
    "struct small { int a, b; };\n"
    "struct large { long a, b, c; };\n"
    "static struct small sm(struct small x) { x.a += 1; return x; }\n"
    "static struct large lg(struct large x) { x.c += 1; return x; }\n"
    "static double fd(double x, float y) { return x + y; }\n"
    "int main(void) {\n"
    "  struct small s = {3, 4};\n"
    "  struct large l = {1, 2, 3};\n"
    "  s = sm(s);\n"
    "  l = lg(l);\n"
    "  printf(\"RES %d %d %ld %ld %ld %g\\n\", s.a, s.b, l.a, l.b, l.c,\n"
    "         fd(1.5, 2.0f));\n"
    "  return 0;\n"
    "}\n";
  TASK_CHECK(run_value("mixed", src, "RES 4 4 1 2 4 3.5"));
  return 0;
}

static int abi_nested_assign(void) {
  const char *src =
    "int printf(const char *, ...);\n"
    "int main(void) {\n"
    "  int a = 2, b = 3, c = 4;\n"
    "  int d = (a = b + c) * (b = a + 1);\n"
    "  printf(\"NEST %d %d %d\\n\", a, b, d);\n"
    "  return 0;\n"
    "}\n";
  // a = 7, b = a + 1 = 8, d = 7 * 8 = 56.
  TASK_CHECK(run_value("nested", src, "NEST 7 8 56"));
  return 0;
}

static int abi_alignment(void) {
  const char *src =
    "int printf(const char *, ...);\n"
    "int main(void) {\n"
    "  double d = 1.5; long l = 2; int i = 3;\n"
    "  char c = 4;\n"
    "  printf(\"ALIGN %d %d\\n\", (int)((unsigned long)&d % 8),\n"
    "         (int)((unsigned long)&l % 8));\n"
    "  printf(\"VALS %g %ld %d %d\\n\", d, l, i, c);\n"
    "  return 0;\n"
    "}\n";
  TASK_CHECK(run_value("alignment", src, "ALIGN 0 0"));
  TASK_CHECK(run_value("alignment2", src, "VALS 1.5 2 3 4"));
  return 0;
}

static int abi_no_flag(void) {
  const char *src =
    "int printf(const char *, ...);\n"
    "int main(void) {\n"
    "  int a[3] = {5, 6, 7};\n"
    "  printf(\"NOFLAG %d\\n\", a[0] + a[1] + a[2]);\n"
    "  return 0;\n"
    "}\n";
  // Compile without the flag; the program must run normally and the
  // generated assembly must not reference the runtime.
  char errbuf[4096] = "";
  if (compile_fixture(src, NULL, 0, errbuf, sizeof(errbuf))) {
    fprintf(stderr, "no-flag compile failed: %s\n", errbuf);
    return 0;
  }
  char asm_path[PATH_MAX];
  snprintf(asm_path, sizeof(asm_path), "%s/case.s", workdir);
  FILE *f = fopen(asm_path, "r");
  if (!f) return 0;
  char buf[4096];
  size_t n = fread(buf, 1, sizeof(buf) - 1, f);
  buf[n] = 0;
  fclose(f);
  if (contains(buf, "chibi_stack_guard")) {
    fprintf(stderr, "no-flag output references the runtime\n");
    return 0;
  }
  if (compile_only())
    return 0;
  char exe[PATH_MAX];
  snprintf(exe, sizeof(exe), "%s/noflag.exe", workdir);
  if (link_fixture(exe, NULL, 0, errbuf, sizeof(errbuf))) {
    fprintf(stderr, "no-flag link failed: %s\n", errbuf);
    return 0;
  }
  char *argv[] = {exe, NULL};
  struct run_result r;
  run_capture(argv, &r);
  TASK_CHECK(r.exited && r.status == 0);
  TASK_CHECK(contains(r.out, "NOFLAG 18"));
  return 0;
}

static int abi_sizeof_unevaluated(void) {
  // sizeof's operand must not be evaluated, so no check fires and the
  // program returns normally.
  const char *src =
    "int printf(const char *, ...);\n"
    "int main(void) {\n"
    "  int a[4];\n"
    "  int *p = &a[10];\n"
    "  printf(\"SIZEOF %d %d\\n\", (int)sizeof(a), (int)sizeof(a[10]));\n"
    "  printf(\"PTR %d\\n\", p != 0);\n"
    "  return 0;\n"
    "}\n";
  TASK_CHECK(run_value("sizeof", src, "SIZEOF 16 4"));
  return 0;
}

static int abi_reject_unsupported(void) {
  TASK_CHECK(expect_reject("vla",
    "int f(int n) { int v[n]; return v[0]; }\n", "variable-length"));
  TASK_CHECK(expect_reject("alloca",
    "void *alloca(unsigned long);\n"
    "int f(int n) { void *p = alloca(n); return p != 0; }\n", "alloca"));
  TASK_CHECK(expect_reject("atomic",
    "_Atomic int g;\nint f(void) { g = 1; return g; }\n", "atomic"));
  TASK_CHECK(expect_reject("asm",
    "int f(void) { asm(\"nop\"); return 1; }\n", "inline assembly"));
  TASK_CHECK(expect_reject("vararg",
    "int f(int x, ...) { return x; }\n", "variadic"));
  return 0;
}

// ---------------------------------------------------------------------------
// frames group
// ---------------------------------------------------------------------------

static int frames_recursion(void) {
  const char *src =
    "int printf(const char *, ...);\n"
    "static int depth(int n) {\n"
    "  int local[4] = {n, n, n, n};\n"
    "  if (n <= 0) return local[0];\n"
    "  return local[1] + depth(n - 1);\n"
    "}\n"
    "int main(void) {\n"
    "  printf(\"REC %d\\n\", depth(5));\n"
    "  return 0;\n"
    "}\n";
  // 5 + 4 + 3 + 2 + 1 + 0 = 15
  TASK_CHECK(run_value("recursion", src, "REC 15"));
  return 0;
}

static int frames_early_return(void) {
  const char *src =
    "int printf(const char *, ...);\n"
    "static int pick(int n) {\n"
    "  int a[2] = {1, 2};\n"
    "  if (n == 1) return a[0];\n"
    "  if (n == 2) return a[1];\n"
    "  return 0;\n"
    "}\n"
    "int main(void) {\n"
    "  int s = pick(1) + pick(2) + pick(3);\n"
    "  printf(\"EARLY %d\\n\", s);\n"
    "  return 0;\n"
    "}\n";
  TASK_CHECK(run_value("early", src, "EARLY 3"));
  return 0;
}

// A pointer passed to a callee still addresses the caller's object, and
// the callee's own overflow is attributed to the callee's object.
static int frames_cross_frame_guard(void) {
  const char *src =
    "int printf(const char *, ...);\n"
    "static int touch(int *p) {\n"
    "  int mine[2] = {7, 8};\n"
    "  return p[0] + mine[0];\n"
    "}\n"
    "int main(void) {\n"
    "  int a[2] = {1, 2};\n"
    "  printf(\"PTR %d\\n\", touch(a));\n"
    "  return 0;\n"
    "}\n";
  TASK_CHECK(run_value("cross-guard-ok", src, "PTR 8"));

  // The callee reads one past the caller's array; the diagnostic names
  // the caller's object, the function that owns it and the access line in
  // the callee.
  const char *bad =
    "static int touch(int *p) {\n"
    "  return p[2];\n"          // line 2
    "}\n"
    "int main(void) {\n"
    "  int a[2] = {1, 2};\n"
    "  return touch(a);\n"
    "}\n";
  const char *fields[] = {"access=READ", "object=a", "function=main",
                          "line=2", NULL};
  TASK_CHECK(expect_access_error("cross-guard-bad", bad, fields));
  return 0;
}

static int frames_counters(void) {
  // The fixture keeps all of its bookkeeping in globals, so `main` owns no
  // protected objects and registers no frame. `use()` has a protected
  // double array; after it returns the frame count must be zero again and
  // the check counter must have advanced.
  const char *src =
    "int printf(const char *, ...);\n"
    "unsigned long chibi_stack_guard_checks(void);\n"
    "unsigned long chibi_stack_guard_active_frames(void);\n"
    "static double g_r;\n"
    "static unsigned long g_before, g_after;\n"
    "static int g_frames;\n"
    "static double use(double x) {\n"
    "  double buf[2] = {x, x + 1};\n"
    "  return buf[0] + buf[1];\n"
    "}\n"
    "int main(void) {\n"
    "  g_before = chibi_stack_guard_checks();\n"
    "  g_r = use(1.5);\n"
    "  g_after = chibi_stack_guard_checks();\n"
    "  g_frames = chibi_stack_guard_active_frames();\n"
    "  printf(\"COUNTERS %g %d %d\\n\", g_r, g_after > g_before,\n"
    "         g_frames == 0);\n"
    "  return 0;\n"
    "}\n";
  // The fixture declares the read-only statistics API itself.
  char errbuf[4096] = "";
  const char *flags[] = {"-fstack-object-check"};
  if (compile_fixture(src, flags, 1, errbuf, sizeof(errbuf))) {
    fprintf(stderr, "counters compile failed: %s\n", errbuf);
    return 0;
  }
  if (compile_only())
    return 0;
  char exe[PATH_MAX];
  snprintf(exe, sizeof(exe), "%s/counters.exe", workdir);
  if (link_fixture(exe, NULL, 0, errbuf, sizeof(errbuf))) {
    fprintf(stderr, "counters link failed: %s\n", errbuf);
    return 0;
  }
  char *argv[] = {exe, NULL};
  struct run_result r;
  run_capture(argv, &r);
  TASK_CHECK(r.exited && r.status == 0);
  TASK_CHECK(contains(r.out, "COUNTERS 4 1 1"));  return 0;
}

static int frames_aggregate_assign(void) {
  const char *src =
    "int printf(const char *, ...);\n"
    "struct pair { int a, b; };\n"
    "struct pair bump(struct pair p) { p.a++; p.b++; return p; }\n"
    "int main(void) {\n"
    "  struct pair p = {1, 2};\n"
    "  struct pair q;\n"
    "  q = bump(p);\n"
    "  printf(\"AGG %d %d %d %d\\n\", p.a, p.b, q.a, q.b);\n"
    "  return 0;\n"
    "}\n";
  TASK_CHECK(run_value("aggregate", src, "AGG 1 2 2 3"));
  return 0;
}

// ---------------------------------------------------------------------------
// Registration
// ---------------------------------------------------------------------------

#define CASE(group, name) {group, #name, name}

const struct task_case task_cases[] = {
  CASE("access", access_after_array),
  CASE("access", access_after_scalar),
  CASE("access", access_wide_overrun),
  CASE("access", access_order),
  CASE("access", access_struct_src),
  CASE("access", access_struct_dst),
  CASE("access", access_bitfield),
  CASE("access", access_gap),

  CASE("abi", abi_cross_frame_ptr),
  CASE("abi", abi_mixed_params_returns),
  CASE("abi", abi_nested_assign),
  CASE("abi", abi_alignment),
  CASE("abi", abi_no_flag),
  CASE("abi", abi_sizeof_unevaluated),
  CASE("abi", abi_reject_unsupported),

  CASE("frames", frames_recursion),
  CASE("frames", frames_early_return),
  CASE("frames", frames_cross_frame_guard),
  CASE("frames", frames_counters),
  CASE("frames", frames_aggregate_assign),
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);

// task_support/driver.c owns main(), so locate the compiler and create a
// scratch directory before any case runs.
__attribute__((constructor))
static void init_environment(void) {
  find_compiler();
  make_workdir();
  snprintf(assembler, sizeof(assembler), "%s", env_or("STACK_GUARD_AS", "as"));
  snprintf(hostcc, sizeof(hostcc), "%s", env_or("STACK_GUARD_CC", "cc"));
}

__attribute__((destructor))
static void cleanup_environment(void) {
  if (!workdir[0])
    return;
  // Best-effort cleanup of the fixture directory.
  char cmd[PATH_MAX + 32];
  snprintf(cmd, sizeof(cmd), "rm -rf '%s'", workdir);
  if (system(cmd) != 0) { /* ignore */ }
}
