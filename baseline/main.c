#include "app/input_host.h"
#include "sqlite3.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define REQUIRE(x) do { if (!(x)) { fprintf(stderr,"baseline failure line %d: %s\n",__LINE__,#x); exit(1); } } while(0)
typedef struct { char text[2048]; unsigned calls; } Document;
static void rejecting_document(void *state, const char *text) {
    Document *d = state;
    REQUIRE(strlen(text) < sizeof(d->text));
    strcpy(d->text, text); d->calls++;
}
static int count_words(const char *path) {
    sqlite3 *db = NULL; sqlite3_stmt *s = NULL; int n;
    REQUIRE(sqlite3_open(path, &db) == SQLITE_OK);
    REQUIRE(sqlite3_prepare_v2(db,"SELECT COUNT(*) FROM userphrase_v1",-1,&s,NULL)==SQLITE_OK);
    REQUIRE(sqlite3_step(s)==SQLITE_ROW); n=sqlite3_column_int(s,0);
    sqlite3_finalize(s); REQUIRE(sqlite3_close(db)==SQLITE_OK); return n;
}
static void fixture(InputHost *h) {
    FILE *f=fopen("fixtures/normal.keys","rb"); int c;
    REQUIRE(f);
    while ((c=fgetc(f))!=EOF) if (c!='\n' && c!='\r') REQUIRE(host_key(h,(unsigned char)c)==0);
    REQUIRE(!ferror(f)); fclose(f);
}
int main(void) {
    const char *dict=".task-build/build/dictionary";
    InputHost a,b,c; Document da={0},db={0},dc={0};
    const char *first=".task-build/legacy.db",*choice=".task-build/choice.db",*shared=".task-build/shared.db";
    remove(first); remove(choice); remove(shared);
    REQUIRE(host_open(&a,dict,first,rejecting_document,&da)==0);
    fixture(&a);
    REQUIRE(strcmp(chewing_buffer_String_static(a.engine),"測試")==0);
    REQUIRE(count_words(first)==0);
    REQUIRE(host_enter(&a)==0);
    REQUIRE(da.calls==1 && strcmp(da.text,"測試")==0);
    REQUIRE(!chewing_buffer_Check(a.engine));
    REQUIRE(count_words(first)==1);
    printf("legacy output=測試 host-rejected=true learned=1\n");
    host_close(&a);
    REQUIRE(host_open(&a,dict,choice,rejecting_document,&da)==0);
    REQUIRE(host_key(&a,'h')==0 && host_key(&a,'k')==0 && host_key(&a,'4')==0);
    REQUIRE(chewing_cand_open(a.engine)==0);
    REQUIRE(chewing_cand_TotalChoice(a.engine)>1);
    REQUIRE(chewing_cand_choose_by_index(a.engine,0)==0);
    REQUIRE(da.calls==1 && count_words(choice)==1);
    REQUIRE(chewing_clean_preedit_buf(a.engine)==0);
    REQUIRE(count_words(choice)==1);
    printf("legacy candidate learned-before-output=1 survives-clear=true\n");
    host_close(&a);
    REQUIRE(host_open(&b,dict,shared,rejecting_document,&db)==0);
    REQUIRE(host_open(&c,dict,shared,rejecting_document,&dc)==0);
    REQUIRE(chewing_userphrase_add(b.engine,"測試","ㄘㄜˋ ㄕˋ")==1);
    REQUIRE(chewing_userphrase_lookup(c.engine,"測試","ㄘㄜˋ ㄕˋ")>0);
    fixture(&c); REQUIRE(host_commit(&c)==0);
    REQUIRE(dc.calls==1 && strcmp(dc.text,"測試")==0 && count_words(shared)==1);
    host_close(&b); host_close(&c);
    printf("shared SQLite contexts see explicit phrase and real commit\n");
    remove(".task-build/overflow.db"); da.calls=0;
    REQUIRE(host_open(&a,dict,".task-build/overflow.db",rejecting_document,&da)==0);
    chewing_set_maxChiSymbolLen(a.engine,2);
    fixture(&a);
    REQUIRE(host_key(&a,'h')==0 && host_key(&a,'k')==0 && host_key(&a,'4')==0);
    REQUIRE(da.calls==1 && strcmp(da.text,"測試")==0);
    REQUIRE(strcmp(chewing_buffer_String_static(a.engine),"冊")==0);
    REQUIRE(count_words(".task-build/overflow.db")==0);
    printf("overflow output=測試 retained=冊 learned=0\n");
    host_close(&a);
    remove(".task-build/punctuation.db"); da.calls=0;
    REQUIRE(host_open(&a,dict,".task-build/punctuation.db",rejecting_document,&da)==0);
    fixture(&a);
    const char *tail="`31hk4";
    while (*tail) REQUIRE(host_key(&a,(unsigned char)*tail++)==0);
    REQUIRE(chewing_buffer_Len(a.engine)==4);
    REQUIRE(strncmp(chewing_buffer_String_static(a.engine),"測試，",9)==0);
    REQUIRE(host_enter(&a)==0);
    REQUIRE(count_words(".task-build/punctuation.db")==2);
    printf("punctuation output=%s learned-items=2\n",da.text);
    host_close(&a);
    printf("BASELINE_COMPLETE\n");
    return 0;
}
