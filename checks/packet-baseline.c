#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "terminal/parse.h"
#include "terminal/key.h"

static int parse_event(const char *seq, KeyEvent *ev)
{
    memset(ev, 0, sizeof(*ev));
    ssize_t len = term_parse_key_event(seq, strlen(seq), ev);
    assert(len == (ssize_t)strlen(seq));
    return 0;
}

int main(void) {
    KeyCode key = KEY_NONE;

    // Control-key control case: Ctrl+a must keep the original key channel
    // and routing (this is the stable baseline that must not change).
    const char *normal = "\033[97;5u";
    assert(term_parse_sequence(normal, strlen(normal), &key) == (ssize_t)strlen(normal));
    assert(key == (MOD_CTRL | 'a'));
    printf("NORMAL_CTRL_A key=%u\n", (unsigned)key);

    // A scalar associated-text packet: key channel stays 'a' (for shortcut
    // lookup) while the whole text channel carries the submitted character.
    KeyEvent ev;
    const char *scalar = "\033[97;1;233u";
    parse_event(scalar, &ev);
    assert(ev.key == 'a');
    assert(ev.text_len == 2);
    assert(strcmp(ev.text, "\xc3\xa9") == 0); // U+00E9 == "é"
    assert(ev.nscalars == 1);
    printf("ASSOCIATED_SCALAR key=%u text=%s\n", (unsigned)ev.key, ev.text);

    // Multi-scalar text with a zero first field (no physical key): the
    // full string (e + combining acute) is delivered as one text channel.
    const char *many = "\033[0;1;101:769u";
    parse_event(many, &ev);
    assert(ev.key == KEY_NONE);
    assert(ev.text_len == 3);
    assert(memcmp(ev.text, "e\xcc\x81", 3) == 0); // e + U+0301
    assert(ev.nscalars == 2);
    printf("ASSOCIATED_MULTI key=%u text_bytes=%zu\n", (unsigned)ev.key, (size_t)ev.text_len);

    // Two CJK scalars in one packet ("中文")
    const char *cjk = "\033[0;1;20013:25991u";
    parse_event(cjk, &ev);
    assert(ev.key == KEY_NONE);
    assert(ev.text_len == 6);
    assert(memcmp(ev.text, "\xe4\xb8\xad\xe6\x96\x87", 6) == 0);
    assert(ev.nscalars == 2);
    printf("ASSOCIATED_CJK text=%s\n", ev.text);

    // Release events are flagged and never carry editable text.
    const char *release = "\033[97;1:3;233u";
    parse_event(release, &ev);
    assert(ev.release);
    assert(ev.text_len == 0);
    KeyCode rk = KEY_NONE;
    assert(term_parse_sequence(release, strlen(release), &rk) == (ssize_t)strlen(release));
    assert(rk == KEY_IGNORE); // Historical KeyCode-only behavior
    printf("RELEASE_FLAGGED release=%d\n", (int)ev.release);

    // Invalid text is discarded as a whole packet (no partial text).
    const char *bad = "\033[0;1;101::769u"; // Empty sub-field
    parse_event(bad, &ev);
    assert(ev.key == KEY_IGNORE);
    assert(ev.text_len == 0);
    printf("INVALID_EMPTY_SUBFIELD ignored=%u\n", (unsigned)ev.key);

    return 0;
}
