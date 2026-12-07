#ifndef TERMINAL_KEY_H
#define TERMINAL_KEY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "util/macros.h"

enum {
    // Buffer size for keycode_to_str()
    KEYCODE_STR_BUFSIZE = 32 // next_pow2(sizeof("QUERY REPLY; 0x12345678"))
};

// Maximum number of Unicode scalars that may be carried by the
// associated-text field of a single Kitty keyboard protocol packet
// (CSI key ; mods ; text:codepoints u).
#define KEY_EVENT_MAX_TEXT_SCALARS 32

// A valid Unicode scalar encodes to at most 4 UTF-8 bytes, plus NUL
#define KEY_EVENT_TEXT_SIZE (KEY_EVENT_MAX_TEXT_SCALARS * 4 + 1)

// NOLINTNEXTLINE(readability-enum-initial-value,cert-int09-c)
enum {
    KEY_NONE = 0,
    KEY_TAB = '\t',
    KEY_ENTER = '\n',
    KEY_SPACE = ' ',

    // This is the maximum Unicode codepoint allowed by RFC 3629.
    // When stored in a 32-bit integer, it only requires the first
    // 21 low-order bits, leaving 11 high-order bits available to
    // be used as bit flags.
    KEY_UNICODE_MAX = 0x10FFFF, // UNICODE_MAX_VALID_CODEPOINT
    KEY_MASK = 0x1FFFFF, // (1 << 21) - 1

    // In addition to the 11 unused, high-order bits, there are also
    // 983,042 unused values in the range from KEY_UNICODE_MAX + 1 to
    // KEY_MASK, which can be used to represent special keys.
    KEY_SPECIAL_MIN = KEY_UNICODE_MAX + 1,

    // Note: these must be kept in sync with the array of names in key.c
    KEY_ESCAPE = KEY_SPECIAL_MIN,
    KEY_BACKSPACE,
    KEY_INSERT,
    KEY_DELETE,
    KEY_HOME,
    KEY_END,
    KEY_PAGE_UP,
    KEY_PAGE_DOWN,
    KEY_UP,
    KEY_DOWN,
    KEY_RIGHT,
    KEY_LEFT,
    KEY_BEGIN, // Keypad '5'
    KEY_SCROLL_LOCK,
    KEY_PRINT_SCREEN,
    KEY_PAUSE,
    KEY_MENU,
    KEY_F1,
    KEY_F2,
    KEY_F3,
    KEY_F4,
    KEY_F5,
    KEY_F6,
    KEY_F7,
    KEY_F8,
    KEY_F9,
    KEY_F10,
    KEY_F11,
    KEY_F12,
    KEY_F13,
    KEY_F14,
    KEY_F15,
    KEY_F16,
    KEY_F17,
    KEY_F18,
    KEY_F19,
    KEY_F20,
    KEY_F21,
    KEY_F22,
    KEY_F23,
    KEY_F24,
    KEY_F25,
    KEY_F26,
    KEY_F27,
    KEY_F28,
    KEY_F29,
    KEY_F30,
    KEY_F31,
    KEY_F32,
    KEY_F33,
    KEY_F34,
    KEY_F35,

    KEY_SPECIAL_MAX = KEY_F35,
    NR_SPECIAL_KEYS = KEY_SPECIAL_MAX - KEY_SPECIAL_MIN + 1,

    // In-band signalling for non-key events
    KEYCODE_DETECTED_PASTE = KEY_SPECIAL_MAX + 1,
    KEYCODE_BRACKETED_PASTE,
    KEYCODE_REDRAW, // Like KEY_NONE, but triggering a redraw
    KEY_IGNORE,

    // Modifier bit flags (as described above)
    // See also: decode_modifiers()
    KEYCODE_MODIFIER_OFFSET = 21,
    MOD_SHIFT =  1 << KEYCODE_MODIFIER_OFFSET,
    MOD_META  =  2 << KEYCODE_MODIFIER_OFFSET,
    MOD_CTRL  =  4 << KEYCODE_MODIFIER_OFFSET,
    MOD_SUPER =  8 << KEYCODE_MODIFIER_OFFSET,
    MOD_HYPER = 16 << KEYCODE_MODIFIER_OFFSET,
    MOD_MASK  = MOD_SHIFT | MOD_META | MOD_CTRL | MOD_SUPER | MOD_HYPER,

    // If this bit is set, all other bits correspond to TermFeatureFlags.
    // This is used by the functions in query.c to communicate replies to
    // term_read_input(), although such values are handled entirely within
    // that function and are never present in KeyCode values it returns.
    KEYCODE_QUERY_REPLY_BIT = 1u << 30,
};

typedef uint32_t KeyCode;

static inline KeyCode keycode_get_key(KeyCode k)
{
    return k & KEY_MASK;
}

static inline KeyCode keycode_get_modifiers(KeyCode k)
{
    return k & MOD_MASK;
}

// One decoded terminal input event, preserving BOTH channels carried
// by a Kitty keyboard protocol packet:
//
// • `key`  - the normalized KeyCode (with modifiers), used for
//            key-binding lookup exactly as before
// • `text` - the complete associated text, as NUL-terminated UTF-8
//            (empty when the packet has no associated-text field)
//
// A packet may carry both (e.g. `ESC[97;1;233u` has key 'a' and text
// "é"). The mode dispatch decides which channel is authoritative:
// command modifiers always route `key` through binding lookup and
// discard `text`; otherwise the whole `text` string is submitted when
// the current mode accepts text insertion.
typedef struct {
    KeyCode key;
    char text[KEY_EVENT_TEXT_SIZE]; // Associated UTF-8 text (NUL-terminated)
    uint8_t text_len;                // Number of UTF-8 bytes in `text` (excluding NUL)
    uint8_t nscalars;               // Number of Unicode scalars in `text`
    bool release;                   // Kitty event-type 3 (key release)
} KeyEvent;

static inline bool key_event_has_text(const KeyEvent *ev)
{
    return ev->text_len != 0;
}

// Modifier bits that force a packet through command-key/binding
// routing rather than text insertion. Shift alone is excluded, so
// Shift+printable packets still submit their associated text.
static inline KeyCode key_event_command_modifiers(const KeyEvent *ev)
{
    return ev->key & (MOD_CTRL | MOD_META | MOD_SUPER | MOD_HYPER);
}

// True for events that carry nothing at all (no key, no text and not
// a release), i.e. ones the input loop should simply skip.
static inline bool key_event_is_empty(const KeyEvent *ev)
{
    return ev->key == KEY_NONE && ev->text_len == 0 && !ev->release;
}

KeyCode keycode_from_str(const char *str) NONNULL_ARGS WARN_UNUSED_RESULT;
size_t keycode_to_str(KeyCode key, char buf[static KEYCODE_STR_BUFSIZE]) NONNULL_ARGS;

#endif
