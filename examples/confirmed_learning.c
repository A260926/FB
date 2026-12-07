/*
 * examples/confirmed_learning.c
 *
 * Demonstrates host-confirmed learning on top of the real InputHost delivery
 * chain:
 *
 *   1. Enable chewing_set_learning_ack() before typing.
 *   2. Every committed output arrives through the InputHost submit callback,
 *      which records the receipt id from chewing_commit_id().
 *   3. The host may keep typing and acknowledge the receipts later and out of
 *      order: accepted fragments are learned atomically, rejected fragments
 *      are discarded and never touch the user phrase database.
 *
 * The build of this example force-includes task_support/example_probe.h,
 * which wraps chewing_ack_learning() so the run script can verify that the
 * example really performs both an accept and a reject decision.
 */

#include "app/input_host.h"

#include "sqlite3.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>

typedef struct {
    InputHost *host;
    uint64_t id;
    char text[256];
    unsigned calls;
} CommitBox;

static void on_commit(void *state, const char *text)
{
    CommitBox *box = (CommitBox *) state;

    if (strlen(text) >= sizeof(box->text)) {
        fprintf(stderr, "commit text too long\n");
        exit(1);
    }
    strcpy(box->text, text);
    box->id = chewing_commit_id(box->host->engine);
    if (!box->id) {
        fprintf(stderr, "commit callback without receipt id for '%s'\n", text);
        exit(1);
    }
    /* The id is stable for repeated reads of the same output. */
    if (chewing_commit_id(box->host->engine) != box->id) {
        fprintf(stderr, "commit id not stable\n");
        exit(1);
    }
    ++box->calls;
}

static void type_keys(InputHost *host, const char *keys)
{
    for (; *keys; ++keys) {
        if (host_key(host, (unsigned char) *keys) != 0) {
            fprintf(stderr, "host_key failed at '%c'\n", *keys);
            exit(1);
        }
    }
}

static int count_user_words(const char *db_path, const char *phrase)
{
    sqlite3 *db = NULL;
    sqlite3_stmt *stmt = NULL;
    int count = -1;
    const char *sql = phrase
        ? "SELECT COUNT(*) FROM userphrase_v1 WHERE phrase = ?1"
        : "SELECT COUNT(*) FROM userphrase_v1";

    if (sqlite3_open(db_path, &db) != SQLITE_OK) {
        fprintf(stderr, "cannot open %s: %s\n", db_path, sqlite3_errmsg(db));
        return -1;
    }
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        fprintf(stderr, "prepare failed: %s\n", sqlite3_errmsg(db));
        sqlite3_close(db);
        return -1;
    }
    if (phrase) {
        sqlite3_bind_text(stmt, 1, phrase, -1, SQLITE_STATIC);
    }
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        count = sqlite3_column_int(stmt, 0);
    }
    sqlite3_finalize(stmt);
    sqlite3_close(db);
    return count;
}

int main(void)
{
    const char *dictionary = ".task-build/build/dictionary";
    const char *db_path = "reports/example.db";
    InputHost host;
    CommitBox box;
    uint64_t accept_id;
    uint64_t reject_id;
    int rows;
    int ce_rows;

    memset(&box, 0, sizeof(box));
    box.host = &host;

    /* reports/ is created by the run script; make the example runnable
     * standalone as well. */
    mkdir("reports", 0777);
    remove(db_path);

    if (host_open(&host, dictionary, db_path, on_commit, &box) != 0) {
        fprintf(stderr, "host_open failed\n");
        return 1;
    }
    if (chewing_set_learning_ack(host.engine, 1) != 0) {
        fprintf(stderr, "enable confirmed learning failed\n");
        host_close(&host);
        return 1;
    }

    /* First output: hk4g4 is the shipped fixture for 測試.  The receipt is
     * kept pending while we continue typing. */
    type_keys(&host, "hk4g4");
    if (host_enter(&host) != 0) {
        fprintf(stderr, "first enter failed\n");
        return 1;
    }
    accept_id = box.id;
    if (box.calls != 1 || strcmp(box.text, "\xE6\xB8\xAC\xE8\xA9\xA6" /* 測試 */) != 0 || !accept_id) {
        fprintf(stderr, "unexpected first commit calls=%u text='%s' id=%llu\n",
                box.calls, box.text, (unsigned long long) accept_id);
        return 1;
    }

    /* Continue with a punctuation + trailing-syllable fragment; its receipt
     * is decided (rejected) after the older one below, exercising delayed
     * and out-of-order acknowledgement. */
    type_keys(&host, "hk4g4`31hk4");
    if (host_enter(&host) != 0) {
        fprintf(stderr, "second enter failed\n");
        return 1;
    }
    reject_id = box.id;
    if (box.calls != 2 || !reject_id || reject_id == accept_id) {
        fprintf(stderr, "unexpected second commit calls=%u id=%llu\n",
                box.calls, (unsigned long long) reject_id);
        return 1;
    }

    /* Accept the older 測試 receipt.  This is the decision the editor made
     * after the text was actually delivered. */
    if (chewing_ack_learning(host.engine, accept_id, 1) != 0) {
        fprintf(stderr, "accept acknowledgement failed\n");
        return 1;
    }
    printf("accepted=\xE6\xB8\xAC\xE8\xA9\xA6\n"); /* accepted=測試 */

    /* Reject the punctuation/suffix fragment: none of its learning items are
     * written, and the already delivered text is not taken back. */
    if (chewing_ack_learning(host.engine, reject_id, 0) != 0) {
        fprintf(stderr, "reject acknowledgement failed\n");
        return 1;
    }
    printf("rejected-learning=0\n");

    /* Cross-check the real user library: exactly the accepted 測試 phrase is
     * stored; the rejected fragment's 冊 item must be absent. */
    rows = count_user_words(db_path, NULL);
    ce_rows = count_user_words(db_path, "\xE5\x86\x8A" /* 冊 */);
    if (rows != 1 || ce_rows != 0) {
        fprintf(stderr, "unexpected userphrase state rows=%d ce=%d\n", rows, ce_rows);
        host_close(&host);
        return 1;
    }

    host_close(&host);

    /* example_probe.h's exit constructor prints EXAMPLE_DECISIONS_COMPLETE
     * after verifying that both accept and reject wrappers ran. */
    return 0;
}
