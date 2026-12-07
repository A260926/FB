#include "types.h"
#include <assert.h>
int main(void) {
  joe_iswinit(); joe_locale(); vmem=vtmp();
  B *a=bmk(NULL), *b=bmk(NULL);
  a->o.charmap=b->o.charmap=utf8_map;
  a->o.tab=b->o.tab=4;
  const char text[]="A\n\t中Z\nC";
  binsm(a->bof,text,sizeof(text)-1);
  binsm(b->bof,"A\nX\nY\nB\nC",9);
  assert(a->eof->byte==9 && a->eof->line==2);
  assert(b->eof->byte==9 && b->eof->line==4);
  P *p=pdup(a->bof,"baseline");
  assert(pnextl(p)); assert(p->line==1);
  assert(pgetc(p)=='\t'); assert(piscol(p)==4);
  assert(pgetc(p)==0x4e2d); assert(piscol(p)==6);
  printf("PRODUCTION left_bytes=%lld left_last_line=%lld right_last_line=%lld unicode_column=%lld\n",(long long)a->eof->byte,(long long)a->eof->line,(long long)b->eof->line,(long long)piscol(p));
  Screen screen={0}; W window={0};
  screen.w=80; screen.h=12; window.t=&screen; window.w=80; window.h=10; window.watom=&watomtw;
  BW *view=bwmk(&window,b,0); window.object=view;
  assert(udnarw(&window,0)==0 && view->cursor->line==1);
  assert(uuparw(&window,0)==0 && view->cursor->line==0);
  printf("PRODUCTION window_cursor_line=%lld independent_top=%lld\n",(long long)view->cursor->line,(long long)view->top->line);
  prm(view->top); prm(view->cursor); joe_free(view);
  P *tail=pdup(a->eof,"tail");
  binsm(a->bof,"Q\n",2);
  assert(tail->line==3 && tail->byte==11);
  assert(b->eof->line==4 && b->eof->byte==9);
  printf("PRODUCTION tracked_tail_line=%lld untouched_peer_bytes=%lld\n",(long long)tail->line,(long long)b->eof->byte);
  prm(p);prm(tail);brm(a);brm(b);return 0;
}
