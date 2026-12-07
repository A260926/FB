#ifndef TERMINAL_INPUT_H
#define TERMINAL_INPUT_H

#include "key.h"
#include "terminal.h"
#include "util/macros.h"

// Read one decoded input event, preserving both the KeyCode channel
// (for binding lookup) and the Kitty associated-text channel.
KeyEvent term_read_key_event(Terminal *term, unsigned int esc_timeout_ms) NONNULL_ARGS;

// KeyCode-only wrapper around term_read_key_event(); associated text
// is discarded. Used by the prompt/showkey/any-key paths and other
// callers that only need the key channel.
KeyCode term_read_input(Terminal *term, unsigned int esc_timeout_ms) NONNULL_ARGS;

#endif
