/*
 * examples/keyboard_events.c
 *
 * Standalone demonstration of the Kitty keyboard protocol negotiation added
 * to libvterm. It does not open a PTY: a single VTerm is driven directly by
 * the same two chains a terminal client would use:
 *
 *   application -> vterm_input_write()   : negotiation CSI sequences
 *   client key  -> vterm_keyboard_*_event(): encoded outbound bytes
 *
 * Every byte the library would write to the PTY master is printed, both in
 * a readable escaped form and as hex, via the VTerm output callback.
 *
 * Build (as task_support/run.sh does):
 *   cc -std=c99 -Iinclude examples/keyboard_events.c \
 *      .task-build/libvterm-task.a -o .task-build/keyboard-demo
 */

#include <stdio.h>
#include <string.h>

#include "vterm.h"

static void print_visible(const char *s, size_t len)
{
  size_t i;
  for(i = 0; i < len; i++) {
    unsigned char c = (unsigned char)s[i];
    switch(c) {
    case 0x1b: fputs("ESC", stdout); break;
    case 0x09: fputs("\\t", stdout); break;
    case 0x0d: fputs("\\r", stdout); break;
    case 0x0a: fputs("\\n", stdout); break;
    case 0x7f: fputs("DEL", stdout); break;
    default:
      if(c >= 0x20 && c < 0x7f)
        putchar((int)c);
      else
        printf("\\x%02x", c);
      break;
    }
  }
}

static void output_callback(const char *s, size_t len, void *user)
{
  size_t i;
  (void)user;
  fputs("      outbound: ", stdout);
  print_visible(s, len);
  fputs("   [hex", stdout);
  for(i = 0; i < len; i++)
    printf(" %02x", (unsigned char)s[i]);
  fputs("]\n", stdout);
}

static void say(const char *what)
{
  printf("\n== %s\n", what);
}

static void negotiate(VTerm *vt, const char *seq, const char *description)
{
  printf("  app writes %-18s (%s)\n", seq, description);
  if(vterm_input_write(vt, seq, strlen(seq)) != strlen(seq))
    printf("  !! short write while feeding negotiation\n");
}

static void key_char(VTerm *vt, uint32_t c, VTermModifier mod,
                     VTermKeyEventType type, const char *description)
{
  printf("  client key event: unichar U+%02X mod=0x%x type=%d (%s)\n",
         c, (unsigned)mod, (int)type, description);
  vterm_keyboard_unichar_event(vt, c, mod, type);
}

static void key(VTerm *vt, VTermKey k, VTermModifier mod,
                VTermKeyEventType type, const char *description)
{
  printf("  client key event: key=%d mod=0x%x type=%d (%s)\n",
         (int)k, (unsigned)mod, (int)type, description);
  vterm_keyboard_key_event(vt, k, mod, type);
}

int main(void)
{
  VTerm *vt = vterm_new(24, 80);
  VTermScreen *screen;
  if(!vt) {
    fprintf(stderr, "vterm_new failed\n");
    return 1;
  }

  vterm_set_utf8(vt, 1);
  screen = vterm_obtain_screen(vt);
  vterm_screen_enable_altscreen(screen, 1);
  vterm_screen_reset(screen, 1);

  /* Capture every outbound byte instead of the internal output buffer. */
  vterm_output_set_callback(vt, output_callback, NULL);

  printf("libvterm Kitty keyboard protocol event trace\n");
  printf("(bytes shown are what the terminal client would send to the shell)\n");

  /* 1. The editor/shell queries the current flags: default is 0. */
  say("query initial keyboard flags");
  negotiate(vt, "\x1b[?u", "CSI ? u");

  /* 2. An full-screen editor enables progressive flag 1 (disambiguate). */
  say("application enables flag 1 (disambiguate escape codes)");
  negotiate(vt, "\x1b[=1u", "CSI = 1 ; mode omitted (replace)");

  key_char(vt, 'c', VTERM_MOD_CTRL, VTERM_KEYEVENT_PRESS,
           "Ctrl+C is now CSI 99;5u instead of ETX");
  key_char(vt, 'a', VTERM_MOD_NONE, VTERM_KEYEVENT_PRESS,
           "ordinary text still uses the raw byte");

  /* 3. Flags 1+2 add repeat/release event sub-fields. */
  say("application upgrades to flags 3 (1|2, report event types)");
  negotiate(vt, "\x1b[=3u", "CSI = 3 u");

  key(vt, VTERM_KEY_UP, VTERM_MOD_NONE, VTERM_KEYEVENT_REPEAT,
      "auto-repeat of Up");
  key(vt, VTERM_KEY_UP, VTERM_MOD_NONE, VTERM_KEYEVENT_RELEASE,
      "release of Up");
  key(vt, VTERM_KEY_FUNCTION(5), VTERM_MOD_SHIFT, VTERM_KEYEVENT_REPEAT,
      "Shift+F5 repeat");

  /* 4. The flag stack supports nested push/pop; flag 8 reports text keys. */
  say("nested push/pop and flag 8 (all keys as events)");
  negotiate(vt, "\x1b[>11u", "CSI > 11 u (push 1|2|8)");
  negotiate(vt, "\x1b[?u", "CSI ? u (expect CSI ? 11 u)");
  key_char(vt, 'a', VTERM_MOD_NONE, VTERM_KEYEVENT_RELEASE,
           "release of plain a under flag 11");
  negotiate(vt, "\x1b[<1u", "CSI < 1 u (pop)");
  negotiate(vt, "\x1b[?u", "CSI ? u (back to flags 3)");

  /* 5. Primary/alternate screens keep independent stacks. */
  say("switch to the alternate screen (its stack starts at 0)");
  negotiate(vt, "\x1b[?1049h", "CSI ? 1049 h");
  negotiate(vt, "\x1b[?u", "query alt stack (expect CSI ? 0 u)");
  negotiate(vt, "\x1b[=11u", "alt screen enables 11");
  key(vt, VTERM_KEY_FUNCTION(1), VTERM_MOD_NONE, VTERM_KEYEVENT_PRESS,
      "F1 uses the protocol CSI 11 P form");
  negotiate(vt, "\x1b[?1049l", "CSI ? 1049 l (back to primary)");
  negotiate(vt, "\x1b[?u", "primary stack restored (expect CSI ? 3 u)");

  /* 6. Reset clears both stacks; the legacy byte stream returns. */
  say("terminal reset clears both stacks; negotiation is gone");
  vterm_screen_reset(screen, 1);
  negotiate(vt, "\x1b[?u", "query after reset (expect CSI ? 0 u)");
  key(vt, VTERM_KEY_UP, VTERM_MOD_NONE, VTERM_KEYEVENT_PRESS,
      "legacy Up is CSI A again");
  key_char(vt, 'c', VTERM_MOD_CTRL, VTERM_KEYEVENT_PRESS,
           "legacy Ctrl+C is ETX again");
  key(vt, VTERM_KEY_TAB, VTERM_MOD_SHIFT, VTERM_KEYEVENT_PRESS,
      "legacy Shift+Tab is CSI Z");

  printf("\nKEYBOARD_DEMO_COMPLETE\n");

  vterm_free(vt);
  return 0;
}
