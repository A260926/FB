/*
 * Task tests for the asyncSignalUnsafe (POSIX signal handler) checker.
 *
 * These tests drive the genuinely built cppcheck binary over small, finite
 * C snippets. The snippets are static analysis input only: no handler is
 * executed and no signal is ever sent.
 */

#include "../task_support/check.h"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

namespace {

std::string tempDir;

std::string cppcheckPath()
{
    const char* env = std::getenv("CPPCHECK_BIN");
    return env && *env ? std::string(env) : std::string(".task-build/cmake/bin/cppcheck");
}

bool writeFile(const std::string& path, const std::string& content)
{
    FILE* f = std::fopen(path.c_str(), "w");
    if (!f)
        return false;
    const bool ok = std::fwrite(content.data(), 1, content.size(), f) == content.size();
    std::fclose(f);
    return ok;
}

std::string snippetPath(const char* name)
{
    return tempDir + "/" + name + ".c";
}

std::string cfgPath(const char* name)
{
    return tempDir + "/" + name + ".cfg";
}

struct ScanResult {
    std::string output;
    int exitCode = 0;
};

// Run cppcheck with the same diagnostics format as task_support/scan.sh.
ScanResult runCppcheck(const std::vector<std::string>& extraArgs, const std::string& inputFile)
{
    std::string cmd = cppcheckPath() +
        " --quiet --enable=warning,style --suppress=checkersReport"
        " --template='{id}|{severity}|{file}|{line}|{message}'"
        " --template-location='LOC {file}:{line}: {info}'";
    for (const std::string& arg : extraArgs) {
        cmd += ' ';
        cmd += arg;
    }
    cmd += ' ';
    cmd += inputFile;
    cmd += " 2>&1";

    ScanResult result;
    FILE* pipe = popen(cmd.c_str(), "r");
    if (!pipe)
        return result;
    char buffer[1024];
    while (std::fgets(buffer, sizeof(buffer), pipe))
        result.output += buffer;
    const int status = pclose(pipe);
    result.exitCode = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    return result;
}

ScanResult scanSnippet(const char* name, const std::string& code)
{
    const std::string path = snippetPath(name);
    if (!writeFile(path, code))
        return ScanResult{};
    return runCppcheck({ "--library=posix" }, path);
}

unsigned countLinesContaining(const std::string& output, const std::string& needle)
{
    unsigned count = 0;
    std::string::size_type pos = 0;
    while ((pos = output.find(needle, pos)) != std::string::npos) {
        ++count;
        pos += needle.size();
    }
    return count;
}

const char* const kDirectBad =
    "int printf(const char *, ...);\n"
    "void (*signal(int, void (*)(int)))(int);\n"
    "static void handler(int n) { (void)printf(\"%d\", n); }\n"
    "void install(void) { (void)signal(2, handler); }\n";

const char* const kCallbackBad =
    "int printf(const char *, ...);\n"
    "void (*signal(int, void (*)(int)))(int);\n"
    "static void unsafe_leaf(void) { (void)printf(\"hello\"); }\n"
    "static void invoke(void (*cb)(void)) { cb(); }\n"
    "static void handler(int n) { (void)n; invoke(unsafe_leaf); }\n"
    "void install(void) { (void)signal(2, handler); }\n";

const char* const kSnapshotBad =
    "int printf(const char *, ...);\n"
    "int write(int, const void *, unsigned long);\n"
    "struct sigaction { void (*sa_handler)(int); void (*sa_sigaction)(int, void *, void *); int sa_flags; };\n"
    "int sigaction(int, const struct sigaction *, struct sigaction *);\n"
    "static void unsafe_handler(int n) { (void)printf(\"%d\", n); }\n"
    "static void safe_handler(int n) { (void)n; (void)write(2, \"x\", 1); }\n"
    "void install(void) { struct sigaction sa = {0}; sa.sa_handler=unsafe_handler; sa.sa_flags=0;"
    " (void)sigaction(2,&sa,0); sa.sa_handler=safe_handler; }\n";

const char* const kSnapshotSafe =
    "int printf(const char *, ...);\n"
    "int write(int, const void *, unsigned long);\n"
    "struct sigaction { void (*sa_handler)(int); void (*sa_sigaction)(int, void *, void *); int sa_flags; };\n"
    "int sigaction(int, const struct sigaction *, struct sigaction *);\n"
    "static void unsafe_handler(int n) { (void)printf(\"%d\", n); }\n"
    "static void safe_handler(int n) { (void)n; (void)write(2, \"x\", 1); }\n"
    "void install(void) { struct sigaction sa = {0}; sa.sa_handler = safe_handler; sa.sa_flags=0;"
    " (void)sigaction(2,&sa,0); sa.sa_handler=unsafe_handler; }\n";

const char* const kNormalSafe =
    "int printf(const char *, ...);\n"
    "int write(int, const void *, unsigned long);\n"
    "void (*signal(int, void (*)(int)))(int);\n"
    "static void unsafe_leaf(void) { (void)printf(\"hello\"); }\n"
    "static void safe_leaf(void) { (void)write(2,\"x\",1); }\n"
    "static void invoke(void (*cb)(void)) { cb(); }\n"
    "static void handler(int n) { (void)n; invoke(safe_leaf); }\n"
    "void install(void) { invoke(unsafe_leaf); (void)signal(2,handler); }\n";

// ---------------------------------------------------------------------------
// Registrations
// ---------------------------------------------------------------------------

int reg_direct()
{
    const ScanResult r = scanSnippet("reg_direct", kDirectBad);
    TASK_CHECK(r.exitCode == 0);
    TASK_CHECK(countLinesContaining(r.output, "asyncSignalUnsafe|warning|") == 1);
    TASK_CHECK(r.output.find("'printf'") != std::string::npos);
    return 0;
}

int reg_sigaction_snapshot_bad()
{
    const ScanResult r = scanSnippet("reg_snapshot_bad", kSnapshotBad);
    TASK_CHECK(countLinesContaining(r.output, "asyncSignalUnsafe|warning|") == 1);
    TASK_CHECK(r.output.find("printf") != std::string::npos);
    return 0;
}

int reg_snapshot_safe()
{
    const ScanResult r = scanSnippet("reg_snapshot_safe", kSnapshotSafe);
    TASK_CHECK(countLinesContaining(r.output, "asyncSignalUnsafe|") == 0);
    return 0;
}

int reg_normal_code_silent()
{
    const ScanResult r = scanSnippet("reg_normal", kNormalSafe);
    TASK_CHECK(countLinesContaining(r.output, "asyncSignalUnsafe|") == 0);
    return 0;
}

int reg_special_handlers_ignored()
{
    const char* code =
        "void (*signal(int, void (*)(int)))(int);\n"
        "int printf(const char *, ...);\n"
        "static void h(int n) { (void)n; (void)printf(\"x\"); }\n"
        "void install(void) {\n"
        "  (void)signal(1, (void (*)(int))0);\n"
        "  (void)signal(2, SIG_DFL);\n"
        "  (void)signal(3, SIG_IGN);\n"
        "}\n";
    const ScanResult r = scanSnippet("reg_special", code);
    TASK_CHECK(countLinesContaining(r.output, "asyncSignalUnsafe|") == 0);
    return 0;
}

int reg_sigaction_null_act()
{
    const char* code =
        "int printf(const char *, ...);\n"
        "struct sigaction { void (*sa_handler)(int); void (*sa_sigaction)(int, void *, void *); int sa_flags; };\n"
        "int sigaction(int, const struct sigaction *, struct sigaction *);\n"
        "static void h(int n) { (void)n; (void)printf(\"x\"); }\n"
        "void query(void) { struct sigaction old; (void)sigaction(1, 0, &old); }\n";
    const ScanResult r = scanSnippet("reg_null_act", code);
    TASK_CHECK(countLinesContaining(r.output, "asyncSignalUnsafe|") == 0);
    return 0;
}

int reg_local_signal_not_posix()
{
    const char* code =
        "int printf(const char *, ...);\n"
        "static void signal(int a, int b) { (void)a; (void)b; (void)printf(\"local\"); }\n"
        "void f(void) { signal(1, 2); }\n";
    const ScanResult r = scanSnippet("reg_local_signal", code);
    TASK_CHECK(countLinesContaining(r.output, "asyncSignalUnsafe|") == 0);
    return 0;
}

int reg_flags_branch_association()
{
    const char* code =
        "#define SA_SIGINFO (1 << 1)\n"
        "int printf(const char *, ...);\n"
        "int write(int, const void *, unsigned long);\n"
        "struct sigaction { void (*sa_handler)(int); void (*sa_sigaction)(int, void *, void *); int sa_flags; };\n"
        "int sigaction(int, const struct sigaction *, struct sigaction *);\n"
        "static void unsafe_h(int n) { (void)n; (void)printf(\"x\"); }\n"
        "static void safe_h(int n, void *a, void *b) { (void)n;(void)a;(void)b;(void)write(2,\"x\",1); }\n"
        "void f(void) {\n"
        "  struct sigaction sa = {0};\n"
        "  sa.sa_sigaction = safe_h;\n"
        "  sa.sa_handler = unsafe_h;\n"
        "  sa.sa_flags = SA_SIGINFO;\n"
        "  (void)sigaction(1, &sa, 0);\n"
        "}\n";
    const ScanResult r = scanSnippet("reg_flags", code);
    TASK_CHECK(countLinesContaining(r.output, "asyncSignalUnsafe|") == 0);
    return 0;
}

// ---------------------------------------------------------------------------
// Callbacks
// ---------------------------------------------------------------------------

int cb_forwarding_chain()
{
    const ScanResult r = scanSnippet("cb_forward", kCallbackBad);
    TASK_CHECK(countLinesContaining(r.output, "asyncSignalUnsafe|warning|") == 1);
    TASK_CHECK(countLinesContaining(r.output, "LOC ") >= 4);
    TASK_CHECK(r.output.find("signal handler registered here") != std::string::npos);
    TASK_CHECK(r.output.find("async-signal-unsafe function 'printf' called") != std::string::npos);
    return 0;
}

int cb_identity_isolation()
{
    const char* code =
        "int printf(const char *, ...);\n"
        "int write(int, const void *, unsigned long);\n"
        "void (*signal(int, void (*)(int)))(int);\n"
        "static void bad(void) { (void)printf(\"b\"); }\n"
        "static void good(void) { (void)write(2,\"g\",1); }\n"
        "static void forward(void (*cb)(void)) { cb(); }\n"
        "static void handler(int n) { (void)n; forward(good); }\n"
        "void install(void) { forward(bad); (void)signal(1, handler); }\n";
    const ScanResult r = scanSnippet("cb_identity", code);
    TASK_CHECK(countLinesContaining(r.output, "asyncSignalUnsafe|") == 0);
    return 0;
}

int cb_unknown_target_silent()
{
    const char* code =
        "void (*signal(int, void (*)(int)))(int);\n"
        "static void handler(int n) { void (*p)(void); (void)n; p(); }\n"
        "void install(void) { (void)signal(1, handler); }\n";
    const ScanResult r = scanSnippet("cb_unknown", code);
    TASK_CHECK(countLinesContaining(r.output, "asyncSignalUnsafe|") == 0);
    return 0;
}

int cb_forwarded_registration()
{
    // A handler callback parameter forwarded into signal() inside another
    // local function must be bound from the concrete caller argument.
    const char* code =
        "void (*signal(int, void (*)(int)))(int);\n"
        "int printf(const char *, ...);\n"
        "static void bad(int n) { (void)n; (void)printf(\"b\"); }\n"
        "static void register_one(void (*hh)(int)) { (void)signal(2, hh); }\n"
        "void driver(void) { register_one(bad); }\n";
    const ScanResult r = scanSnippet("cb_fwd_reg", code);
    TASK_CHECK(countLinesContaining(r.output, "asyncSignalUnsafe|warning|") == 1);
    // The registration is the signal() call on the forwarding function's line.
    TASK_CHECK(r.output.find("registered here") != std::string::npos);
    return 0;
}

int cb_recursion_reports_once()
{
    const char* code =
        "void (*signal(int, void (*)(int)))(int);\n"
        "int printf(const char *, ...);\n"
        "static void rec(int n) { (void)printf(\"r\"); if (n > 0) rec(n - 1); }\n"
        "void install(void) { (void)signal(1, rec); }\n";
    const ScanResult r = scanSnippet("cb_recurse", code);
    TASK_CHECK(countLinesContaining(r.output, "asyncSignalUnsafe|warning|") == 1);
    return 0;
}

int cb_fp_rebind()
{
    const char* code =
        "void (*signal(int, void (*)(int)))(int);\n"
        "int printf(const char *, ...);\n"
        "int write(int, const void *, unsigned long);\n"
        "static void bad(void) { (void)printf(\"b\"); }\n"
        "static void good(void) { (void)write(2,\"g\",1); }\n"
        "static void handler(int n) {\n"
        "  (void)n; void (*p)(void) = good; p = bad; p();\n"
        "}\n"
        "void install(void) { (void)signal(1, handler); }\n";
    const ScanResult r = scanSnippet("cb_rebind", code);
    TASK_CHECK(countLinesContaining(r.output, "asyncSignalUnsafe|warning|") == 1);
    return 0;
}

int cb_alias_invalidation()
{
    const char* code =
        "int printf(const char *, ...);\n"
        "struct sigaction { void (*sa_handler)(int); void (*sa_sigaction)(int, void *, void *); int sa_flags; };\n"
        "int sigaction(int, const struct sigaction *, struct sigaction *);\n"
        "int external(struct sigaction *);\n"
        "static void h(int n) { (void)n; (void)printf(\"x\"); }\n"
        "void f(void) {\n"
        "  struct sigaction sa = {0}; sa.sa_handler = h; sa.sa_flags = 0;\n"
        "  (void)external(&sa);\n"
        "  (void)sigaction(1, &sa, 0);\n"
        "}\n";
    const ScanResult r = scanSnippet("cb_alias", code);
    TASK_CHECK(countLinesContaining(r.output, "asyncSignalUnsafe|") == 0);
    return 0;
}

int cb_keeps_confirmed_danger_past_unknown()
{
    const char* code =
        "void (*signal(int, void (*)(int)))(int);\n"
        "int printf(const char *, ...);\n"
        "int mystery(void);\n"
        "static void handler(int n) { (void)n; (void)printf(\"x\"); (void)mystery(); }\n"
        "void install(void) { (void)signal(1, handler); }\n";
    const ScanResult r = scanSnippet("cb_kept", code);
    TASK_CHECK(countLinesContaining(r.output, "asyncSignalUnsafe|warning|") == 1);
    return 0;
}

} // namespace

namespace {

// Build an XML close tag at runtime so the source does not contain a literal
// "</" sequence that is awkward to embed through some tooling.
std::string closeTag(const char* name)
{
    return std::string("<") + "/" + name + ">";
}

std::string asyncCfg(const std::string& body)
{
    std::string s = "<?xml version=\"1.0\"?>\n<def format=\"2\">\n";
    s += "  <function name=\"write\">\n    <async-signal-safe>";
    s += body;
    s += closeTag("async-signal-safe");
    s += "\n  " + closeTag("function") + "\n" + closeTag("def") + "\n";
    return s;
}

int contract_cfg_rejected(const std::string& body, const char* label)
{
    const std::string path = cfgPath(label);
    if (!writeFile(path, asyncCfg(body)))
        return 1;
    const ScanResult r = runCppcheck({ "--library=" + path }, snippetPath("reg_direct"));
    TASK_CHECK(r.exitCode != 0);
    TASK_CHECK(r.output.find("Failed to load library") != std::string::npos);
    return 0;
}

int contract_empty_value_rejected()
{
    return contract_cfg_rejected("", "contract_empty.cfg");
}

int contract_bad_value_rejected()
{
    return contract_cfg_rejected("maybe", "contract_bad.cfg");
}

int contract_duplicate_rejected()
{
    const std::string path = cfgPath("contract_dup.cfg");
    std::string s = "<?xml version=\"1.0\"?>\n<def format=\"2\">\n  <function name=\"write\">\n";
    s += "    <async-signal-safe>true" + closeTag("async-signal-safe") + "\n";
    s += "    <async-signal-safe>false" + closeTag("async-signal-safe") + "\n";
    s += "  " + closeTag("function") + "\n" + closeTag("def") + "\n";
    if (!writeFile(path, s))
        return 1;
    const ScanResult r = runCppcheck({ "--library=" + path }, snippetPath("reg_direct"));
    TASK_CHECK(r.exitCode != 0);
    TASK_CHECK(r.output.find("Failed to load library") != std::string::npos);
    return 0;
}

int contract_unknown_default_silent()
{
    // A function with no async-signal-safe element stays unknown and does not
    // by itself create a finding.
    const char* code =
        "void (*signal(int, void (*)(int)))(int);\n"
        "int custom_unmodelled(void);\n"
        "static void h(int n) { (void)n; (void)custom_unmodelled(); }\n"
        "void install(void) { (void)signal(1, h); }\n";
    const ScanResult r = scanSnippet("contract_unknown", code);
    TASK_CHECK(countLinesContaining(r.output, "asyncSignalUnsafe|") == 0);
    return 0;
}

int contract_memory_check_preserved()
{
    const char* code =
        "void *malloc(unsigned long);\n"
        "void free(void *);\n"
        "void broken(void) { void *p=malloc(8); free(p); free(p); }\n";
    const ScanResult r = scanSnippet("contract_memory", code);
    TASK_CHECK(countLinesContaining(r.output, "doubleFree|error|") == 1);
    return 0;
}

int setup_tempdir()
{
    const char* base = std::getenv("TMPDIR");
    std::string tmpl = (base ? base : "/tmp") + std::string("/cppcheck-sig-XXXXXX");
    std::vector<char> buffer(tmpl.begin(), tmpl.end());
    buffer.push_back('\0');
    if (!mkdtemp(buffer.data()))
        return 1;
    tempDir = buffer.data();
    return 0;
}

} // namespace

// ---------------------------------------------------------------------------
// Test registration consumed by task_support/driver.c
// ---------------------------------------------------------------------------

const struct task_case task_cases[] = {
    { "Registrations", "direct",              reg_direct },
    { "Registrations", "snapshot_bad",        reg_sigaction_snapshot_bad },
    { "Registrations", "snapshot_safe",       reg_snapshot_safe },
    { "Registrations", "normal_code_silent",  reg_normal_code_silent },
    { "Registrations", "special_handlers",    reg_special_handlers_ignored },
    { "Registrations", "sigaction_null_act",  reg_sigaction_null_act },
    { "Registrations", "local_signal",        reg_local_signal_not_posix },
    { "Registrations", "flags_association",   reg_flags_branch_association },

    { "Callbacks", "forwarding_chain",        cb_forwarding_chain },
    { "Callbacks", "identity_isolation",      cb_identity_isolation },
    { "Callbacks", "forwarded_registration",  cb_forwarded_registration },
    { "Callbacks", "unknown_target_silent",   cb_unknown_target_silent },
    { "Callbacks", "recursion_once",          cb_recursion_reports_once },
    { "Callbacks", "fp_rebind",               cb_fp_rebind },
    { "Callbacks", "alias_invalidation",      cb_alias_invalidation },
    { "Callbacks", "keeps_confirmed_danger",  cb_keeps_confirmed_danger_past_unknown },

    { "Contracts", "empty_value_rejected",    contract_empty_value_rejected },
    { "Contracts", "bad_value_rejected",      contract_bad_value_rejected },
    { "Contracts", "duplicate_rejected",      contract_duplicate_rejected },
    { "Contracts", "unknown_default_silent",  contract_unknown_default_silent },
    { "Contracts", "memory_check_preserved",  contract_memory_check_preserved },
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);

// One-time temporary directory setup. The driver calls each test directly, so
// create the directory from a static initializer.
namespace {
const int g_tempdir_ready = setup_tempdir();
}
