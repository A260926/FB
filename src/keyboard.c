#include "vterm_internal.h"

#include <stdio.h>
#include <string.h>

#include "utf8.h"

/* ======================================================================
 * Kitty keyboard protocol progressive enhancement
 *
 * Only the first three negotiated bits are implemented and reported:
 *   1 (0x01) Disambiguate escape codes
 *   2 (0x02) Report press/repeat/release event types
 *   8 (0x08) Report all keys (including ordinary text) as key events
 * Other flag bits are accepted on the wire but ignored and masked out
 * of every stored/query-reported mask.
 * ====================================================================== */

#define KBD_FLAG_DISAMBIGUATE   0x01u
#define KBD_FLAG_EVENT_TYPES    0x02u
#define KBD_FLAG_ALL_KEYS       0x08u
#define KBD_FLAG_SUPPORTED_MASK \
  (KBD_FLAG_DISAMBIGUATE | KBD_FLAG_EVENT_TYPES | KBD_FLAG_ALL_KEYS) /* 0x0b */

void vterm_kbd_stacks_reset(VTermState *state)
{
  int buf, i;
  for(buf = 0; buf < 2; buf++) {
    state->kbd_stack[buf].depth = 1;
    state->kbd_stack[buf].flags[0] = 0;
    for(i = 1; i < VTERM_KBD_STACK_DEPTH_MAX; i++)
      state->kbd_stack[buf].flags[i] = 0;
  }
}

static VTermKbdFlagStack *kbd_active_stack(VTermState *state)
{
  int idx = state->mode.alt_screen ? BUFIDX_ALTSCREEN : BUFIDX_PRIMARY;
  return &state->kbd_stack[idx];
}

unsigned int vterm_kbd_current_flags(const VTermState *state)
{
  const VTermKbdFlagStack *st;
  if(!state)
    return 0;
  st = &state->kbd_stack[state->mode.alt_screen ? BUFIDX_ALTSCREEN : BUFIDX_PRIMARY];
  if(st->depth <= 0)
    return 0;
  return st->flags[st->depth - 1] & KBD_FLAG_SUPPORTED_MASK;
}

static void kbd_stack_push(VTermKbdFlagStack *st, unsigned int flags)
{
  if(st->depth < VTERM_KBD_STACK_DEPTH_MAX) {
    st->flags[st->depth++] = (unsigned char)flags;
  }
  else {
    /* Stack is full: drop the earliest (bottom) level and append the new
     * value as the current top. */
    memmove(st->flags, st->flags + 1,
        (VTERM_KBD_STACK_DEPTH_MAX - 1) * sizeof(st->flags[0]));
    st->flags[VTERM_KBD_STACK_DEPTH_MAX - 1] = (unsigned char)flags;
  }
}

static void kbd_stack_pop(VTermKbdFlagStack *st, int count)
{
  if(count == 0)
    return;

  if(count >= st->depth) {
    /* Popped past the bottom: return to the initial state, a single top
     * holding the value 0. */
    st->depth = 1;
    st->flags[0] = 0;
    return;
  }

  st->depth -= count;
}

static long kbd_csi_arg(const long args[], int argcount, int index, long def)
{
  if(index >= argcount || !args)
    return def;
  if(CSI_ARG_IS_MISSING(args[index]))
    return def;
  return CSI_ARG(args[index]);
}

int vterm_kbd_handle_csi(VTermState *state, const char *leader,
    const long args[], int argcount, const char *intermed, char command)
{
  VTerm *vt = state->vt;
  VTermKbdFlagStack *st;
  unsigned int flags;
  int mode, count;

  /* Every Kitty negotiation sequence terminates with 'u' and has no
   * intermediate bytes and exactly one leader byte of the four forms. */
  if(command != 'u' || (intermed && intermed[0]))
    return 0;
  if(!leader || !leader[0] || leader[1])
    return 0;

  st = kbd_active_stack(state);

  switch(leader[0]) {
  case '?':
    /* CSI ? u — query current flags; reply CSI ? flags u */
    flags = st->flags[st->depth - 1] & KBD_FLAG_SUPPORTED_MASK;
    vterm_push_output_sprintf_ctrl(vt, C1_CSI, "?%du", flags);
    return 1;

  case '=':
    /* CSI = flags ; mode u — modify the stack top.
     * mode omitted defaults to 1 (replace); 1 replace, 2 set bits,
     * 3 clear bits. */
    flags = (unsigned int)kbd_csi_arg(args, argcount, 0, 0)
            & KBD_FLAG_SUPPORTED_MASK;
    mode = (int)kbd_csi_arg(args, argcount, 1, 1);

    switch(mode) {
    case 1: /* replace */
      st->flags[st->depth - 1] = (unsigned char)flags;
      break;
    case 2: /* set */
      st->flags[st->depth - 1] = (unsigned char)(
          (st->flags[st->depth - 1] | flags) & KBD_FLAG_SUPPORTED_MASK);
      break;
    case 3: /* clear */
      st->flags[st->depth - 1] = (unsigned char)(
          st->flags[st->depth - 1] & ~flags & KBD_FLAG_SUPPORTED_MASK);
      break;
    default:
      /* Unknown mode: leave the top untouched but consume the sequence. */
      break;
    }
    return 1;

  case '>':
    /* CSI > flags u — push a new top value; omitted flags is 0. */
    flags = (unsigned int)kbd_csi_arg(args, argcount, 0, 0)
            & KBD_FLAG_SUPPORTED_MASK;
    kbd_stack_push(st, flags);
    return 1;

  case '<':
    /* CSI < count u — pop count levels; omitted count is 1; count 0 is a
     * no-op; popping everything returns to the initial stack. */
    count = (int)kbd_csi_arg(args, argcount, 0, 1);
    if(count < 0)
      count = 0;
    kbd_stack_pop(st, count);
    return 1;

  default:
    return 0;
  }
}

/* Emit one Kitty-style key event. The second CSI parameter is
 *   modifiers[:event-type]
 * where the encoded modifier value is the VTermModifier bitmask plus one
 * (so no modifiers is 1) and the event type is 1 press / 2 repeat /
 * 3 release. The default press sub-field and the default modifier value
 * are omitted when possible, as permitted by the protocol. */
static void kbd_emit_event(VTerm *vt, int keycode, char final,
    VTermModifier mod, VTermKeyEventType type, unsigned int flags)
{
  int modvalue = (int)(mod & VTERM_ALL_MODS_MASK) + 1;
  int with_event = (type != VTERM_KEYEVENT_PRESS)
                   && (flags & KBD_FLAG_EVENT_TYPES);

  if(!with_event && modvalue == 1) {
    vterm_push_output_sprintf_ctrl(vt, C1_CSI, "%d%c", keycode, final);
  }
  else if(!with_event) {
    vterm_push_output_sprintf_ctrl(vt, C1_CSI, "%d;%d%c",
        keycode, modvalue, final);
  }
  else {
    vterm_push_output_sprintf_ctrl(vt, C1_CSI, "%d;%d:%d%c",
        keycode, modvalue, (int)type, final);
  }
}

/* ---- Original (flags == 0) byte encoding, kept verbatim ---- */

static void kbd_unichar_legacy(VTerm *vt, uint32_t c, VTermModifier mod)
{
  /* The shift modifier is never important for Unicode characters
   * apart from Space
   */
  if(c != ' ')
    mod &= ~VTERM_MOD_SHIFT;

  if(mod == 0) {
    // Normal text - ignore just shift
    char str[6];
    int seqlen = fill_utf8(c, str);
    vterm_push_output_bytes(vt, str, seqlen);
    return;
  }

  int needs_CSIu;
  switch(c) {
    /* Special Ctrl- letters that can't be represented elsewise */
    case 'i': case 'j': case 'm': case '[':
      needs_CSIu = 1;
      break;
    /* Ctrl-\ ] ^ _ don't need CSUu */
    case '\\': case ']': case '^': case '_':
      needs_CSIu = 0;
      break;
    /* Shift-space needs CSIu */
    case ' ':
      needs_CSIu = !!(mod & VTERM_MOD_SHIFT);
      break;
    /* All other characters needs CSIu except for letters a-z */
    default:
      needs_CSIu = (c < 'a' || c > 'z');
  }

  /* ALT we can just prefix with ESC; anything else requires CSI u */
  if(needs_CSIu && (mod & ~VTERM_MOD_ALT)) {
    vterm_push_output_sprintf_ctrl(vt, C1_CSI, "%d;%du", c, mod+1);
    return;
  }

  if(mod & VTERM_MOD_CTRL)
    c &= 0x1f;

  vterm_push_output_sprintf(vt, "%s%c", mod & VTERM_MOD_ALT ? ESC_S : "", c);
}

typedef struct {
  enum {
    KEYCODE_NONE,
    KEYCODE_LITERAL,
    KEYCODE_TAB,
    KEYCODE_ENTER,
    KEYCODE_SS3,
    KEYCODE_CSI,
    KEYCODE_CSI_CURSOR,
    KEYCODE_CSINUM,
    KEYCODE_KEYPAD,
  } type;
  char literal;
  int csinum;
} keycodes_s;

static keycodes_s keycodes[] = {
  { KEYCODE_NONE }, // NONE

  { KEYCODE_ENTER,   '\r'   }, // ENTER
  { KEYCODE_TAB,     '\t'   }, // TAB
  { KEYCODE_LITERAL, '\x7f' }, // BACKSPACE == ASCII DEL
  { KEYCODE_LITERAL, '\x1b' }, // ESCAPE

  { KEYCODE_CSI_CURSOR, 'A' }, // UP
  { KEYCODE_CSI_CURSOR, 'B' }, // DOWN
  { KEYCODE_CSI_CURSOR, 'D' }, // LEFT
  { KEYCODE_CSI_CURSOR, 'C' }, // RIGHT

  { KEYCODE_CSINUM, '~', 2 },  // INS
  { KEYCODE_CSINUM, '~', 3 },  // DEL
  { KEYCODE_CSI_CURSOR, 'H' }, // HOME
  { KEYCODE_CSI_CURSOR, 'F' }, // END
  { KEYCODE_CSINUM, '~', 5 },  // PAGEUP
  { KEYCODE_CSINUM, '~', 6 },  // PAGEDOWN
};

static keycodes_s keycodes_fn[] = {
  { KEYCODE_NONE },            // F0 - shouldn't happen
  { KEYCODE_SS3,    'P' },     // F1
  { KEYCODE_SS3,    'Q' },     // F2
  { KEYCODE_SS3,    'R' },     // F3
  { KEYCODE_SS3,    'S' },     // F4
  { KEYCODE_CSINUM, '~', 15 }, // F5
  { KEYCODE_CSINUM, '~', 17 }, // F6
  { KEYCODE_CSINUM, '~', 18 }, // F7
  { KEYCODE_CSINUM, '~', 19 }, // F8
  { KEYCODE_CSINUM, '~', 20 }, // F9
  { KEYCODE_CSINUM, '~', 21 }, // F10
  { KEYCODE_CSINUM, '~', 23 }, // F11
  { KEYCODE_CSINUM, '~', 24 }, // F12
};

static keycodes_s keycodes_kp[] = {
  { KEYCODE_KEYPAD, '0', 'p' }, // KP_0
  { KEYCODE_KEYPAD, '1', 'q' }, // KP_1
  { KEYCODE_KEYPAD, '2', 'r' }, // KP_2
  { KEYCODE_KEYPAD, '3', 's' }, // KP_3
  { KEYCODE_KEYPAD, '4', 't' }, // KP_4
  { KEYCODE_KEYPAD, '5', 'u' }, // KP_5
  { KEYCODE_KEYPAD, '6', 'v' }, // KP_6
  { KEYCODE_KEYPAD, '7', 'w' }, // KP_7
  { KEYCODE_KEYPAD, '8', 'x' }, // KP_8
  { KEYCODE_KEYPAD, '9', 'y' }, // KP_9
  { KEYCODE_KEYPAD, '*', 'j' }, // KP_MULT
  { KEYCODE_KEYPAD, '+', 'k' }, // KP_PLUS
  { KEYCODE_KEYPAD, ',', 'l' }, // KP_COMMA
  { KEYCODE_KEYPAD, '-', 'm' }, // KP_MINUS
  { KEYCODE_KEYPAD, '.', 'n' }, // KP_PERIOD
  { KEYCODE_KEYPAD, '/', 'o' }, // KP_DIVIDE
  { KEYCODE_KEYPAD, '\n', 'M' }, // KP_ENTER
  { KEYCODE_KEYPAD, '=', 'X' }, // KP_EQUAL
};

static void kbd_key_legacy(VTerm *vt, VTermKey key, VTermModifier mod)
{
  if(key == VTERM_KEY_NONE)
    return;

  keycodes_s k;
  if(key < VTERM_KEY_FUNCTION_0) {
    if(key >= (int)(sizeof(keycodes)/sizeof(keycodes[0])))
      return;
    k = keycodes[key];
  }
  else if(key >= VTERM_KEY_FUNCTION_0 && key <= VTERM_KEY_FUNCTION_MAX) {
    if((key - VTERM_KEY_FUNCTION_0) >= (int)(sizeof(keycodes_fn)/sizeof(keycodes_fn[0])))
      return;
    k = keycodes_fn[key - VTERM_KEY_FUNCTION_0];
  }
  else if(key >= VTERM_KEY_KP_0) {
    if((key - VTERM_KEY_KP_0) >= (int)(sizeof(keycodes_kp)/sizeof(keycodes_kp[0])))
      return;
    k = keycodes_kp[key - VTERM_KEY_KP_0];
  }
  else {
    return;
  }

  switch(k.type) {
  case KEYCODE_NONE:
    break;

  case KEYCODE_TAB:
    /* Shift-Tab is CSI Z but plain Tab is 0x09 */
    if(mod == VTERM_MOD_SHIFT)
      vterm_push_output_sprintf_ctrl(vt, C1_CSI, "Z");
    else if(mod & VTERM_MOD_SHIFT)
      vterm_push_output_sprintf_ctrl(vt, C1_CSI, "1;%dZ", mod+1);
    else
      goto case_LITERAL;
    break;

  case KEYCODE_ENTER:
    /* Enter is CRLF in newline mode, but just LF in linefeed */
    if(vt->state->mode.newline)
      vterm_push_output_sprintf(vt, "\r\n");
    else
      goto case_LITERAL;
    break;

  case KEYCODE_LITERAL: case_LITERAL:
    if(mod & (VTERM_MOD_SHIFT|VTERM_MOD_CTRL))
      vterm_push_output_sprintf_ctrl(vt, C1_CSI, "%d;%du", k.literal, mod+1);
    else
      vterm_push_output_sprintf(vt, mod & VTERM_MOD_ALT ? ESC_S "%c" : "%c", k.literal);
    break;

  case KEYCODE_SS3: case_SS3:
    if(mod == 0)
      vterm_push_output_sprintf_ctrl(vt, C1_SS3, "%c", k.literal);
    else
      goto case_CSI;
    break;

  case KEYCODE_CSI: case_CSI:
    if(mod == 0)
      vterm_push_output_sprintf_ctrl(vt, C1_CSI, "%c", k.literal);
    else
      vterm_push_output_sprintf_ctrl(vt, C1_CSI, "1;%d%c", mod + 1, k.literal);
    break;

  case KEYCODE_CSINUM:
    if(mod == 0)
      vterm_push_output_sprintf_ctrl(vt, C1_CSI, "%d%c", k.csinum, k.literal);
    else
      vterm_push_output_sprintf_ctrl(vt, C1_CSI, "%d;%d%c", k.csinum, mod + 1, k.literal);
    break;

  case KEYCODE_CSI_CURSOR:
    if(vt->state->mode.cursor)
      goto case_SS3;
    else
      goto case_CSI;

  case KEYCODE_KEYPAD:
    if(vt->state->mode.keypad) {
      k.literal = k.csinum;
      goto case_SS3;
    }
    else
      goto case_LITERAL;
  }
}

/* ---- Kitty descriptor table for the named keys in scope ---- */

typedef enum {
  KBD_KEY_FUNC,  /* protocol CSI key-code with the key's legacy final byte */
  KBD_KEY_CTRL,  /* Enter/Tab/Backspace/Escape: Unicode code, 'u' final */
  KBD_KEY_KP,    /* keypad keys: Unicode codes once flag 8 is active */
} KbdKeyCategory;

typedef struct {
  int code;
  char final;
  KbdKeyCategory cat;
} KbdKeyDesc;

static const KbdKeyDesc *kbd_key_descriptor(VTermKey key)
{
  static const struct { VTermKey key; KbdKeyDesc desc; } table[] = {
    { VTERM_KEY_ENTER,     { 13,  'u', KBD_KEY_CTRL } },
    { VTERM_KEY_TAB,       { 9,   'u', KBD_KEY_CTRL } },
    { VTERM_KEY_BACKSPACE, { 127, 'u', KBD_KEY_CTRL } },
    { VTERM_KEY_ESCAPE,    { 27,  'u', KBD_KEY_CTRL } },

    { VTERM_KEY_UP,        { 1, 'A', KBD_KEY_FUNC } },
    { VTERM_KEY_DOWN,      { 2, 'B', KBD_KEY_FUNC } },
    { VTERM_KEY_LEFT,      { 4, 'D', KBD_KEY_FUNC } },
    { VTERM_KEY_RIGHT,     { 3, 'C', KBD_KEY_FUNC } },
    { VTERM_KEY_INS,       { 2, '~', KBD_KEY_FUNC } },
    { VTERM_KEY_DEL,       { 3, '~', KBD_KEY_FUNC } },
    { VTERM_KEY_HOME,      { 1, 'H', KBD_KEY_FUNC } },
    { VTERM_KEY_END,       { 1, 'F', KBD_KEY_FUNC } },
    { VTERM_KEY_PAGEUP,    { 5, '~', KBD_KEY_FUNC } },
    { VTERM_KEY_PAGEDOWN,  { 6, '~', KBD_KEY_FUNC } },

    { VTERM_KEY_FUNCTION(1),  { 11, 'P', KBD_KEY_FUNC } }, /* F1 */
    { VTERM_KEY_FUNCTION(2),  { 12, 'Q', KBD_KEY_FUNC } }, /* F2 */
    { VTERM_KEY_FUNCTION(3),  { 13, 'R', KBD_KEY_FUNC } }, /* F3 */
    { VTERM_KEY_FUNCTION(4),  { 14, 'S', KBD_KEY_FUNC } }, /* F4 */
    { VTERM_KEY_FUNCTION(5),  { 15, '~', KBD_KEY_FUNC } }, /* F5 */
    { VTERM_KEY_FUNCTION(6),  { 17, '~', KBD_KEY_FUNC } }, /* F6 */
    { VTERM_KEY_FUNCTION(7),  { 18, '~', KBD_KEY_FUNC } }, /* F7 */
    { VTERM_KEY_FUNCTION(8),  { 19, '~', KBD_KEY_FUNC } }, /* F8 */
    { VTERM_KEY_FUNCTION(9),  { 20, '~', KBD_KEY_FUNC } }, /* F9 */
    { VTERM_KEY_FUNCTION(10), { 21, '~', KBD_KEY_FUNC } }, /* F10 */
    { VTERM_KEY_FUNCTION(11), { 23, '~', KBD_KEY_FUNC } }, /* F11 */
    { VTERM_KEY_FUNCTION(12), { 24, '~', KBD_KEY_FUNC } }, /* F12 */

    { VTERM_KEY_KP_0,     { '0', 'u', KBD_KEY_KP } },
    { VTERM_KEY_KP_1,     { '1', 'u', KBD_KEY_KP } },
    { VTERM_KEY_KP_2,     { '2', 'u', KBD_KEY_KP } },
    { VTERM_KEY_KP_3,     { '3', 'u', KBD_KEY_KP } },
    { VTERM_KEY_KP_4,     { '4', 'u', KBD_KEY_KP } },
    { VTERM_KEY_KP_5,     { '5', 'u', KBD_KEY_KP } },
    { VTERM_KEY_KP_6,     { '6', 'u', KBD_KEY_KP } },
    { VTERM_KEY_KP_7,     { '7', 'u', KBD_KEY_KP } },
    { VTERM_KEY_KP_8,     { '8', 'u', KBD_KEY_KP } },
    { VTERM_KEY_KP_9,     { '9', 'u', KBD_KEY_KP } },
    { VTERM_KEY_KP_MULT,  { '*', 'u', KBD_KEY_KP } },
    { VTERM_KEY_KP_PLUS,  { '+', 'u', KBD_KEY_KP } },
    { VTERM_KEY_KP_COMMA, { ',', 'u', KBD_KEY_KP } },
    { VTERM_KEY_KP_MINUS, { '-', 'u', KBD_KEY_KP } },
    { VTERM_KEY_KP_PERIOD,{ '.', 'u', KBD_KEY_KP } },
    { VTERM_KEY_KP_DIVIDE,{ '/', 'u', KBD_KEY_KP } },
    { VTERM_KEY_KP_ENTER, { 13,  'u', KBD_KEY_KP } },
    { VTERM_KEY_KP_EQUAL, { '=', 'u', KBD_KEY_KP } },
  };
  size_t i;
  for(i = 0; i < sizeof(table)/sizeof(table[0]); i++) {
    if(table[i].key == key)
      return &table[i].desc;
  }
  return NULL;
}

/* ---- Public event-aware entry points ---- */

void vterm_keyboard_unichar_event(VTerm *vt, uint32_t c, VTermModifier mod,
    VTermKeyEventType type)
{
  unsigned int flags = vterm_kbd_current_flags(vt->state);

  /* Negotiation inactive: the original byte stream. REPEAT is identical to
   * PRESS (auto-repeat traditionally resends the same bytes) and RELEASE
   * has no representation. */
  if(flags == 0) {
    if(type == VTERM_KEYEVENT_RELEASE)
      return;
    kbd_unichar_legacy(vt, c, mod);
    return;
  }

  /* Event type sub-fields are only part of the encoding when flag 2 is
   * negotiated; without it repeat collapses to press and release is not
   * reported. */
  if(type == VTERM_KEYEVENT_RELEASE && !(flags & KBD_FLAG_EVENT_TYPES))
    return;
  if(type == VTERM_KEYEVENT_REPEAT && !(flags & KBD_FLAG_EVENT_TYPES))
    type = VTERM_KEYEVENT_PRESS;

  /* Flag 8 turns every Unicode key into a key event, including release. */
  if(flags & KBD_FLAG_ALL_KEYS) {
    kbd_emit_event(vt, (int)c, 'u', mod, type, flags);
    return;
  }

  /* Without flag 8 ordinary text stays on the original text path and no
   * release is reported for it. Flag 1 only lifts modified text keys whose
   * legacy encoding collapses into an ambiguous C0/ESC sequence (e.g. Ctrl+c
   * -> ETX, Alt+a -> ESC a) into the CSI-u form. Plain unmodified text is
   * untouched. */
  if(type == VTERM_KEYEVENT_RELEASE)
    return;

  if((flags & KBD_FLAG_DISAMBIGUATE) && mod != VTERM_MOD_NONE) {
    kbd_emit_event(vt, (int)c, 'u', mod, type, flags);
    return;
  }

  kbd_unichar_legacy(vt, c, mod);
}

void vterm_keyboard_key_event(VTerm *vt, VTermKey key, VTermModifier mod,
    VTermKeyEventType type)
{
  const KbdKeyDesc *desc;
  unsigned int flags;

  if(key == VTERM_KEY_NONE)
    return;

  flags = vterm_kbd_current_flags(vt->state);

  /* Negotiation inactive: exact legacy behaviour, with the new event type
   * mapped onto the traditional press-only stream. */
  if(flags == 0) {
    if(type == VTERM_KEYEVENT_RELEASE)
      return;
    kbd_key_legacy(vt, key, mod);
    return;
  }

  if(type == VTERM_KEYEVENT_RELEASE && !(flags & KBD_FLAG_EVENT_TYPES))
    return;
  if(type == VTERM_KEYEVENT_REPEAT && !(flags & KBD_FLAG_EVENT_TYPES))
    type = VTERM_KEYEVENT_PRESS;

  desc = kbd_key_descriptor(key);
  if(!desc) {
    /* Keys outside the negotiated descriptor table keep the legacy path. */
    if(type == VTERM_KEYEVENT_RELEASE)
      return;
    kbd_key_legacy(vt, key, mod);
    return;
  }

  if(desc->cat == KBD_KEY_CTRL) {
    /* Documented compatibility exception: Enter/Tab/Backspace release
     * events are not reported unless flag 8 is enabled. Escape is covered
     * by flag 1 disambiguation instead. */
    if(type == VTERM_KEYEVENT_RELEASE &&
       (key == VTERM_KEY_ENTER || key == VTERM_KEY_TAB ||
        key == VTERM_KEY_BACKSPACE) &&
       !(flags & KBD_FLAG_ALL_KEYS))
      return;

    if(type != VTERM_KEYEVENT_RELEASE) {
      /* Press/repeat of the C0 control keys only move to CSI-u under
       * flag 1 (disambiguation) or flag 8 (all keys as events). */
      if(!(flags & (KBD_FLAG_DISAMBIGUATE | KBD_FLAG_ALL_KEYS))) {
        kbd_key_legacy(vt, key, mod);
        return;
      }
    }
    else if(!(flags & (KBD_FLAG_DISAMBIGUATE | KBD_FLAG_ALL_KEYS))) {
      return;
    }
  }
  else if(desc->cat == KBD_KEY_KP) {
    /* Keypad keys keep the mode-dependent legacy encoding (normal versus
     * DECKPAM application keypad) unless flag 8 makes them key events. */
    if(!(flags & KBD_FLAG_ALL_KEYS)) {
      if(type == VTERM_KEYEVENT_RELEASE)
        return;
      kbd_key_legacy(vt, key, mod);
      return;
    }
  }
  /* KBD_KEY_FUNC keys always use the protocol's own CSI key-code form with
   * their legacy terminator (arrows A/B/C/D, Home/End H/F, ~ keys and
   * F1-F4 P/Q/R/S); this is independent of DECCKM/DECKPAM application
   * modes while negotiation is active. */

  kbd_emit_event(vt, desc->code, desc->final, mod, type, flags);
}

/* The original entry points remain PRESS wrappers so existing callers and
 * the traditional byte stream keep working. */
void vterm_keyboard_unichar(VTerm *vt, uint32_t c, VTermModifier mod)
{
  vterm_keyboard_unichar_event(vt, c, mod, VTERM_KEYEVENT_PRESS);
}

void vterm_keyboard_key(VTerm *vt, VTermKey key, VTermModifier mod)
{
  vterm_keyboard_key_event(vt, key, mod, VTERM_KEYEVENT_PRESS);
}

void vterm_keyboard_start_paste(VTerm *vt)
{
  if(vt->state->mode.bracketpaste)
    vterm_push_output_sprintf_ctrl(vt, C1_CSI, "200~");
}

void vterm_keyboard_end_paste(VTerm *vt)
{
  if(vt->state->mode.bracketpaste)
    vterm_push_output_sprintf_ctrl(vt, C1_CSI, "201~");
}
