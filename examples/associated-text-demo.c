/*
 * associated-text-demo.c — demonstrate dte's Kitty keyboard protocol
 * associated-text delivery end to end.
 *
 * It feeds the three canonical protocol packets through a real pipe
 * (the same read(2) path term_read_key_event() uses for a terminal),
 * dispatches them through the real mode/edit chain (handle_key_event()),
 * prints the submitted UTF-8 buffer, and then undoes each packet as an
 * independent commit to show the undo boundaries.
 *
 * Build (from the repository root, as task_support/run.sh does):
 *   bash checks/link.sh .task-build/associated-demo examples/associated-text-demo.c
 *   .task-build/associated-demo
 *
 * The three packets are exactly the examples from the task:
 *   ESC[97;1;233u            -> insert é (U+00E9), key channel is 'a'
 *   ESC[0;1;101:769u         -> insert e + U+0301 (one combining sequence)
 *   ESC[0;1;20013:25991u     -> insert "中文" (U+4E2D U+6587)
 */

#include <assert.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "block.h"
#include "change.h"
#include "editor.h"
#include "mode.h"
#include "terminal/feature.h"
#include "terminal/input.h"
#include "terminal/key.h"
#include "terminal/terminal.h"
#include "util/string.h"

#define PKT_E    "\033[97;1;233u"
#define PKT_COMB "\033[0;1;101:769u"
#define PKT_CN   "\033[0;1;20013:25991u"

static String buffer_text(const EditorState *e)
{
    String s = string_new(256);
    Block *blk;
    block_for_each(blk, &e->buffer->blocks) {
        string_append_buf(&s, blk->data, blk->size);
    }
    return s;
}

static void print_buffer(const char *label, const EditorState *e)
{
    String s = buffer_text(e);
    printf("%-28s |%.*s|\n", label, (int)s.len, s.buffer);
    string_free(&s);
}

static int fail(const char *msg)
{
    fprintf(stderr, "demo check failed: %s\n", msg);
    return 1;
}

int main(void)
{
    setenv("LC_ALL", "C.UTF-8", 1);

    char base[PATH_MAX];
    const char *tmp = getenv("TMPDIR");
    if (!tmp || !*tmp) {
        tmp = "/tmp";
    }
    snprintf(base, sizeof(base), "%s/dte-associated-demo-XXXXXX", tmp);
    if (mkdtemp(base) == NULL) {
        return fail(strerror(errno));
    }
    char home[PATH_MAX], dte_home[PATH_MAX];
    snprintf(home, sizeof(home), "%s/home", base);
    snprintf(dte_home, sizeof(dte_home), "%s/dte-home", base);
    mkdir(home, 0755);
    mkdir(dte_home, 0755);
    setenv("HOME", home, 1);
    setenv("DTE_HOME", dte_home, 1);

    EditorState *e = init_editor_state(home, dte_home);
    assert(e);
    e->options.lock_files = false;
    e->window = new_window(e);
    e->root_frame = new_root_frame(e->window);
    set_view(window_open_empty_buffer(e->window));
    term_init(&e->terminal, "xterm-kitty", NULL);
    assert(e->terminal.features & TFLAG_KITTY_KEYBOARD);

    printf("Kitty associated-text demo\n");
    printf("==========================\n\n");

    // Feed all three packets (coalesced, as they may arrive in one read)
    // through a pipe whose read end is STDIN_FILENO.
    const char packets[] = PKT_E PKT_COMB PKT_CN;
    size_t packets_len = sizeof(packets) - 1;

    int pipefd[2];
    if (pipe(pipefd) != 0) {
        return fail("pipe()");
    }
    int saved_stdin = dup(STDIN_FILENO);
    if (saved_stdin < 0 || dup2(pipefd[0], STDIN_FILENO) < 0) {
        return fail("dup2()");
    }
    size_t off = 0;
    while (off < packets_len) {
        ssize_t rc = write(pipefd[1], packets + off, packets_len - off);
        if (rc <= 0) {
            return fail("write()");
        }
        off += (size_t)rc;
    }
    close(pipefd[1]);

    const char *names[3] = {"ESC[97;1;233u", "ESC[0;1;101:769u", "ESC[0;1;20013:25991u"};
    for (int i = 0; i < 3; i++) {
        KeyEvent ev = term_read_key_event(&e->terminal, 100);
        if (key_event_is_empty(&ev)) {
            return fail("empty event from packet");
        }
        handle_key_event(e, &ev);
        printf("packet %d %-22s key=0x%08x text=%.*s (%u scalar%s)\n",
               i + 1, names[i], (unsigned)ev.key,
               (int)ev.text_len, ev.text,
               (unsigned)ev.nscalars, ev.nscalars == 1 ? "" : "s");
    }

    if (dup2(saved_stdin, STDIN_FILENO) < 0) {
        return fail("restore stdin");
    }
    close(saved_stdin);
    close(pipefd[0]);

    printf("\nSubmission results (one packet = one undo unit):\n");
    print_buffer("after 3 packets", e);

    String final_buf = buffer_text(e);
    const char expected[] = "\xc3\xa9" "e\xcc\x81" "\xe4\xb8\xad\xe6\x96\x87" "\n";
    if (final_buf.len != sizeof(expected) - 1 ||
        memcmp(final_buf.buffer, expected, sizeof(expected) - 1) != 0) {
        string_free(&final_buf);
        return fail("submitted buffer does not match é + e/U+0301 + 中文");
    }
    string_free(&final_buf);
    printf("  -> buffer is exactly: e-acute(U+00E9) + e + combining-acute(U+0301) + 中文\n");

    printf("\nUndo each packet separately:\n");
    if (!undo(e->view, &e->err)) {
        return fail("undo 1");
    }
    print_buffer("undo #1 (removes 中文)", e);
    if (!undo(e->view, &e->err)) {
        return fail("undo 2");
    }
    print_buffer("undo #2 (removes e+U+0301)", e);
    if (!undo(e->view, &e->err)) {
        return fail("undo 3");
    }
    print_buffer("undo #3 (removes é)", e);

    String empty_buf = buffer_text(e);
    int emptied = (empty_buf.len == 0);
    string_free(&empty_buf);
    if (!emptied) {
        return fail("buffer not empty after three undos");
    }
    printf("\nAll three packet commits undone independently; demo OK.\n");
    return 0;
}
