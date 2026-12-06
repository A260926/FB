/*
 * tests/keyboard_protocol.c
 *
 * Byte-for-byte acceptance tests for the Kitty keyboard protocol progressive
 * negotiation added to libvterm:
 *   - CSI = flags ; mode u / CSI ? u / CSI > flags u / CSI < count u
 *   - per-screen flag stacks with push/pop and reset semantics
 *   - vterm_keyboard_unichar_event() / vterm_keyboard_key_event()
 *     with VTERM_KEYEVENT_PRESS/REPEAT/RELEASE
 *   - flag bits 1, 2 and 8 only (other bits ignored/masked)
 *   - the traditional key / screen / cursor behaviour when negotiation is
 *     off, the Enter/Tab/Backspace release compatibility exception, the
 *     cursor/keypad application-mode interaction, unknown-CSI fallback and
 *     bracketed-paste boundaries.
 *
 * Registered through task_support/check.h task_cases; run by
 * task_support/driver.c via task_support/run.sh target.
 */

#include "check.h"
#include "vterm.h"

#include <stdio.h>
#include <string.h>

/* ESC is the CSI introducer (Escape followed by '['), so e.g.
 * ESC "?u" is the bytes 1b 5b 3f 75. ESC0 is the bare Escape byte for
 * non-CSI escapes: SS3 sequences (ESC O P ...), DECKPAM/DECKPNM (ESC = / >)
 * and RIS (ESC c). */
#define ESC  "\x1b["
#define ESC0 "\x1b"

/* ------------------------------------------------------------------ */
/* Small byte-comparison harness                                       */
/* ------------------------------------------------------------------ */

static int report_mismatch(const char *what, const char *got, size_t gotn,
                           const char *want, size_t wantn)
{
  size_t i;
  fprintf(stderr, "  byte mismatch: %s\n    got (%zu):", what, gotn);
  for(i = 0; i < gotn; i++)
    fprintf(stderr, " %02x", (unsigned char)got[i]);
  fprintf(stderr, "\n    want(%zu):", wantn);
  for(i = 0; i < wantn; i++)
    fprintf(stderr, " %02x", (unsigned char)want[i]);
  fprintf(stderr, "\n");
  return 0;
}

/* Drain the whole current output buffer and compare with @want. */
static int expect_bytes(VTerm *vt, const char *want, size_t wantn,
                        const char *what)
{
  char buf[2048];
  size_t gotn = vterm_output_read(vt, buf, sizeof(buf));
  if(gotn != wantn || memcmp(buf, want, wantn) != 0)
    return report_mismatch(what, buf, gotn, want, wantn);
  return 1;
}

static int expect_str(VTerm *vt, const char *want, const char *what)
{
  return expect_bytes(vt, want, strlen(want), what);
}

#define EXPECT(vt, s, what) TASK_CHECK(expect_str((vt), (s), (what)))

static int expect_empty(VTerm *vt, const char *what)
{
  char buf[64];
  size_t n = vterm_output_read(vt, buf, sizeof(buf));
  if(n != 0)
    return report_mismatch(what, buf, n, "", 0);
  return 1;
}
#define EXPECT_EMPTY(vt, what) TASK_CHECK(expect_empty((vt), (what)))

static int feed_ok(VTerm *vt, const char *s)
{
  size_t n = strlen(s);
  return vterm_input_write(vt, s, n) == n;
}
#define FEED(vt, s) TASK_CHECK(feed_ok((vt), (s)))

static int feed_bytewise(VTerm *vt, const char *s)
{
  const unsigned char *p;
  for(p = (const unsigned char *)s; *p; p++)
    if(vterm_input_write(vt, (const char *)p, 1) != 1)
      return 0;
  return 1;
}
#define FEED_BYTEWISE(vt, s) TASK_CHECK(feed_bytewise((vt), (s)))

/* Snapshot all output currently buffered into a grow-free fixed buffer. */
static size_t drain_all(VTerm *vt, char *buf, size_t cap)
{
  size_t total = 0, n;
  while(total < cap) {
    n = vterm_output_read(vt, buf + total, cap - total);
    if(n == 0)
      break;
    total += n;
  }
  return total;
}

/* ------------------------------------------------------------------ */
/* Unknown-CSI fallback spy                                            */
/* ------------------------------------------------------------------ */

static int g_fb_calls;
static char g_fb_command;
static char g_fb_leader[16];

static int spy_csi(const char *leader, const long args[], int argcount,
                   const char *intermed, char command, void *user)
{
  (void)args;
  (void)argcount;
  (void)intermed;
  (void)user;
  ++g_fb_calls;
  g_fb_command = command;
  g_fb_leader[0] = 0;
  if(leader) {
    size_t i = 0;
    while(leader[i] && i < sizeof(g_fb_leader) - 1) {
      g_fb_leader[i] = leader[i];
      i++;
    }
    g_fb_leader[i] = 0;
  }
  return 1;
}

static VTerm *make_vt(int use_spy)
{
  /* Static so the pointer stored in VTermState->fallbacks stays valid for
   * the lifetime of the VTerm. */
  static VTermStateFallbacks fb;
  VTerm *vt = vterm_new(24, 80);
  VTermScreen *sc;
  VTermState *st;
  if(!vt)
    return NULL;
  vterm_set_utf8(vt, 1);
  sc = vterm_obtain_screen(vt);
  vterm_screen_enable_altscreen(sc, 1);
  vterm_screen_reset(sc, 1);
  st = vterm_obtain_state(vt);
  if(use_spy) {
    memset(&fb, 0, sizeof(fb));
    fb.csi = &spy_csi;
    g_fb_calls = 0;
    g_fb_command = 0;
    g_fb_leader[0] = 0;
    vterm_state_set_unrecognised_fallbacks(st, &fb, &g_fb_calls);
  }
  return vt;
}

/* ================================================================== */
/* Group: negotiation                                                  */
/* ================================================================== */

static int case_enum_values(void)
{
  TASK_CHECK(VTERM_KEYEVENT_PRESS == 1);
  TASK_CHECK(VTERM_KEYEVENT_REPEAT == 2);
  TASK_CHECK(VTERM_KEYEVENT_RELEASE == 3);
  return 0;
}

static int case_query_initial(void)
{
  VTerm *vt = make_vt(1);
  TASK_CHECK(vt != NULL);

  FEED(vt, ESC "?u");
  EXPECT(vt, ESC "?0u", "initial query reply");
  TASK_CHECK(g_fb_calls == 0);

  /* Query is repeatable and always reports the current top. */
  FEED(vt, ESC "?u");
  EXPECT(vt, ESC "?0u", "second initial query");

  vterm_free(vt);
  return 0;
}

static int case_set_modes_and_mask(void)
{
  VTerm *vt = make_vt(0);
  TASK_CHECK(vt != NULL);

  /* CSI = flags ; mode u — mode omitted means 1 (replace). */
  FEED(vt, ESC "=1u");
  EXPECT_EMPTY(vt, "set produces no reply");
  FEED(vt, ESC "?u");
  EXPECT(vt, ESC "?1u", "replace flag 1");

  FEED(vt, ESC "=0u");
  FEED(vt, ESC "?u");
  EXPECT(vt, ESC "?0u", "replace with omitted mode / zero flags");

  /* mode 2 sets bits. */
  FEED(vt, ESC "=3;2u");
  FEED(vt, ESC "?u");
  EXPECT(vt, ESC "?3u", "set bits 1|2");

  /* Flag bit 2 (value 4) and any other bits are ignored on store. */
  FEED(vt, ESC "=4;2u");
  FEED(vt, ESC "?u");
  EXPECT(vt, ESC "?3u", "unsupported bit 4 ignored");

  FEED(vt, ESC "=8;2u");
  FEED(vt, ESC "?u");
  EXPECT(vt, ESC "?11u", "set bit 8 -> 1|2|8");

  /* mode 3 clears bits. */
  FEED(vt, ESC "=2;3u");
  FEED(vt, ESC "?u");
  EXPECT(vt, ESC "?9u", "clear event-types bit");

  FEED(vt, ESC "=1;3u");
  FEED(vt, ESC "?u");
  EXPECT(vt, ESC "?8u", "clear disambiguate bit");

  /* Replace with the full supported mask and masking of high bits. */
  FEED(vt, ESC "=11;1u");
  FEED(vt, ESC "?u");
  EXPECT(vt, ESC "?11u", "replace 11");

  FEED(vt, ESC "=15u"); /* 15 = 1111b -> only 0b1011 supported */
  FEED(vt, ESC "?u");
  EXPECT(vt, ESC "?11u", "replace masks unsupported bits");

  FEED(vt, ESC "=5u");  /* 5 = 0101b -> only bit 0 survives */
  FEED(vt, ESC "?u");
  EXPECT(vt, ESC "?1u", "replace masks value 5 to 1");

  /* Omitted flags before the semicolon default to 0; mode 2 keeps top. */
  FEED(vt, ESC "=;2u");
  FEED(vt, ESC "?u");
  EXPECT(vt, ESC "?1u", "empty flags default 0 in set");

  vterm_free(vt);
  return 0;
}

static int case_push_pop_stack(void)
{
  VTerm *vt = make_vt(0);
  TASK_CHECK(vt != NULL);

  FEED(vt, ESC "?u");
  EXPECT(vt, ESC "?0u", "fresh stack top");

  /* Push a new value (CSI > flags u). */
  FEED(vt, ESC ">3u");
  FEED(vt, ESC "?u");
  EXPECT(vt, ESC "?3u", "push 3");

  /* Omitted push value is 0. */
  FEED(vt, ESC ">u");
  FEED(vt, ESC "?u");
  EXPECT(vt, ESC "?0u", "push omitted -> 0");

  /* Pop one restores the previous top (3). */
  FEED(vt, ESC "<1u");
  FEED(vt, ESC "?u");
  EXPECT(vt, ESC "?3u", "pop 1 restores 3");

  /* Pop two with depth 2 pops past the bottom -> initial state. */
  FEED(vt, ESC "<2u");
  FEED(vt, ESC "?u");
  EXPECT(vt, ESC "?0u", "pop past bottom returns initial");

  /* count 0 is a no-op. */
  FEED(vt, ESC "<0u");
  FEED(vt, ESC "?u");
  EXPECT(vt, ESC "?0u", "pop 0 no-op");

  /* Over-pop on the initial stack stays at the initial value. */
  FEED(vt, ESC "<9u");
  FEED(vt, ESC "?u");
  EXPECT(vt, ESC "?0u", "over-pop initial stack");

  /* Pushed values are masked too. */
  FEED(vt, ESC ">15u");
  FEED(vt, ESC "?u");
  EXPECT(vt, ESC "?11u", "push masks to supported bits");
  FEED(vt, ESC ">16u");
  FEED(vt, ESC "?u");
  EXPECT(vt, ESC "?0u", "push 16 masks to 0");

  vterm_free(vt);
  return 0;
}

static int case_stack_capacity_eviction(void)
{
  VTerm *vt = make_vt(0);
  int i;
  TASK_CHECK(vt != NULL);

  /* 17 pushes of value 1. The stack is capped at 16 levels with earliest
   * eviction, so the window always holds sixteen 1s; popping 16 then reaches
   * the empty/reset path and reports the initial 0. An unbounded stack would
   * instead expose the original bottom 0 followed by seventeen 1s and report
   * 1 after popping 16. */
  for(i = 0; i < 17; i++)
    FEED(vt, ESC ">1u");
  FEED(vt, ESC "?u");
  EXPECT(vt, ESC "?1u", "top after 17 pushes is 1");

  FEED(vt, ESC "<16u");
  FEED(vt, ESC "?u");
  EXPECT(vt, ESC "?0u", "cap/eviction + pop-all returns initial");

  /* Fill exactly to the cap with 3s: the first 15 pushes fill the initial
   * entry plus 15; the 16th push evicts the earliest level. Fifteen single
   * pops leave the capped window's bottom (3) as top; the next pop resets. */
  for(i = 0; i < 16; i++)
    FEED(vt, ESC ">3u");
  for(i = 0; i < 15; i++)
    FEED(vt, ESC "<1u");
  FEED(vt, ESC "?u");
  EXPECT(vt, ESC "?3u", "fifteen pops leave evicted window bottom");

  FEED(vt, ESC "<1u");
  FEED(vt, ESC "?u");
  EXPECT(vt, ESC "?0u", "final pop resets to initial");

  vterm_free(vt);
  return 0;
}

static int case_fragmented_parity(void)
{
  static const char script[] =
      ESC "=1;1u"
      ESC "?u"
      ESC ">3u"
      ESC "?u"
      ESC "=11;2u"
      ESC "?u"
      ESC "<1u"
      ESC "?u"
      ESC "=3u"
      ESC "?u";
  VTerm *one = make_vt(0);
  VTerm *chunk = make_vt(0);
  char out_one[1024], out_chunk[1024];
  size_t n_one, n_chunk;
  TASK_CHECK(one != NULL && chunk != NULL);

  FEED(one, script);
  FEED_BYTEWISE(chunk, script);

  n_one = drain_all(one, out_one, sizeof(out_one));
  n_chunk = drain_all(chunk, out_chunk, sizeof(out_chunk));
  TASK_CHECK(n_one == n_chunk);
  TASK_CHECK(n_one > 0);
  TASK_CHECK(memcmp(out_one, out_chunk, n_one) == 0);

  /* The resulting flags must also drive identical key bytes. */
  vterm_keyboard_key_event(one, VTERM_KEY_UP, VTERM_MOD_NONE,
                           VTERM_KEYEVENT_REPEAT);
  vterm_keyboard_key_event(chunk, VTERM_KEY_UP, VTERM_MOD_NONE,
                           VTERM_KEYEVENT_REPEAT);
  TASK_CHECK(expect_bytes(one, ESC "1;1:2A", 8, "one-shot repeat key"));
  TASK_CHECK(expect_bytes(chunk, ESC "1;1:2A", 8, "chunked repeat key"));

  vterm_free(one);
  vterm_free(chunk);
  return 0;
}

static int case_incomplete_and_cancelled(void)
{
  VTerm *vt = make_vt(1);
  VTerm *vt_can = make_vt(1);
  TASK_CHECK(vt != NULL && vt_can != NULL);

  /* A CSI that has not reached its final byte must not change flags. */
  FEED(vt, ESC "=11;1");
  EXPECT_EMPTY(vt, "partial set emits nothing");
  FEED(vt, ESC "?u");
  EXPECT(vt, ESC "?0u", "partial set did not apply");
  TASK_CHECK(g_fb_calls == 0);

  /* An ESC byte cancels a pending CSI. */
  FEED(vt, ESC ">3");
  FEED(vt, ESC0 "");
  FEED(vt, ESC "?u");
  EXPECT(vt, ESC "?0u", "ESC-cancelled push did not apply");

  /* CAN (0x18) likewise aborts a pending CSI without applying it. */
  FEED(vt_can, ESC "=11;1");
  FEED(vt_can, "\x18");
  FEED(vt_can, ESC "?u");
  EXPECT(vt_can, ESC "?0u", "CAN-cancelled set did not apply");
  TASK_CHECK(g_fb_calls == 0);

  vterm_free(vt);
  vterm_free(vt_can);
  return 0;
}

static int case_unknown_csi_uses_fallback(void)
{
  VTerm *vt = make_vt(1);
  TASK_CHECK(vt != NULL);

  /* Unknown CSI with the original '?' leader still reaches the fallback. */
  FEED(vt, ESC "?15;2z");
  TASK_CHECK(g_fb_calls == 1);
  TASK_CHECK(g_fb_command == 'z');
  TASK_CHECK(strcmp(g_fb_leader, "?") == 0);
  EXPECT_EMPTY(vt, "fallback consumed unknown CSI");

  /* Unknown CSI with '>' leader and a non-Kitty final too. */
  FEED(vt, ESC ">9x");
  TASK_CHECK(g_fb_calls == 2);
  TASK_CHECK(g_fb_command == 'x');
  TASK_CHECK(strcmp(g_fb_leader, ">") == 0);

  /* Bare CSI (no leader) unknown final still falls back. */
  FEED(vt, ESC "123q");
  TASK_CHECK(g_fb_calls == 3);
  TASK_CHECK(g_fb_command == 'q');
  TASK_CHECK(g_fb_leader[0] == 0);

  /* The four Kitty sequences are consumed by the new handler and must not
   * be reported as unrecognised. Drain the query reply first. */
  g_fb_calls = 0;
  FEED(vt, ESC "=1u");
  FEED(vt, ESC "?u");
  EXPECT(vt, ESC "?1u", "query after set");
  FEED(vt, ESC ">2u");
  FEED(vt, ESC "<1u");
  TASK_CHECK(g_fb_calls == 0);

  vterm_free(vt);
  return 0;
}

/* ================================================================== */
/* Group: encoding                                                     */
/* ================================================================== */

static int case_anchor_bytes(void)
{
  VTerm *vt = make_vt(0);
  TASK_CHECK(vt != NULL);

  /* Spec example 1: flag 1, Ctrl+c -> CSI 99;5u; plain a stays a. */
  FEED(vt, ESC "=1u");
  vterm_keyboard_unichar(vt, 'c', VTERM_MOD_CTRL);
  EXPECT(vt, ESC "99;5u", "flag1 Ctrl+c");
  vterm_keyboard_unichar(vt, 'a', VTERM_MOD_NONE);
  EXPECT(vt, "a", "flag1 plain a");

  /* Spec example 2: flag 3, Up repeat/release. */
  FEED(vt, ESC "=3u");
  vterm_keyboard_key_event(vt, VTERM_KEY_UP, VTERM_MOD_NONE,
                           VTERM_KEYEVENT_REPEAT);
  EXPECT(vt, ESC "1;1:2A", "flag3 Up repeat");
  vterm_keyboard_key_event(vt, VTERM_KEY_UP, VTERM_MOD_NONE,
                           VTERM_KEYEVENT_RELEASE);
  EXPECT(vt, ESC "1;1:3A", "flag3 Up release");

  /* Spec example 3: flag 11, plain a release. */
  FEED(vt, ESC "=11u");
  vterm_keyboard_unichar_event(vt, 'a', VTERM_MOD_NONE,
                               VTERM_KEYEVENT_RELEASE);
  EXPECT(vt, ESC "97;1:3u", "flag11 a release");

  vterm_free(vt);
  return 0;
}

static int case_unichar_encoding_matrix(void)
{
  VTerm *vt = make_vt(0);
  TASK_CHECK(vt != NULL);

  /* Flag 1 disambiguates Alt/Ctrl-modified text; plain text is untouched. */
  FEED(vt, ESC "=1u");
  vterm_keyboard_unichar_event(vt, 'a', VTERM_MOD_ALT, VTERM_KEYEVENT_PRESS);
  EXPECT(vt, ESC "97;3u", "flag1 Alt+a");
  vterm_keyboard_unichar_event(vt, 'c', VTERM_MOD_CTRL, VTERM_KEYEVENT_PRESS);
  EXPECT(vt, ESC "99;5u", "flag1 Ctrl+c via event API");
  vterm_keyboard_unichar_event(vt, ' ', VTERM_MOD_SHIFT, VTERM_KEYEVENT_PRESS);
  EXPECT(vt, ESC "32;2u", "flag1 Shift+Space");
  vterm_keyboard_unichar_event(vt, 'z', VTERM_MOD_NONE, VTERM_KEYEVENT_PRESS);
  EXPECT(vt, "z", "flag1 plain z text path");
  /* The legacy special Ctrl+i code is the same CSI-u shape. */
  vterm_keyboard_unichar_event(vt, 'i', VTERM_MOD_CTRL, VTERM_KEYEVENT_PRESS);
  EXPECT(vt, ESC "105;5u", "flag1 Ctrl+i");

  /* Flag 8 turns every text key into a key event; default modifier omitted. */
  FEED(vt, ESC "=8u");
  vterm_keyboard_unichar_event(vt, 'a', VTERM_MOD_NONE, VTERM_KEYEVENT_PRESS);
  EXPECT(vt, ESC "97u", "flag8 a press omits default modifier");
  vterm_keyboard_unichar_event(vt, '0', VTERM_MOD_NONE, VTERM_KEYEVENT_PRESS);
  EXPECT(vt, ESC "48u", "flag8 digit 0");

  /* Flag 11 adds typed repeat/release sub-fields with explicit modifiers. */
  FEED(vt, ESC "=11u");
  vterm_keyboard_unichar_event(vt, 'b', VTERM_MOD_ALT, VTERM_KEYEVENT_REPEAT);
  EXPECT(vt, ESC "98;3:2u", "flag11 Alt+b repeat");
  vterm_keyboard_unichar_event(vt, 'b', VTERM_MOD_CTRL, VTERM_KEYEVENT_RELEASE);
  EXPECT(vt, ESC "98;5:3u", "flag11 Ctrl+b release");
  vterm_keyboard_unichar_event(vt, 'x', VTERM_MOD_NONE, VTERM_KEYEVENT_PRESS);
  EXPECT(vt, ESC "120u", "flag11 plain x press omission");

  vterm_free(vt);
  return 0;
}

static int case_cursor_nav_encoding(void)
{
  static const struct { VTermKey key; const char *press; const char *repeat;
                        const char *release; } rows[] = {
    { VTERM_KEY_UP,       ESC "1A",  ESC "1;1:2A",  ESC "1;1:3A"  },
    { VTERM_KEY_DOWN,     ESC "2B",  ESC "2;1:2B",  ESC "2;1:3B"  },
    { VTERM_KEY_LEFT,     ESC "4D",  ESC "4;1:2D",  ESC "4;1:3D"  },
    { VTERM_KEY_RIGHT,    ESC "3C",  ESC "3;1:2C",  ESC "3;1:3C"  },
    { VTERM_KEY_HOME,     ESC "1H",  ESC "1;1:2H",  ESC "1;1:3H"  },
    { VTERM_KEY_END,      ESC "1F",  ESC "1;1:2F",  ESC "1;1:3F"  },
    { VTERM_KEY_INS,      ESC "2~",  ESC "2;1:2~",  ESC "2;1:3~"  },
    { VTERM_KEY_DEL,      ESC "3~",  ESC "3;1:2~",  ESC "3;1:3~"  },
    { VTERM_KEY_PAGEUP,   ESC "5~",  ESC "5;1:2~",  ESC "5;1:3~"  },
    { VTERM_KEY_PAGEDOWN, ESC "6~",  ESC "6;1:2~",  ESC "6;1:3~"  },
  };
  VTerm *vt = make_vt(0);
  size_t i;
  TASK_CHECK(vt != NULL);
  FEED(vt, ESC "=3u");

  for(i = 0; i < sizeof(rows)/sizeof(rows[0]); i++) {
    vterm_keyboard_key_event(vt, rows[i].key, VTERM_MOD_NONE,
                             VTERM_KEYEVENT_PRESS);
    EXPECT(vt, rows[i].press, "nav press");
    vterm_keyboard_key_event(vt, rows[i].key, VTERM_MOD_NONE,
                             VTERM_KEYEVENT_REPEAT);
    EXPECT(vt, rows[i].repeat, "nav repeat");
    vterm_keyboard_key_event(vt, rows[i].key, VTERM_MOD_NONE,
                             VTERM_KEYEVENT_RELEASE);
    EXPECT(vt, rows[i].release, "nav release");
  }

  /* Modifiers ride the existing Shift/Alt/Ctrl bits. */
  vterm_keyboard_key_event(vt, VTERM_KEY_UP, VTERM_MOD_SHIFT,
                           VTERM_KEYEVENT_PRESS);
  EXPECT(vt, ESC "1;2A", "Shift+Up");
  vterm_keyboard_key_event(vt, VTERM_KEY_HOME, VTERM_MOD_CTRL,
                           VTERM_KEYEVENT_REPEAT);
  EXPECT(vt, ESC "1;5:2H", "Ctrl+Home repeat");
  vterm_keyboard_key_event(vt, VTERM_KEY_PAGEDOWN, VTERM_MOD_ALT,
                           VTERM_KEYEVENT_RELEASE);
  EXPECT(vt, ESC "6;3:3~", "Alt+PageDown release");

  vterm_free(vt);
  return 0;
}

static int case_function_key_encoding(void)
{
  static const struct { VTermKey key; const char *kitty; } fkeys[] = {
    { VTERM_KEY_FUNCTION(1),  ESC "11P"  },
    { VTERM_KEY_FUNCTION(2),  ESC "12Q"  },
    { VTERM_KEY_FUNCTION(3),  ESC "13R"  },
    { VTERM_KEY_FUNCTION(4),  ESC "14S"  },
    { VTERM_KEY_FUNCTION(5),  ESC "15~"  },
    { VTERM_KEY_FUNCTION(6),  ESC "17~"  },
    { VTERM_KEY_FUNCTION(7),  ESC "18~"  },
    { VTERM_KEY_FUNCTION(8),  ESC "19~"  },
    { VTERM_KEY_FUNCTION(9),  ESC "20~"  },
    { VTERM_KEY_FUNCTION(10), ESC "21~" },
    { VTERM_KEY_FUNCTION(11), ESC "23~" },
    { VTERM_KEY_FUNCTION(12), ESC "24~" },
  };
  VTerm *vt = make_vt(0);
  size_t i;
  TASK_CHECK(vt != NULL);
  FEED(vt, ESC "=11u");

  /* Functional keys keep their protocol CSI terminator and key code; they
   * are never encoded as Unicode-number + 'u'. */
  for(i = 0; i < sizeof(fkeys)/sizeof(fkeys[0]); i++) {
    vterm_keyboard_key(vt, fkeys[i].key, VTERM_MOD_NONE);
    EXPECT(vt, fkeys[i].kitty, "F-key press");
  }

  vterm_keyboard_key_event(vt, VTERM_KEY_FUNCTION(1), VTERM_MOD_NONE,
                           VTERM_KEYEVENT_RELEASE);
  EXPECT(vt, ESC "11;1:3P", "F1 release keeps P terminator");
  vterm_keyboard_key_event(vt, VTERM_KEY_FUNCTION(5), VTERM_MOD_SHIFT,
                           VTERM_KEYEVENT_REPEAT);
  EXPECT(vt, ESC "15;2:2~", "Shift+F5 repeat");
  vterm_keyboard_key_event(vt, VTERM_KEY_FUNCTION(12),
                           VTERM_MOD_ALT | VTERM_MOD_CTRL,
                           VTERM_KEYEVENT_REPEAT);
  EXPECT(vt, ESC "24;7:2~", "Alt+Ctrl+F12 repeat");

  vterm_free(vt);
  return 0;
}

static int case_control_key_encoding(void)
{
  VTerm *vt = make_vt(0);
  TASK_CHECK(vt != NULL);

  /* Flag 1 disambiguates Escape/Enter/Tab/Backspace with CSI-u codes. */
  FEED(vt, ESC "=1u");
  vterm_keyboard_key_event(vt, VTERM_KEY_ESCAPE, VTERM_MOD_NONE,
                           VTERM_KEYEVENT_PRESS);
  EXPECT(vt, ESC "27u", "Escape flag1 press");
  vterm_keyboard_key_event(vt, VTERM_KEY_ENTER, VTERM_MOD_NONE,
                           VTERM_KEYEVENT_PRESS);
  EXPECT(vt, ESC "13u", "Enter flag1 press");
  vterm_keyboard_key_event(vt, VTERM_KEY_TAB, VTERM_MOD_NONE,
                           VTERM_KEYEVENT_PRESS);
  EXPECT(vt, ESC "9u", "Tab flag1 press");
  vterm_keyboard_key_event(vt, VTERM_KEY_BACKSPACE, VTERM_MOD_NONE,
                           VTERM_KEYEVENT_PRESS);
  EXPECT(vt, ESC "127u", "Backspace flag1 press");
  vterm_keyboard_key(vt, VTERM_KEY_TAB, VTERM_MOD_SHIFT);
  EXPECT(vt, ESC "9;2u", "Shift+Tab flag1 (not legacy CSI Z)");
  vterm_keyboard_key(vt, VTERM_KEY_ESCAPE, VTERM_MOD_ALT);
  EXPECT(vt, ESC "27;3u", "Alt+Escape flag1");

  /* Flag 3 adds typed events; Escape reports release under flag 1+2. */
  FEED(vt, ESC "=3u");
  vterm_keyboard_key_event(vt, VTERM_KEY_ESCAPE, VTERM_MOD_NONE,
                           VTERM_KEYEVENT_REPEAT);
  EXPECT(vt, ESC "27;1:2u", "Escape repeat");
  vterm_keyboard_key_event(vt, VTERM_KEY_ESCAPE, VTERM_MOD_NONE,
                           VTERM_KEYEVENT_RELEASE);
  EXPECT(vt, ESC "27;1:3u", "Escape release");
  vterm_keyboard_key_event(vt, VTERM_KEY_TAB, VTERM_MOD_NONE,
                           VTERM_KEYEVENT_REPEAT);
  EXPECT(vt, ESC "9;1:2u", "Tab repeat without flag8");

  /* Flag 11 reports release for all four control keys. */
  FEED(vt, ESC "=11u");
  vterm_keyboard_key_event(vt, VTERM_KEY_ENTER, VTERM_MOD_NONE,
                           VTERM_KEYEVENT_RELEASE);
  EXPECT(vt, ESC "13;1:3u", "Enter release flag11");
  vterm_keyboard_key_event(vt, VTERM_KEY_TAB, VTERM_MOD_NONE,
                           VTERM_KEYEVENT_RELEASE);
  EXPECT(vt, ESC "9;1:3u", "Tab release flag11");
  vterm_keyboard_key_event(vt, VTERM_KEY_BACKSPACE, VTERM_MOD_NONE,
                           VTERM_KEYEVENT_RELEASE);
  EXPECT(vt, ESC "127;1:3u", "Backspace release flag11");

  vterm_free(vt);
  return 0;
}

static int case_keypad_encoding(void)
{
  VTerm *vt = make_vt(0);
  TASK_CHECK(vt != NULL);

  /* Default (negotiation off): normal keypad mode emits the literals. */
  vterm_keyboard_key(vt, VTERM_KEY_KP_0, VTERM_MOD_NONE);
  EXPECT(vt, "0", "KP0 normal");
  vterm_keyboard_key(vt, VTERM_KEY_KP_ENTER, VTERM_MOD_NONE);
  EXPECT(vt, "\n", "KP Enter normal LF");
  vterm_keyboard_key(vt, VTERM_KEY_KP_EQUAL, VTERM_MOD_NONE);
  EXPECT(vt, "=", "KP Equal normal");
  vterm_keyboard_key(vt, VTERM_KEY_KP_DIVIDE, VTERM_MOD_NONE);
  EXPECT(vt, "/", "KP Divide normal");

  /* DECKPAM application keypad mode restores the SS3 keypad sequences. */
  FEED(vt, ESC0 "=");
  vterm_keyboard_key(vt, VTERM_KEY_KP_0, VTERM_MOD_NONE);
  EXPECT(vt, ESC0 "Op", "KP0 DECKPAM");
  vterm_keyboard_key(vt, VTERM_KEY_KP_7, VTERM_MOD_NONE);
  EXPECT(vt, ESC0 "Ow", "KP7 DECKPAM");
  vterm_keyboard_key(vt, VTERM_KEY_KP_ENTER, VTERM_MOD_NONE);
  EXPECT(vt, ESC0 "OM", "KP Enter DECKPAM");
  vterm_keyboard_key(vt, VTERM_KEY_KP_EQUAL, VTERM_MOD_NONE);
  EXPECT(vt, ESC0 "OX", "KP Equal DECKPAM");

  /* Flag 3 (no bit 8) leaves keypad on the mode-dependent legacy path. */
  FEED(vt, ESC "=3u");
  vterm_keyboard_key(vt, VTERM_KEY_KP_0, VTERM_MOD_NONE);
  EXPECT(vt, ESC0 "Op", "KP0 still DECKPAM under flags 3");

  /* Flag 8 turns keypad keys into Unicode key events regardless of DECKPAM. */
  FEED(vt, ESC "=11u");
  vterm_keyboard_key(vt, VTERM_KEY_KP_0, VTERM_MOD_NONE);
  EXPECT(vt, ESC "48u", "KP0 Kitty code 48");
  vterm_keyboard_key_event(vt, VTERM_KEY_KP_5, VTERM_MOD_NONE,
                           VTERM_KEYEVENT_RELEASE);
  EXPECT(vt, ESC "53;1:3u", "KP5 release");
  vterm_keyboard_key(vt, VTERM_KEY_KP_MULT, VTERM_MOD_NONE);
  EXPECT(vt, ESC "42u", "KP Multiply code 42");
  vterm_keyboard_key(vt, VTERM_KEY_KP_ENTER, VTERM_MOD_NONE);
  EXPECT(vt, ESC "13u", "KP Enter Kitty code 13");

  /* Closing negotiation restores the DECKPAM bytes produced by the mode. */
  FEED(vt, ESC "=0u");
  vterm_keyboard_key(vt, VTERM_KEY_KP_0, VTERM_MOD_NONE);
  EXPECT(vt, ESC0 "Op", "KP0 DECKPAM restored after negotiation off");
  FEED(vt, ESC0 ">"); /* DECKPNM */
  vterm_keyboard_key(vt, VTERM_KEY_KP_0, VTERM_MOD_NONE);
  EXPECT(vt, "0", "KP0 normal after DECKPNM");

  vterm_free(vt);
  return 0;
}

/* ================================================================== */
/* Group: buffers (per-screen stacks, switching, reset)                */
/* ================================================================== */

static int case_primary_alt_stacks(void)
{
  VTerm *vt = make_vt(0);
  VTermScreen *sc = vterm_obtain_screen(vt);
  TASK_CHECK(vt != NULL && sc != NULL);

  /* Primary screen negotiates flag 1. */
  FEED(vt, ESC "=1u");
  FEED(vt, ESC "?u");
  EXPECT(vt, ESC "?1u", "primary flags");

  /* Switch to the alternate screen: its stack starts at 0. */
  FEED(vt, ESC "?1049h");
  FEED(vt, ESC "?u");
  EXPECT(vt, ESC "?0u", "alt stack initial");

  FEED(vt, ESC "=9u"); /* 9 = 1|8 */
  FEED(vt, ESC "?u");
  EXPECT(vt, ESC "?9u", "alt flags independent");

  /* Encoding follows the active (alt) stack: flag 8 is on. */
  vterm_keyboard_unichar(vt, 'a', VTERM_MOD_NONE);
  EXPECT(vt, ESC "97u", "alt encoding uses alt stack");

  /* Switch back: the primary stack and its flag 1 are preserved. */
  FEED(vt, ESC "?1049l");
  FEED(vt, ESC "?u");
  EXPECT(vt, ESC "?1u", "primary stack preserved");
  vterm_keyboard_unichar(vt, 'c', VTERM_MOD_CTRL);
  EXPECT(vt, ESC "99;5u", "primary encoding restored");

  vterm_free(vt);
  return 0;
}

static int case_nested_push_pop_across_screens(void)
{
  VTerm *vt = make_vt(0);
  TASK_CHECK(vt != NULL);

  /* Primary: push 3 -> [0,3]. */
  FEED(vt, ESC ">3u");
  FEED(vt, ESC "?u");
  EXPECT(vt, ESC "?3u", "primary pushed");

  /* Enter alt: its own stack; nested pushes/pops there. */
  FEED(vt, ESC "?1049h");
  FEED(vt, ESC ">11u");
  FEED(vt, ESC "?u");
  EXPECT(vt, ESC "?11u", "alt push 11");
  FEED(vt, ESC ">1u");
  FEED(vt, ESC "?u");
  EXPECT(vt, ESC "?1u", "alt nested push 1");
  FEED(vt, ESC "<1u");
  FEED(vt, ESC "?u");
  EXPECT(vt, ESC "?11u", "alt nested pop back to 11");
  FEED(vt, ESC "<1u");
  FEED(vt, ESC "?u");
  EXPECT(vt, ESC "?0u", "alt pop past bottom resets");

  /* Back to primary: nested stack state untouched. */
  FEED(vt, ESC "?1049l");
  FEED(vt, ESC "?u");
  EXPECT(vt, ESC "?3u", "primary nested stack preserved");
  FEED(vt, ESC "<1u");
  FEED(vt, ESC "?u");
  EXPECT(vt, ESC "?0u", "primary pop restores initial");

  vterm_free(vt);
  return 0;
}

static int reset_both_stacks_once(int reset_kind)
{
  VTerm *vt = make_vt(0);
  VTermScreen *sc = vterm_obtain_screen(vt);
  TASK_CHECK(vt != NULL);

  FEED(vt, ESC "=11u");            /* dirty primary */
  FEED(vt, ESC "?1049h");         /* switch to alt */
  FEED(vt, ESC "=3u");             /* dirty alt */
  FEED(vt, ESC "?u");
  TASK_CHECK(expect_str(vt, ESC "?3u", "alt dirty before reset"));

  if(reset_kind == 0)
    vterm_screen_reset(sc, 1);           /* programmatic hard reset */
  else if(reset_kind == 1)
    FEED(vt, ESC0 "c");                   /* RIS */
  else
    FEED(vt, ESC "!p");                  /* DECSTR soft reset */

  /* After any reset both stacks are initial; the active index is primary
   * because reset clears mode.alt_screen. */
  FEED(vt, ESC "?u");
  TASK_CHECK(expect_str(vt, ESC "?0u", "primary after reset"));

  /* Re-enter alt and query its stack: also cleared. */
  FEED(vt, ESC "?1049h");
  FEED(vt, ESC "?u");
  TASK_CHECK(expect_str(vt, ESC "?0u", "alt after reset"));

  vterm_free(vt);
  return 0;
}

static int case_reset_clears_both_stacks(void)
{
  TASK_CHECK(reset_both_stacks_once(0) == 0);
  TASK_CHECK(reset_both_stacks_once(1) == 0);
  TASK_CHECK(reset_both_stacks_once(2) == 0);
  return 0;
}

static int case_chunked_screen_stack_parity(void)
{
  static const char script[] =
      ESC "=11u"
      ESC "?1049h"
      ESC ">3u"
      ESC "=1;2u"
      ESC "?u"
      ESC "?1049l"
      ESC "?u";
  VTerm *one = make_vt(0);
  VTerm *chunk = make_vt(0);
  char o1[512], o2[512];
  size_t n1, n2;
  TASK_CHECK(one != NULL && chunk != NULL);

  FEED(one, script);
  FEED_BYTEWISE(chunk, script);
  n1 = drain_all(one, o1, sizeof(o1));
  n2 = drain_all(chunk, o2, sizeof(o2));
  TASK_CHECK(n1 == n2);
  /* Two query replies: alt '?3u' is 5 bytes, primary '?11u' is 6. */
  TASK_CHECK(n1 == 11);
  TASK_CHECK(memcmp(o1, o2, n1) == 0);
  /* Alt query after '=1;2' on pushed top [0,3]: 3 | 1 = 3; primary top 11. */
  TASK_CHECK(memcmp(o1, ESC "?3u" ESC "?11u", 11) == 0);

  vterm_free(one);
  vterm_free(chunk);
  return 0;
}

/* ================================================================== */
/* Group: compatibility                                                */
/* ================================================================== */

static int case_legacy_stream_unchanged(void)
{
  VTerm *vt = make_vt(1);
  TASK_CHECK(vt != NULL);

  /* The new event entry with PRESS and flags == 0 must reproduce the exact
   * traditional bytes of the original functions. */
  vterm_keyboard_unichar_event(vt, 'a', VTERM_MOD_NONE, VTERM_KEYEVENT_PRESS);
  EXPECT(vt, "a", "legacy unichar a");
  vterm_keyboard_unichar_event(vt, 'c', VTERM_MOD_CTRL, VTERM_KEYEVENT_PRESS);
  EXPECT(vt, "\x03", "legacy Ctrl+c");
  vterm_keyboard_unichar_event(vt, 'i', VTERM_MOD_CTRL, VTERM_KEYEVENT_PRESS);
  EXPECT(vt, ESC "105;5u", "legacy Ctrl+i CSI u");
  vterm_keyboard_unichar_event(vt, ' ', VTERM_MOD_SHIFT, VTERM_KEYEVENT_PRESS);
  EXPECT(vt, ESC "32;2u", "legacy Shift+Space");

  vterm_keyboard_key_event(vt, VTERM_KEY_ENTER, VTERM_MOD_NONE,
                           VTERM_KEYEVENT_PRESS);
  EXPECT(vt, "\r", "legacy Enter CR");
  vterm_keyboard_key_event(vt, VTERM_KEY_TAB, VTERM_MOD_NONE,
                           VTERM_KEYEVENT_PRESS);
  EXPECT(vt, "\t", "legacy Tab");
  vterm_keyboard_key_event(vt, VTERM_KEY_BACKSPACE, VTERM_MOD_NONE,
                           VTERM_KEYEVENT_PRESS);
  EXPECT(vt, "\x7f", "legacy Backspace DEL");
  vterm_keyboard_key_event(vt, VTERM_KEY_ESCAPE, VTERM_MOD_NONE,
                           VTERM_KEYEVENT_PRESS);
  EXPECT(vt, ESC0, "legacy Escape byte");

  vterm_keyboard_key_event(vt, VTERM_KEY_UP, VTERM_MOD_NONE,
                           VTERM_KEYEVENT_PRESS);
  EXPECT(vt, ESC "A", "legacy Up");
  vterm_keyboard_key_event(vt, VTERM_KEY_DOWN, VTERM_MOD_NONE,
                           VTERM_KEYEVENT_PRESS);
  EXPECT(vt, ESC "B", "legacy Down");
  vterm_keyboard_key_event(vt, VTERM_KEY_LEFT, VTERM_MOD_NONE,
                           VTERM_KEYEVENT_PRESS);
  EXPECT(vt, ESC "D", "legacy Left");
  vterm_keyboard_key_event(vt, VTERM_KEY_RIGHT, VTERM_MOD_NONE,
                           VTERM_KEYEVENT_PRESS);
  EXPECT(vt, ESC "C", "legacy Right");
  vterm_keyboard_key_event(vt, VTERM_KEY_INS, VTERM_MOD_NONE,
                           VTERM_KEYEVENT_PRESS);
  EXPECT(vt, ESC "2~", "legacy Ins");
  vterm_keyboard_key_event(vt, VTERM_KEY_DEL, VTERM_MOD_NONE,
                           VTERM_KEYEVENT_PRESS);
  EXPECT(vt, ESC "3~", "legacy Del");
  vterm_keyboard_key_event(vt, VTERM_KEY_HOME, VTERM_MOD_NONE,
                           VTERM_KEYEVENT_PRESS);
  EXPECT(vt, ESC "H", "legacy Home");
  vterm_keyboard_key_event(vt, VTERM_KEY_END, VTERM_MOD_NONE,
                           VTERM_KEYEVENT_PRESS);
  EXPECT(vt, ESC "F", "legacy End");
  vterm_keyboard_key_event(vt, VTERM_KEY_PAGEUP, VTERM_MOD_NONE,
                           VTERM_KEYEVENT_PRESS);
  EXPECT(vt, ESC "5~", "legacy PageUp");
  vterm_keyboard_key_event(vt, VTERM_KEY_PAGEDOWN, VTERM_MOD_NONE,
                           VTERM_KEYEVENT_PRESS);
  EXPECT(vt, ESC "6~", "legacy PageDown");

  vterm_keyboard_key_event(vt, VTERM_KEY_TAB, VTERM_MOD_SHIFT,
                           VTERM_KEYEVENT_PRESS);
  EXPECT(vt, ESC "Z", "legacy Shift+Tab");
  vterm_keyboard_key_event(vt, VTERM_KEY_UP, VTERM_MOD_SHIFT,
                           VTERM_KEYEVENT_PRESS);
  EXPECT(vt, ESC "1;2A", "legacy Shift+Up");
  vterm_keyboard_key_event(vt, VTERM_KEY_INS, VTERM_MOD_CTRL,
                           VTERM_KEYEVENT_PRESS);
  EXPECT(vt, ESC "2;5~", "legacy Ctrl+Ins");

  vterm_keyboard_key_event(vt, VTERM_KEY_FUNCTION(1), VTERM_MOD_NONE,
                           VTERM_KEYEVENT_PRESS);
  EXPECT(vt, ESC0 "OP", "legacy F1 SS3");
  vterm_keyboard_key_event(vt, VTERM_KEY_FUNCTION(4), VTERM_MOD_NONE,
                           VTERM_KEYEVENT_PRESS);
  EXPECT(vt, ESC0 "OS", "legacy F4 SS3");
  vterm_keyboard_key_event(vt, VTERM_KEY_FUNCTION(5), VTERM_MOD_NONE,
                           VTERM_KEYEVENT_PRESS);
  EXPECT(vt, ESC "15~", "legacy F5");
  vterm_keyboard_key_event(vt, VTERM_KEY_FUNCTION(12), VTERM_MOD_NONE,
                           VTERM_KEYEVENT_PRESS);
  EXPECT(vt, ESC "24~", "legacy F12");

  vterm_keyboard_key_event(vt, VTERM_KEY_KP_0, VTERM_MOD_NONE,
                           VTERM_KEYEVENT_PRESS);
  EXPECT(vt, "0", "legacy KP0");
  vterm_keyboard_key_event(vt, VTERM_KEY_KP_ENTER, VTERM_MOD_NONE,
                           VTERM_KEYEVENT_PRESS);
  EXPECT(vt, "\n", "legacy KP Enter");

  /* With negotiation off, REPEAT equals PRESS and RELEASE is silent. */
  vterm_keyboard_unichar_event(vt, 'a', VTERM_MOD_NONE, VTERM_KEYEVENT_REPEAT);
  EXPECT(vt, "a", "flags0 repeat text == press");
  vterm_keyboard_key_event(vt, VTERM_KEY_UP, VTERM_MOD_NONE,
                           VTERM_KEYEVENT_REPEAT);
  EXPECT(vt, ESC "A", "flags0 repeat Up == press");
  vterm_keyboard_key_event(vt, VTERM_KEY_FUNCTION(1), VTERM_MOD_NONE,
                           VTERM_KEYEVENT_REPEAT);
  EXPECT(vt, ESC0 "OP", "flags0 repeat F1 == press");
  vterm_keyboard_unichar_event(vt, 'a', VTERM_MOD_NONE,
                               VTERM_KEYEVENT_RELEASE);
  EXPECT_EMPTY(vt, "flags0 text release silent");
  vterm_keyboard_key_event(vt, VTERM_KEY_UP, VTERM_MOD_NONE,
                           VTERM_KEYEVENT_RELEASE);
  EXPECT_EMPTY(vt, "flags0 Up release silent");
  vterm_keyboard_key_event(vt, VTERM_KEY_ENTER, VTERM_MOD_NONE,
                           VTERM_KEYEVENT_RELEASE);
  EXPECT_EMPTY(vt, "flags0 Enter release silent");

  TASK_CHECK(g_fb_calls == 0);
  vterm_free(vt);
  return 0;
}

static int case_release_compatibility_exceptions(void)
{
  VTerm *vt = make_vt(0);
  TASK_CHECK(vt != NULL);

  /* Flags 3 = 1|2: event types are on but flag 8 is off. */
  FEED(vt, ESC "=3u");

  /* Ordinary text stays on the raw text path and reports no release. */
  vterm_keyboard_unichar_event(vt, 'a', VTERM_MOD_NONE,
                               VTERM_KEYEVENT_PRESS);
  EXPECT(vt, "a", "flag3 plain text still raw");
  vterm_keyboard_unichar_event(vt, 'a', VTERM_MOD_NONE,
                               VTERM_KEYEVENT_RELEASE);
  EXPECT_EMPTY(vt, "flag3 plain text release suppressed");
  vterm_keyboard_unichar_event(vt, 'c', VTERM_MOD_CTRL,
                               VTERM_KEYEVENT_RELEASE);
  EXPECT_EMPTY(vt, "flag3 modified text release suppressed without 8");

  /* Enter/Tab/Backspace do not report release without flag 8. */
  vterm_keyboard_key_event(vt, VTERM_KEY_ENTER, VTERM_MOD_NONE,
                           VTERM_KEYEVENT_RELEASE);
  EXPECT_EMPTY(vt, "Enter release suppressed without 8");
  vterm_keyboard_key_event(vt, VTERM_KEY_TAB, VTERM_MOD_NONE,
                           VTERM_KEYEVENT_RELEASE);
  EXPECT_EMPTY(vt, "Tab release suppressed without 8");
  vterm_keyboard_key_event(vt, VTERM_KEY_BACKSPACE, VTERM_MOD_NONE,
                           VTERM_KEYEVENT_RELEASE);
  EXPECT_EMPTY(vt, "Backspace release suppressed without 8");

  /* Escape is covered by flag 1 disambiguation and does report release. */
  vterm_keyboard_key_event(vt, VTERM_KEY_ESCAPE, VTERM_MOD_NONE,
                           VTERM_KEYEVENT_RELEASE);
  EXPECT(vt, ESC "27;1:3u", "Escape release allowed under flag1+2");

  /* Functional keys report typed events regardless of flag 8. */
  vterm_keyboard_key_event(vt, VTERM_KEY_UP, VTERM_MOD_NONE,
                           VTERM_KEYEVENT_RELEASE);
  EXPECT(vt, ESC "1;1:3A", "Up release under flag3");

  /* Flag 1 without flag 2: non-press events are not typed — repeat follows
   * the press encoding and release produces no bytes. */
  FEED(vt, ESC "=1u");
  vterm_keyboard_key_event(vt, VTERM_KEY_UP, VTERM_MOD_NONE,
                           VTERM_KEYEVENT_REPEAT);
  EXPECT(vt, ESC "1A", "flag1 Up repeat collapses to press form");
  vterm_keyboard_key_event(vt, VTERM_KEY_UP, VTERM_MOD_NONE,
                           VTERM_KEYEVENT_RELEASE);
  EXPECT_EMPTY(vt, "flag1 Up release silent without event-types bit");

  /* Flag 2 alone: typed events are added to the functional-key Kitty form,
   * while plain text stays on the raw text path and Enter release still
   * waits for flag 8. */
  FEED(vt, ESC "=2u");
  vterm_keyboard_unichar_event(vt, 'a', VTERM_MOD_NONE,
                               VTERM_KEYEVENT_PRESS);
  EXPECT(vt, "a", "flag2 plain text raw");
  vterm_keyboard_unichar_event(vt, 'a', VTERM_MOD_NONE,
                               VTERM_KEYEVENT_REPEAT);
  EXPECT(vt, "a", "flag2 text repeat follows text path");
  vterm_keyboard_key_event(vt, VTERM_KEY_UP, VTERM_MOD_NONE,
                           VTERM_KEYEVENT_REPEAT);
  EXPECT(vt, ESC "1;1:2A", "flag2 Up repeat typed");
  vterm_keyboard_key_event(vt, VTERM_KEY_UP, VTERM_MOD_NONE,
                           VTERM_KEYEVENT_RELEASE);
  EXPECT(vt, ESC "1;1:3A", "flag2 Up release typed");
  vterm_keyboard_key_event(vt, VTERM_KEY_ENTER, VTERM_MOD_NONE,
                           VTERM_KEYEVENT_RELEASE);
  EXPECT_EMPTY(vt, "flag2 Enter release still needs flag8");

  /* Full mask 11 lifts every exception. */
  FEED(vt, ESC "=11u");
  vterm_keyboard_unichar_event(vt, 'a', VTERM_MOD_NONE,
                               VTERM_KEYEVENT_RELEASE);
  EXPECT(vt, ESC "97;1:3u", "flag11 text release");
  vterm_keyboard_key_event(vt, VTERM_KEY_TAB, VTERM_MOD_NONE,
                           VTERM_KEYEVENT_RELEASE);
  EXPECT(vt, ESC "9;1:3u", "flag11 Tab release");

  vterm_free(vt);
  return 0;
}

static int case_app_modes_and_negotiation(void)
{
  VTerm *vt = make_vt(0);
  TASK_CHECK(vt != NULL);

  /* DECCKM cursor-key application mode changes legacy cursor bytes. */
  FEED(vt, ESC "?1h");
  vterm_keyboard_key(vt, VTERM_KEY_UP, VTERM_MOD_NONE);
  EXPECT(vt, ESC0 "OA", "DECCKM on Up SS3");
  FEED(vt, ESC "?1l");
  vterm_keyboard_key(vt, VTERM_KEY_UP, VTERM_MOD_NONE);
  EXPECT(vt, ESC "A", "DECCKM off Up CSI");

  /* DECKPAM keypad application mode changes keypad bytes. */
  FEED(vt, ESC0 "=");
  vterm_keyboard_key(vt, VTERM_KEY_KP_0, VTERM_MOD_NONE);
  EXPECT(vt, ESC0 "Op", "DECKPAM KP0 SS3");

  /* Negotiation while the application modes are active: Kitty encoding is
   * canonical and independent of the legacy mode switches. */
  FEED(vt, ESC "?1h"); /* DECCKM on again */
  FEED(vt, ESC "=3u");
  vterm_keyboard_key_event(vt, VTERM_KEY_UP, VTERM_MOD_NONE,
                           VTERM_KEYEVENT_REPEAT);
  EXPECT(vt, ESC "1;1:2A", "negotiated Up repeat ignores DECCKM");
  vterm_keyboard_key(vt, VTERM_KEY_UP, VTERM_MOD_NONE);
  EXPECT(vt, ESC "1A", "negotiated Up press not SS3");

  FEED(vt, ESC "=11u");
  vterm_keyboard_key(vt, VTERM_KEY_KP_0, VTERM_MOD_NONE);
  EXPECT(vt, ESC "48u", "negotiated KP0 ignores DECKPAM");

  /* Closing negotiation restores exactly the bytes the active modes produce. */
  FEED(vt, ESC "=0u");
  vterm_keyboard_key(vt, VTERM_KEY_UP, VTERM_MOD_NONE);
  EXPECT(vt, ESC0 "OA", "Up SS3 restored with DECCKM on");
  vterm_keyboard_key(vt, VTERM_KEY_KP_0, VTERM_MOD_NONE);
  EXPECT(vt, ESC0 "Op", "KP0 SS3 restored with DECKPAM on");

  FEED(vt, ESC "?1l");
  FEED(vt, ESC0 ">"); /* DECKPNM */
  vterm_keyboard_key(vt, VTERM_KEY_UP, VTERM_MOD_NONE);
  EXPECT(vt, ESC "A", "Up legacy after DECCKM off");
  vterm_keyboard_key(vt, VTERM_KEY_KP_0, VTERM_MOD_NONE);
  EXPECT(vt, "0", "KP0 literal after DECKPNM");

  vterm_free(vt);
  return 0;
}

static int case_end_to_end_flow(void)
{
  VTerm *vt = make_vt(1);
  VTermScreen *sc;
  VTermState *state;
  VTermPos pos;
  VTermScreenCell cell;
  TASK_CHECK(vt != NULL);
  sc = vterm_obtain_screen(vt);
  state = vterm_obtain_state(vt);

  /* 1. Negotiate progressively on one VTerm and drive chars + function keys. */
  FEED(vt, ESC "=1u");
  vterm_keyboard_unichar(vt, 'c', VTERM_MOD_CTRL);
  EXPECT(vt, ESC "99;5u", "e2e flag1 Ctrl+c");
  vterm_keyboard_unichar(vt, 'a', VTERM_MOD_NONE);
  EXPECT(vt, "a", "e2e flag1 a");

  FEED(vt, ESC "=3u");
  vterm_keyboard_key_event(vt, VTERM_KEY_UP, VTERM_MOD_NONE,
                           VTERM_KEYEVENT_REPEAT);
  EXPECT(vt, ESC "1;1:2A", "e2e Up repeat");
  vterm_keyboard_key_event(vt, VTERM_KEY_UP, VTERM_MOD_NONE,
                           VTERM_KEYEVENT_RELEASE);
  EXPECT(vt, ESC "1;1:3A", "e2e Up release");
  vterm_keyboard_key(vt, VTERM_KEY_FUNCTION(1), VTERM_MOD_NONE);
  EXPECT(vt, ESC "11P", "e2e F1");
  vterm_keyboard_key_event(vt, VTERM_KEY_FUNCTION(5), VTERM_MOD_SHIFT,
                           VTERM_KEYEVENT_REPEAT);
  EXPECT(vt, ESC "15;2:2~", "e2e Shift+F5 repeat");

  /* 2. Push/pop nesting on the primary stack. */
  FEED(vt, ESC ">11u");
  FEED(vt, ESC "?u");
  EXPECT(vt, ESC "?11u", "e2e primary push");
  FEED(vt, ESC ">3u");
  FEED(vt, ESC "?u");
  EXPECT(vt, ESC "?3u", "e2e nested push");
  FEED(vt, ESC "<1u");
  FEED(vt, ESC "?u");
  EXPECT(vt, ESC "?11u", "e2e nested pop");

  /* 3. Switch to the alternate screen; it has its own fresh stack. */
  FEED(vt, ESC "?1049h");
  FEED(vt, ESC "?u");
  EXPECT(vt, ESC "?0u", "e2e alt fresh stack");
  FEED(vt, ESC ">9u");
  FEED(vt, ESC "?u");
  EXPECT(vt, ESC "?9u", "e2e alt push");
  FEED(vt, ESC "?1049l");
  FEED(vt, ESC "?u");
  EXPECT(vt, ESC "?11u", "e2e primary stack back");

  /* 4. Reset clears both stacks; query and continue with legacy keys. */
  vterm_screen_reset(sc, 1);
  FEED(vt, ESC "?u");
  EXPECT(vt, ESC "?0u", "e2e post-reset query");
  vterm_keyboard_unichar(vt, 'a', VTERM_MOD_NONE);
  EXPECT(vt, "a", "e2e legacy char after reset");
  vterm_keyboard_key(vt, VTERM_KEY_UP, VTERM_MOD_NONE);
  EXPECT(vt, ESC "A", "e2e legacy Up after reset");
  vterm_keyboard_key(vt, VTERM_KEY_TAB, VTERM_MOD_SHIFT);
  EXPECT(vt, ESC "Z", "e2e legacy Shift+Tab after reset");

  /* 5. Unknown input CSI still goes through the original fallback chain. */
  g_fb_calls = 0;
  FEED(vt, ESC "?25z");
  TASK_CHECK(g_fb_calls == 1);
  TASK_CHECK(g_fb_command == 'z');

  /* 6. Bracketed-paste boundaries are untouched by the protocol work. */
  FEED(vt, ESC "?2004h");
  vterm_keyboard_start_paste(vt);
  vterm_keyboard_unichar(vt, 'h', VTERM_MOD_NONE);
  vterm_keyboard_unichar(vt, 'i', VTERM_MOD_NONE);
  vterm_keyboard_unichar(vt, '!', VTERM_MOD_NONE);
  vterm_keyboard_end_paste(vt);
  EXPECT(vt, ESC "200~hi!" ESC "201~", "e2e paste boundaries");

  /* 7. Traditional screen content and cursor position still work. */
  FEED(vt, ESC "2;3H");
  FEED(vt, "AB");
  vterm_state_get_cursorpos(state, &pos);
  TASK_CHECK(pos.row == 1 && pos.col == 4); /* after writing A,B at col 2..3 */
  TASK_CHECK(vterm_screen_get_cell(sc, (VTermPos){1, 2}, &cell) == 1);
  TASK_CHECK(cell.chars[0] == 'A');
  TASK_CHECK(vterm_screen_get_cell(sc, (VTermPos){1, 3}, &cell) == 1);
  TASK_CHECK(cell.chars[0] == 'B');

  vterm_free(vt);
  return 0;
}

/* ------------------------------------------------------------------ */
/* Task case registry                                                  */
/* ------------------------------------------------------------------ */

const struct task_case task_cases[] = {
  /* negotiation */
  { "negotiation", "enum_values",                 case_enum_values },
  { "negotiation", "query_initial",               case_query_initial },
  { "negotiation", "set_modes_and_mask",          case_set_modes_and_mask },
  { "negotiation", "push_pop_stack",              case_push_pop_stack },
  { "negotiation", "stack_capacity_eviction",     case_stack_capacity_eviction },
  { "negotiation", "fragmented_parity",           case_fragmented_parity },
  { "negotiation", "incomplete_and_cancelled",     case_incomplete_and_cancelled },
  { "negotiation", "unknown_csi_uses_fallback",   case_unknown_csi_uses_fallback },

  /* encoding */
  { "encoding", "anchor_bytes",                   case_anchor_bytes },
  { "encoding", "unichar_matrix",                 case_unichar_encoding_matrix },
  { "encoding", "cursor_nav",                     case_cursor_nav_encoding },
  { "encoding", "function_keys",                   case_function_key_encoding },
  { "encoding", "control_keys",                   case_control_key_encoding },
  { "encoding", "keypad",                         case_keypad_encoding },

  /* buffers */
  { "buffers", "primary_alt_stacks",              case_primary_alt_stacks },
  { "buffers", "nested_push_pop_across_screens",   case_nested_push_pop_across_screens },
  { "buffers", "reset_clears_both_stacks",        case_reset_clears_both_stacks },
  { "buffers", "chunked_screen_stack_parity",      case_chunked_screen_stack_parity },

  /* compatibility */
  { "compatibility", "legacy_stream_unchanged",   case_legacy_stream_unchanged },
  { "compatibility", "release_exceptions",       case_release_compatibility_exceptions },
  { "compatibility", "app_modes_and_negotiation",  case_app_modes_and_negotiation },
  { "compatibility", "end_to_end_flow",           case_end_to_end_flow },
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);
