#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "libtsm.h"
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x); exit(1); } } while (0)
static char grid[8][33], osc[256], output[256];
static int osc_calls;
static void writer(struct tsm_vte *v, const char *s, size_t n, void *p) {
  (void)v;(void)p; CHECK(strlen(output)+n<sizeof output); strncat(output,s,n);
}
static void osc_cb(struct tsm_vte *v, const char *s, size_t n, void *p) {
  (void)v;(void)p;CHECK(n<sizeof osc);memcpy(osc,s,n);osc[n]=0;++osc_calls;
}
static int draw(struct tsm_screen *s, uint64_t id, const uint32_t *ch, size_t n, unsigned w, unsigned x, unsigned y, const struct tsm_screen_attr *a, tsm_age_t age, void *p) {
  (void)s;(void)id;(void)w;(void)a;(void)age;(void)p;
  CHECK(y<8 && x<32);grid[y][x]=(n && ch[0]>=32 && ch[0]<127)?(char)ch[0]:' ';return 0;
}
static void snap(struct tsm_screen *s) { memset(grid,' ',sizeof grid);tsm_screen_draw(s,draw,NULL);for(unsigned y=0;y<8;y++)grid[y][32]=0; }
static void feed(struct tsm_vte *v,const char *s) { tsm_vte_input(v,s,strlen(s)); }
int main(void) {
  struct tsm_screen *s=NULL;struct tsm_vte *v=NULL;
  CHECK(tsm_screen_new(&s,NULL,NULL)==0);CHECK(tsm_screen_resize(s,12,3)==0);tsm_screen_set_max_sb(s,4);
  CHECK(tsm_vte_new(&v,s,writer,NULL,NULL,NULL)==0);tsm_vte_set_osc_cb(v,osc_cb,NULL);
  feed(v,"one\r\ntwo\r\nthree\r\nfour");snap(s);CHECK(!strncmp(grid[0],"two",3));CHECK(!strncmp(grid[2],"four",4));CHECK(tsm_screen_sb_get_line_count(s)==1);
  puts("LIVE two|three|four");
  tsm_screen_sb_up(s,1);snap(s);CHECK(!strncmp(grid[0],"one",3));CHECK(!strncmp(grid[2],"three",5));
  puts("HISTORY one|two|three");tsm_screen_sb_reset(s);
  feed(v,"\033]133;");CHECK(osc_calls==0);feed(v,"A\033");CHECK(osc_calls==1);feed(v,"\\");CHECK(osc_calls==1);CHECK(!strcmp(osc,"133;A"));
  feed(v,"\033]0;title\007");CHECK(osc_calls==2);CHECK(!strcmp(osc,"0;title"));puts("OSC ESC-dispatched callbacks=2");
  feed(v,"\033[6n");CHECK(!strcmp(output,"\033[3;5R"));puts("DSR row=3 col=5");
  feed(v,"\033[?1049h\033[HALT");snap(s);CHECK(!strncmp(grid[0],"ALT",3));feed(v,"\033[?1049l");snap(s);CHECK(!strncmp(grid[0],"two",3));CHECK(!strncmp(grid[2],"four",4));puts("ALT main restored");
  CHECK(tsm_screen_resize(s,12,2)==0);CHECK(tsm_screen_get_height(s)==2);snap(s);CHECK(!strncmp(grid[1],"four",4));puts("RESIZE retained four");
  tsm_vte_unref(v);tsm_screen_unref(s);puts("BASELINE_OK libtsm production parser-screen-render");return 0;
}
