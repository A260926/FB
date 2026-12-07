/**
 * learning_ack.c
 *
 * Optional host-confirmed learning receipts.
 *
 * When chewing_set_learning_ack() is enabled, candidate selection and buffer
 * editing no longer touch the user phrase database.  Every real non-empty
 * commit output is captured as an in-memory receipt carrying the exact output
 * text and the AutoLearnPhrase-derived items (syllables + text + boundaries).
 * The host acknowledges a receipt later; accepted receipts are applied in a
 * single short SQLite transaction, rejected ones are discarded.
 *
 * Receipts are per-context but their ids come from one process-wide monotonic
 * counter, so ids are unique across contexts and never reused.  Receipts live
 * for the lifetime of their ChewingContext; deleting the context frees them
 * without writing anything.
 */

#ifdef HAVE_CONFIG_H
#    include <config.h>
#endif

#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#include "chewing.h"
#include "chewing-private.h"
#include "chewing-utf8-util.h"
#include "learning-ack-private.h"
#include "userphrase-private.h"
#include "bopomofo-private.h"
#include "sqlite3.h"

/* Process-wide id source: non-zero, unique across contexts, never reused. */
static uint64_t g_learning_ack_next_id = 0;

LearningAckRegistry *LearningAckNew(ChewingContext *owner)
{
    LearningAckRegistry *registry;

    registry = (LearningAckRegistry *) calloc(1, sizeof(*registry));
    if (!registry) {
        return NULL;
    }
    registry->owner = owner;
    registry->enabled = 0;
    registry->current_id = 0;
    return registry;
}

void LearningAckFree(LearningAckRegistry *registry)
{
    int i;

    if (!registry) {
        return;
    }
    for (i = 0; i < registry->nreceipts; ++i) {
        free(registry->receipts[i]->items);
        free(registry->receipts[i]);
    }
    free(registry->receipts);
    free(registry);
}

int LearningAckIsEnabled(const ChewingData *pgdata)
{
    return pgdata && pgdata->learn && pgdata->learn->enabled;
}

LearnReceipt *LearningAckFind(const LearningAckRegistry *registry, uint64_t id)
{
    int i;

    if (!registry || id == 0) {
        return NULL;
    }
    for (i = 0; i < registry->nreceipts; ++i) {
        if (registry->receipts[i]->id == id) {
            return registry->receipts[i];
        }
    }
    return NULL;
}

static int LearnItemEqual(const LearnPhraseItem *a, const LearnPhraseItem *b)
{
    int i;

    if (strcmp(a->wordSeq, b->wordSeq) != 0) {
        return 0;
    }
    for (i = 0; i < MAX_PHONE_SEQ_LEN + 1; ++i) {
        if (a->phoneSeq[i] != b->phoneSeq[i]) {
            return 0;
        }
        if (a->phoneSeq[i] == 0) {
            break;
        }
    }
    return 1;
}

/* Same validity checks as UserUpdatePhrase(): syllable count must equal the
 * UTF-8 character count and the phrase must fit the userphrase schema. */
static int LearnItemStorable(const LearnPhraseItem *item)
{
    int phone_len = 0;
    int word_len;

    while (phone_len < MAX_PHONE_SEQ_LEN && item->phoneSeq[phone_len] != 0) {
        ++phone_len;
    }
    word_len = ueStrLen(item->wordSeq);
    return phone_len >= 1 && phone_len == word_len && word_len <= MAX_PHRASE_LEN;
}

uint64_t LearningAckAppendReceipt(LearningAckRegistry *registry, const char *text,
                                 const LearnPhraseItem *items, int nitems)
{
    LearnReceipt *receipt;
    int i;

    if (!registry || !text || !*text) {
        return 0;
    }

    receipt = (LearnReceipt *) calloc(1, sizeof(*receipt));
    if (!receipt) {
        return 0;
    }
    receipt->id = ++g_learning_ack_next_id;
    receipt->owner = registry->owner;
    receipt->status = LEARN_RECEIPT_PENDING;
    strncpy(receipt->text, text, sizeof(receipt->text) - 1);
    receipt->text[sizeof(receipt->text) - 1] = '\0';

    receipt->items = (LearnPhraseItem *) calloc((size_t)(nitems > 0 ? nitems : 1),
                                               sizeof(LearnPhraseItem));
    if (!receipt->items) {
        free(receipt);
        return 0;
    }

    for (i = 0; i < nitems; ++i) {
        int j;
        int duplicate = 0;

        if (!LearnItemStorable(&items[i])) {
            continue;
        }
        for (j = 0; j < receipt->nitems; ++j) {
            if (LearnItemEqual(&receipt->items[j], &items[i])) {
                duplicate = 1;
                break;
            }
        }
        if (duplicate) {
            /* Same text and syllables within one id update only once. */
            continue;
        }
        receipt->items[receipt->nitems++] = items[i];
    }

    if (registry->nreceipts == registry->receipts_cap) {
        int new_cap = registry->receipts_cap ? registry->receipts_cap * 2 : 16;
        LearnReceipt **grown = (LearnReceipt **) realloc(registry->receipts,
                                                         (size_t) new_cap * sizeof(*grown));
        if (!grown) {
            free(receipt->items);
            free(receipt);
            return 0;
        }
        registry->receipts = grown;
        registry->receipts_cap = new_cap;
    }
    registry->receipts[registry->nreceipts++] = receipt;
    registry->current_id = receipt->id;

    return receipt->id;
}

static int AckExecSql(sqlite3 *db, const char *sql)
{
    char *errmsg = NULL;
    int rc;

    rc = sqlite3_exec(db, sql, NULL, NULL, &errmsg);
    if (errmsg) {
        sqlite3_free(errmsg);
    }
    return rc == SQLITE_OK ? 0 : -1;
}

/* Apply every item of one receipt inside a single short transaction. */
static int LearningAckApply(ChewingContext *ctx, LearnReceipt *receipt)
{
    ChewingData *pgdata = ctx->data;
    sqlite3 *db;
    int i;

    if (!pgdata || !pgdata->static_data.db) {
        return -1;
    }
    db = pgdata->static_data.db;

    /* Waiting for the host never holds a write transaction: we only begin
     * one here, at acknowledgement time. */
    if (AckExecSql(db, "BEGIN") != 0) {
        return -1;
    }

    for (i = 0; i < receipt->nitems; ++i) {
        if (UserUpdatePhraseAckItem(pgdata, receipt->items[i].phoneSeq,
                                    receipt->items[i].wordSeq,
                                    (int) pgdata->static_data.new_lifetime) != 0) {
            AckExecSql(db, "ROLLBACK");
            return -1;
        }
    }

    if (AckExecSql(db, "COMMIT") != 0) {
        AckExecSql(db, "ROLLBACK");
        return -1;
    }
    return 0;
}

CHEWING_API int chewing_set_learning_ack(ChewingContext *ctx, int enabled)
{
    LearningAckRegistry *registry;
    ChewingData *pgdata;

    if (!ctx || !ctx->data || !ctx->data->learn) {
        return -1;
    }
    if (enabled != 0 && enabled != 1) {
        return -1;
    }
    registry = ctx->data->learn;

    /* Re-setting the current mode is always a successful no-op. */
    if (registry->enabled == enabled) {
        return 0;
    }

    pgdata = ctx->data;

    /* Switching is only allowed from a quiescent editing state. */
    if (pgdata->chiSymbolBufLen != 0) {
        return -1;               /* composition text still present */
    }
    if (BopomofoIsEntering(&pgdata->bopomofoData)) {
        return -1;               /* unfinished syllable */
    }
    if (pgdata->bSelect) {
        return -1;               /* candidate window open */
    }
    if (ctx->output && (ctx->output->keystrokeRtn & KEYSTROKE_COMMIT)) {
        return -1;               /* a commit output is still current */
    }

    registry->enabled = enabled;
    if (!enabled) {
        registry->current_id = 0;
    }
    return 0;
}

CHEWING_API uint64_t chewing_commit_id(const ChewingContext *ctx)
{
    const LearningAckRegistry *registry;

    if (!ctx || !ctx->data || !ctx->data->learn) {
        return 0;
    }
    registry = ctx->data->learn;
    if (!registry->enabled) {
        return 0;
    }
    /* The id describes the commit currently sitting in the output buffer;
     * a later input operation without a commit replaces keystrokeRtn and
     * makes the value read as 0. */
    if (!ctx->output || !(ctx->output->keystrokeRtn & KEYSTROKE_COMMIT)) {
        return 0;
    }
    return registry->current_id;
}

CHEWING_API int chewing_ack_learning(ChewingContext *ctx, uint64_t id, int accepted)
{
    LearningAckRegistry *registry;
    LearnReceipt *receipt;

    if (!ctx || !ctx->data || !ctx->data->learn) {
        return -1;
    }
    if (accepted != 0 && accepted != 1) {
        return -1;
    }
    if (id == 0) {
        return -1;
    }
    registry = ctx->data->learn;
    receipt = LearningAckFind(registry, id);

    /* Unknown id, or an id belonging to another context. */
    if (!receipt || receipt->owner != ctx) {
        return -1;
    }

    if (receipt->status == LEARN_RECEIPT_ACCEPTED) {
        /* Replaying the same decision is idempotent and adds no frequency. */
        return accepted == 1 ? 0 : -1;
    }
    if (receipt->status == LEARN_RECEIPT_REJECTED) {
        return accepted == 0 ? 0 : -1;
    }

    /* Pending, or a previous accept attempt failed and left the receipt
     * retryable. */
    if (accepted == 0) {
        receipt->status = LEARN_RECEIPT_REJECTED;
        return 0;
    }

    if (LearningAckApply(ctx, receipt) == 0) {
        receipt->status = LEARN_RECEIPT_ACCEPTED;
        return 0;
    }
    /* Storage failure: transaction rolled back; keep the id pending so the
     * host may retry accept or switch to reject. */
    return -1;
}
