/*
 * tests/learning_contract.c
 *
 * Contract suite for optional host-confirmed learning
 * (chewing_set_learning_ack / chewing_commit_id / chewing_ack_learning).
 *
 * The suite is driven by task_support/driver.c and exports the task_cases
 * table required by task_support/check.h.  All cases drive the real engine
 * through app/input_host.c (the same delivery chain used by the fixed
 * task_support/consumer.c), use independent SQLite files under .task-build/,
 * and assert through both the public API and the internal receipt registry.
 */

#include "task_support/check.h"

#include "app/input_host.h"
#include "chewing.h"
#include "chewing-private.h"
#include "learning-ack-private.h"
#include "sqlite3.h"

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

#define LC_DICT ".task-build/build/dictionary"

/* UTF-8 literals for the shipped hk4g4 fixture outcomes. */
#define LC_TEST_PHRASE "\xE6\xB8\xAC\xE8\xA9\xA6"          /* 測試 */
#define LC_CE_CHAR     "\xE5\x86\x8A"                      /* 冊 */
#define LC_COMMA       "\xEF\xBC\x8C"                      /* ， fullwidth */
#define LC_PUNCT_TEXT  LC_TEST_PHRASE LC_COMMA LC_CE_CHAR  /* 測試，冊 */
#define LC_BOPOMOFO_TEST "ㄘㄜˋ ㄕˋ" /* ㄘㄜˋ ㄕˋ */

typedef struct {
    InputHost host;
    char text[512];
    uint64_t id;
    unsigned calls;
} LcBox;

static void lc_receive(void *state, const char *text)
{
    LcBox *box = (LcBox *) state;
    size_t n = strlen(text);

    if (n >= sizeof(box->text)) {
        n = sizeof(box->text) - 1;
    }
    memcpy(box->text, text, n);
    box->text[n] = '\0';
    box->id = chewing_commit_id(box->host.engine);
    ++box->calls;
}

static int lc_open(LcBox *box, const char *db, int ack)
{
    memset(box, 0, sizeof(*box));
    if (host_open(&box->host, LC_DICT, db, lc_receive, box) != 0) {
        return -1;
    }
    if (ack && chewing_set_learning_ack(box->host.engine, 1) != 0) {
        host_close(&box->host);
        return -1;
    }
    return 0;
}

static void lc_close(LcBox *box)
{
    host_close(&box->host);
}

static int lc_type(LcBox *box, const char *keys)
{
    for (; *keys; ++keys) {
        if (host_key(&box->host, (unsigned char) *keys) != 0) {
            return -1;
        }
    }
    return 0;
}

static LearningAckRegistry *lc_reg(ChewingContext *ctx)
{
    return ctx->data->learn;
}

static LearnReceipt *lc_receipt(ChewingContext *ctx, uint64_t id)
{
    return LearningAckFind(lc_reg(ctx), id);
}

static int lc_sql_open(const char *path, sqlite3 **db)
{
    if (sqlite3_open(path, db) != SQLITE_OK) {
        return -1;
    }
    return 0;
}

static int lc_sql_count(const char *path, const char *phrase)
{
    sqlite3 *db = NULL;
    sqlite3_stmt *st = NULL;
    int count = -1;
    const char *sql = phrase
        ? "SELECT COUNT(*) FROM userphrase_v1 WHERE phrase = ?1"
        : "SELECT COUNT(*) FROM userphrase_v1";

    if (lc_sql_open(path, &db) != 0) {
        return -2;
    }
    if (sqlite3_prepare_v2(db, sql, -1, &st, NULL) != SQLITE_OK) {
        sqlite3_close(db);
        return -3;
    }
    if (phrase) {
        sqlite3_bind_text(st, 1, phrase, -1, SQLITE_STATIC);
    }
    if (sqlite3_step(st) == SQLITE_ROW) {
        count = sqlite3_column_int(st, 0);
    }
    sqlite3_finalize(st);
    sqlite3_close(db);
    return count;
}

static int lc_sql_int(const char *path, const char *sql)
{
    sqlite3 *db = NULL;
    sqlite3_stmt *st = NULL;
    int value = -1;

    if (lc_sql_open(path, &db) != 0) {
        return -2;
    }
    if (sqlite3_prepare_v2(db, sql, -1, &st, NULL) != SQLITE_OK) {
        sqlite3_close(db);
        return -3;
    }
    if (sqlite3_step(st) == SQLITE_ROW) {
        value = sqlite3_column_int(st, 0);
    }
    sqlite3_finalize(st);
    sqlite3_close(db);
    return value;
}

static int lc_sql_int_from(const char *path, const char *sql, const char *phrase)
{
    sqlite3 *db = NULL;
    sqlite3_stmt *st = NULL;
    int value = -1;

    if (lc_sql_open(path, &db) != 0) {
        return -2;
    }
    if (sqlite3_prepare_v2(db, sql, -1, &st, NULL) != SQLITE_OK) {
        sqlite3_close(db);
        return -3;
    }
    if (phrase) {
        sqlite3_bind_text(st, 1, phrase, -1, SQLITE_STATIC);
    }
    if (sqlite3_step(st) == SQLITE_ROW) {
        value = sqlite3_column_int(st, 0);
    }
    sqlite3_finalize(st);
    sqlite3_close(db);
    return value;
}

static int lc_sql_freq(const char *path, const char *phrase)
{
    return lc_sql_int_from(path, "SELECT user_freq FROM userphrase_v1 WHERE phrase = ?1", phrase);
}

static int lc_sql_time(const char *path, const char *phrase)
{
    return lc_sql_int_from(path, "SELECT time FROM userphrase_v1 WHERE phrase = ?1", phrase);
}

static int lc_sql_exec(const char *path, const char *sql)
{
    sqlite3 *db = NULL;
    char *err = NULL;
    int rc;

    if (lc_sql_open(path, &db) != 0) {
        return -1;
    }
    rc = sqlite3_exec(db, sql, NULL, NULL, &err);
    if (err) {
        sqlite3_free(err);
    }
    sqlite3_close(db);
    return rc == SQLITE_OK ? 0 : -1;
}

/* The same BEFORE INSERT trigger used by the fixed consumer: the second
 * userphrase insert raises ABORT. */
static int lc_install_second_word_fault(const char *db)
{
    char sql[1200];

    snprintf(sql, sizeof(sql),
             "CREATE TABLE fault_counter(n INTEGER);"
             "INSERT INTO fault_counter VALUES(0);"
             "CREATE TRIGGER fail_second BEFORE INSERT ON userphrase_v1 BEGIN "
             "UPDATE fault_counter SET n=n+1; "
             "SELECT CASE WHEN (SELECT n FROM fault_counter)=2 "
             "THEN RAISE(ABORT,'second word blocked') END; END;");
    return lc_sql_exec(db, sql);
}

/* ====================================================================== */
/* composition group                                                       */
/* ====================================================================== */

static int case_comp_evidence(void)
{
    const char *db = ".task-build/lc-comp-evidence.db";
    LcBox box;
    LearnReceipt *rc;

    remove(db);
    TASK_CHECK(lc_open(&box, db, 1) == 0);

    TASK_CHECK(lc_type(&box, "hk4g4") == 0);
    TASK_CHECK(host_enter(&box.host) == 0);
    TASK_CHECK(box.calls == 1);
    TASK_CHECK(strcmp(box.text, LC_TEST_PHRASE) == 0);
    TASK_CHECK(box.id != 0);
    TASK_CHECK(chewing_commit_id(box.host.engine) == box.id);
    TASK_CHECK(chewing_commit_id(box.host.engine) == box.id);
    TASK_CHECK(chewing_commit_id(NULL) == 0);

    rc = lc_receipt(box.host.engine, box.id);
    TASK_CHECK(rc != NULL);
    TASK_CHECK(rc->status == LEARN_RECEIPT_PENDING);
    TASK_CHECK(strcmp(rc->text, LC_TEST_PHRASE) == 0);
    TASK_CHECK(rc->nitems == 1);
    TASK_CHECK(strcmp(rc->items[0].wordSeq, LC_TEST_PHRASE) == 0);
    TASK_CHECK(rc->items[0].phoneSeq[0] == 0x281c); /* ㄘ */
    TASK_CHECK(rc->items[0].phoneSeq[1] == 0x2204); /* ㄕ */
    TASK_CHECK(rc->items[0].phoneSeq[2] == 0);

    /* Nothing is written while the receipt is pending. */
    TASK_CHECK(lc_sql_count(db, NULL) == 0);

    /* The next input operation without a commit clears the current id. */
    TASK_CHECK(chewing_handle_Default(box.host.engine, 'h') == 0);
    TASK_CHECK(chewing_commit_id(box.host.engine) == 0);

    /* The receipt remains ackable after further input. */
    TASK_CHECK(chewing_ack_learning(box.host.engine, box.id, 1) == 0);
    TASK_CHECK(lc_sql_count(db, NULL) == 1);
    TASK_CHECK(lc_sql_count(db, LC_TEST_PHRASE) == 1);

    lc_close(&box);
    return 0;
}

static int case_comp_reselect_cancel(void)
{
    const char *db = ".task-build/lc-comp-reselect.db";
    LcBox box;
    uint64_t commit_id;

    remove(db);
    TASK_CHECK(lc_open(&box, db, 1) == 0);

    /* Open the candidate window for hk4 (ㄘㄜˋ) and choose index 0. */
    TASK_CHECK(lc_type(&box, "hk4") == 0);
    TASK_CHECK(chewing_cand_open(box.host.engine) == 0);
    TASK_CHECK(chewing_cand_TotalChoice(box.host.engine) >= 2);
    TASK_CHECK(chewing_cand_choose_by_index(box.host.engine, 0) == 0);
    TASK_CHECK(box.calls == 0);
    TASK_CHECK(lc_reg(box.host.engine)->nreceipts == 0);
    TASK_CHECK(lc_sql_count(db, NULL) == 0);

    /* Reopen and change the selection (反复改选). */
    TASK_CHECK(chewing_cand_open(box.host.engine) == 0);
    TASK_CHECK(chewing_cand_choose_by_index(box.host.engine, 1) == 0);
    TASK_CHECK(box.calls == 0);
    TASK_CHECK(lc_reg(box.host.engine)->nreceipts == 0);
    TASK_CHECK(lc_sql_count(db, NULL) == 0);

    /* Cancel/clear the composition after choosing. */
    TASK_CHECK(chewing_clean_preedit_buf(box.host.engine) == 0);
    TASK_CHECK(chewing_buffer_Len(box.host.engine) == 0);
    TASK_CHECK(lc_sql_count(db, NULL) == 0);

    /* Esc with escCleanAllBuf clears the whole composition. */
    chewing_set_escCleanAllBuf(box.host.engine, 1);
    TASK_CHECK(lc_type(&box, "hk4g4") == 0);
    TASK_CHECK(chewing_buffer_Len(box.host.engine) == 2);
    TASK_CHECK(chewing_handle_Esc(box.host.engine) == 0);
    TASK_CHECK(chewing_buffer_Len(box.host.engine) == 0);
    TASK_CHECK(box.calls == 0);
    TASK_CHECK(lc_reg(box.host.engine)->nreceipts == 0);
    TASK_CHECK(lc_sql_count(db, NULL) == 0);

    /* A later real commit that is rejected still leaves no entry. */
    TASK_CHECK(lc_type(&box, "hk4g4") == 0);
    TASK_CHECK(host_enter(&box.host) == 0);
    TASK_CHECK(box.calls == 1);
    TASK_CHECK(strcmp(box.text, LC_TEST_PHRASE) == 0);
    commit_id = box.id;
    TASK_CHECK(commit_id != 0);
    TASK_CHECK(chewing_ack_learning(box.host.engine, commit_id, 0) == 0);
    TASK_CHECK(lc_sql_count(db, NULL) == 0);

    lc_close(&box);
    return 0;
}

static int case_comp_punctuation_suffix(void)
{
    const char *db = ".task-build/lc-comp-punct.db";
    LcBox box;
    LearnReceipt *rc;

    remove(db);
    TASK_CHECK(lc_open(&box, db, 1) == 0);

    /* hk4g4 = 測試; `31 inserts the fullwidth comma via the symbol list;
     * hk4 leaves the trailing syllable rendered as 冊 in context. */
    TASK_CHECK(lc_type(&box, "hk4g4`31hk4") == 0);
    TASK_CHECK(chewing_buffer_Len(box.host.engine) == 4);
    TASK_CHECK(strncmp(chewing_buffer_String_static(box.host.engine),
                       LC_TEST_PHRASE LC_COMMA, strlen(LC_TEST_PHRASE LC_COMMA)) == 0);

    TASK_CHECK(host_enter(&box.host) == 0);
    TASK_CHECK(box.calls == 1);
    TASK_CHECK(strcmp(box.text, LC_PUNCT_TEXT) == 0);

    rc = lc_receipt(box.host.engine, box.id);
    TASK_CHECK(rc != NULL);
    /* Symbol splits the syllable sequence: two independent learn items,
     * the comma itself produces none and the suffix is not concatenated. */
    TASK_CHECK(rc->nitems == 2);
    TASK_CHECK(strcmp(rc->items[0].wordSeq, LC_TEST_PHRASE) == 0);
    TASK_CHECK(rc->items[0].phoneSeq[0] == 0x281c);
    TASK_CHECK(rc->items[0].phoneSeq[1] == 0x2204);
    TASK_CHECK(strcmp(rc->items[1].wordSeq, LC_CE_CHAR) == 0);
    TASK_CHECK(rc->items[1].phoneSeq[0] == 0x281c);
    TASK_CHECK(rc->items[1].phoneSeq[1] == 0);

    TASK_CHECK(chewing_ack_learning(box.host.engine, box.id, 1) == 0);
    TASK_CHECK(lc_sql_count(db, NULL) == 2);
    TASK_CHECK(lc_sql_count(db, LC_TEST_PHRASE) == 1);
    TASK_CHECK(lc_sql_count(db, LC_CE_CHAR) == 1);

    lc_close(&box);
    return 0;
}

static int case_comp_prefix_isolated(void)
{
    const char *db = ".task-build/lc-comp-prefix.db";
    LcBox box;
    LearnReceipt *rc;
    uint64_t second_id;

    remove(db);
    TASK_CHECK(lc_open(&box, db, 1) == 0);
    chewing_set_maxChiSymbolLen(box.host.engine, 2);

    /* Exceeding the limit auto-outputs the head prefix 測試 and leaves the
     * last syllable (冊) in the editing buffer. */
    TASK_CHECK(lc_type(&box, "hk4g4hk4") == 0);
    TASK_CHECK(box.calls == 1);
    TASK_CHECK(strcmp(box.text, LC_TEST_PHRASE) == 0);
    TASK_CHECK(box.id != 0);
    TASK_CHECK(chewing_commit_id(box.host.engine) == box.id);
    TASK_CHECK(chewing_buffer_Len(box.host.engine) == 1);
    TASK_CHECK(strcmp(chewing_buffer_String_static(box.host.engine), LC_CE_CHAR) == 0);

    rc = lc_receipt(box.host.engine, box.id);
    TASK_CHECK(rc != NULL);
    TASK_CHECK(rc->nitems == 1);
    TASK_CHECK(strcmp(rc->items[0].wordSeq, LC_TEST_PHRASE) == 0);
    /* The retained suffix character must not be part of the prefix receipt. */
    TASK_CHECK(lc_sql_count(db, NULL) == 0);

    /* Reset clears editing state but keeps mode and historical receipts. */
    TASK_CHECK(chewing_Reset(box.host.engine) == 0);
    TASK_CHECK(lc_reg(box.host.engine)->enabled == 1);
    TASK_CHECK(lc_receipt(box.host.engine, box.id) == rc);

    TASK_CHECK(chewing_ack_learning(box.host.engine, box.id, 1) == 0);
    TASK_CHECK(lc_sql_count(db, NULL) == 1);
    TASK_CHECK(lc_sql_count(db, LC_TEST_PHRASE) == 1);
    TASK_CHECK(lc_sql_count(db, LC_CE_CHAR) == 0);

    /* Confirmed mode still works after Reset. */
    TASK_CHECK(lc_type(&box, "hk4g4") == 0);
    TASK_CHECK(host_enter(&box.host) == 0);
    TASK_CHECK(box.calls == 2);
    second_id = box.id;
    TASK_CHECK(second_id != 0);
    TASK_CHECK(second_id != rc->id);
    TASK_CHECK(chewing_ack_learning(box.host.engine, second_id, 0) == 0);
    TASK_CHECK(lc_sql_count(db, NULL) == 1);

    lc_close(&box);
    return 0;
}

static int case_comp_within_receipt_dedup(void)
{
    const char *db = ".task-build/lc-comp-dedup.db";
    LcBox box;
    LearnReceipt *rc;
    uint64_t r0, r1;
    int f0, f1;

    remove(db);
    TASK_CHECK(lc_open(&box, db, 1) == 0);

    /* Seed the 測試 row with one accepted receipt (5 typing keys). */
    TASK_CHECK(lc_type(&box, "hk4g4") == 0);
    TASK_CHECK(host_enter(&box.host) == 0);
    r0 = box.id;
    TASK_CHECK(chewing_ack_learning(box.host.engine, r0, 1) == 0);
    f0 = lc_sql_freq(db, LC_TEST_PHRASE);
    TASK_CHECK(f0 > 0);

    /* 測試測試 segments into two identical 測試 groups inside one output. */
    TASK_CHECK(lc_type(&box, "hk4g4hk4g4") == 0);
    TASK_CHECK(host_enter(&box.host) == 0);
    r1 = box.id;
    TASK_CHECK(r1 != 0 && r1 != r0);
    TASK_CHECK(strcmp(box.text, LC_TEST_PHRASE LC_TEST_PHRASE) == 0);
    rc = lc_receipt(box.host.engine, r1);
    TASK_CHECK(rc != NULL);
    TASK_CHECK(strcmp(rc->text, LC_TEST_PHRASE LC_TEST_PHRASE) == 0);
    /* Same text and syllables within one id collapse to a single item. */
    TASK_CHECK(rc->nitems == 1);
    TASK_CHECK(strcmp(rc->items[0].wordSeq, LC_TEST_PHRASE) == 0);

    TASK_CHECK(chewing_ack_learning(box.host.engine, r1, 1) == 0);
    TASK_CHECK(lc_sql_count(db, NULL) == 1);
    f1 = lc_sql_freq(db, LC_TEST_PHRASE);
    /* Exactly one update for the duplicated group, not two. */
    TASK_CHECK(f1 == f0 + 1);

    lc_close(&box);
    return 0;
}

static int case_comp_pure_symbol(void)
{
    const char *db = ".task-build/lc-comp-symbol.db";
    LcBox box;
    LearnReceipt *rc;
    uint64_t num_id;

    remove(db);
    TASK_CHECK(lc_open(&box, db, 1) == 0);

    /* English/symbol mode: a raw letter is quick-committed directly. */
    chewing_set_ChiEngMode(box.host.engine, SYMBOL_MODE);
    TASK_CHECK(chewing_get_ChiEngMode(box.host.engine) == SYMBOL_MODE);
    TASK_CHECK(lc_type(&box, "a") == 0);
    TASK_CHECK(box.calls == 1);
    TASK_CHECK(strcmp(box.text, "a") == 0);
    TASK_CHECK(box.id != 0);
    rc = lc_receipt(box.host.engine, box.id);
    TASK_CHECK(rc != NULL);
    TASK_CHECK(rc->nitems == 0); /* pure symbol: receipt without learn items */
    TASK_CHECK(chewing_ack_learning(box.host.engine, box.id, 1) == 0);
    TASK_CHECK(lc_sql_count(db, NULL) == 0);

    /* The Numlock direct-output path produces the same kind of receipt. */
    chewing_set_ChiEngMode(box.host.engine, CHINESE_MODE);
    TASK_CHECK(chewing_get_ChiEngMode(box.host.engine) == CHINESE_MODE);
    TASK_CHECK(chewing_handle_Numlock(box.host.engine, '1') == 0);
    num_id = chewing_commit_id(box.host.engine);
    TASK_CHECK(num_id != 0);
    TASK_CHECK(strcmp(chewing_commit_String_static(box.host.engine), "1") == 0);
    rc = lc_receipt(box.host.engine, num_id);
    TASK_CHECK(rc != NULL);
    TASK_CHECK(rc->nitems == 0);
    TASK_CHECK(chewing_ack_learning(box.host.engine, num_id, 0) == 0);
    TASK_CHECK(lc_sql_count(db, NULL) == 0);

    lc_close(&box);
    return 0;
}

static int case_comp_set_guards(void)
{
    const char *db = ".task-build/lc-comp-guards.db";
    LcBox box;
    ChewingContext *ctx;

    remove(db);
    TASK_CHECK(lc_open(&box, db, 0) == 0); /* starts in legacy mode */
    ctx = box.host.engine;

    TASK_CHECK(chewing_set_learning_ack(NULL, 1) == -1);
    TASK_CHECK(chewing_set_learning_ack(ctx, 2) == -1);
    TASK_CHECK(chewing_set_learning_ack(ctx, -1) == -1);
    TASK_CHECK(lc_reg(ctx)->enabled == 0); /* invalid calls change nothing */

    TASK_CHECK(chewing_set_learning_ack(ctx, 1) == 0);
    TASK_CHECK(lc_reg(ctx)->enabled == 1);
    TASK_CHECK(chewing_set_learning_ack(ctx, 1) == 0); /* repeat current mode */

    /* Composition text blocks the switch. */
    TASK_CHECK(lc_type(&box, "hk4") == 0);
    TASK_CHECK(chewing_set_learning_ack(ctx, 0) == -1);
    TASK_CHECK(lc_reg(ctx)->enabled == 1);
    TASK_CHECK(chewing_clean_preedit_buf(ctx) == 0);
    TASK_CHECK(chewing_set_learning_ack(ctx, 0) == 0);
    TASK_CHECK(lc_reg(ctx)->enabled == 0);

    /* Candidate window blocks the switch. */
    TASK_CHECK(chewing_set_learning_ack(ctx, 1) == 0);
    TASK_CHECK(lc_type(&box, "hk4") == 0);
    TASK_CHECK(chewing_cand_open(ctx) == 0);
    TASK_CHECK(chewing_set_learning_ack(ctx, 0) == -1);
    TASK_CHECK(chewing_cand_close(ctx) == 0);
    TASK_CHECK(chewing_set_learning_ack(ctx, 0) == -1); /* buffer still has text */
    TASK_CHECK(chewing_clean_preedit_buf(ctx) == 0);
    TASK_CHECK(chewing_set_learning_ack(ctx, 0) == 0);

    /* A current commit output (未决提交) blocks the switch. */
    TASK_CHECK(chewing_set_learning_ack(ctx, 1) == 0);
    TASK_CHECK(lc_type(&box, "hk4g4") == 0);
    TASK_CHECK(host_enter(&box.host) == 0);
    TASK_CHECK(box.calls == 1);
    TASK_CHECK(chewing_set_learning_ack(ctx, 0) == -1);
    /* A non-commit operation replaces the output state. */
    TASK_CHECK(chewing_handle_Esc(ctx) == 0);
    TASK_CHECK(chewing_set_learning_ack(ctx, 0) == 0);

    /* The unacked receipt is released with the context and never learned. */
    TASK_CHECK(lc_sql_count(db, NULL) == 0);
    lc_close(&box);
    return 0;
}

static int case_comp_default_legacy_preserved(void)
{
    const char *db1 = ".task-build/lc-comp-legacy.db";
    const char *db2 = ".task-build/lc-comp-legacy-cand.db";
    const char *db3 = ".task-build/lc-comp-userphrase.db";
    const char *db4 = ".task-build/lc-comp-ctrlnum.db";
    LcBox box;

    /* Default mode: commit learns immediately and commit_id stays 0. */
    remove(db1);
    TASK_CHECK(lc_open(&box, db1, 0) == 0);
    TASK_CHECK(lc_type(&box, "hk4g4") == 0);
    TASK_CHECK(host_enter(&box.host) == 0);
    TASK_CHECK(box.calls == 1);
    TASK_CHECK(strcmp(box.text, LC_TEST_PHRASE) == 0);
    TASK_CHECK(chewing_commit_id(box.host.engine) == 0);
    TASK_CHECK(lc_sql_count(db1, NULL) == 1);
    TASK_CHECK(lc_sql_freq(db1, LC_TEST_PHRASE) > 0);
    lc_close(&box);

    /* Default mode: candidate selection still writes user frequency at once. */
    remove(db2);
    TASK_CHECK(lc_open(&box, db2, 0) == 0);
    TASK_CHECK(lc_type(&box, "hk4") == 0);
    TASK_CHECK(chewing_cand_open(box.host.engine) == 0);
    TASK_CHECK(chewing_cand_choose_by_index(box.host.engine, 0) == 0);
    TASK_CHECK(lc_sql_count(db2, NULL) == 1);
    lc_close(&box);

    /* Explicit chewing_userphrase_add keeps its original meaning in ack mode. */
    remove(db3);
    TASK_CHECK(lc_open(&box, db3, 1) == 0);
    TASK_CHECK(chewing_userphrase_add(box.host.engine, LC_TEST_PHRASE,
                                      LC_BOPOMOFO_TEST) == 1);
    TASK_CHECK(lc_sql_count(db3, NULL) == 1);
    TASK_CHECK(chewing_userphrase_lookup(box.host.engine, LC_TEST_PHRASE,
                                          LC_BOPOMOFO_TEST) > 0);
    lc_close(&box);

    /* CtrlNum phrase adding keeps its original meaning in ack mode. */
    remove(db4);
    TASK_CHECK(lc_open(&box, db4, 1) == 0);
    chewing_set_addPhraseDirection(box.host.engine, 1);
    TASK_CHECK(lc_type(&box, "hk4g4") == 0);
    TASK_CHECK(chewing_handle_CtrlNum(box.host.engine, '2') == 0);
    TASK_CHECK(lc_sql_count(db4, NULL) == 1);
    TASK_CHECK(chewing_userphrase_lookup(box.host.engine, LC_TEST_PHRASE,
                                          LC_BOPOMOFO_TEST) > 0);
    lc_close(&box);

    return 0;
}

/* ====================================================================== */
/* receipts group                                                          */
/* ====================================================================== */

static int case_rec_out_of_order_replay(void)
{
    const char *db = ".task-build/lc-rec-order.db";
    LcBox a, b;
    uint64_t idA, idB, idC;
    int fB, fA;

    remove(db);
    TASK_CHECK(lc_open(&a, db, 1) == 0);
    TASK_CHECK(lc_open(&b, db, 1) == 0);

    TASK_CHECK(lc_type(&a, "hk4g4") == 0);
    TASK_CHECK(host_enter(&a.host) == 0);
    idA = a.id;
    TASK_CHECK(idA != 0 && strcmp(a.text, LC_TEST_PHRASE) == 0);

    TASK_CHECK(lc_type(&b, "hk4g4") == 0);
    TASK_CHECK(host_commit(&b.host) == 0);
    idB = b.id;
    TASK_CHECK(idB != 0 && idB != idA && strcmp(b.text, LC_TEST_PHRASE) == 0);

    /* Unconfirmed fragments are invisible in the shared library. */
    TASK_CHECK(lc_sql_count(db, NULL) == 0);

    /* A receipt cannot be acknowledged through another context. */
    TASK_CHECK(chewing_ack_learning(a.host.engine, idB, 1) == -1);
    TASK_CHECK(chewing_ack_learning(b.host.engine, idA, 1) == -1);

    /* Unknown / zero / null / bad accepted values. */
    TASK_CHECK(chewing_ack_learning(a.host.engine, 0, 1) == -1);
    TASK_CHECK(chewing_ack_learning(NULL, idA, 1) == -1);
    TASK_CHECK(chewing_ack_learning(a.host.engine, UINT64_MAX, 1) == -1);
    TASK_CHECK(chewing_ack_learning(a.host.engine, idA, 2) == -1);
    TASK_CHECK(chewing_ack_learning(a.host.engine, idA, -1) == -1);

    TASK_CHECK(lc_receipt(a.host.engine, idA) != NULL);
    TASK_CHECK(lc_receipt(a.host.engine, idB) == NULL);
    TASK_CHECK(lc_receipt(b.host.engine, idB) != NULL);

    /* Out-of-order acknowledgement: b's newer receipt first. */
    TASK_CHECK(chewing_ack_learning(b.host.engine, idB, 1) == 0);
    TASK_CHECK(lc_sql_count(db, NULL) == 1);
    fB = lc_sql_freq(db, LC_TEST_PHRASE);
    TASK_CHECK(fB > 0);

    /* Reset keeps the historical receipt and mode. */
    TASK_CHECK(chewing_Reset(a.host.engine) == 0);
    TASK_CHECK(lc_reg(a.host.engine)->enabled == 1);
    TASK_CHECK(lc_receipt(a.host.engine, idA) != NULL);
    TASK_CHECK(chewing_ack_learning(a.host.engine, idA, 1) == 0);
    fA = lc_sql_freq(db, LC_TEST_PHRASE);
    TASK_CHECK(fA > fB);

    /* Replaying the same decision is idempotent and adds no frequency. */
    TASK_CHECK(chewing_ack_learning(a.host.engine, idA, 1) == 0);
    TASK_CHECK(lc_sql_freq(db, LC_TEST_PHRASE) == fA);
    TASK_CHECK(chewing_ack_learning(b.host.engine, idB, 1) == 0);
    TASK_CHECK(lc_sql_freq(db, LC_TEST_PHRASE) == fA);

    /* Reverse decisions on decided receipts are rejected. */
    TASK_CHECK(chewing_ack_learning(a.host.engine, idA, 0) == -1);
    TASK_CHECK(chewing_ack_learning(b.host.engine, idB, 0) == -1);
    TASK_CHECK(lc_sql_freq(db, LC_TEST_PHRASE) == fA);

    /* A third fragment, reset then rejected. */
    TASK_CHECK(lc_type(&a, "hk4g4") == 0);
    TASK_CHECK(host_enter(&a.host) == 0);
    idC = a.id;
    TASK_CHECK(idC != 0 && idC != idA && idC != idB);
    TASK_CHECK(chewing_Reset(a.host.engine) == 0);
    TASK_CHECK(chewing_ack_learning(a.host.engine, idC, 0) == 0);
    TASK_CHECK(chewing_ack_learning(a.host.engine, idC, 0) == 0);
    TASK_CHECK(chewing_ack_learning(a.host.engine, idC, 1) == -1);
    TASK_CHECK(lc_sql_count(db, NULL) == 1);
    TASK_CHECK(lc_sql_freq(db, LC_TEST_PHRASE) == fA);

    lc_close(&a);
    lc_close(&b);
    return 0;
}

static int case_rec_reset_delete_lifecycle(void)
{
    const char *db = ".task-build/lc-rec-life.db";
    const char *db2 = ".task-build/lc-rec-delete.db";
    LcBox a, d;
    uint64_t r1, r2, rd;
    LearnReceipt *rc2;

    remove(db);
    TASK_CHECK(lc_open(&a, db, 1) == 0);

    TASK_CHECK(lc_type(&a, "hk4g4") == 0);
    TASK_CHECK(host_enter(&a.host) == 0);
    r1 = a.id;
    TASK_CHECK(r1 != 0);
    TASK_CHECK(chewing_Reset(a.host.engine) == 0);
    TASK_CHECK(lc_receipt(a.host.engine, r1)->status == LEARN_RECEIPT_PENDING);

    TASK_CHECK(lc_type(&a, "hk4g4`31hk4") == 0);
    TASK_CHECK(host_enter(&a.host) == 0);
    r2 = a.id;
    TASK_CHECK(r2 != 0 && r2 != r1);
    TASK_CHECK(lc_reg(a.host.engine)->nreceipts == 2);

    /* While waiting for the host no write transaction is held. */
    TASK_CHECK(sqlite3_get_autocommit(a.host.engine->data->static_data.db) == 1);

    rc2 = lc_receipt(a.host.engine, r2);
    TASK_CHECK(rc2 != NULL && rc2->nitems == 2);

    TASK_CHECK(chewing_ack_learning(a.host.engine, r2, 0) == 0);
    TASK_CHECK(rc2->status == LEARN_RECEIPT_REJECTED);
    TASK_CHECK(chewing_ack_learning(a.host.engine, r2, 0) == 0);
    TASK_CHECK(chewing_ack_learning(a.host.engine, r2, 1) == -1);

    TASK_CHECK(chewing_ack_learning(a.host.engine, r1, 1) == 0);
    TASK_CHECK(lc_sql_count(db, NULL) == 1);
    TASK_CHECK(lc_sql_count(db, LC_TEST_PHRASE) == 1);
    TASK_CHECK(lc_sql_count(db, LC_CE_CHAR) == 0);
    lc_close(&a);

    /* Deleting a context with pending receipts releases them and learns
     * nothing. */
    remove(db2);
    TASK_CHECK(lc_open(&d, db2, 1) == 0);
    TASK_CHECK(lc_type(&d, "hk4g4") == 0);
    TASK_CHECK(host_enter(&d.host) == 0);
    rd = d.id;
    TASK_CHECK(rd != 0);
    TASK_CHECK(lc_sql_count(db2, NULL) == 0);
    lc_close(&d);
    TASK_CHECK(lc_sql_count(db2, NULL) == 0);

    return 0;
}

static int case_rec_global_ids_unique(void)
{
    const char *dbA = ".task-build/lc-rec-uniq-a.db";
    const char *dbB = ".task-build/lc-rec-uniq-b.db";
    const char *dbC = ".task-build/lc-rec-uniq-c.db";
    LcBox a, b, c;
    uint64_t ids[4];
    int i, j;

    remove(dbA); remove(dbB); remove(dbC);
    TASK_CHECK(lc_open(&a, dbA, 1) == 0);
    TASK_CHECK(lc_open(&b, dbB, 1) == 0);
    TASK_CHECK(lc_open(&c, dbC, 1) == 0);

    TASK_CHECK(lc_type(&a, "hk4g4") == 0);
    TASK_CHECK(host_enter(&a.host) == 0);
    ids[0] = a.id;

    TASK_CHECK(lc_type(&b, "hk4g4") == 0);
    TASK_CHECK(host_commit(&b.host) == 0);
    ids[1] = b.id;

    chewing_set_ChiEngMode(c.host.engine, SYMBOL_MODE);
    TASK_CHECK(chewing_get_ChiEngMode(c.host.engine) == SYMBOL_MODE);
    TASK_CHECK(lc_type(&c, "a") == 0);
    ids[2] = c.id;

    TASK_CHECK(lc_type(&a, "hk4g4") == 0);
    TASK_CHECK(host_enter(&a.host) == 0);
    ids[3] = a.id;

    for (i = 0; i < 4; ++i) {
        TASK_CHECK(ids[i] != 0);
        for (j = i + 1; j < 4; ++j) {
            TASK_CHECK(ids[i] != ids[j]);
        }
    }

    /* Each id lives only in its owner registry. */
    TASK_CHECK(lc_receipt(a.host.engine, ids[0]) != NULL);
    TASK_CHECK(lc_receipt(a.host.engine, ids[3]) != NULL);
    TASK_CHECK(lc_receipt(a.host.engine, ids[1]) == NULL);
    TASK_CHECK(lc_receipt(b.host.engine, ids[1]) != NULL);
    TASK_CHECK(lc_receipt(c.host.engine, ids[2]) != NULL);

    TASK_CHECK(chewing_ack_learning(a.host.engine, ids[0], 1) == 0);
    TASK_CHECK(chewing_ack_learning(b.host.engine, ids[1], 1) == 0);
    TASK_CHECK(chewing_ack_learning(c.host.engine, ids[2], 0) == 0);
    TASK_CHECK(chewing_ack_learning(a.host.engine, ids[3], 0) == 0);

    lc_close(&a);
    lc_close(&b);
    lc_close(&c);
    return 0;
}

/* ====================================================================== */
/* storage group                                                           */
/* ====================================================================== */

static int case_stor_shared_latest(void)
{
    const char *db = ".task-build/lc-stor-shared.db";
    LcBox a, b;
    uint64_t ra, rb, rc, rd;
    int fAfterB, fFinal;

    remove(db);
    TASK_CHECK(lc_open(&a, db, 1) == 0);
    TASK_CHECK(lc_open(&b, db, 1) == 0);

    TASK_CHECK(lc_type(&a, "hk4g4") == 0); /* ctx A lifetime 5 */
    TASK_CHECK(host_enter(&a.host) == 0);
    ra = a.id;

    TASK_CHECK(lc_type(&b, "hk4g4") == 0); /* ctx B lifetime 5 */
    TASK_CHECK(host_commit(&b.host) == 0);
    rb = b.id;

    TASK_CHECK(lc_sql_count(db, NULL) == 0);

    /* B accepts first: inserts 測試 with the base frequency. */
    TASK_CHECK(chewing_ack_learning(b.host.engine, rb, 1) == 0);
    TASK_CHECK(lc_sql_count(db, NULL) == 1);
    fAfterB = lc_sql_freq(db, LC_TEST_PHRASE);
    TASK_CHECK(fAfterB > 0);
    TASK_CHECK(lc_sql_time(db, LC_TEST_PHRASE) == 5);

    /* A accepts its older receipt against the latest library state. */
    TASK_CHECK(chewing_ack_learning(a.host.engine, ra, 1) == 0);
    TASK_CHECK(lc_sql_freq(db, LC_TEST_PHRASE) == fAfterB + 1);

    /* Two more receipts, interleaved across the two contexts. */
    TASK_CHECK(lc_type(&a, "hk4g4") == 0); /* A lifetime 10 */
    TASK_CHECK(host_enter(&a.host) == 0);
    rc = a.id;

    TASK_CHECK(lc_type(&b, "hk4g4") == 0); /* B lifetime 10 */
    TASK_CHECK(host_commit(&b.host) == 0);
    rd = b.id;

    TASK_CHECK(chewing_ack_learning(a.host.engine, rc, 1) == 0);
    TASK_CHECK(lc_sql_freq(db, LC_TEST_PHRASE) == fAfterB + 2);
    TASK_CHECK(lc_sql_time(db, LC_TEST_PHRASE) == 10);

    /* B's apply reads the row A just committed; its lower effective age is
     * clamped to zero and the time is not moved backwards. */
    TASK_CHECK(chewing_ack_learning(b.host.engine, rd, 1) == 0);
    fFinal = lc_sql_freq(db, LC_TEST_PHRASE);
    TASK_CHECK(fFinal == fAfterB + 3);
    TASK_CHECK(lc_sql_time(db, LC_TEST_PHRASE) == 10);
    TASK_CHECK(lc_sql_count(db, NULL) == 1);

    lc_close(&a);
    lc_close(&b);
    return 0;
}

static int case_stor_age_clamp(void)
{
    const char *db = ".task-build/lc-stor-age.db";
    LcBox a;
    uint64_t r1, r2, r3;
    int f0, f1;

    remove(db);
    TASK_CHECK(lc_open(&a, db, 1) == 0);

    TASK_CHECK(lc_type(&a, "hk4g4") == 0); /* lifetime 5 */
    TASK_CHECK(host_enter(&a.host) == 0);
    r1 = a.id;
    TASK_CHECK(chewing_ack_learning(a.host.engine, r1, 1) == 0);
    f0 = lc_sql_freq(db, LC_TEST_PHRASE);
    TASK_CHECK(f0 > 0);
    TASK_CHECK(lc_sql_time(db, LC_TEST_PHRASE) == 5);

    /* Second receipt; force this context's lifetime behind the entry time. */
    TASK_CHECK(lc_type(&a, "hk4g4") == 0);
    TASK_CHECK(host_enter(&a.host) == 0);
    r2 = a.id;
    a.host.engine->data->static_data.new_lifetime = 2;
    TASK_CHECK(chewing_ack_learning(a.host.engine, r2, 1) == 0);
    TASK_CHECK(lc_sql_time(db, LC_TEST_PHRASE) == 5); /* not earlier */
    f1 = lc_sql_freq(db, LC_TEST_PHRASE);
    TASK_CHECK(f1 == f0 + 1);                        /* age clamped to 0 */

    /* A later lifetime writes the new time and keeps the formula. */
    TASK_CHECK(lc_type(&a, "hk4g4") == 0);
    TASK_CHECK(host_enter(&a.host) == 0);
    r3 = a.id;
    a.host.engine->data->static_data.new_lifetime = 20;
    TASK_CHECK(chewing_ack_learning(a.host.engine, r3, 1) == 0);
    TASK_CHECK(lc_sql_time(db, LC_TEST_PHRASE) == 20);
    TASK_CHECK(lc_sql_freq(db, LC_TEST_PHRASE) == f0 + 2);

    lc_close(&a);
    return 0;
}

static int case_stor_atomic_retry(void)
{
    const char *db = ".task-build/lc-stor-atomic.db";
    LcBox c;
    uint64_t fid;
    int freq_before_replay;

    remove(db);
    TASK_CHECK(lc_open(&c, db, 1) == 0);

    TASK_CHECK(lc_type(&c, "hk4g4`31hk4") == 0);
    TASK_CHECK(chewing_buffer_Len(c.host.engine) == 4);
    TASK_CHECK(host_enter(&c.host) == 0);
    fid = c.id;
    TASK_CHECK(fid != 0);
    TASK_CHECK(strcmp(c.text, LC_PUNCT_TEXT) == 0);
    TASK_CHECK(lc_receipt(c.host.engine, fid)->nitems == 2);

    /* Second userphrase write is forced to fail by a real SQLite trigger. */
    TASK_CHECK(lc_install_second_word_fault(db) == 0);
    TASK_CHECK(chewing_ack_learning(c.host.engine, fid, 1) == -1);

    /* Whole group rolled back: no phrase rows and the trigger counter's
     * updates were rolled back too. */
    TASK_CHECK(lc_sql_count(db, NULL) == 0);
    TASK_CHECK(lc_sql_int(db, "SELECT n FROM fault_counter") == 0);

    /* Fault removed: the original id retries successfully as one group. */
    TASK_CHECK(lc_sql_exec(db, "DROP TRIGGER fail_second") == 0);
    TASK_CHECK(chewing_ack_learning(c.host.engine, fid, 1) == 0);
    TASK_CHECK(lc_sql_count(db, NULL) == 2);
    TASK_CHECK(lc_sql_count(db, LC_TEST_PHRASE) == 1);
    TASK_CHECK(lc_sql_count(db, LC_CE_CHAR) == 1);
    freq_before_replay = lc_sql_freq(db, LC_TEST_PHRASE);

    /* Decided receipt replay neither re-writes nor increases frequency. */
    TASK_CHECK(chewing_ack_learning(c.host.engine, fid, 1) == 0);
    TASK_CHECK(lc_sql_count(db, NULL) == 2);
    TASK_CHECK(lc_sql_freq(db, LC_TEST_PHRASE) == freq_before_replay);

    lc_close(&c);
    return 0;
}

static int case_stor_failure_then_reject(void)
{
    const char *db = ".task-build/lc-stor-fail-reject.db";
    LcBox c;
    uint64_t fid;

    remove(db);
    TASK_CHECK(lc_open(&c, db, 1) == 0);

    TASK_CHECK(lc_type(&c, "hk4g4`31hk4") == 0);
    TASK_CHECK(host_enter(&c.host) == 0);
    fid = c.id;
    TASK_CHECK(fid != 0);

    TASK_CHECK(lc_install_second_word_fault(db) == 0);
    TASK_CHECK(chewing_ack_learning(c.host.engine, fid, 1) == -1);
    TASK_CHECK(lc_sql_count(db, NULL) == 0);

    /* A failed accept can still be converted into a rejection. */
    TASK_CHECK(chewing_ack_learning(c.host.engine, fid, 0) == 0);
    TASK_CHECK(lc_sql_count(db, NULL) == 0);
    TASK_CHECK(chewing_ack_learning(c.host.engine, fid, 0) == 0);
    TASK_CHECK(chewing_ack_learning(c.host.engine, fid, 1) == -1);

    lc_close(&c);
    return 0;
}

/* ====================================================================== */
/* task table (consumed by task_support/driver.c)                          */
/* ====================================================================== */

const struct task_case task_cases[] = {
    { "composition", "evidence_receipt",          case_comp_evidence },
    { "composition", "reselect_then_cancel",      case_comp_reselect_cancel },
    { "composition", "punctuation_and_suffix",    case_comp_punctuation_suffix },
    { "composition", "prefix_output_isolated",    case_comp_prefix_isolated },
    { "composition", "within_receipt_dedup",       case_comp_within_receipt_dedup },
    { "composition", "pure_symbol_receipt",       case_comp_pure_symbol },
    { "composition", "set_mode_guards",           case_comp_set_guards },
    { "composition", "default_legacy_preserved",  case_comp_default_legacy_preserved },
    { "receipts",    "out_of_order_and_replay",   case_rec_out_of_order_replay },
    { "receipts",    "reset_and_delete_lifecycle", case_rec_reset_delete_lifecycle },
    { "receipts",    "global_ids_unique",         case_rec_global_ids_unique },
    { "storage",     "shared_contexts_latest",    case_stor_shared_latest },
    { "storage",     "age_clamp_and_time",        case_stor_age_clamp },
    { "storage",     "atomic_failure_retry",      case_stor_atomic_retry },
    { "storage",     "failure_then_reject",       case_stor_failure_then_reject },
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
