// Tests for capture srules (srule_new_capture): literal end markers captured
// from a named group in the start regex, wired through the buffer style
// engine, syntax config, and bview drawing.
#include "mle.h"
#include "task_support/check.h"
#include <errno.h>
#include <fcntl.h>
#include <locale.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

#define CAP_RE "<<(?<tag>[A-Za-z_]+)"
#define LIT(s) s, sizeof(s) - 1

static void test_setup(void) {
    const char *loc;
    loc = setlocale(LC_CTYPE, "C.UTF-8");
    if (!loc) loc = setlocale(LC_CTYPE, "en_US.UTF-8");
    if (!loc) loc = setlocale(LC_CTYPE, "");
    if (!pcre2_md) pcre2_md = pcre2_match_data_create(10, NULL);
}

static bline_t *test_line(buffer_t *b, bint_t n) {
    bline_t *p;
    for (p = b->first_line; p && n > 0; n--) p = p->next;
    if (p) MLBUF_BLINE_ENSURE_CHARS(p);
    return p;
}

// Check fg of every char on line n
static int test_line_fg(buffer_t *b, bint_t n, uint16_t fg, const char *file, int line) {
    bline_t *l;
    bint_t c;
    char msg[128];
    l = test_line(b, n);
    if (!l) return task_check(0, "line exists", file, line);
    for (c = 0; c < l->char_count; c++) {
        snprintf(msg, sizeof(msg), "line %jd col %jd fg==%u (got %u)",
            (intmax_t)n, (intmax_t)c, (unsigned)fg, (unsigned)l->chars[c].style.fg);
        if (!task_check(l->chars[c].style.fg == fg, msg, file, line)) return 0;
    }
    return 1;
}
#define LINE_FG(b, n, fg) do { if (!test_line_fg((b), (n), (fg), __FILE__, __LINE__)) return 1; } while (0)

// Check fg of a single char on line n
static int test_char_fg(buffer_t *b, bint_t n, bint_t c, uint16_t fg, const char *file, int line) {
    bline_t *l;
    char msg[128];
    l = test_line(b, n);
    if (!l || c >= l->char_count) return task_check(0, "char exists", file, line);
    snprintf(msg, sizeof(msg), "line %jd col %jd fg==%u (got %u)",
        (intmax_t)n, (intmax_t)c, (unsigned)fg, (unsigned)l->chars[c].style.fg);
    return task_check(l->chars[c].style.fg == fg, msg, file, line);
}
#define CHAR_FG(b, n, c, fg) do { if (!test_char_fg((b), (n), (c), (fg), __FILE__, __LINE__)) return 1; } while (0)

// Compare per-char styles of buf against a from-scratch restyle of its text
static int test_vs_fresh(buffer_t *buf, srule_t **rules, int nrules, const char *file, int line) {
    char *data;
    bint_t data_len;
    buffer_t *ref;
    bline_t *a, *b;
    int i, ok;
    ok = 1;
    buffer_get(buf, &data, &data_len);
    ref = buffer_new();
    if (!ref) return task_check(0, "ref buffer_new", file, line);
    if (buffer_set(ref, data, data_len) != MLBUF_OK) ok = 0;
    for (i = 0; i < nrules; i++) {
        if (buffer_add_srule(ref, rules[i]) != MLBUF_OK) ok = 0;
    }
    a = buf->first_line;
    b = ref->first_line;
    while (ok && a && b) {
        bint_t c;
        MLBUF_BLINE_ENSURE_CHARS(a);
        MLBUF_BLINE_ENSURE_CHARS(b);
        if (a->char_count != b->char_count) ok = 0;
        for (c = 0; ok && c < a->char_count; c++) {
            if (a->chars[c].style.fg != b->chars[c].style.fg
                || a->chars[c].style.bg != b->chars[c].style.bg
            ) {
                ok = 0;
            }
        }
        a = a->next;
        b = b->next;
    }
    if (a || b) ok = 0;
    for (i = 0; i < nrules; i++) buffer_remove_srule(ref, rules[i]);
    buffer_destroy(ref);
    return task_check(ok, "styles match from-scratch restyle", file, line);
}
#define VS_FRESH(buf, rules, nrules) do { if (!test_vs_fresh((buf), (rules), (nrules), __FILE__, __LINE__)) return 1; } while (0)

// Set all chars on line n to a sentinel style (to observe restyle reach)
static void test_corrupt_line(buffer_t *b, bint_t n) {
    bline_t *l;
    bint_t c;
    l = test_line(b, n);
    if (!l) return;
    for (c = 0; c < l->char_count; c++) {
        l->chars[c].style.fg = 77;
        l->chars[c].style.bg = 66;
    }
}

///////////////////////////////////////////////////////////////////////////////
// capture group
///////////////////////////////////////////////////////////////////////////////

static int case_capture_constructor(void) {
    srule_t *r;
    test_setup();
    // Valid rule
    r = srule_new_capture(CAP_RE, sizeof(CAP_RE) - 1, "tag", 3, 0);
    TASK_CHECK(r != NULL);
    TASK_CHECK(r->type == MLBUF_SRULE_TYPE_CAPTURE);
    TASK_CHECK(r->style.fg == 3 && r->style.bg == 0);
    srule_destroy(r);
    // Bad start regex
    r = srule_new_capture(LIT("<<(?<tag>[A-Za-z_]+"), "tag", 3, 0);
    TASK_CHECK(r == NULL);
    // Named group missing from regex
    r = srule_new_capture(CAP_RE, sizeof(CAP_RE) - 1, "nope", 3, 0);
    TASK_CHECK(r == NULL);
    // No named group at all
    r = srule_new_capture(LIT("<<[A-Za-z_]+"), "tag", 3, 0);
    TASK_CHECK(r == NULL);
    // Empty capture name
    r = srule_new_capture(CAP_RE, sizeof(CAP_RE) - 1, "", 3, 0);
    TASK_CHECK(r == NULL);
    r = srule_new_capture(CAP_RE, sizeof(CAP_RE) - 1, NULL, 3, 0);
    TASK_CHECK(r == NULL);
    return 0;
}

static int case_capture_fixed_rules_still_work(void) {
    buffer_t *buf;
    srule_t *multi, *single, *cap;
    srule_t *rules[3];
    char text[] = "BEGIN\nmid\nEND\n<<A\nbody\nA\ntail #x\n";
    test_setup();
    buf = buffer_new();
    multi = srule_new_multi("^BEGIN$", 7, "^END$", 5, 4, 0);
    single = srule_new_single("#.*$", 4, 0, 6, 0);
    cap = srule_new_capture(CAP_RE, sizeof(CAP_RE) - 1, "tag", 3, 0);
    TASK_CHECK(multi && single && cap);
    rules[0] = multi; rules[1] = single; rules[2] = cap;
    TASK_CHECK(buffer_set(buf, text, sizeof(text) - 1) == MLBUF_OK);
    TASK_CHECK(buffer_add_srule(buf, multi) == MLBUF_OK);
    TASK_CHECK(buffer_add_srule(buf, single) == MLBUF_OK);
    TASK_CHECK(buffer_add_srule(buf, cap) == MLBUF_OK);
    // Multi region lines 0-2
    LINE_FG(buf, 0, 4);
    LINE_FG(buf, 1, 4);
    LINE_FG(buf, 2, 4);
    // Capture region lines 3-5
    LINE_FG(buf, 3, 3);
    LINE_FG(buf, 4, 3);
    LINE_FG(buf, 5, 3);
    // Line 6: 'tail ' plain, '#x' single-rule fg 6
    CHAR_FG(buf, 6, 0, 0);
    CHAR_FG(buf, 6, 4, 0);
    CHAR_FG(buf, 6, 5, 6);
    CHAR_FG(buf, 6, 6, 6);
    VS_FRESH(buf, rules, 3);
    buffer_remove_srule(buf, multi);
    buffer_remove_srule(buf, single);
    buffer_remove_srule(buf, cap);
    buffer_destroy(buf);
    srule_destroy(multi);
    srule_destroy(single);
    srule_destroy(cap);
    return 0;
}

static int case_capture_literal_example(void) {
    // Example from the spec: first region ends only at ONE
    buffer_t *buf;
    srule_t *cap;
    srule_t *rules[1];
    char text[] = "<<ONE\na\nTWO\nb\nONE\nplain\n<<TWO\nc\nTWO\nend";
    test_setup();
    buf = buffer_new();
    cap = srule_new_capture(CAP_RE, sizeof(CAP_RE) - 1, "tag", 3, 0);
    TASK_CHECK(cap);
    rules[0] = cap;
    TASK_CHECK(buffer_set(buf, text, sizeof(text) - 1) == MLBUF_OK);
    TASK_CHECK(buffer_add_srule(buf, cap) == MLBUF_OK);
    TASK_CHECK(buf->line_count == 10);
    // Region 1: <<ONE .. ONE (TWO on line 2 is just body)
    LINE_FG(buf, 0, 3);
    LINE_FG(buf, 1, 3);
    LINE_FG(buf, 2, 3);
    LINE_FG(buf, 3, 3);
    LINE_FG(buf, 4, 3);
    LINE_FG(buf, 5, 0); // plain
    // Region 2: <<TWO .. TWO
    LINE_FG(buf, 6, 3);
    LINE_FG(buf, 7, 3);
    LINE_FG(buf, 8, 3);
    LINE_FG(buf, 9, 0); // end
    VS_FRESH(buf, rules, 1);
    buffer_remove_srule(buf, cap);
    buffer_destroy(buf);
    srule_destroy(cap);
    return 0;
}

static int case_capture_literal_metachar_utf8(void) {
    buffer_t *buf;
    srule_t *cap;
    srule_t *rules[1];
    // Marker contains regex metacharacters; compared literally
    char text1[] = "<<a.b[c]*\nbody\naXb[c]\na.b[c]*\nafter";
    // UTF-8 (Chinese) marker
    char text2[] = "<<\xe7\xbb\x93\xe6\x9d\x9f\nbody\xe4\xbd\x93\n\xe7\xbb\x93\xe6\x9d\x9f\nplain";
    test_setup();
    // Metachar marker
    buf = buffer_new();
    cap = srule_new_capture(LIT("<<(?<tag>\\S+)"), "tag", 3, 0);
    TASK_CHECK(cap);
    rules[0] = cap;
    TASK_CHECK(buffer_set(buf, text1, sizeof(text1) - 1) == MLBUF_OK);
    TASK_CHECK(buffer_add_srule(buf, cap) == MLBUF_OK);
    LINE_FG(buf, 0, 3); // <<a.b[c]*
    LINE_FG(buf, 1, 3); // body
    LINE_FG(buf, 2, 3); // aXb[c] is not the literal marker
    LINE_FG(buf, 3, 3); // a.b[c]* terminates
    LINE_FG(buf, 4, 0); // after
    VS_FRESH(buf, rules, 1);
    buffer_remove_srule(buf, cap);
    buffer_destroy(buf);
    srule_destroy(cap);
    // UTF-8 marker
    buf = buffer_new();
    cap = srule_new_capture(LIT("<<(?<tag>.+)"), "tag", 5, 0);
    TASK_CHECK(cap);
    rules[0] = cap;
    TASK_CHECK(buffer_set(buf, text2, sizeof(text2) - 1) == MLBUF_OK);
    TASK_CHECK(buffer_add_srule(buf, cap) == MLBUF_OK);
    LINE_FG(buf, 0, 5); // <<结束
    LINE_FG(buf, 1, 5); // body体
    LINE_FG(buf, 2, 5); // 结束 terminates
    LINE_FG(buf, 3, 0); // plain
    VS_FRESH(buf, rules, 1);
    buffer_remove_srule(buf, cap);
    buffer_destroy(buf);
    srule_destroy(cap);
    return 0;
}

static int case_capture_invalid_capture_no_region(void) {
    buffer_t *buf;
    srule_t *cap, *fallback;
    srule_t *rules[2];
    // Line 0 '>>' has empty capture -> no region; line 2 '>>AB' opens
    char text1[] = ">>\nAB\n>>AB\nx\nAB\ny";
    // Capture containing CR is rejected
    char text2[] = ">>A\rB\nx\nA\rB\ny";
    // Group does not participate on '>>123'
    char text3[] = ">>123\nABC\n>>ABC\nx\nABC\ny";
    test_setup();
    // Empty capture rejected; other rules still match at that position
    buf = buffer_new();
    cap = srule_new_capture(LIT(">>(?<tag>[A-Za-z]*)"), "tag", 3, 0);
    fallback = srule_new_single(">>", 2, 0, 5, 0);
    TASK_CHECK(cap && fallback);
    rules[0] = cap; rules[1] = fallback;
    TASK_CHECK(buffer_set(buf, text1, sizeof(text1) - 1) == MLBUF_OK);
    TASK_CHECK(buffer_add_srule(buf, cap) == MLBUF_OK);
    TASK_CHECK(buffer_add_srule(buf, fallback) == MLBUF_OK);
    CHAR_FG(buf, 0, 0, 5); // '>>' colored by fallback single rule
    CHAR_FG(buf, 0, 1, 5);
    LINE_FG(buf, 1, 0);   // 'AB' plain: no region was opened
    LINE_FG(buf, 2, 3);   // '>>AB' opens region
    LINE_FG(buf, 3, 3);   // body
    LINE_FG(buf, 4, 3);   // 'AB' terminates
    LINE_FG(buf, 5, 0);   // plain
    VS_FRESH(buf, rules, 2);
    buffer_remove_srule(buf, cap);
    buffer_remove_srule(buf, fallback);
    buffer_destroy(buf);
    srule_destroy(cap);
    srule_destroy(fallback);
    // CR in capture rejected
    buf = buffer_new();
    cap = srule_new_capture(LIT(">>(?<tag>.+)"), "tag", 3, 0);
    TASK_CHECK(cap);
    rules[0] = cap;
    TASK_CHECK(buffer_set(buf, text2, sizeof(text2) - 1) == MLBUF_OK);
    TASK_CHECK(buffer_add_srule(buf, cap) == MLBUF_OK);
    LINE_FG(buf, 0, 0); // '>>A\rB' capture has CR -> no region
    LINE_FG(buf, 1, 0);
    LINE_FG(buf, 2, 0);
    LINE_FG(buf, 3, 0);
    VS_FRESH(buf, rules, 1);
    buffer_remove_srule(buf, cap);
    buffer_destroy(buf);
    srule_destroy(cap);
    // Non-participating group
    buf = buffer_new();
    cap = srule_new_capture(LIT(">>(?:(?<tag>[A-Z]+)|[0-9]+)"), "tag", 3, 0);
    TASK_CHECK(cap);
    rules[0] = cap;
    TASK_CHECK(buffer_set(buf, text3, sizeof(text3) - 1) == MLBUF_OK);
    TASK_CHECK(buffer_add_srule(buf, cap) == MLBUF_OK);
    LINE_FG(buf, 0, 0); // '>>123' group unset -> no region
    LINE_FG(buf, 1, 0); // 'ABC' plain
    LINE_FG(buf, 2, 3); // '>>ABC' opens
    LINE_FG(buf, 3, 3);
    LINE_FG(buf, 4, 3); // 'ABC' terminates
    LINE_FG(buf, 5, 0);
    VS_FRESH(buf, rules, 1);
    buffer_remove_srule(buf, cap);
    buffer_destroy(buf);
    srule_destroy(cap);
    return 0;
}

static int case_capture_shape_of_region(void) {
    buffer_t *buf;
    srule_t *cap;
    srule_t *rules[1];
    // No nesting; terminator must be the whole line; mid-line start
    char text1[] = "<<A\n<<B\nA\nB\ny";
    char text2[] = "<<A\nx\nA \n A\nA\ny";
    char text3[] = "pre<<A\nx\nA\ny";
    char text4[] = "<<A\n\nx\nA\ny";
    test_setup();
    // No nesting: <<B on line 1 is body, region ends at line 2 'A'
    buf = buffer_new();
    cap = srule_new_capture(CAP_RE, sizeof(CAP_RE) - 1, "tag", 3, 0);
    TASK_CHECK(cap);
    rules[0] = cap;
    TASK_CHECK(buffer_set(buf, text1, sizeof(text1) - 1) == MLBUF_OK);
    TASK_CHECK(buffer_add_srule(buf, cap) == MLBUF_OK);
    LINE_FG(buf, 0, 3);
    LINE_FG(buf, 1, 3); // '<<B' is body, not a nested region
    LINE_FG(buf, 2, 3); // 'A' terminates
    LINE_FG(buf, 3, 0); // 'B' plain
    LINE_FG(buf, 4, 0);
    VS_FRESH(buf, rules, 1);
    buffer_remove_srule(buf, cap);
    buffer_destroy(buf);
    // Terminator must occupy the whole line
    buf = buffer_new();
    cap = srule_new_capture(CAP_RE, sizeof(CAP_RE) - 1, "tag", 3, 0);
    TASK_CHECK(cap);
    rules[0] = cap;
    TASK_CHECK(buffer_set(buf, text2, sizeof(text2) - 1) == MLBUF_OK);
    TASK_CHECK(buffer_add_srule(buf, cap) == MLBUF_OK);
    LINE_FG(buf, 0, 3);
    LINE_FG(buf, 1, 3);
    LINE_FG(buf, 2, 3); // 'A ' not terminator
    LINE_FG(buf, 3, 3); // ' A' not terminator
    LINE_FG(buf, 4, 3); // 'A' terminates
    LINE_FG(buf, 5, 0);
    VS_FRESH(buf, rules, 1);
    buffer_remove_srule(buf, cap);
    buffer_destroy(buf);
    // Mid-line start: only chars from the match to EOL are colored
    buf = buffer_new();
    cap = srule_new_capture(CAP_RE, sizeof(CAP_RE) - 1, "tag", 3, 0);
    TASK_CHECK(cap);
    rules[0] = cap;
    TASK_CHECK(buffer_set(buf, text3, sizeof(text3) - 1) == MLBUF_OK);
    TASK_CHECK(buffer_add_srule(buf, cap) == MLBUF_OK);
    CHAR_FG(buf, 0, 0, 0); // 'p'
    CHAR_FG(buf, 0, 1, 0); // 'r'
    CHAR_FG(buf, 0, 2, 0); // 'e'
    CHAR_FG(buf, 0, 3, 3); // '<'
    CHAR_FG(buf, 0, 5, 3); // 'A'
    LINE_FG(buf, 1, 3);
    LINE_FG(buf, 2, 3);
    LINE_FG(buf, 3, 0);
    VS_FRESH(buf, rules, 1);
    buffer_remove_srule(buf, cap);
    buffer_destroy(buf);
    // Empty body line keeps region open
    buf = buffer_new();
    cap = srule_new_capture(CAP_RE, sizeof(CAP_RE) - 1, "tag", 3, 0);
    TASK_CHECK(cap);
    rules[0] = cap;
    TASK_CHECK(buffer_set(buf, text4, sizeof(text4) - 1) == MLBUF_OK);
    TASK_CHECK(buffer_add_srule(buf, cap) == MLBUF_OK);
    LINE_FG(buf, 0, 3);
    TASK_CHECK(test_line(buf, 1)->eol_rule == cap); // empty line inside region
    TASK_CHECK(test_line(buf, 1)->eol_capture_len == 1);
    TASK_CHECK(memcmp(test_line(buf, 1)->eol_capture, "A", 1) == 0);
    LINE_FG(buf, 2, 3);
    LINE_FG(buf, 3, 3);
    LINE_FG(buf, 4, 0);
    VS_FRESH(buf, rules, 1);
    buffer_remove_srule(buf, cap);
    buffer_destroy(buf);
    srule_destroy(cap);
    return 0;
}

static int case_capture_shared_rule_two_buffers(void) {
    // One srule shared by two buffers; captures must not leak across buffers
    buffer_t *a, *b;
    srule_t *cap;
    char text_a[] = "<<ONE\nx\nONE\np";
    char text_b[] = "<<TWO\ny\nTWO\nq";
    test_setup();
    a = buffer_new();
    b = buffer_new();
    cap = srule_new_capture(CAP_RE, sizeof(CAP_RE) - 1, "tag", 3, 0);
    TASK_CHECK(cap);
    TASK_CHECK(buffer_set(a, text_a, sizeof(text_a) - 1) == MLBUF_OK);
    TASK_CHECK(buffer_set(b, text_b, sizeof(text_b) - 1) == MLBUF_OK);
    TASK_CHECK(buffer_add_srule(a, cap) == MLBUF_OK);
    TASK_CHECK(buffer_add_srule(b, cap) == MLBUF_OK);
    LINE_FG(a, 1, 3);
    LINE_FG(a, 3, 0);
    LINE_FG(b, 1, 3);
    LINE_FG(b, 3, 0);
    // Restyling a must not disturb b's capture state
    TASK_CHECK(buffer_apply_styles(a, a->first_line, a->line_count) == MLBUF_OK);
    LINE_FG(b, 1, 3);
    LINE_FG(b, 3, 0);
    TASK_CHECK(test_line(a, 0)->eol_capture_len == 3);
    TASK_CHECK(memcmp(test_line(a, 0)->eol_capture, "ONE", 3) == 0);
    TASK_CHECK(test_line(b, 0)->eol_capture_len == 3);
    TASK_CHECK(memcmp(test_line(b, 0)->eol_capture, "TWO", 3) == 0);
    // Removing the rule from a releases a's state; b keeps its own
    TASK_CHECK(buffer_remove_srule(a, cap) == MLBUF_OK);
    TASK_CHECK(test_line(a, 0)->eol_rule == NULL);
    TASK_CHECK(test_line(a, 0)->eol_capture == NULL);
    LINE_FG(a, 1, 0);
    LINE_FG(b, 1, 3);
    TASK_CHECK(test_line(b, 0)->eol_rule == cap);
    buffer_remove_srule(b, cap);
    buffer_destroy(a);
    buffer_destroy(b);
    srule_destroy(cap);
    return 0;
}

static int case_capture_editor_config(void) {
    // Real editor config: @capture selects new form; \x40 keeps old form;
    // unknown capture name is a config error
    editor_t e;
    char sdef1[] = "capsyn,.*,4,0";
    char rule1[] = "<<(?<tag>[A-Za-z_]+),@tag,3,0";
    char *args1[] = { "mle", "-N", "-H1", "-S", sdef1, "-s", rule1, NULL };
    char text1[] = "<<A\nx\nA\ny";
    char sdef2[] = "escsyn,.*,4,0";
    char rule2[] = "^x$,\\x40end,2,0";
    char *args2[] = { "mle", "-N", "-H1", "-S", sdef2, "-s", rule2, NULL };
    char text2[] = "x\ny\n@end\nz";
    char sdef3[] = "badsyn,.*,4,0";
    char rule3[] = "<<(?<tag>[A-Z]+),@nope,3,0";
    char *args3[] = { "mle", "-N", "-H1", "-S", sdef3, "-s", rule3, NULL };
    test_setup();
    freopen("/dev/null", "r", stdin);
    // @capture form via -s
    memset(&e, 0, sizeof(e));
    TASK_CHECK(editor_init(&e, 7, args1) == MLE_OK);
    TASK_CHECK(bview_set_syntax(e.active_edit, "capsyn") == MLE_OK);
    TASK_CHECK(buffer_set(e.active_edit->buffer, text1, sizeof(text1) - 1) == MLBUF_OK);
    LINE_FG(e.active_edit->buffer, 0, 3);
    LINE_FG(e.active_edit->buffer, 1, 3);
    LINE_FG(e.active_edit->buffer, 2, 3);
    LINE_FG(e.active_edit->buffer, 3, 0);
    editor_deinit(&e);
    pcre2_md = NULL;
    // Old-style end regex literally starting with @ via \x40
    memset(&e, 0, sizeof(e));
    TASK_CHECK(editor_init(&e, 7, args2) == MLE_OK);
    TASK_CHECK(bview_set_syntax(e.active_edit, "escsyn") == MLE_OK);
    TASK_CHECK(buffer_set(e.active_edit->buffer, text2, sizeof(text2) - 1) == MLBUF_OK);
    LINE_FG(e.active_edit->buffer, 0, 2);
    LINE_FG(e.active_edit->buffer, 1, 2);
    LINE_FG(e.active_edit->buffer, 2, 2);
    LINE_FG(e.active_edit->buffer, 3, 0);
    editor_deinit(&e);
    pcre2_md = NULL;
    // Unknown capture name rejected
    memset(&e, 0, sizeof(e));
    TASK_CHECK(editor_init(&e, 7, args3) != MLE_OK);
    editor_deinit(&e);
    pcre2_md = NULL;
    return 0;
}

///////////////////////////////////////////////////////////////////////////////
// incremental group
///////////////////////////////////////////////////////////////////////////////

static int case_incremental_marker_edit_propagates(void) {
    buffer_t *buf;
    srule_t *cap;
    srule_t *rules[1];
    char text[] = "<<ONE\na\nTWO\nb\nONE\nplain\n<<TWO\nc\nTWO\nend";
    test_setup();
    buf = buffer_new();
    cap = srule_new_capture(CAP_RE, sizeof(CAP_RE) - 1, "tag", 3, 0);
    TASK_CHECK(cap);
    rules[0] = cap;
    TASK_CHECK(buffer_set(buf, text, sizeof(text) - 1) == MLBUF_OK);
    TASK_CHECK(buffer_add_srule(buf, cap) == MLBUF_OK);
    VS_FRESH(buf, rules, 1);
    // Corrupt a line inside the old region and one far past it
    test_corrupt_line(buf, 3); // 'b' will become plain after the edit
    test_corrupt_line(buf, 9); // 'end' must remain untouched
    // Change start marker ONE -> TWO; region must now end at line 2 'TWO'
    TASK_CHECK(buffer_delete(buf, 2, 3) == MLBUF_OK);
    TASK_CHECK(buffer_insert(buf, 2, "TWO", 3, NULL) == MLBUF_OK);
    LINE_FG(buf, 0, 3); // <<TWO
    LINE_FG(buf, 1, 3); // a
    LINE_FG(buf, 2, 3); // TWO terminates now
    LINE_FG(buf, 3, 0); // b: old color must be gone (corruption fixed)
    LINE_FG(buf, 4, 0); // ONE plain now
    LINE_FG(buf, 5, 0); // plain
    LINE_FG(buf, 6, 3); // <<TWO reopens
    LINE_FG(buf, 7, 3);
    LINE_FG(buf, 8, 3);
    LINE_FG(buf, 9, 77); // corruption survived: propagation stopped at stable state
    // Force full restyle, then compare against from-scratch
    TASK_CHECK(buffer_apply_styles(buf, buf->first_line, buf->line_count) == MLBUF_OK);
    LINE_FG(buf, 9, 0);
    VS_FRESH(buf, rules, 1);
    // Undo both edits; redo both
    TASK_CHECK(buffer_undo(buf) == MLBUF_OK);
    TASK_CHECK(buffer_undo(buf) == MLBUF_OK);
    VS_FRESH(buf, rules, 1);
    LINE_FG(buf, 3, 3); // 'b' colored again
    LINE_FG(buf, 5, 0);
    TASK_CHECK(buffer_redo(buf) == MLBUF_OK);
    TASK_CHECK(buffer_redo(buf) == MLBUF_OK);
    VS_FRESH(buf, rules, 1);
    LINE_FG(buf, 3, 0);
    buffer_remove_srule(buf, cap);
    buffer_destroy(buf);
    srule_destroy(cap);
    return 0;
}

static int case_incremental_plain_edit_no_propagate(void) {
    buffer_t *buf;
    srule_t *cap;
    srule_t *rules[1];
    char text[] = "<<A\nx\nA\np1\np2\np3";
    test_setup();
    buf = buffer_new();
    cap = srule_new_capture(CAP_RE, sizeof(CAP_RE) - 1, "tag", 3, 0);
    TASK_CHECK(cap);
    rules[0] = cap;
    TASK_CHECK(buffer_set(buf, text, sizeof(text) - 1) == MLBUF_OK);
    TASK_CHECK(buffer_add_srule(buf, cap) == MLBUF_OK);
    VS_FRESH(buf, rules, 1);
    // Corrupt a line after the closed region, then edit a plain line before it
    test_corrupt_line(buf, 5); // 'p3'
    TASK_CHECK(buffer_insert(buf, 8, "!", 1, NULL) == MLBUF_OK); // 'p1' -> '!p1'
    LINE_FG(buf, 3, 0); // edited line restyled, still plain
    LINE_FG(buf, 5, 77); // untouched: eol state did not change
    // Full restyle clears the sentinel
    TASK_CHECK(buffer_apply_styles(buf, buf->first_line, buf->line_count) == MLBUF_OK);
    LINE_FG(buf, 5, 0);
    VS_FRESH(buf, rules, 1);
    // Edit inside the region body: eol state unchanged, later lines untouched
    test_corrupt_line(buf, 4); // 'p2'
    TASK_CHECK(buffer_insert(buf, 4, "z", 1, NULL) == MLBUF_OK); // 'x' -> 'zx'
    LINE_FG(buf, 1, 3); // still body
    LINE_FG(buf, 2, 3); // terminator still colored
    LINE_FG(buf, 4, 77); // untouched
    TASK_CHECK(buffer_apply_styles(buf, buf->first_line, buf->line_count) == MLBUF_OK);
    VS_FRESH(buf, rules, 1);
    buffer_remove_srule(buf, cap);
    buffer_destroy(buf);
    srule_destroy(cap);
    return 0;
}

static int case_incremental_terminator_delete_undo_redo(void) {
    buffer_t *buf;
    srule_t *cap;
    srule_t *rules[1];
    char text[] = "<<A\nx\nA\ny\nz";
    test_setup();
    buf = buffer_new();
    cap = srule_new_capture(CAP_RE, sizeof(CAP_RE) - 1, "tag", 3, 0);
    TASK_CHECK(cap);
    rules[0] = cap;
    TASK_CHECK(buffer_set(buf, text, sizeof(text) - 1) == MLBUF_OK);
    TASK_CHECK(buffer_add_srule(buf, cap) == MLBUF_OK);
    LINE_FG(buf, 0, 3);
    LINE_FG(buf, 1, 3);
    LINE_FG(buf, 2, 3);
    LINE_FG(buf, 3, 0);
    LINE_FG(buf, 4, 0);
    // Delete the terminator line 'A\n' (offset 6, 2 chars): region extends to EOF
    TASK_CHECK(buffer_delete(buf, 6, 2) == MLBUF_OK);
    TASK_CHECK(buf->line_count == 4);
    LINE_FG(buf, 0, 3);
    LINE_FG(buf, 1, 3);
    LINE_FG(buf, 2, 3); // 'y' is body now
    LINE_FG(buf, 3, 3); // 'z' is body now
    VS_FRESH(buf, rules, 1);
    // Undo restores the terminator
    TASK_CHECK(buffer_undo(buf) == MLBUF_OK);
    TASK_CHECK(buf->line_count == 5);
    LINE_FG(buf, 2, 3);
    LINE_FG(buf, 3, 0);
    LINE_FG(buf, 4, 0);
    VS_FRESH(buf, rules, 1);
    // Redo deletes it again
    TASK_CHECK(buffer_redo(buf) == MLBUF_OK);
    LINE_FG(buf, 2, 3);
    LINE_FG(buf, 3, 3);
    VS_FRESH(buf, rules, 1);
    buffer_remove_srule(buf, cap);
    buffer_destroy(buf);
    srule_destroy(cap);
    return 0;
}

static int case_incremental_split_join_lines(void) {
    buffer_t *buf;
    srule_t *cap;
    srule_t *rules[1];
    char text[] = "<<A\nx\nAB\ny";
    test_setup();
    buf = buffer_new();
    cap = srule_new_capture(CAP_RE, sizeof(CAP_RE) - 1, "tag", 3, 0);
    TASK_CHECK(cap);
    rules[0] = cap;
    TASK_CHECK(buffer_set(buf, text, sizeof(text) - 1) == MLBUF_OK);
    TASK_CHECK(buffer_add_srule(buf, cap) == MLBUF_OK);
    // 'AB' is not the terminator; region runs to EOF
    LINE_FG(buf, 0, 3);
    LINE_FG(buf, 1, 3);
    LINE_FG(buf, 2, 3);
    LINE_FG(buf, 3, 3);
    VS_FRESH(buf, rules, 1);
    // Split 'AB' into 'A' + 'B': line 2 becomes the terminator
    TASK_CHECK(buffer_insert(buf, 7, "\n", 1, NULL) == MLBUF_OK);
    TASK_CHECK(buf->line_count == 5);
    LINE_FG(buf, 0, 3);
    LINE_FG(buf, 1, 3);
    LINE_FG(buf, 2, 3); // 'A' terminates
    LINE_FG(buf, 3, 0); // 'B'
    LINE_FG(buf, 4, 0); // 'y'
    VS_FRESH(buf, rules, 1);
    // Undo joins the lines again; region extends to EOF
    TASK_CHECK(buffer_undo(buf) == MLBUF_OK);
    TASK_CHECK(buf->line_count == 4);
    LINE_FG(buf, 2, 3);
    LINE_FG(buf, 3, 3);
    VS_FRESH(buf, rules, 1);
    // Delete the newline again (join) via redo
    TASK_CHECK(buffer_redo(buf) == MLBUF_OK);
    LINE_FG(buf, 2, 3);
    LINE_FG(buf, 3, 0);
    VS_FRESH(buf, rules, 1);
    buffer_remove_srule(buf, cap);
    buffer_destroy(buf);
    srule_destroy(cap);
    return 0;
}

static int cb_count;
static void test_callback(buffer_t *buffer, baction_t *action, void *udata) {
    (void)udata;
    if (buffer && action) cb_count++;
}

static int case_incremental_cross_line_edit(void) {
    buffer_t *buf;
    srule_t *cap;
    srule_t *rules[1];
    char text[] = "<<A\nx\nA\nmid\n<<B\ny\nB\nz";
    test_setup();
    buf = buffer_new();
    cap = srule_new_capture(CAP_RE, sizeof(CAP_RE) - 1, "tag", 3, 0);
    TASK_CHECK(cap);
    rules[0] = cap;
    TASK_CHECK(buffer_set(buf, text, sizeof(text) - 1) == MLBUF_OK);
    TASK_CHECK(buffer_add_srule(buf, cap) == MLBUF_OK);
    LINE_FG(buf, 0, 3);
    LINE_FG(buf, 3, 0);
    LINE_FG(buf, 4, 3);
    LINE_FG(buf, 7, 0);
    VS_FRESH(buf, rules, 1);
    // Notifications still fire for normal edits
    cb_count = 0;
    TASK_CHECK(buffer_set_callback(buf, test_callback, NULL) == MLBUF_OK);
    // Delete across lines: from 'x' (offset 4) thru 'y\n' (14 chars)
    TASK_CHECK(buffer_delete(buf, 4, 14) == MLBUF_OK);
    TASK_CHECK(cb_count == 1);
    // Text is now '<<A\nB\nz'; 'B' is not the marker, region runs to EOF
    TASK_CHECK(buf->line_count == 3);
    LINE_FG(buf, 0, 3);
    LINE_FG(buf, 1, 3);
    LINE_FG(buf, 2, 3);
    VS_FRESH(buf, rules, 1);
    // Undo restores everything
    TASK_CHECK(buffer_undo(buf) == MLBUF_OK);
    TASK_CHECK(buf->line_count == 8);
    LINE_FG(buf, 0, 3);
    LINE_FG(buf, 2, 3);
    LINE_FG(buf, 3, 0);
    LINE_FG(buf, 4, 3);
    LINE_FG(buf, 6, 3);
    LINE_FG(buf, 7, 0);
    VS_FRESH(buf, rules, 1);
    // Insert a fresh region at the top
    TASK_CHECK(buffer_insert(buf, 0, "<<C\nq\nC\n", 8, NULL) == MLBUF_OK);
    LINE_FG(buf, 0, 3);
    LINE_FG(buf, 1, 3);
    LINE_FG(buf, 2, 3);
    LINE_FG(buf, 3, 3); // old <<A region follows
    VS_FRESH(buf, rules, 1);
    TASK_CHECK(buffer_undo(buf) == MLBUF_OK);
    VS_FRESH(buf, rules, 1);
    buffer_remove_srule(buf, cap);
    buffer_destroy(buf);
    srule_destroy(cap);
    return 0;
}

///////////////////////////////////////////////////////////////////////////////
// views group
///////////////////////////////////////////////////////////////////////////////

static int case_views_shared_syntax_two_bviews(void) {
    editor_t e;
    bview_t *bv1, *bv2;
    char sdef[] = "capsyn,.*,4,0";
    char rule[] = "<<(?<tag>[A-Za-z_]+),@tag,3,0";
    char *args[] = { "mle", "-N", "-H1", "-S", sdef, "-s", rule, NULL };
    char text1[] = "<<ONE\nx\nONE\np";
    char text2[] = "<<TWO\ny\nTWO\nq";
    test_setup();
    freopen("/dev/null", "r", stdin);
    memset(&e, 0, sizeof(e));
    TASK_CHECK(editor_init(&e, 7, args) == MLE_OK);
    // First bview with marker ONE
    bv1 = e.active_edit;
    TASK_CHECK(bview_set_syntax(bv1, "capsyn") == MLE_OK);
    TASK_CHECK(buffer_set(bv1->buffer, text1, sizeof(text1) - 1) == MLBUF_OK);
    // Second real bview sharing the same syntax (same srule objects)
    bv2 = NULL;
    TASK_CHECK(editor_open_bview(&e, NULL, MLE_BVIEW_TYPE_EDIT, NULL, 0, 1, 0, 0, NULL, &bv2) == MLE_OK);
    TASK_CHECK(bv2 && bv2 != bv1);
    TASK_CHECK(bview_set_syntax(bv2, "capsyn") == MLE_OK);
    TASK_CHECK(buffer_set(bv2->buffer, text2, sizeof(text2) - 1) == MLBUF_OK);
    // Both regions colored independently
    LINE_FG(bv1->buffer, 1, 3);
    LINE_FG(bv1->buffer, 3, 0);
    LINE_FG(bv2->buffer, 1, 3);
    LINE_FG(bv2->buffer, 3, 0);
    TASK_CHECK(test_line(bv1->buffer, 0)->eol_capture_len == 3);
    TASK_CHECK(memcmp(test_line(bv1->buffer, 0)->eol_capture, "ONE", 3) == 0);
    TASK_CHECK(test_line(bv2->buffer, 0)->eol_capture_len == 3);
    TASK_CHECK(memcmp(test_line(bv2->buffer, 0)->eol_capture, "TWO", 3) == 0);
    // Change bv1's marker to TWO: bv1's region now runs to EOF; bv2 unaffected
    TASK_CHECK(buffer_delete(bv1->buffer, 2, 3) == MLBUF_OK);
    TASK_CHECK(buffer_insert(bv1->buffer, 2, "TWO", 3, NULL) == MLBUF_OK);
    LINE_FG(bv1->buffer, 0, 3);
    LINE_FG(bv1->buffer, 1, 3);
    LINE_FG(bv1->buffer, 2, 3); // 'ONE' is body now
    LINE_FG(bv1->buffer, 3, 3); // 'p' is body now
    LINE_FG(bv2->buffer, 1, 3);
    LINE_FG(bv2->buffer, 2, 3);
    LINE_FG(bv2->buffer, 3, 0); // bv2 still ends at its own TWO
    // Unset syntax on bv1: region state released
    bview_set_syntax(bv1, NULL);
    TASK_CHECK(test_line(bv1->buffer, 0)->eol_rule == NULL);
    TASK_CHECK(test_line(bv1->buffer, 0)->eol_capture == NULL);
    TASK_CHECK(test_line(bv1->buffer, 1)->eol_rule == NULL);
    TASK_CHECK(test_line(bv1->buffer, 1)->eol_capture == NULL);
    LINE_FG(bv1->buffer, 0, 0);
    LINE_FG(bv1->buffer, 1, 0);
    // bv2 keeps its own state
    LINE_FG(bv2->buffer, 1, 3);
    LINE_FG(bv2->buffer, 3, 0);
    TASK_CHECK(test_line(bv2->buffer, 0)->eol_rule != NULL);
    // Re-set syntax on bv1: state rebuilt from current text
    TASK_CHECK(bview_set_syntax(bv1, "capsyn") == MLE_OK);
    LINE_FG(bv1->buffer, 0, 3);
    LINE_FG(bv1->buffer, 1, 3);
    LINE_FG(bv1->buffer, 2, 3);
    LINE_FG(bv1->buffer, 3, 3);
    TASK_CHECK(test_line(bv1->buffer, 0)->eol_capture_len == 3);
    TASK_CHECK(memcmp(test_line(bv1->buffer, 0)->eol_capture, "TWO", 3) == 0);
    // bv2 still independent
    LINE_FG(bv2->buffer, 1, 3);
    LINE_FG(bv2->buffer, 3, 0);
    editor_deinit(&e);
    pcre2_md = NULL;
    return 0;
}

// Terminal test doubles. termbox's init path requires a tty (isatty, ioctl
// TIOCGWINSZ, tcgetattr/tcsetattr), but no tty device is available here, so a
// plain pipe fd poses as the terminal instead. The linker resolves these
// references from the editor/termbox objects to these definitions.
static int test_tty_fd = -1;

int isatty(int fd) {
    return fd == test_tty_fd ? 1 : 0;
}

int ioctl(int fd, unsigned long request, ...) {
    va_list ap;
    if (fd == test_tty_fd && request == TIOCGWINSZ) {
        struct winsize *ws;
        va_start(ap, request);
        ws = va_arg(ap, struct winsize *);
        va_end(ap);
        memset(ws, 0, sizeof(*ws));
        ws->ws_col = 80;
        ws->ws_row = 24;
        return 0;
    }
    errno = ENOTTY;
    return -1;
}

int tcgetattr(int fd, struct termios *tios) {
    if (fd == test_tty_fd) {
        memset(tios, 0, sizeof(*tios));
        return 0;
    }
    errno = ENOTTY;
    return -1;
}

int tcsetattr(int fd, int action, const struct termios *tios) {
    (void)action;
    (void)tios;
    if (fd == test_tty_fd) return 0;
    errno = ENOTTY;
    return -1;
}

static int case_views_editor_draw_cells(void) {
    editor_t e;
    bview_t *bv;
    int fds[2], x0, y0, rc;
    struct tb_cell *cell;
    char sdef[] = "capsyn,.*,4,0";
    char rule[] = "<<(?<tag>[A-Za-z_]+),@tag,3,0";
    char *args[] = { "mle", "-N", "-H1", "-S", sdef, "-s", rule, NULL };
    char text[] = "<<ONE\na\nTWO\nb\nONE\nplain";
    test_setup();
    freopen("/dev/null", "r", stdin);
    memset(&e, 0, sizeof(e));
    TASK_CHECK(editor_init(&e, 7, args) == MLE_OK);
    bv = e.active_edit;
    TASK_CHECK(bview_set_syntax(bv, "capsyn") == MLE_OK);
    TASK_CHECK(buffer_set(bv->buffer, text, sizeof(text) - 1) == MLBUF_OK);
    // Init termbox on a pipe posing as the terminal and draw the bview
    TASK_CHECK(pipe(fds) == 0);
    test_tty_fd = fds[0];
    TASK_CHECK(tb_init_rwfd(fds[0], fds[1]) == TB_OK);
    e.w = 80;
    e.h = 24;
    TASK_CHECK(bview_resize(e.active_edit_root, 0, 0, 80, 22) == MLE_OK);
    TASK_CHECK(bview_draw(e.active_edit_root) == MLE_OK);
    x0 = bv->rect_buffer.x;
    y0 = bv->rect_buffer.y;
    TASK_CHECK(x0 > 0 && y0 > 0);
    // Line 0 '<<ONE' colored fg 3
    rc = tb_get_cell(x0 + 0, y0 + 0, 1, &cell);
    TASK_CHECK(rc == TB_OK && cell->ch == '<' && cell->fg == 3);
    rc = tb_get_cell(x0 + 4, y0 + 0, 1, &cell);
    TASK_CHECK(rc == TB_OK && cell->ch == 'E' && cell->fg == 3);
    // Line 1 'a' (body) colored
    rc = tb_get_cell(x0 + 0, y0 + 1, 1, &cell);
    TASK_CHECK(rc == TB_OK && cell->ch == 'a' && cell->fg == 3);
    // Line 2 'TWO' (body, not terminator) colored
    rc = tb_get_cell(x0 + 0, y0 + 2, 1, &cell);
    TASK_CHECK(rc == TB_OK && cell->ch == 'T' && cell->fg == 3);
    // Line 3 'b' colored
    rc = tb_get_cell(x0 + 0, y0 + 3, 1, &cell);
    TASK_CHECK(rc == TB_OK && cell->ch == 'b' && cell->fg == 3);
    // Line 4 'ONE' (terminator) colored
    rc = tb_get_cell(x0 + 0, y0 + 4, 1, &cell);
    TASK_CHECK(rc == TB_OK && cell->ch == 'O' && cell->fg == 3);
    // Line 5 'plain' not colored
    rc = tb_get_cell(x0 + 0, y0 + 5, 1, &cell);
    TASK_CHECK(rc == TB_OK && cell->ch == 'p' && cell->fg == 0);
    rc = tb_get_cell(x0 + 4, y0 + 5, 1, &cell);
    TASK_CHECK(rc == TB_OK && cell->ch == 'n' && cell->fg == 0);
    // Edit marker ONE -> TWO and redraw: colors follow the new terminator
    TASK_CHECK(buffer_delete(bv->buffer, 2, 3) == MLBUF_OK);
    TASK_CHECK(buffer_insert(bv->buffer, 2, "TWO", 3, NULL) == MLBUF_OK);
    TASK_CHECK(bview_draw(e.active_edit_root) == MLE_OK);
    rc = tb_get_cell(x0 + 0, y0 + 2, 1, &cell); // 'TWO' now terminator
    TASK_CHECK(rc == TB_OK && cell->ch == 'T' && cell->fg == 3);
    rc = tb_get_cell(x0 + 0, y0 + 3, 1, &cell); // 'b' now plain
    TASK_CHECK(rc == TB_OK && cell->ch == 'b' && cell->fg == 0);
    rc = tb_get_cell(x0 + 0, y0 + 4, 1, &cell); // 'ONE' now plain
    TASK_CHECK(rc == TB_OK && cell->ch == 'O' && cell->fg == 0);
    tb_shutdown();
    test_tty_fd = -1;
    close(fds[0]);
    close(fds[1]);
    editor_deinit(&e);
    pcre2_md = NULL;
    return 0;
}

///////////////////////////////////////////////////////////////////////////////

const struct task_case task_cases[] = {
    { "capture", "constructor", case_capture_constructor },
    { "capture", "fixed_rules_still_work", case_capture_fixed_rules_still_work },
    { "capture", "literal_example", case_capture_literal_example },
    { "capture", "literal_metachar_utf8", case_capture_literal_metachar_utf8 },
    { "capture", "invalid_capture_no_region", case_capture_invalid_capture_no_region },
    { "capture", "shape_of_region", case_capture_shape_of_region },
    { "capture", "shared_rule_two_buffers", case_capture_shared_rule_two_buffers },
    { "capture", "editor_config", case_capture_editor_config },
    { "incremental", "marker_edit_propagates", case_incremental_marker_edit_propagates },
    { "incremental", "plain_edit_no_propagate", case_incremental_plain_edit_no_propagate },
    { "incremental", "terminator_delete_undo_redo", case_incremental_terminator_delete_undo_redo },
    { "incremental", "split_join_lines", case_incremental_split_join_lines },
    { "incremental", "cross_line_edit", case_incremental_cross_line_edit },
    { "views", "shared_syntax_two_bviews", case_views_shared_syntax_two_bviews },
    { "views", "editor_draw_cells", case_views_editor_draw_cells },
};
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
