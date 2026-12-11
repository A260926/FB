/* Replay a captured terminal session through libvterm and print the final
 * screen and window title.
 *
 *   replay [-b BYTES] FILE
 *
 * By default the whole file is handed to libvterm in one call.  With -b the
 * file is delivered in pieces of at most BYTES bytes, the way a pty reader
 * would see it.  Prints the time spent inside libvterm to stderr.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "vterm.h"

static char title[4096];
static size_t titlelen;

static int settermprop(VTermProp prop, VTermValue *val, void *user)
{
  if(prop != VTERM_PROP_TITLE)
    return 1;
  if(val->string.initial)
    titlelen = 0;
  size_t n = val->string.len;
  if(titlelen + n > sizeof(title) - 1)
    n = sizeof(title) - 1 - titlelen;
  memcpy(title + titlelen, val->string.str, n);
  titlelen += n;
  return 1;
}

static const VTermScreenCallbacks cbs = { .settermprop = settermprop };

static int fill_utf8_local(uint32_t c, char *b)
{
  if(c < 0x80) { b[0] = c; return 1; }
  if(c < 0x800) { b[0] = 0xc0 | (c >> 6); b[1] = 0x80 | (c & 0x3f); return 2; }
  if(c < 0x10000) { b[0] = 0xe0 | (c >> 12); b[1] = 0x80 | ((c >> 6) & 0x3f); b[2] = 0x80 | (c & 0x3f); return 3; }
  b[0] = 0xf0 | (c >> 18); b[1] = 0x80 | ((c >> 12) & 0x3f); b[2] = 0x80 | ((c >> 6) & 0x3f); b[3] = 0x80 | (c & 0x3f); return 4;
}

static void put_utf8(uint32_t c)
{
  char b[6];
  int n = fill_utf8_local(c, b);
  fwrite(b, 1, n, stdout);
}

int main(int argc, char *argv[])
{
  size_t step = 0;
  int argi = 1;
  if(argc > 2 && strcmp(argv[1], "-b") == 0) {
    step = strtoul(argv[2], NULL, 10);
    argi = 3;
  }
  if(argi >= argc) {
    fprintf(stderr, "usage: %s [-b BYTES] FILE\n", argv[0]);
    return 2;
  }

  FILE *f = fopen(argv[argi], "rb");
  if(!f) { perror(argv[argi]); return 1; }
  fseek(f, 0, SEEK_END);
  size_t len = ftell(f);
  fseek(f, 0, SEEK_SET);
  char *data = malloc(len ? len : 1);
  if(fread(data, 1, len, f) != len) { perror("read"); return 1; }
  fclose(f);

  VTerm *vt = vterm_new(25, 80);
  vterm_set_utf8(vt, 1);
  VTermScreen *screen = vterm_obtain_screen(vt);
  vterm_screen_set_callbacks(screen, &cbs, NULL);
  vterm_screen_reset(screen, 1);

  clock_t t0 = clock();
  for(size_t pos = 0; pos < len; ) {
    size_t n = step ? step : len;
    if(n > len - pos)
      n = len - pos;
    char *buf = malloc(n);
    memcpy(buf, data + pos, n);
    vterm_input_write(vt, buf, n);
    free(buf);
    pos += n;
  }
  clock_t t1 = clock();

  printf("title: %.*s\n", (int)titlelen, title);
  for(int row = 0; row < 25; row++) {
    for(int col = 0; col < 80; ) {
      VTermScreenCell cell;
      vterm_screen_get_cell(screen, (VTermPos){ .row = row, .col = col }, &cell);
      if(!cell.chars[0])
        putchar(' ');
      for(int i = 0; i < VTERM_MAX_CHARS_PER_CELL && cell.chars[i]; i++)
        put_utf8(cell.chars[i]);
      col += cell.width > 0 ? cell.width : 1;
    }
    putchar('\n');
  }
  fprintf(stderr, "cpu: %.3f s\n", (double)(t1 - t0) / CLOCKS_PER_SEC);

  vterm_free(vt);
  free(data);
  return 0;
}
