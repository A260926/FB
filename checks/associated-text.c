/*
 * Task checks for full Kitty keyboard-protocol associated-text delivery.
 *
 * The cases below drive the real chain:
 *   pipe/terminal input buffer -> term_read_key_event() (fragmented and
 *   coalesced reads) -> handle_key_event() mode dispatch -> normal
 *   buffer / command line / search box -> selection replacement, undo
 *   and macro record/replay.
 *
 * They are registered through task_support/check.h task_cases[] into the
 * text_delivery, command_routing and history_macro groups consumed by
 * task_support/driver.c and task_support/run.sh.
 */

#include "task_support/check.h"

#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "block.h"
#include "change.h"
#include "command/macro.h"
#include "completion.h"
#include "editor.h"
#include "mode.h"
#include "terminal/feature.h"
#include "terminal/input.h"
#include "terminal/parse.h"
#include "terminal/terminal.h"
#include "util/ptr-array.h"
#include "util/string.h"
#include "util/xmalloc.h"

// ---- Protocol packets used by the cases ---------------------------------

// ESC[97;1;233u: key 'a' (97), no modifiers, associated text U+00E9 (é)
#define PKT_E "\033[97;1;233u"
// ESC[0;1;101:769u: no physical key, text = 'e' + U+0301 (combining acute)
#define PKT_COMB "\033[0;1;101:769u"
// ESC[0;1;20013:25991u: no physical key, text = U+4E2D U+6587 ("中文")
#define PKT_CN "\033[0;1;20013:25991u"

// Ctrl+a (key channel MOD_CTRL|'a') carrying associated text é
#define PKT_CTRL_A_TEXT "\033[97;5;233u"
// Alt/Meta+a carrying é (modifiers field 3 == mask 2 + 1)
#define PKT_META_A_TEXT "\033[97;3;233u"
// Super+h carrying é (modifiers field 9 == mask 8 + 1)
#define PKT_SUPER_H_TEXT "\033[104;9;233u"
// Shift+a with associated text 'A' (modifiers field 2 == mask 1 + 1)
#define PKT_SHIFT_A_TEXT "\033[97;2;65u"
// Key release (event-type 3) of the é packet
#define PKT_RELEASE_E "\033[97;1:3;233u"
// Key repeat (event-type 2) of the é packet; handled as a new submission
#define PKT_REPEAT_E "\033[97;1:2;233u"

#define TEXT_E "\xc3\xa9"                 // U+00E9, 2 bytes
#define TEXT_COMB "e\xcc\x81"             // e + U+0301, 3 bytes
#define TEXT_CN "\xe4\xb8\xad\xe6\x96\x87" // 中文, 6 bytes

// ---- Editor setup --------------------------------------------------------

static char g_tmp_base[PATH_MAX];

static void setup_tmp_base(void)
{
    const char *t = getenv("TMPDIR");
    if (!t || !*t) {
        t = "/tmp";
    }
    snprintf(g_tmp_base, sizeof(g_tmp_base), "%s/dte-associated-text-XXXXXX", t);
    if (mkdtemp(g_tmp_base) == NULL) {
        fprintf(stderr, "mkdtemp(%s): %s\n", g_tmp_base, strerror(errno));
        exit(2);
    }
}

// Build a fully wired headless EditorState with the built-in default
// configuration (so real bindings exist) and a Kitty-feature terminal.
static EditorState *new_editor(void)
{
    static bool base_done;
    if (!base_done) {
        setup_tmp_base();
        base_done = true;
    }

    char home[PATH_MAX];
    char dte_home[PATH_MAX];
    snprintf(home, sizeof(home), "%s/home-%ld", g_tmp_base, (long)getpid());
    snprintf(dte_home, sizeof(dte_home), "%s/dte-home-%ld", g_tmp_base, (long)getpid());
    if (mkdir(home, 0755) != 0 && errno != EEXIST) {
        fprintf(stderr, "mkdir %s: %s\n", home, strerror(errno));
        exit(2);
    }
    if (mkdir(dte_home, 0755) != 0 && errno != EEXIST) {
        fprintf(stderr, "mkdir %s: %s\n", dte_home, strerror(errno));
        exit(2);
    }

    setenv("HOME", home, 1);
    setenv("DTE_HOME", dte_home, 1);
    setenv("XDG_RUNTIME_DIR", dte_home, 1);
    setenv("LC_ALL", "C.UTF-8", 1);
    unsetenv("TERM");
    unsetenv("COLORTERM");

    EditorState *e = init_editor_state(home, dte_home);
    if (!e) {
        fprintf(stderr, "init_editor_state failed\n");
        exit(2);
    }
    e->options.lock_files = false;

    // Load the embedded built-in rc + binding/default, exactly like the
    // unit test harness's init_headless_mode().
    exec_rc_files(e, NULL, false, false);

    e->window = new_window(e);
    e->root_frame = new_root_frame(e->window);
    set_view(window_open_empty_buffer(e->window));

    term_init(&e->terminal, "xterm-kitty", NULL);
    assert(e->terminal.features & TFLAG_KITTY_KEYBOARD);
    return e;
}

// Concatenate all blocks of the current buffer (block data covers the
// complete file contents, including terminating newlines).
static String buffer_contents(const EditorState *e)
{
    String s = string_new(256);
    Block *blk;
    block_for_each(blk, &e->buffer->blocks) {
        string_append_buf(&s, blk->data, blk->size);
    }
    return s;
}

static int buffer_equals(const EditorState *e, const char *expected, size_t len)
{
    String s = buffer_contents(e);
    int ok = (s.len == len && memcmp(s.buffer, expected, len) == 0);
    if (!ok) {
        fprintf(stderr, "buffer contents mismatch: got %zu bytes:", s.len);
        for (size_t i = 0; i < s.len && i < 80; i++) {
            fprintf(stderr, " %02x", (unsigned char)s.buffer[i]);
        }
        fprintf(stderr, "\n  expected %zu bytes:", len);
        for (size_t i = 0; i < len && i < 80; i++) {
            fprintf(stderr, " %02x", (unsigned char)expected[i]);
        }
        fprintf(stderr, "\n");
    }
    string_free(&s);
    return ok;
}

static int buffer_contains(const EditorState *e, const char *needle, size_t nlen)
{
    String s = buffer_contents(e);
    int found = (s.len >= nlen && memmem(s.buffer, s.len, needle, nlen) != NULL);
    string_free(&s);
    return found;
}

static size_t buffer_count(const EditorState *e, const char *needle, size_t nlen)
{
    String s = buffer_contents(e);
    size_t count = 0;
    const char *p = s.buffer;
    size_t left = s.len;
    while (left >= nlen) {
        const void *hit = memmem(p, left, needle, nlen);
        if (!hit) {
            break;
        }
        count++;
        size_t off = (const char *)hit - p + nlen;
        p += off;
        left -= off;
    }
    string_free(&s);
    return count;
}

// ---- Pipe input with optional fragmentation -----------------------------

struct chunk_writer {
    int fd;
    const char *data;
    size_t len;
    size_t chunk;   // If > 0, write in pieces of this many bytes
    unsigned delay_us;
};

static void *chunk_writer_main(void *arg)
{
    struct chunk_writer *w = arg;
    size_t off = 0;
    while (off < w->len) {
        size_t n = w->chunk ? (w->chunk < w->len - off ? w->chunk : w->len - off)
                           : (w->len - off);
        ssize_t rc = write(w->fd, w->data + off, n);
        if (rc <= 0) {
            return NULL;
        }
        off += (size_t)rc;
        if (w->chunk && off < w->len) {
            usleep(w->delay_us);
        }
    }
    return NULL;
}

typedef struct {
    int rd;
    int wr;
    int saved_stdin;
    pthread_t thread;
    struct chunk_writer writer;
    bool threaded;
} PipeFeed;

static int pipe_feed_start(PipeFeed *pf, const char *blob, size_t len, size_t chunk, unsigned delay_us)
{
    int p[2];
    if (pipe(p) != 0) {
        fprintf(stderr, "pipe: %s\n", strerror(errno));
        return -1;
    }
    pf->rd = p[0];
    pf->wr = p[1];
    pf->saved_stdin = dup(STDIN_FILENO);
    if (pf->saved_stdin < 0) {
        close(p[0]);
        close(p[1]);
        return -1;
    }
    if (dup2(p[0], STDIN_FILENO) < 0) {
        fprintf(stderr, "dup2: %s\n", strerror(errno));
        close(p[0]);
        close(p[1]);
        close(pf->saved_stdin);
        return -1;
    }

    pf->writer = (struct chunk_writer) {
        .fd = p[1],
        .data = blob,
        .len = len,
        .chunk = chunk,
        .delay_us = delay_us,
    };
    pf->threaded = false;

    if (chunk > 0) {
        if (pthread_create(&pf->thread, NULL, chunk_writer_main, &pf->writer) == 0) {
            pf->threaded = true;
            return 0;
        }
        // Fall through to a synchronous write if thread creation fails.
    }

    size_t off = 0;
    while (off < len) {
        ssize_t rc = write(p[1], blob + off, len - off);
        if (rc <= 0) {
            fprintf(stderr, "write pipe: %s\n", strerror(errno));
            return -1;
        }
        off += (size_t)rc;
    }
    return 0;
}

static void pipe_feed_finish(PipeFeed *pf)
{
    if (pf->threaded) {
        pthread_join(pf->thread, NULL);
    }
    close(pf->wr);
    close(pf->rd);
    if (dup2(pf->saved_stdin, STDIN_FILENO) < 0) {
        fprintf(stderr, "restore stdin: %s\n", strerror(errno));
    }
    close(pf->saved_stdin);
}

// Mirror the main loop's event handling (editor.c main_loop()).
static void dispatch_event(EditorState *e, const KeyEvent *ev)
{
    if (ev->release || key_event_is_empty(ev)) {
        return;
    }
    if (ev->key == KEYCODE_REDRAW) {
        e->screen_update |= UPDATE_ALL_WINDOWS;
        return;
    }
    clear_error(&e->err);
    handle_key_event(e, ev);
}

// Start a pipe carrying `blob`, read exactly `nevents` events through the
// real term_read_key_event() chain and dispatch each one.
static int feed_blob(
    EditorState *e,
    const char *blob,
    size_t len,
    size_t chunk,
    unsigned delay_us,
    KeyEvent *events,
    size_t nevents
) {
    PipeFeed pf;
    if (pipe_feed_start(&pf, blob, len, chunk, delay_us) != 0) {
        return -1;
    }
    for (size_t i = 0; i < nevents; i++) {
        events[i] = term_read_key_event(&e->terminal, 100);
        dispatch_event(e, &events[i]);
    }
    pipe_feed_finish(&pf);
    return 0;
}

static int run_command(EditorState *e, const char *cmd)
{
    return handle_normal_command(e, cmd, false);
}

// Select byte range [so, eo) as a character selection (with the
// select-cursor-char extension disabled so the range is exact).
static void set_char_selection(EditorState *e, size_t so, size_t eo)
{
    e->options.select_cursor_char = false;
    block_iter_goto_offset(&e->view->cursor, (ssize_t)eo);
    e->view->sel_so = (ssize_t)so;
    e->view->sel_eo = SEL_EO_RECALC;
    e->view->selection = SELECT_CHARS;
    block_iter_goto_offset(&e->view->cursor, (ssize_t)eo);
}

// ---- Group: text_delivery ------------------------------------------------

// The three canonical protocol examples: é, e+U+0301 and 中文, all
// arriving coalesced in one pipe write (a "连包").
static int case_text_canonical(void)
{
    EditorState *e = new_editor();
    const char blob[] = PKT_E PKT_COMB PKT_CN;
    KeyEvent ev[3];

    TASK_CHECK(feed_blob(e, blob, sizeof(blob) - 1, 0, 0, ev, 3) == 0);

    TASK_CHECK(ev[0].key == 'a');
    TASK_CHECK(ev[0].text_len == 2);
    TASK_CHECK(memcmp(ev[0].text, TEXT_E, 2) == 0);
    TASK_CHECK(ev[0].nscalars == 1);

    TASK_CHECK(ev[1].key == KEY_NONE); // First field 0: no physical key
    TASK_CHECK(ev[1].text_len == 3);
    TASK_CHECK(memcmp(ev[1].text, TEXT_COMB, 3) == 0);
    TASK_CHECK(ev[1].nscalars == 2);

    TASK_CHECK(ev[2].key == KEY_NONE);
    TASK_CHECK(ev[2].text_len == 6);
    TASK_CHECK(memcmp(ev[2].text, TEXT_CN, 6) == 0);
    TASK_CHECK(ev[2].nscalars == 2);

    TASK_CHECK(buffer_equals(e, TEXT_E TEXT_COMB TEXT_CN "\n", 12));
    return 0;
}

// A packet split into 2-byte writes over a real pipe is reassembled by
// the partial-read loop; truncated prefixes parse as PARTIAL_MATCH and
// coalesced adjacent packets keep their own text boundaries.
static int case_text_fragmented_boundaries(void)
{
    EditorState *e = new_editor();

    // (a) Fragmented delivery through the real read chain.
    KeyEvent ev;
    PipeFeed pf;
    TASK_CHECK(pipe_feed_start(&pf, PKT_CN, sizeof(PKT_CN) - 1, 2, 2000) == 0);
    ev = term_read_key_event(&e->terminal, 100);
    pipe_feed_finish(&pf);
    TASK_CHECK(ev.release == false);
    TASK_CHECK(ev.text_len == 6);
    TASK_CHECK(memcmp(ev.text, TEXT_CN, 6) == 0);
    dispatch_event(e, &ev);
    TASK_CHECK(buffer_equals(e, TEXT_CN "\n", 7));

    // (b) Every prefix shorter than the full packet is a partial match
    //     and yields no event data.
    size_t plen = sizeof(PKT_CN) - 1;
    for (size_t n = 1; n < plen; n++) {
        KeyEvent part;
        memset(&part, 0, sizeof(part));
        ssize_t rc = term_parse_key_event(PKT_CN, n, &part);
        TASK_CHECK(rc == TPARSE_PARTIAL_MATCH);
        TASK_CHECK(part.text_len == 0);
    }

    // (c) Two coalesced packets in one buffer parse independently and
    //     the second cannot pick up the first packet's text.
    char combo[256];
    size_t clen = (size_t)snprintf(combo, sizeof(combo), "%s%s", PKT_E, PKT_CN);
    KeyEvent first, second;
    memset(&first, 0, sizeof(first));
    memset(&second, 0, sizeof(second));
    ssize_t r1 = term_parse_key_event(combo, clen, &first);
    TASK_CHECK(r1 == (ssize_t)strlen(PKT_E));
    TASK_CHECK(first.text_len == 2 && memcmp(first.text, TEXT_E, 2) == 0);
    ssize_t r2 = term_parse_key_event(combo + r1, clen - (size_t)r1, &second);
    TASK_CHECK(r2 == (ssize_t)strlen(PKT_CN));
    TASK_CHECK(second.text_len == 6 && memcmp(second.text, TEXT_CN, 6) == 0);
    return 0;
}

// One packet replaces the current character selection as a single undo
// unit; two separately submitted packets are separately undoable.
static int case_text_selection_and_undo(void)
{
    EditorState *e = new_editor();
    TASK_CHECK(run_command(e, "insert -m abcdef"));
    TASK_CHECK(buffer_equals(e, "abcdef\n", 7));

    // Select "cde" (byte offsets 2..5) and submit 中文: it replaces
    // the selection in one commit/undo unit.
    set_char_selection(e, 2, 5);
    KeyEvent cn;
    TASK_CHECK(feed_blob(e, PKT_CN, sizeof(PKT_CN) - 1, 0, 0, &cn, 1) == 0);
    TASK_CHECK(e->view->selection == SELECT_NONE);
    TASK_CHECK(buffer_equals(e, "ab" TEXT_CN "f\n", 10));

    TASK_CHECK(undo(e->view, &e->err));
    TASK_CHECK(buffer_equals(e, "abcdef\n", 7));

    // Two separate packets at the cursor (offset 2 after undo): each
    // is its own undo unit.
    const char blob[] = PKT_E PKT_COMB;
    KeyEvent ev[2];
    TASK_CHECK(feed_blob(e, blob, sizeof(blob) - 1, 0, 0, ev, 2) == 0);
    TASK_CHECK(buffer_equals(e, "ab" TEXT_E TEXT_COMB "cdef\n", 12));

    TASK_CHECK(undo(e->view, &e->err)); // Undo the combining packet
    TASK_CHECK(buffer_equals(e, "ab" TEXT_E "cdef\n", 9));

    TASK_CHECK(undo(e->view, &e->err)); // Undo the é packet
    TASK_CHECK(buffer_equals(e, "abcdef\n", 7));
    return 0;
}

// Command line and search box both receive the whole UTF-8 string at
// UTF-8 byte cursor positions, with completion/history-search state
// cleared.
static int case_text_cmdline_and_search(void)
{
    EditorState *e = new_editor();
    CommandLine *c = &e->cmdline;

    TASK_CHECK(run_command(e, "mode command"));
    TASK_CHECK(e->mode == e->command_mode);

    // Simulate stale completion and history-search state.
    c->completion.orig = xstrdup("stale-completion");
    c->search_pos = (const HistoryEntry *)(uintptr_t)0x1;

    const char cmd_blob[] = PKT_E PKT_CN;
    KeyEvent ev[2];
    TASK_CHECK(feed_blob(e, cmd_blob, sizeof(cmd_blob) - 1, 0, 0, ev, 2) == 0);

    TASK_CHECK(c->buf.len == 8); // é (2) + 中文 (6)
    TASK_CHECK(c->pos == 8);     // Cursor advanced by UTF-8 bytes
    TASK_CHECK(memcmp(c->buf.buffer, TEXT_E TEXT_CN, 8) == 0);
    TASK_CHECK(c->search_pos == NULL);
    TASK_CHECK(c->completion.orig == NULL); // Completion state reset

    // Switch to search mode and submit the combining packet.
    TASK_CHECK(run_command(e, "mode search"));
    TASK_CHECK(e->mode == e->search_mode);
    c->search_pos = (const HistoryEntry *)(uintptr_t)0x1;

    KeyEvent comb;
    TASK_CHECK(feed_blob(e, PKT_COMB, sizeof(PKT_COMB) - 1, 0, 0, &comb, 1) == 0);

    TASK_CHECK(c->buf.len == 11); // 8 + e+U+0301 (3)
    TASK_CHECK(c->pos == 11);
    TASK_CHECK(memcmp(c->buf.buffer + 8, TEXT_COMB, 3) == 0);
    TASK_CHECK(c->search_pos == NULL);
    return 0;
}

// Malformed packets (overlong text, invalid scalars, C0/C1 controls,
// empty sub-fields) are dropped as a whole; a valid packet afterwards
// is still delivered and no half text remains.
static int case_text_invalid_dropped(void)
{
    EditorState *e = new_editor();

    char over32[1024];
    int n = snprintf(over32, sizeof(over32), "\033[0;1;");
    for (unsigned int i = 0; i < 33; i++) {
        n += snprintf(over32 + n, sizeof(over32) - (size_t)n, "%s20013", i ? ":" : "");
    }
    n += snprintf(over32 + n, sizeof(over32) - (size_t)n, "u");
    size_t over32_len = (size_t)n;

    const char *bad_packets[] = {
        over32,                                  // 33 scalars (limit is 32)
        "\033[0;1;1114112u",                     // > U+10FFFF
        "\033[0;1;55296u",                        // Surrogate U+D800
        "\033[0;1;0u",                           // C0 control (NUL)
        "\033[0;1;9u",                           // C0 control (TAB)
        "\033[0;1;128u",                         // C1 control (0x80)
        "\033[0;1;159u",                         // C1 control (0x9F)
        "\033[0;1;101::769u",                    // Empty middle sub-field
        "\033[0;1;101:u",                        // Trailing empty sub-field
        "\033[0;1;:769u",                        // Leading empty sub-field
        "\033[97;5:4u",                          // Unknown event type 4
    };
    enum { NR_BAD = (int)ARRAYLEN(bad_packets) };

    PipeFeed pf;
    // Concatenate all bad packets into one pipe blob.
    size_t total = 0;
    for (int i = 0; i < NR_BAD; i++) {
        total += strlen(bad_packets[i]);
    }
    char *blob = xmalloc(total + 1);
    size_t off = 0;
    for (int i = 0; i < NR_BAD; i++) {
        size_t l = strlen(bad_packets[i]);
        memcpy(blob + off, bad_packets[i], l);
        off += l;
    }
    blob[off] = '\0';

    TASK_CHECK(pipe_feed_start(&pf, blob, total, 0, 0) == 0);
    for (int i = 0; i < NR_BAD; i++) {
        KeyEvent ev = term_read_key_event(&e->terminal, 100);
        TASK_CHECK(ev.key == KEY_NONE);
        TASK_CHECK(ev.text_len == 0);
        TASK_CHECK(ev.release == false);
        dispatch_event(e, &ev); // Must be a no-op
    }
    pipe_feed_finish(&pf);
    free(blob);

    TASK_CHECK(buffer_equals(e, "", 0));

    // A valid packet after the bad batch is delivered normally.
    KeyEvent ok;
    TASK_CHECK(feed_blob(e, PKT_E, sizeof(PKT_E) - 1, 0, 0, &ok, 1) == 0);
    TASK_CHECK(ok.text_len == 2);
    TASK_CHECK(buffer_equals(e, TEXT_E "\n", 3));
    return 0;
}

// Exactly 32 scalars (the per-packet limit), each a 4-byte astral
// character (U+1F600), fills the 128-byte text buffer and is delivered
// intact through the pipe chain.
static int case_text_max_32_scalars(void)
{
    EditorState *e = new_editor();

    char pkt[1024];
    int n = snprintf(pkt, sizeof(pkt), "\033[0;1;");
    for (unsigned int i = 0; i < KEY_EVENT_MAX_TEXT_SCALARS; i++) {
        n += snprintf(pkt + n, sizeof(pkt) - (size_t)n, "%s128512", i ? ":" : "");
    }
    n += snprintf(pkt + n, sizeof(pkt) - (size_t)n, "u");
    size_t pkt_len = (size_t)n;

    KeyEvent parsed;
    memset(&parsed, 0, sizeof(parsed));
    ssize_t rc = term_parse_key_event(pkt, pkt_len, &parsed);
    TASK_CHECK(rc == (ssize_t)pkt_len);
    TASK_CHECK(parsed.nscalars == KEY_EVENT_MAX_TEXT_SCALARS);
    TASK_CHECK(parsed.text_len == KEY_EVENT_MAX_TEXT_SCALARS * 4);
    // Last scalar U+1F600 encodes as F0 9F 98 80 at bytes 124..127
    TASK_CHECK((unsigned char)parsed.text[124] == 0xF0);
    TASK_CHECK((unsigned char)parsed.text[127] == 0x80);
    TASK_CHECK(parsed.text[KEY_EVENT_TEXT_SIZE - 1] == '\0');

    KeyEvent ev;
    TASK_CHECK(feed_blob(e, pkt, pkt_len, 0, 0, &ev, 1) == 0);
    TASK_CHECK(ev.nscalars == 32);
    TASK_CHECK(ev.text_len == 128);

    String s = buffer_contents(e);
    TASK_CHECK(s.len == 129); // 32 * 4 UTF-8 bytes + forced trailing newline
    TASK_CHECK(s.buffer[128] == '\n');
    size_t emoji_count = 0;
    for (size_t i = 0; i + 4 <= s.len; ) {
        if ((unsigned char)s.buffer[i] == 0xF0 &&
            (unsigned char)s.buffer[i + 1] == 0x9F &&
            (unsigned char)s.buffer[i + 2] == 0x98 &&
            (unsigned char)s.buffer[i + 3] == 0x80) {
            emoji_count++;
            i += 4;
        } else {
            i++;
        }
    }
    TASK_CHECK(emoji_count == 32);
    string_free(&s);
    return 0;
}

// Release events do not edit; repeat events are processed as a fresh
// submission.
static int case_text_release_and_repeat(void)
{
    EditorState *e = new_editor();
    const char blob[] = PKT_RELEASE_E PKT_REPEAT_E;
    KeyEvent ev[2];
    TASK_CHECK(feed_blob(e, blob, sizeof(blob) - 1, 0, 0, ev, 2) == 0);

    TASK_CHECK(ev[0].release == true);
    TASK_CHECK(ev[0].text_len == 0);
    TASK_CHECK(ev[1].release == false);
    TASK_CHECK(ev[1].text_len == 2);
    TASK_CHECK(memcmp(ev[1].text, TEXT_E, 2) == 0);

    // Only the repeat submitted one é; the release left no text.
    TASK_CHECK(buffer_equals(e, TEXT_E "\n", 3));
    return 0;
}

// ---- Group: command_routing ---------------------------------------------

// A Ctrl packet with attached text hits its binding exactly once and
// the attached text is discarded.
static int case_route_ctrl_binding(void)
{
    EditorState *e = new_editor();
    TASK_CHECK(run_command(e, "bind C-a 'insert -m CTRLA-MARK'"));

    KeyEvent ev;
    TASK_CHECK(feed_blob(e, PKT_CTRL_A_TEXT, sizeof(PKT_CTRL_A_TEXT) - 1, 0, 0, &ev, 1) == 0);

    TASK_CHECK(ev.key == (MOD_CTRL | 'a'));
    TASK_CHECK(ev.text_len == 2); // Both channels arrived...
    TASK_CHECK(memcmp(ev.text, TEXT_E, 2) == 0);

    // ...but only the binding side effect happened, once, with no é.
    TASK_CHECK(buffer_equals(e, "CTRLA-MARK\n", 11));
    TASK_CHECK(buffer_count(e, "CTRLA-MARK", 10) == 1);
    TASK_CHECK(!buffer_contains(e, TEXT_E, 2));
    return 0;
}

// Ctrl/Alt/Meta/Super packets without a matching binding are never
// inserted as text, even when they carry associated text.
static int case_route_modifiers_unbound(void)
{
    EditorState *e = new_editor(); // Default bindings: no normal C-a/M-a/Super-h

    const char blob[] = PKT_CTRL_A_TEXT PKT_META_A_TEXT PKT_SUPER_H_TEXT;
    KeyEvent ev[3];
    TASK_CHECK(feed_blob(e, blob, sizeof(blob) - 1, 0, 0, ev, 3) == 0);

    TASK_CHECK(ev[0].key == (MOD_CTRL | 'a'));
    TASK_CHECK(ev[1].key == (MOD_META | 'a'));
    TASK_CHECK(ev[2].key == (MOD_SUPER | 'h'));
    for (size_t i = 0; i < 3; i++) {
        TASK_CHECK(ev[i].text_len == 2);
    }

    TASK_CHECK(buffer_equals(e, "", 0));
    return 0;
}

// Shift alone (or no modifiers) follows text insertion rules.
static int case_route_shift_submits_text(void)
{
    EditorState *e = new_editor();
    KeyEvent ev;
    TASK_CHECK(feed_blob(e, PKT_SHIFT_A_TEXT, sizeof(PKT_SHIFT_A_TEXT) - 1, 0, 0, &ev, 1) == 0);

    TASK_CHECK(ev.key == (MOD_SHIFT | 'a'));
    TASK_CHECK(ev.text_len == 1);
    TASK_CHECK(ev.text[0] == 'A');
    TASK_CHECK(key_event_command_modifiers(&ev) == 0);
    TASK_CHECK(buffer_equals(e, "A\n", 2));
    return 0;
}

// A command-modifier packet whose binding switches mode must not deliver
// the same packet's text to the newly active mode.
static int case_route_ctrl_binding_switches_mode(void)
{
    EditorState *e = new_editor();
    TASK_CHECK(run_command(e, "bind C-a 'mode command'"));

    KeyEvent ev;
    TASK_CHECK(feed_blob(e, PKT_CTRL_A_TEXT, sizeof(PKT_CTRL_A_TEXT) - 1, 0, 0, &ev, 1) == 0);

    TASK_CHECK(e->mode == e->command_mode);
    TASK_CHECK(e->cmdline.buf.len == 0);
    TASK_CHECK(buffer_equals(e, "", 0));
    return 0;
}

// Custom -u mode: text is not inserted by the mode itself; the packet
// key is looked up in its bindings and, on a miss, falls through to
// normal mode where the text is delivered.
static int case_route_u_fallthrough(void)
{
    EditorState *e = new_editor();
    TASK_CHECK(run_command(e, "def-mode -u guard normal"));
    ModeHandler *guard = get_mode_handler(&e->modes, "guard");
    TASK_CHECK(guard != NULL);
    TASK_CHECK(guard->flags & MHF_NO_TEXT_INSERTION);
    TASK_CHECK(!(guard->flags & MHF_NO_TEXT_INSERTION_RECURSIVE));
    set_input_mode(e, guard);

    KeyEvent ev;
    TASK_CHECK(feed_blob(e, PKT_E, sizeof(PKT_E) - 1, 0, 0, &ev, 1) == 0);

    TASK_CHECK(e->mode == guard); // No binding/command ran
    TASK_CHECK(buffer_equals(e, TEXT_E "\n", 3)); // Fallthrough to normal inserted
    return 0;
}

// Custom -U mode propagates no-text-insertion to fallthrough modes too,
// so the packet text is dropped everywhere after binding lookup misses.
static int case_route_U_blocks_fallthrough(void)
{
    EditorState *e = new_editor();
    TASK_CHECK(run_command(e, "def-mode -U sealed normal"));
    ModeHandler *sealed = get_mode_handler(&e->modes, "sealed");
    TASK_CHECK(sealed != NULL);
    TASK_CHECK(sealed->flags & MHF_NO_TEXT_INSERTION_RECURSIVE);
    set_input_mode(e, sealed);

    KeyEvent ev;
    TASK_CHECK(feed_blob(e, PKT_E, sizeof(PKT_E) - 1, 0, 0, &ev, 1) == 0);

    TASK_CHECK(e->mode == sealed);
    TASK_CHECK(buffer_equals(e, "", 0));
    return 0;
}

// In a -u custom mode, a binding on the packet's key runs (and may switch
// mode); the packet text is never handed to the new mode.
static int case_route_u_binding_switch(void)
{
    EditorState *e = new_editor();
    TASK_CHECK(run_command(e, "def-mode -u guard normal"));
    TASK_CHECK(run_command(e, "bind -T guard a 'mode command'"));
    ModeHandler *guard = get_mode_handler(&e->modes, "guard");
    TASK_CHECK(guard != NULL);
    set_input_mode(e, guard);

    KeyEvent ev;
    TASK_CHECK(feed_blob(e, PKT_E, sizeof(PKT_E) - 1, 0, 0, &ev, 1) == 0);

    TASK_CHECK(e->mode == e->command_mode);
    TASK_CHECK(e->cmdline.buf.len == 0);
    TASK_CHECK(buffer_equals(e, "", 0));
    return 0;
}

// ---- Group: history_macro ------------------------------------------------

// Recording stores each whole packet as its own `insert -m` macro entry
// with the real UTF-8 text (é, not the key 'a'); replay reproduces the
// content and keeps the per-packet commit/undo boundaries.
static int case_macro_packet_record_replay(void)
{
    EditorState *e = new_editor();
    MacroRecorder *m = &e->macro;
    TASK_CHECK(macro_record(m));
    TASK_CHECK(macro_is_recording(m));

    const char blob[] = PKT_E PKT_COMB PKT_CN;
    KeyEvent ev[3];
    TASK_CHECK(feed_blob(e, blob, sizeof(blob) - 1, 0, 0, ev, 3) == 0);
    TASK_CHECK(buffer_equals(e, TEXT_E TEXT_COMB TEXT_CN "\n", 12));

    TASK_CHECK(macro_stop(m));
    TASK_CHECK(!macro_is_recording(m));

    // One macro command per packet, each carrying the complete text.
    TASK_CHECK(m->macro.count == 3);
    TASK_CHECK(strcmp(m->macro.ptrs[0], "insert -m " TEXT_E) == 0);
    TASK_CHECK(strcmp(m->macro.ptrs[1], "insert -m " TEXT_COMB) == 0);
    TASK_CHECK(strcmp(m->macro.ptrs[2], "insert -m " TEXT_CN) == 0);

    String dump = dump_macro(m);
    TASK_CHECK(strstr(dump.buffer, "insert -m " TEXT_E) != NULL);
    TASK_CHECK(strstr(dump.buffer, "insert -m " TEXT_COMB) != NULL);
    TASK_CHECK(strstr(dump.buffer, "insert -m " TEXT_CN) != NULL);
    // The old key-only recording would have produced `insert -k a`; it
    // must not appear for the é packet.
    TASK_CHECK(strstr(dump.buffer, "insert -k a") == NULL);
    string_free(&dump);

    // Undo the three live packet commits back to an empty buffer.
    TASK_CHECK(undo(e->view, &e->err));
    TASK_CHECK(undo(e->view, &e->err));
    TASK_CHECK(undo(e->view, &e->err));
    TASK_CHECK(buffer_equals(e, "", 0));

    // Replay the recorded macro: content is reproduced exactly.
    TASK_CHECK(run_command(e, "macro play"));
    TASK_CHECK(buffer_equals(e, TEXT_E TEXT_COMB TEXT_CN "\n", 12));

    // Replayed entries keep their commit boundaries: one undo removes
    // only the last packet (中文).
    TASK_CHECK(undo(e->view, &e->err));
    TASK_CHECK(buffer_equals(e, TEXT_E TEXT_COMB "\n", 6));
    return 0;
}

// A fragmented packet recorded while a macro is active stores the full
// reassembled text as one entry (layout-independent, not the base key).
static int case_macro_fragmented_packet(void)
{
    EditorState *e = new_editor();
    MacroRecorder *m = &e->macro;
    TASK_CHECK(macro_record(m));

    KeyEvent ev;
    PipeFeed pf;
    TASK_CHECK(pipe_feed_start(&pf, PKT_CN, sizeof(PKT_CN) - 1, 3, 2000) == 0);
    ev = term_read_key_event(&e->terminal, 100);
    pipe_feed_finish(&pf);
    TASK_CHECK(ev.text_len == 6);
    dispatch_event(e, &ev);

    TASK_CHECK(macro_stop(m));
    TASK_CHECK(m->macro.count == 1);
    TASK_CHECK(strcmp(m->macro.ptrs[0], "insert -m " TEXT_CN) == 0);

    // Replay into a fresh editor via the recorded command string.
    EditorState *e2 = new_editor();
    TASK_CHECK(handle_normal_command(e2, (const char *)m->macro.ptrs[0], false));
    TASK_CHECK(buffer_equals(e2, TEXT_CN "\n", 7));
    return 0;
}

// ---- Task case registry --------------------------------------------------

const struct task_case task_cases[] = {
    {"text_delivery", "canonical_examples", case_text_canonical},
    {"text_delivery", "fragmented_and_boundaries", case_text_fragmented_boundaries},
    {"text_delivery", "selection_replace_and_undo", case_text_selection_and_undo},
    {"text_delivery", "cmdline_and_search", case_text_cmdline_and_search},
    {"text_delivery", "invalid_packets_dropped", case_text_invalid_dropped},
    {"text_delivery", "max_32_scalars", case_text_max_32_scalars},
    {"text_delivery", "release_and_repeat", case_text_release_and_repeat},

    {"command_routing", "ctrl_binding_discards_text", case_route_ctrl_binding},
    {"command_routing", "modifiers_unbound_no_text", case_route_modifiers_unbound},
    {"command_routing", "shift_only_submits_text", case_route_shift_submits_text},
    {"command_routing", "ctrl_binding_switches_mode", case_route_ctrl_binding_switches_mode},
    {"command_routing", "u_fallthrough_inserts", case_route_u_fallthrough},
    {"command_routing", "U_blocks_fallthrough", case_route_U_blocks_fallthrough},
    {"command_routing", "u_binding_switch_mode", case_route_u_binding_switch},

    {"history_macro", "packet_record_replay", case_macro_packet_record_replay},
    {"history_macro", "fragmented_packet_record", case_macro_fragmented_packet},
};

const size_t task_case_count = ARRAYLEN(task_cases);
