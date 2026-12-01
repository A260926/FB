/*
 * Example driver for the asyncSignalUnsafe checker.
 *
 * Usage:
 *   signal_paths <path-to-cppcheck> <path-to-c-file>
 *
 * It launches the cppcheck binary as a child process with the same analysis
 * options and diagnostics format as task_support/scan.sh, then forwards the
 * scanner's output. The driver exits non-zero only when the scanner cannot be
 * launched or terminates abnormally; a normal scan (including one that reports
 * findings and therefore returns cppcheck's own non-zero status) is reported
 * through the diagnostics and leaves the driver successful.
 *
 * Scope and limitations of the underlying checker (one translation unit,
 * C functions only):
 *  - signal()/sigaction() registrations are tracked from the registration
 *    point through local function-pointer variables, local sigaction objects
 *    and their local pointer aliases, including assignment initialization,
 *    whole-object copies and field writes through aliases.
 *  - SA_SIGINFO is read from the preprocessed constant expression. When the
 *    bit is known, sa_sigaction/sa_handler is selected accordingly; when it is
 *    unknown, either member may be the active one.
 *  - Reachable calls follow local function bodies, callback parameters and
 *    their forwarding, (mutual) recursion and local function-pointer copy and
 *    rebinding. The same forwarding function keeps separate callback identity
 *    per call site, so a dangerous normal-code callback is never conflated
 *    with a safe handler callback.
 *  - Only explicitly modelled async-signal-unsafe library functions are
 *    definite endpoints. An unknown external function or an unknown target
 *    never invents a danger, but it does not erase a confirmed unsafe call on
 *    the same path.
 *  - Not modelled: heap objects, cross-file analysis, function-pointer return
 *    values, arbitrary pointer arithmetic, goto and the actual timing of signal
 *    delivery. Unsupported relationships stay unknown while other confirmed
 *    registrations and calls continue to be analysed.
 *  - The C input is analysed statically; no handler is executed and no signal
 *    is sent.
 */

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

namespace {

std::string shellQuote(const std::string& s)
{
    std::string out = "'";
    for (char c : s) {
        if (c == '\'')
            out += "'\\''";
        else
            out += c;
    }
    out += "'";
    return out;
}

} // namespace

int main(int argc, char** argv)
{
    if (argc != 3) {
        std::fprintf(stderr, "usage: %s <cppcheck> <c-file>\n",
                     argc > 0 ? argv[0] : "signal_paths");
        return 2;
    }

    const std::string cppcheck = argv[1];
    const std::string source = argv[2];

    // Distinguish "the scanner cannot run" (a driver failure) from "the scanner
    // ran and reported findings" (normal). popen() falls back to the shell for
    // a missing binary, so validate the executable explicitly first.
    if (access(cppcheck.c_str(), X_OK) != 0) {
        std::fprintf(stderr, "cppcheck binary is not executable: %s: %s\n",
                     cppcheck.c_str(), std::strerror(errno));
        return 1;
    }

    // Mirror task_support/scan.sh.
    std::string command;
    command += shellQuote(cppcheck);
    command += " --quiet --enable=warning,style";
    command += " --suppress=checkersReport";
    command += " --library=posix";
    command += " --template='{id}|{severity}|{file}|{line}|{message}'";
    command += " --template-location='LOC {file}:{line}: {info}'";
    command += ' ';
    command += shellQuote(source);
    command += " 2>&1";

    FILE* pipe = popen(command.c_str(), "r");
    if (!pipe) {
        std::fprintf(stderr, "failed to launch cppcheck: %s\n", std::strerror(errno));
        return 1;
    }

    char buffer[4096];
    while (std::fgets(buffer, sizeof(buffer), pipe))
        std::fputs(buffer, stdout);

    const int status = pclose(pipe);
    if (status == -1) {
        std::fprintf(stderr, "failed to wait for cppcheck: %s\n", std::strerror(errno));
        return 1;
    }
    if (!WIFEXITED(status)) {
        std::fprintf(stderr, "cppcheck terminated abnormally\n");
        return 1;
    }

    // The scanner ran to completion. Its own exit status may be non-zero purely
    // because findings were reported; that information is already conveyed by
    // the forwarded diagnostics, so the driver itself stays successful.
    return 0;
}
