/*
 * chewingio.h
 *
 * Copyright (c) 1999, 2000, 2001
 *      Lu-chuan Kung and Kang-pen Chen.
 *      All rights reserved.
 *
 * Copyright (c) 2004, 2005, 2008
 *      libchewing Core Team. See ChangeLog for details.
 *
 * See the file "COPYING" for information on usage and redistribution
 * of this file.
 */

/* *INDENT-OFF* */
#ifndef _CHEWING_IO_H
#define _CHEWING_IO_H
/* *INDENT-ON* */

/*! \file chewingio.h
 *  \brief Chewing I/O module
 *  \author libchewing Core Team
 */

#include <stdint.h>

#include "global.h"

#define KEYSTROKE_IGNORE 1
#define KEYSTROKE_COMMIT 2
#define KEYSTROKE_BELL 4
#define KEYSTROKE_ABSORB 8

/*! \name Series of functions handling key stroke.
 */

/*@{*/
/**
 * @brief Handle the input key stroke: Space
 * @param ctx Chewing IM context
 */
CHEWING_API int chewing_handle_Space(ChewingContext *ctx);

/**
 * @brief Handle the input key stroke: Escape
 * @param ctx Chewing IM context
 */
CHEWING_API int chewing_handle_Esc(ChewingContext *ctx);

/**
 * @brief Handle the input key stroke: Enter/Return
 * @param ctx Chewing IM context
 */
CHEWING_API int chewing_handle_Enter(ChewingContext *ctx);

/**
 * @brief Handle the input key stroke: Delete
 * @param ctx Chewing IM context
 */
CHEWING_API int chewing_handle_Del(ChewingContext *ctx);

/**
 * @brief Handle the input key stroke: Backspace
 * @param ctx Chewing IM context
 */
CHEWING_API int chewing_handle_Backspace(ChewingContext *ctx);

/**
 * @brief Handle the input key stroke: Tab
 * @param ctx Chewing IM context
 */
CHEWING_API int chewing_handle_Tab(ChewingContext *ctx);

/**
 * @brief Handle the input key stroke: Shift + Left
 * @param ctx Chewing IM context
 */
CHEWING_API int chewing_handle_ShiftLeft(ChewingContext *ctx);

/**
 * @brief Handle the input key stroke: Left
 * @param ctx Chewing IM context
 */
CHEWING_API int chewing_handle_Left(ChewingContext *ctx);

/**
 * @brief Handle the input key stroke: Shift + Right
 * @param ctx Chewing IM context
 */
CHEWING_API int chewing_handle_ShiftRight(ChewingContext *ctx);

/**
 * @brief Handle the input key stroke: Right
 * @param ctx Chewing IM context
 */
CHEWING_API int chewing_handle_Right(ChewingContext *ctx);

/**
 * @brief Handle the input key stroke: Up
 * @param ctx Chewing IM context
 */
CHEWING_API int chewing_handle_Up(ChewingContext *ctx);

/**
 * @brief Handle the input key stroke: Home
 * @param ctx Chewing IM context
 */
CHEWING_API int chewing_handle_Home(ChewingContext *ctx);

/**
 * @brief Handle the input key stroke: End
 * @param ctx Chewing IM context
 */

CHEWING_API int chewing_handle_End(ChewingContext *ctx);

/**
 * @brief Handle the input key stroke: PageUp
 * @param ctx Chewing IM context
 */
CHEWING_API int chewing_handle_PageUp(ChewingContext *ctx);

/**
 * @brief Handle the input key stroke: PageDown
 * @param ctx Chewing IM context
 */
CHEWING_API int chewing_handle_PageDown(ChewingContext *ctx);

/**
 * @brief Handle the input key stroke: Down
 * @param ctx Chewing IM context
 */
CHEWING_API int chewing_handle_Down(ChewingContext *ctx);

/**
 * @brief Handle the input key stroke: Capslock
 * @param ctx Chewing IM context
 */
CHEWING_API int chewing_handle_Capslock(ChewingContext *ctx);

/**
 * @brief Handle the input key stroke: casual key
 * @param ctx Chewing IM context
 * @param key scan code of key stroke
 */
CHEWING_API int chewing_handle_Default(ChewingContext *ctx, int key);

/**
 * @brief Handle the input key stroke: Ctrl + Number-key
 * @param ctx Chewing IM context
 * @param key scan code of number key
 */
CHEWING_API int chewing_handle_CtrlNum(ChewingContext *ctx, int key);

/**
 * @brief Handle the input key stroke: Shift + Space
 * @param ctx Chewing IM context
 */
CHEWING_API int chewing_handle_ShiftSpace(ChewingContext *ctx);

/**
 * @brief Handle the input key stroke: double Tab
 * @param ctx Chewing IM context
 */
CHEWING_API int chewing_handle_DblTab(ChewingContext *ctx);

/**
 * @brief Handle the input key stroke: Numlock (keypad)
 * @param ctx Chewing IM context
 * @param key scan code of number key
 */
CHEWING_API int chewing_handle_Numlock(ChewingContext *ctx, int key);

/*@}*/


/*! \name Chewing IM Instance Management
 */

/*@{*/
/**
 * @brief Create new handle of the instance for Chewing IM
 * @see chewing_delete()
 */
CHEWING_API ChewingContext *chewing_new();

/**
 * @brief Release the handle and internal memory by given Chewing instance
 * @see chewing_new()
 *
 * @param ctx Chewing IM context
 */
CHEWING_API void chewing_delete(ChewingContext *ctx);

/**
 * @brief Release memory allocated used by given pointer used in APIs
 */
CHEWING_API void chewing_free(void *);

/*@}*/


/*! \name Chewing IM Setup
 */

/**
 * @brief Reset all settings
 *
 * @param ctx
 * @return If successed than return 0
 */
CHEWING_API int chewing_Reset(ChewingContext *ctx);

/*@}*/

/*! \name Keyboard mapping
 */

/*@{*/
/**
 * @brief Set keyboard mapping type
 *
 * @param ctx
 * @param kbtype index number of keyboard mapping type from KBStr2Num
 * @return If successed then return 0
 */
CHEWING_API int chewing_set_KBType(ChewingContext *ctx, int kbtype);

/**
 * @brief Get keyboard mapping type
 *
 * @param ctx
 * @return If successed then return keyboard mapping type from KBStr2Num
 */
CHEWING_API int chewing_get_KBType(const ChewingContext *ctx);

/**
 * @brief Get keyboard mapping type in C-style string format
 * @see KBStr2Num()
 *
 * @param ctx
 * @return The name of the current keyboard layout. The caller must free it.
 */
CHEWING_API char *chewing_get_KBString(const ChewingContext *ctx);

/**
 * @brief Get the index number of keyboard mapping type from given string
 *
 * @param str[] name of kbtype eg. "KB_HSU"
 */
CHEWING_API int chewing_KBStr2Num(const char str[]);

/*@}*/


/*! \name Operating language mode of Chewing IM
 */

/*@{*/
/**
 * @brief Set the operating language mode of Chewing IM.
 *
 * @param ctx
 * @param mode CHINESE_MODE or ENGLISH_MODE
 */
CHEWING_API void chewing_set_ChiEngMode(ChewingContext *ctx, int mode);

/**
 * @brief Get current operating language mode: English / Chinese
 *
 * @param ctx
 *
 * @return CHINESE_MODE or ENGLISH_MODE
 */
CHEWING_API int chewing_get_ChiEngMode(const ChewingContext *ctx);

/*@*/


/*! \name Shape mode of output symbols
 */

/*@{*/
/**
 * @brief Set the shape mode of output symbols: full-shape / half-shape
 *
 * @param ctx
 * @param mode FULLSHAPE_MODE or HALFSHAPE_MODE
 */
CHEWING_API void chewing_set_ShapeMode(ChewingContext *ctx, int mode);

/**
 * @brief Get current shape mode of output symbols
 *
 * @param ctx
 *
 * @return FULLSHAPE_MODE or HALFSHAPE_MODE
 */
CHEWING_API int chewing_get_ShapeMode(const ChewingContext *ctx);

/*@}*/


/*! \name Number of selection candidate per page
 */

/*@{*/
/**
 * @brief Set the number of selection candidate per page
 *
 * @param ctx
 * @param n number of selection candidate
 */
CHEWING_API void chewing_set_candPerPage(ChewingContext *ctx, int n);

/**
 * @brief Get the number of selection candidate per page
 *
 * @param ctx
 */
CHEWING_API int chewing_get_candPerPage(const ChewingContext *ctx);

/*@}*/


/*! \name Maximum length of Chinese symbols
 */

/*@{*/
/**
 * @brief Set the maximum length of Chinese symbols
 *
 * @param ctx
 * @param n maximum length
 */
CHEWING_API void chewing_set_maxChiSymbolLen(ChewingContext *ctx, int n);

/**
 * @brief Get the maximum length of Chinese symbols
 *
 * @param ctx
 */
CHEWING_API int chewing_get_maxChiSymbolLen(const ChewingContext *ctx);

/*@}*/


/*! \name Key sequence for selecting phrases
 */

/*@{*/
/**
 * @brief Set the key sequence for selecting phrases
 *
 * @param ctx
 * @param selkeys
 * @param len
 */
CHEWING_API void chewing_set_selKey(ChewingContext *ctx, const int *selkeys, int len);

/**
 * @brief Get the key sequence for selecting phrases
 *
 * @param ctx
 */
CHEWING_API int *chewing_get_selKey(const ChewingContext *ctx);

/*@}*/


/*! \name Direction of adding new user-defined phrases
 */

/*@{*/
/**
 * @brief Set the direction of adding new user-defined phrases
 *
 * @param ctx
 * @param direction
 */
CHEWING_API void chewing_set_addPhraseDirection(ChewingContext *ctx, int direction);

/**
 * @brief Get the direction of adding new user-defined phrases
 *
 * @param ctx
 */
CHEWING_API int chewing_get_addPhraseDirection(const ChewingContext *ctx);

/*@}*/


/*! \name Behavior whether if space key is regarded as selection key
 */

/*@{*/
/**
 * @brief Set the behavior whether if space key is regarded as selection key
 *
 * @param ctx
 * @param mode
 */
CHEWING_API void chewing_set_spaceAsSelection(ChewingContext *ctx, int mode);

/**
 * @brief Get the behavior if space key is regarded as selection key or not
 *
 * @param ctx
 */
CHEWING_API int chewing_get_spaceAsSelection(const ChewingContext *ctx);

/*@}*/


/*! \name Behavior whether if Escape should clean all buffer
 */

/*@{*/
/**
 * @brief Set the behavior whether if Escape key should clean all buffer
 *
 * @param ctx
 * @param mode
 */
CHEWING_API void chewing_set_escCleanAllBuf(ChewingContext *ctx, int mode);

/**
 * @brief Get the behavior whether if Escape key should clean all buffer
 *
 * @param ctx
 */
CHEWING_API int chewing_get_escCleanAllBuf(const ChewingContext *ctx);

/*@}*/


/*! \name Behavior of automatically shifting cursor after selection
 */

/*@{*/
/**
 * @brief Set the behavior of automatically shifting cursor after selection
 *
 * @param ctx
 * @param mode
 */
CHEWING_API void chewing_set_autoShiftCur(ChewingContext *ctx, int mode);

/**
 * @brief Get the behavior of automatically shifting cursor after selection
 *
 * @param ctx
 */
CHEWING_API int chewing_get_autoShiftCur(const ChewingContext *ctx);

/*@}*/


/*! \name Operating mode during easy symbol input
 */

/*@{*/
/**
 * @brief Set the operating mode during easy symbol input
 *
 * @param ctx
 * @param mode
 */
CHEWING_API void chewing_set_easySymbolInput(ChewingContext *ctx, int mode);

/**
 * @brief Get the operating mode during easy symbol input
 *
 * @param ctx
 */
CHEWING_API int chewing_get_easySymbolInput(const ChewingContext *ctx);

/*@}*/


/*! \name Behavior for phrase choice to be rearward or not
 */

/*@{*/
/**
 * @brief Set the behavior for phrase choice to be rearward or not
 *
 * @param ctx
 * @param mode
 */
CHEWING_API void chewing_set_phraseChoiceRearward(ChewingContext *ctx, int mode);

/**
 * @brief Get the behavior for phrase choice to be rearward or not
 *
 * @param ctx
 */
CHEWING_API int chewing_get_phraseChoiceRearward(const ChewingContext *ctx);

/*@}*/


/*! \name Phonetic sequence in Chewing internal state machine
 */

/*@{*/
/**
 * @brief Get phonetic sequence in Chewing internal state machine
 *
 * @param ctx
 */
CHEWING_API unsigned short *chewing_get_phoneSeq(const ChewingContext *ctx);

/**
 * @brief Get the length of phonetic sequence in Chewing internal state machine
 *
 * @param ctx
 */
CHEWING_API int chewing_get_phoneSeqLen(const ChewingContext *ctx);

/*@}*/

CHEWING_API void chewing_set_logger(ChewingContext *ctx,
                                    void (*logger) (void *data, int level, const char *fmt, ...), void *data);

CHEWING_API int chewing_userphrase_enumerate(ChewingContext *ctx);

CHEWING_API int chewing_userphrase_has_next(ChewingContext *ctx, unsigned int *phrase_len, unsigned int *bopomofo_len);

CHEWING_API int chewing_userphrase_get(ChewingContext *ctx,
                                       char *phrase_buf, unsigned int phrase_len,
                                       char *bopomofo_buf, unsigned int bopomofo_len);

CHEWING_API int chewing_userphrase_add(ChewingContext *ctx, const char *phrase_buf, const char *bopomofo_buf);

CHEWING_API int chewing_userphrase_remove(ChewingContext *ctx, const char *phrase_buf, const char *bopomofo_buf);

CHEWING_API int chewing_userphrase_lookup(ChewingContext *ctx, const char *phrase_buf, const char *bopomofo_buf);

CHEWING_API int chewing_cand_list_first(ChewingContext *ctx);
CHEWING_API int chewing_cand_list_last(ChewingContext *ctx);
CHEWING_API int chewing_cand_list_has_next(ChewingContext *ctx);
CHEWING_API int chewing_cand_list_has_prev(ChewingContext *ctx);
CHEWING_API int chewing_cand_list_next(ChewingContext *ctx);
CHEWING_API int chewing_cand_list_prev(ChewingContext *ctx);

CHEWING_API int chewing_commit_preedit_buf(ChewingContext *ctx);
CHEWING_API int chewing_clean_preedit_buf(ChewingContext *ctx);

CHEWING_API int chewing_clean_bopomofo_buf(ChewingContext *ctx);

/*! \name Confirmed (host-acknowledged) learning
 *
 * By default libchewing learns immediately: choosing a candidate updates the
 * user phrase frequency, and committing a buffer runs AutoLearnPhrase.
 *
 * When confirmed learning is enabled with chewing_set_learning_ack(), no
 * frequency is written while the user is still composing, reselecting or
 * editing.  Every real non-empty commit output is recorded as a receipt with
 * a process-wide unique non-zero id (see chewing_commit_id()); the host later
 * decides with chewing_ack_learning() whether that fragment was accepted by
 * the editor.  Accepted receipts are learned in one short transaction;
 * rejected receipts are discarded.  Receipts survive further input,
 * reselecting, deletion, clearing and chewing_Reset(); they are released when
 * the context is deleted without being learned.
 */
/*@{*/
/**
 * @brief Enable or disable host-confirmed learning.
 *
 * @param ctx Chewing IM context
 * @param enabled 0 to keep the legacy immediate-learning behavior (default),
 *                1 to record commit receipts and learn only on acknowledgement
 * @return 0 on success; -1 for a null context, an invalid value (not 0/1), or
 *         when the mode cannot be switched while composition text, an
 *         unfinished syllable, an open candidate window or an unconsumed
 *         commit is present.  Setting the mode to the current value always
 *         succeeds and changes no state.
 */
CHEWING_API int chewing_set_learning_ack(ChewingContext *ctx, int enabled);

/**
 * @brief Get the receipt id of the latest commit output.
 *
 * The id is non-zero for every real non-empty commit produced while confirmed
 * learning is enabled (including pure-symbol outputs, which carry no learning
 * items).  Repeated reads for the same output return the same id; after the
 * next input operation that produces no new output the value is 0.  Returns 0
 * when confirmed learning is disabled, for a null context, or when there is no
 * current commit.  Ids are unique across contexts within one process and are
 * never reused; a receipt can only be acknowledged by its owning context.
 */
CHEWING_API uint64_t chewing_commit_id(const ChewingContext *ctx);

/**
 * @brief Acknowledge a previously recorded commit receipt.
 *
 * @param ctx Chewing IM context that owns the receipt
 * @param id receipt id returned by chewing_commit_id() (or captured from the
 *           host submission callback)
 * @param accepted 1 to learn the receipt's items atomically, 0 to discard them
 * @return 0 when the decision was applied (or the same decision is replayed
 *         for an already decided receipt); -1 for a null context, an unknown
 *         or foreign id, id 0, an invalid accepted value, a reverse decision
 *         on a decided receipt, or a storage failure.  A failed accept keeps
 *         the receipt pending so the same id can be retried (or changed to a
 *         rejection).
 */
CHEWING_API int chewing_ack_learning(ChewingContext *ctx, uint64_t id, int accepted);
/*@}*/

CHEWING_API ChewingContext *chewing_new2(const char *syspath,
                                         const char *userpath,
                                         void (*logger) (void *data, int level, const char *fmt, ...),
                                         void *loggerdata);

/* *INDENT-OFF* */
#endif                          /* _CHEWING_IO_H */
/* *INDENT-ON* */
