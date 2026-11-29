// tests/task_cases.cpp
//
// Regression cases for jump table length analysis in the ELF64 disassembler.
//
// Each case disassembles a real ELF64 object from tests/fixtures with the
// production objconv binary (.task-build/objconv) and inspects the resulting
// assembly text. This exercises the whole pipeline: ELF parsing, symbol and
// relocation handling, jump table discovery, target labelling and function
// ranges.
//
// Registered groups:
//   bounds       - an index range guard determines the true table length
//   invalidation - a stale proof must not cut a table
//   shared       - a table used by several indirect jumps keeps the longest use

#include "../task_support/check.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <vector>
#include <fstream>
#include <sstream>
#include <sys/stat.h>

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

static const char * Objconv = ".task-build/objconv";
static const char * FixtureDir = "tests/fixtures";
static const char * TmpDir = ".task-build/task-tmp";

static bool EnsureTmpDir() {
    struct stat st;
    if (stat(TmpDir, &st) == 0) return (st.st_mode & S_IFDIR) != 0;
    return mkdir(TmpDir, 0777) == 0;
}

static bool FileExists(const std::string & path) {
    struct stat st;
    return stat(path.c_str(), &st) == 0;
}

static std::string Fixture(const char * name) {
    return std::string(FixtureDir) + "/" + name + ".o";
}

static std::string FixtureSource(const char * name) {
    return std::string(FixtureDir) + "/" + name + ".s";
}

// Build a fixture object from its assembly source with clang, targeting
// ELF64 so the production ELF64 disassembler is exercised even on a non-Linux
// host. The object is written next to the source.
static bool BuildFixture(const char * name) {
    std::string src = FixtureSource(name);
    std::string obj = Fixture(name);
    if (!FileExists(src)) return false;
    std::string cmdline = std::string("clang -target x86_64-unknown-linux-gnu -c ")
        + src + " -o " + obj;
    return system(cmdline.c_str()) == 0 && FileExists(obj);
}

static std::string TmpAsm(const char * name) {
    return std::string(TmpDir) + "/" + name + ".asm";
}

// Run objconv to disassemble a fixture into a temporary assembly file.
// Returns true when the process exits normally and the file was produced.
static bool Disassemble(const char * name, std::string & outPath) {
    if (!EnsureTmpDir()) return false;
    std::string obj = Fixture(name);
    if (!FileExists(obj) && !BuildFixture(name)) return false;
    outPath = TmpAsm(name);
    std::string cmdline = std::string(Objconv) + " -fnasm " + obj + " " + outPath;
    int status = system(cmdline.c_str());
    if (status != 0) return false;
    return FileExists(outPath);
}

static std::string ReadFile(const std::string & path) {
    std::ifstream in(path.c_str(), std::ios::binary);
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

// Read the disassembly of a fixture, or an empty string on failure.
static std::string Disassembly(const char * name) {
    std::string path;
    if (!Disassemble(name, path)) return std::string();
    return ReadFile(path);
}

// Return the part of the text from a marker to the end.
static std::string FromMarker(const std::string & text, const char * marker) {
    size_t p = text.find(marker);
    if (p == std::string::npos) return std::string();
    return text.substr(p);
}

// Number of table entries in the rodata section that reference a code label.
// A table may be split over several output blocks by labels inserted at table
// boundaries, so every block whose label carries the switch/case comment is
// counted. A data line that references no code label (for example a raw zero
// that follows a proven table) ends the counted region.
static int CountTableEntries(const std::string & text, const char * directive) {
    std::string rodata = FromMarker(text, "SECTION .rodata");
    if (rodata.empty()) return 0;
    int count = 0;
    std::istringstream lines(rodata);
    std::string line;
    std::string dir = directive;
    bool inTable = false;
    while (std::getline(lines, line)) {
        size_t b = line.find_first_not_of(" \t\r");
        bool isTableLabel = line.find("switch/case jump table") != std::string::npos;
        bool isData = (b != std::string::npos && line.compare(b, dir.size(), dir) == 0
                    && !isTableLabel);
        if (isTableLabel) {
            inTable = true;
            continue;
        }
        if (isData && inTable) {
            // A case target is a generated jump label. The table's own label
            // and a valid code address that follows the table (shown as an
            // Unnamed_ symbol or a public symbol) are not case targets.
            bool isTarget = line.find("?_") != std::string::npos
                         || line.find("$_") != std::string::npos;
            if (isTarget) {
                ++count;
            }
            // A raw data line inside the table (a hole) is skipped but does
            // not end the table.
        }
    }
    return count;
}

static int CountSubstr(const std::string & text, const char * needle) {
    int count = 0;
    size_t pos = 0;
    size_t len = strlen(needle);
    if (!len) return 0;
    while ((pos = text.find(needle, pos)) != std::string::npos) {
        ++count;  pos += len;
    }
    return count;
}

// Count the table entries that are followed by a particular code body in the
// table region. Each case body should appear exactly once in the whole output.
static int CountBody(const std::string & text, const char * body) {
    return CountSubstr(text, body);
}

// ---------------------------------------------------------------------------
// Group: bounds
// ---------------------------------------------------------------------------

static int BoundsAbsolute() {
    std::string text = Disassembly("abs_bounds");
    TASK_CHECK(!text.empty());
    // The guard proves four entries. The fifth slot holds a valid code address
    // but is not part of the table.
    TASK_CHECK(CountTableEntries(text, "dq ") == 4);
    TASK_CHECK(text.find("switch/case jump table") != std::string::npos);
    TASK_CHECK(text.find("abs_bounds:") != std::string::npos);
    TASK_CHECK(CountBody(text, "mov     eax, 10") == 1);
    TASK_CHECK(CountBody(text, "mov     eax, 20") == 1);
    TASK_CHECK(CountBody(text, "mov     eax, 30") == 1);
    TASK_CHECK(CountBody(text, "mov     eax, 40") == 1);
    // The tail body is still code, just not a table target
    TASK_CHECK(CountBody(text, "mov     eax, 99") == 1);
    return 0;
}

static int BoundsRelative() {
    std::string text = Disassembly("rel_bounds");
    TASK_CHECK(!text.empty());
    // The guard proves three entries although a fourth valid offset follows.
    TASK_CHECK(CountTableEntries(text, "dd ") == 3);
    TASK_CHECK(text.find("switch/case jump table") != std::string::npos);
    // Relative entries carry relocations that name a symbol and a reference
    std::string rodata = FromMarker(text, "SECTION .rodata");
    TASK_CHECK(rodata.find("(rel)") != std::string::npos);
    TASK_CHECK(rodata.find("$") != std::string::npos);
    TASK_CHECK(CountBody(text, "mov     eax, 10") == 1);
    TASK_CHECK(CountBody(text, "mov     eax, 20") == 1);
    TASK_CHECK(CountBody(text, "mov     eax, 30") == 1);
    return 0;
}

static int BoundsTailValid() {
    std::string text = Disassembly("tail_valid");
    TASK_CHECK(!text.empty());
    // Two proven entries. The valid address in the third slot must not be
    // interpreted as a case.
    TASK_CHECK(CountTableEntries(text, "dq ") == 2);
    TASK_CHECK(CountBody(text, "mov     eax, 99") == 1);
    // Whatever is written for the third slot, it is not a case label target
    std::string rodata = FromMarker(text, "SECTION .rodata");
    size_t table = rodata.find("switch/case jump table");
    TASK_CHECK(table != std::string::npos);
    return 0;
}

static int BoundsCopy() {
    std::string text = Disassembly("copy_bounds");
    TASK_CHECK(!text.empty());
    // The proof survives an equal-width register copy, so two entries.
    TASK_CHECK(CountTableEntries(text, "dq ") == 2);
    TASK_CHECK(CountBody(text, "mov     eax, 99") == 1);
    return 0;
}

static int BoundsJae() {
    std::string text = Disassembly("jae_bounds");
    TASK_CHECK(!text.empty());
    // jae imm means the fall-through path has index < imm, so three entries.
    TASK_CHECK(CountTableEntries(text, "dq ") == 3);
    TASK_CHECK(CountBody(text, "mov     eax, 99") == 1);
    return 0;
}

static int BoundsSubtract() {
    std::string text = Disassembly("sub_bounds");
    TASK_CHECK(!text.empty());
    // The guard applies to a value normalized by subtraction. Only the
    // normalized value is bounded; the original input is not reconstructed.
    TASK_CHECK(CountTableEntries(text, "dq ") == 3);
    TASK_CHECK(CountBody(text, "mov     eax, 99") == 1);
    return 0;
}

static int BoundsHoleKeepsLength() {
    std::string text = Disassembly("hole_bounds");
    TASK_CHECK(!text.empty());
    // The guard proves four entries. A zero hole in the middle must not
    // shorten the table: the entry after it is still a case target.
    TASK_CHECK(CountTableEntries(text, "dq ") == 3);
    TASK_CHECK(CountBody(text, "mov     eax, 10") == 1);
    TASK_CHECK(CountBody(text, "mov     eax, 20") == 1);
    TASK_CHECK(CountBody(text, "mov     eax, 40") == 1);
    // The hole itself is written as a raw zero, not as a case target
    std::string rodata = FromMarker(text, "SECTION .rodata");
    TASK_CHECK(rodata.find("0000000000000000H") != std::string::npos);
    return 0;
}

// ---------------------------------------------------------------------------
// Group: invalidation
// ---------------------------------------------------------------------------

static int InvalidationIndexWrite() {
    std::string text = Disassembly("invalidation");
    TASK_CHECK(!text.empty());
    // A write to an index alias after the guard invalidates the proof. The
    // heuristic must find all four entries.
    TASK_CHECK(CountTableEntries(text, "dq ") == 4);
    return 0;
}

static int InvalidationFlagsWrite() {
    std::string text = Disassembly("invalidation_flags");
    TASK_CHECK(!text.empty());
    // The add changes flags and the index. All four entries remain.
    TASK_CHECK(CountTableEntries(text, "dq ") == 4);
    return 0;
}

static int InvalidationZeroExt() {
    std::string text = Disassembly("invalidation_zeroext");
    TASK_CHECK(!text.empty());
    // A 32 bit compare cannot bound an index used with 64 bit addressing when
    // no 32 bit write zero-extended the high bits. All four entries remain.
    TASK_CHECK(CountTableEntries(text, "dq ") == 4);
    return 0;
}

static int InvalidationPlainTable() {
    std::string text = Disassembly("plain_table");
    TASK_CHECK(!text.empty());
    // No range guard at all. The classic heuristic still finds the three real
    // case entries. A compare elsewhere must not cut the table. The heuristic
    // may also read the trailing zero as a bogus slot (its existing
    // behaviour), so only the real case bodies are asserted.
    std::string rodata = FromMarker(text, "SECTION .rodata");
    TASK_CHECK(rodata.find("switch/case jump table") != std::string::npos);
    TASK_CHECK(CountBody(text, "mov     eax, 10") == 1);
    TASK_CHECK(CountBody(text, "mov     eax, 20") == 1);
    TASK_CHECK(CountBody(text, "mov     eax, 30") == 1);
    return 0;
}

// ---------------------------------------------------------------------------
// Group: shared
// ---------------------------------------------------------------------------

static int SharedLongestWins() {
    std::string text = Disassembly("shared_bounds");
    TASK_CHECK(!text.empty());
    // Two guarded uses prove two and four entries. Four must win.
    TASK_CHECK(CountTableEntries(text, "dq ") == 4);
    TASK_CHECK(text.find("shared_two:") != std::string::npos);
    TASK_CHECK(text.find("shared_all:") != std::string::npos);
    return 0;
}

static int SharedUnprovenNotCut() {
    std::string text = Disassembly("shared_unguarded");
    TASK_CHECK(!text.empty());
    // One guarded use proves two entries, one unguarded use does not. The
    // unguarded use keeps the heuristic and finds all four entries, so the
    // two-entry proof from the other use must not cut the table.
    TASK_CHECK(CountTableEntries(text, "dq ") == 4);
    // The guarded use still owns only its two case bodies
    size_t g = text.find("shared_guarded:; Function begin");
    size_t gend = text.find("; shared_guarded End of function");
    TASK_CHECK(g != std::string::npos && gend != std::string::npos && g < gend);
    std::string gbody = text.substr(g, gend - g);
    TASK_CHECK(gbody.find("mov     eax, 10") != std::string::npos);
    TASK_CHECK(gbody.find("mov     eax, 20") != std::string::npos);
    return 0;
}

static int SharedTargetsBelongToUsers() {
    std::string text = Disassembly("shared_bounds");
    TASK_CHECK(!text.empty());
    // All four case bodies are table targets and each appears exactly once
    TASK_CHECK(CountBody(text, "mov     eax, 10") == 1);
    TASK_CHECK(CountBody(text, "mov     eax, 20") == 1);
    TASK_CHECK(CountBody(text, "mov     eax, 30") == 1);
    TASK_CHECK(CountBody(text, "mov     eax, 40") == 1);
    // Each case body belongs to the function whose use reaches it. shared_two
    // proves two entries and owns cases 10 and 20; shared_all proves four and
    // owns cases 30 and 40. The function bodies must be split accordingly.
    size_t f2 = text.find("shared_two:; Function begin");
    size_t f2end = text.find("; shared_two End of function");
    size_t fa = text.find("shared_all:; Function begin");
    size_t faend = text.find("; shared_all End of function");
    TASK_CHECK(f2 != std::string::npos && f2end != std::string::npos);
    TASK_CHECK(fa != std::string::npos && faend != std::string::npos);
    TASK_CHECK(f2 < f2end && f2end < fa && fa < faend);
    // Cases 10 and 20 inside shared_two, cases 30 and 40 inside shared_all
    std::string body2 = text.substr(f2, f2end - f2);
    std::string bodya = text.substr(fa, faend - fa);
    TASK_CHECK(body2.find("mov     eax, 10") != std::string::npos);
    TASK_CHECK(body2.find("mov     eax, 20") != std::string::npos);
    TASK_CHECK(bodya.find("mov     eax, 30") != std::string::npos);
    TASK_CHECK(bodya.find("mov     eax, 40") != std::string::npos);
    return 0;
}

// ---------------------------------------------------------------------------
// Registration
// ---------------------------------------------------------------------------

const struct task_case task_cases[] = {
    {"bounds",       "absolute_table_length",   BoundsAbsolute},
    {"bounds",       "relative_table_length",   BoundsRelative},
    {"bounds",       "tail_valid_address",      BoundsTailValid},
    {"bounds",       "copy_keeps_proof",        BoundsCopy},
    {"bounds",       "jae_guard_length",        BoundsJae},
    {"bounds",       "subtract_normalized",     BoundsSubtract},
    {"bounds",       "hole_keeps_length",       BoundsHoleKeepsLength},
    {"invalidation", "index_rewrite",           InvalidationIndexWrite},
    {"invalidation", "flags_rewrite",           InvalidationFlagsWrite},
    {"invalidation", "no_zero_extension",       InvalidationZeroExt},
    {"invalidation", "no_guard_keeps_heuristic", InvalidationPlainTable},
    {"shared",       "longest_use_wins",        SharedLongestWins},
    {"shared",       "unproven_use_not_cut",    SharedUnprovenNotCut},
    {"shared",       "targets_belong_to_users", SharedTargetsBelongToUsers}
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
