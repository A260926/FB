/**
 * learning-ack-private.h
 *
 * Host-confirmed (acknowledged) learning receipts.
 *
 * The public API is declared in chewingio.h; this header exposes the
 * per-context receipt registry and the capture/apply hooks used by the
 * engine internals and by the contract test.
 */

/* *INDENT-OFF* */
#ifndef _CHEWING_LEARNING_ACK_PRIVATE_H
#define _CHEWING_LEARNING_ACK_PRIVATE_H
/* *INDENT-ON* */

#ifdef HAVE_CONFIG_H
#    include <config.h>
#endif

#ifdef HAVE_INTTYPES_H
#    include <inttypes.h>
#elif defined HAVE_STDINT_H
#    include <stdint.h>
#endif

#include "chewing-private.h"

/* One derived AutoLearn item: a syllable sequence plus its committed text. */
typedef struct LearnPhraseItem {
    uint16_t phoneSeq[MAX_PHONE_SEQ_LEN + 1];
    char wordSeq[MAX_PHONE_SEQ_LEN * MAX_UTF8_SIZE + 1];
} LearnPhraseItem;

typedef enum LearnReceiptStatus {
    LEARN_RECEIPT_PENDING = 0,   /* not decided, or an accept attempt failed */
    LEARN_RECEIPT_ACCEPTED = 1,
    LEARN_RECEIPT_REJECTED = 2
} LearnReceiptStatus;

typedef struct LearnReceipt {
    uint64_t id;
    ChewingContext *owner;
    int status;
    /** Exact output fragment text handed to the host. */
    char text[MAX_PHONE_SEQ_LEN * MAX_UTF8_SIZE + 1];
    /** Deduped learning items derived with the AutoLearnPhrase rules. */
    LearnPhraseItem *items;
    int nitems;
} LearnReceipt;

typedef struct LearningAckRegistry {
    ChewingContext *owner;
    int enabled;
    /** Id of the commit currently represented by ctx->output. */
    uint64_t current_id;
    LearnReceipt **receipts;
    int nreceipts;
    int receipts_cap;
} LearningAckRegistry;

LearningAckRegistry *LearningAckNew(ChewingContext *owner);
void LearningAckFree(LearningAckRegistry *registry);

int LearningAckIsEnabled(const ChewingData *pgdata);

/**
 * @brief Append a receipt for a captured output fragment.  Items that are not
 *        storable (phone/text length mismatch or phrase too long) are
 *        dropped, and identical (phone sequence, text) items within the same
 *        receipt are collapsed to one.
 * @return the assigned receipt id.
 */
uint64_t LearningAckAppendReceipt(LearningAckRegistry *registry, const char *text,
                                 const LearnPhraseItem *items, int nitems);

/**
 * @brief Build the AutoLearn items for the committed prefix and store a
 *        receipt.  Called before the buffer is cleared or left-trimmed.
 * @param preedit_len number of leading preeditBuf entries that form the
 *                    actual output fragment (the same length passed to
 *                    WriteChiSymbolToCommitBuf)
 * @return the newly assigned non-zero receipt id, or 0 when ack mode is off
 *         or the fragment carries no text.
 */
uint64_t LearningAckCaptureCommit(ChewingData *pgdata, int preedit_len);

LearnReceipt *LearningAckFind(const LearningAckRegistry *registry, uint64_t id);

/* The transactional SQLite item writer is declared in userphrase-private.h
 * (UserUpdatePhraseAckItem). */

/* *INDENT-OFF* */
#endif
/* *INDENT-ON* */
