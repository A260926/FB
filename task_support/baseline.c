#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "vterm.h"
static int checks, sequences;
#define CHECK(x) do { ++checks; if(!(x)) { fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x);exit(1); } } while(0)
static void feed(VTerm *vt,const char *s) {CHECK(vterm_input_write(vt,s,strlen(s))==strlen(s));}
static void bytes(VTerm *vt,const char *s,size_t n) {char buf[256];size_t got=vterm_output_read(vt,buf,sizeof buf);CHECK(got==n);CHECK(!memcmp(buf,s,n));++sequences;}
static int unhandled(const char *l,const long a[],int n,const char *i,char c,void *user) {int *hits=user;(void)l;(void)a;(void)n;(void)i;if(c=='u')++*hits;return 1;}
int main(int argc, char **argv) {
 (void)argv;
 VTerm *vt=vterm_new(4,12);CHECK(vt!=NULL);vterm_set_utf8(vt,1);
 VTermScreen *sc=vterm_obtain_screen(vt);vterm_screen_enable_altscreen(sc,1);vterm_screen_reset(sc,1);
 VTermState *state=vterm_obtain_state(vt);int unknown=0;VTermStateFallbacks fb={.csi=unhandled};vterm_state_set_unrecognised_fallbacks(state,&fb,&unknown);
 vterm_keyboard_unichar(vt,'a',VTERM_MOD_NONE);bytes(vt,"a",1);
 vterm_keyboard_unichar(vt,'c',VTERM_MOD_CTRL);bytes(vt,"\x03",1);
 vterm_keyboard_unichar(vt,'i',VTERM_MOD_CTRL);bytes(vt,"\x1b[105;5u",8);
 vterm_keyboard_key(vt,VTERM_KEY_UP,VTERM_MOD_NONE);bytes(vt,"\x1b[A",3);
 feed(vt,"\x1b[?1h");vterm_keyboard_key(vt,VTERM_KEY_UP,VTERM_MOD_NONE);bytes(vt,"\x1bOA",3);
 feed(vt,"\x1b[?1l");vterm_keyboard_key(vt,VTERM_KEY_TAB,VTERM_MOD_SHIFT);bytes(vt,"\x1b[Z",3);
 if(argc>1) {
 feed(vt,"\x1b[>3u");feed(vt,"\x1b[?u");CHECK(unknown==2);bytes(vt,"",0);
 vterm_keyboard_unichar(vt,'c',VTERM_MOD_CTRL);bytes(vt,"\x03",1);
 }
 feed(vt,"\x1b[2;3H\x1b" "7\x1b[1;1H\x1b" "8");VTermPos pos;vterm_state_get_cursorpos(state,&pos);CHECK(pos.row==1&&pos.col==2);
 feed(vt,"AB");VTermScreenCell cell;CHECK(vterm_screen_get_cell(sc,(VTermPos){1,2},&cell));CHECK(cell.chars[0]=='A');
 feed(vt,"\x1b[?1049hX\x1b[?1049l");CHECK(vterm_screen_get_cell(sc,(VTermPos){1,2},&cell));CHECK(cell.chars[0]=='A');
 printf("LEGACY sequences=%d ctrl_c=03 csi_u=105;5u\n",sequences);
 printf("NEGOTIATION existing_fallbacks=%d reply_bytes=0\n",unknown);
 printf("SCREEN primary_cell=%u saved_cursor=%d,%d checks=%d\n",cell.chars[0],pos.row,pos.col,checks);
 vterm_free(vt);return 0;
}
