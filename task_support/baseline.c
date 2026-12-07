#include "mle.h"
#include <locale.h>
#include <assert.h>
static bline_t *line(buffer_t *b,int n){bline_t *p=b->first_line;while(n--)p=p->next;MLBUF_BLINE_ENSURE_CHARS(p);return p;}
int main(void) {
    const char *loc=setlocale(LC_CTYPE,"C.UTF-8");
    if(!loc)loc=setlocale(LC_CTYPE,"en_US.UTF-8");
    if(!loc)loc=setlocale(LC_CTYPE,"");assert(loc);
    pcre2_md=pcre2_match_data_create(10,NULL);
    buffer_t *a=buffer_new(),*b=buffer_new();
    char text[]="BEGIN\ninside\nEND\nplain";
    assert(buffer_set(a,text,sizeof(text)-1)==MLBUF_OK);
    assert(buffer_set(b,text,sizeof(text)-1)==MLBUF_OK);
    srule_t *r=srule_new_multi("^BEGIN$",7,"^END$",5,3,0);assert(r);
    assert(buffer_add_srule(a,r)==MLBUF_OK && buffer_add_srule(b,r)==MLBUF_OK);
    assert(line(a,1)->chars[0].style.fg==3 && line(a,3)->chars[0].style.fg==0);
    assert(line(b,1)->chars[0].style.fg==3);
    printf("PRODUCTION fixed_body_fg=%u plain_fg=%u shared_peer_fg=%u lines=%jd\n",line(a,1)->chars[0].style.fg,line(a,3)->chars[0].style.fg,line(b,1)->chars[0].style.fg,a->line_count);
    assert(buffer_delete(a,0,1)==MLBUF_OK);
    assert(line(a,1)->chars[0].style.fg==0 && line(b,1)->chars[0].style.fg==3);
    assert(buffer_undo(a)==MLBUF_OK);
    assert(line(a,1)->chars[0].style.fg==3);
    printf("PRODUCTION undo_body_fg=%u untouched_peer_fg=%u\n",line(a,1)->chars[0].style.fg,line(b,1)->chars[0].style.fg);
    buffer_remove_srule(a,r);buffer_remove_srule(b,r);buffer_destroy(a);buffer_destroy(b);srule_destroy(r);
    pcre2_match_data_free(pcre2_md);pcre2_md=NULL;
    editor_t e={0};
    char sdef[]="demo,.*,4,0", rule[]="^BEGIN$,^END$,3,0";
    char *args[]={"mle","-N","-H1","-S",sdef,"-s",rule,NULL};
    assert(editor_init(&e,7,args)==MLE_OK);
    assert(bview_set_syntax(e.active_edit,"demo")==MLE_OK);
    assert(buffer_set(e.active_edit->buffer,text,sizeof(text)-1)==MLBUF_OK);
    assert(line(e.active_edit->buffer,1)->chars[0].style.fg==3);
    printf("PRODUCTION configured_view_fg=%u\n",line(e.active_edit->buffer,1)->chars[0].style.fg);
    editor_deinit(&e);return 0;
}
