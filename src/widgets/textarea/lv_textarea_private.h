/**
 * @file lv_textarea_private.h
 *
 */

#ifndef LV_TEXTAREA_PRIVATE_H
#define LV_TEXTAREA_PRIVATE_H

#ifdef __cplusplus
extern "C" {
#endif

/*********************
 *      INCLUDES
 *********************/

#include "../../core/lv_obj_private.h"
#include "../../lvgl_public.h"

#if LV_USE_TEXTAREA

/*********************
 *      DEFINES
 *********************/

/**********************
 *      TYPEDEFS
 **********************/

/** Data of text area */
struct _lv_textarea_t {
    lv_obj_t obj;
    lv_obj_t * label;            /**< Label of the text area */
    char * placeholder_txt;      /**< Place holder label. only visible if text is an empty string */
    lv_point_t placeholder_txt_size; /**Size of the placeholder text */
    char * pwd_tmp;              /**< Used to store the original text in password mode */
    char * pwd_bullet;           /**< Replacement characters displayed in password mode */
    char * accepted_chars;       /**< Only these characters will be accepted. NULL: accept all */
    const char * insert_replace; /**< Text set from `LV_EVENT_INSERT` to replace the inserted text.
                                  *   Kept per object so nested inserts on other text areas
                                  *   cannot overwrite it. */
    uint32_t max_length;         /**< The max. number of characters. 0: no limit */
    uint32_t pwd_show_time;      /**< Time to show characters in password mode before change them to '*' */
    struct {
        int32_t valid_x;         /**< Used when stepping up/down to a shorter line.
                                  *(Used by the library) */
        uint32_t pos;            /**< The current cursor position
                                  *(0: before 1st letter; 1: before 2nd letter ...) */
        lv_area_t area;          /**< Cursor area relative to the Text Area */
        uint32_t txt_byte_pos;   /**< Byte index of the letter after (on) the cursor */
        uint8_t show : 1;        /**< Cursor is visible now or not (Handled by the library) */
        uint8_t click_pos : 1;   /**< 1: Enable positioning the cursor by clicking the text area */
    } cursor;
#if LV_LABEL_TEXT_SELECTION
    uint32_t sel_start;           /**< Temporary values for text selection */
    uint32_t sel_end;
    uint8_t text_sel_in_prog : 1; /**< User is in process of selecting */
    uint8_t text_sel_en : 1;      /**< Text can be selected on this text area */
#endif
    struct {
        char * candidate;        /**< Current composition (preedit) text, owned by the text area */
        uint32_t start;          /**< Codepoint range of the committed text the composition replaces */
        uint32_t end;
        uint32_t sel_start;      /**< Selection inside the candidate (codepoints) */
        uint32_t sel_end;        /**< Selection end inside the candidate: the composition cursor */
        uint32_t saved_cursor;   /**< Committed cursor position remembered on begin */
#if LV_LABEL_TEXT_SELECTION
        uint32_t saved_sel_start; /**< Text selection remembered on begin */
        uint32_t saved_sel_end;
#endif
        uint32_t generation;     /**< Bumped on every composition state change */
        uint8_t active : 1;      /**< A composition session is in progress */
    } composition;
    uint8_t pwd_mode : 1;         /**< Replace characters with '*' */
    uint8_t one_line : 1;         /**< One line mode (ignore line breaks) */
    uint8_t static_accepted_chars : 1; /**<1: Only a pointer is saved in `accepted_chars` */
};


/**********************
 * GLOBAL PROTOTYPES
 **********************/

/**********************
 *      MACROS
 **********************/

#endif /* LV_USE_TEXTAREA != 0 */

#ifdef __cplusplus
} /*extern "C"*/
#endif

#endif /*LV_TEXTAREA_PRIVATE_H*/
