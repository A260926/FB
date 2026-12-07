#include "app/input_host.h"
#include "sqlite3.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"consumer line %d: %s\n",__LINE__,#x); exit(1); } } while(0)
typedef struct { InputHost *host; uint64_t id; char text[1024]; unsigned calls; } Mailbox;
static void receive(void *state, const char *text) {
    Mailbox *m=state;
    CHECK(strlen(text)<sizeof(m->text)); strcpy(m->text,text);
    m->id=chewing_commit_id(m->host->engine); CHECK(m->id);
    CHECK(chewing_commit_id(m->host->engine)==m->id); ++m->calls;
}
static void open_host(InputHost *h, Mailbox *m, const char *db) {
    memset(m,0,sizeof(*m)); m->host=h;
    CHECK(host_open(h,".task-build/build/dictionary",db,receive,m)==0);
    CHECK(chewing_set_learning_ack(h->engine,1)==0);
}
static void keys(InputHost *h, const char *s) {
    for (; *s; ++s) CHECK(host_key(h,(unsigned char)*s)==0);
}
static int query(const char *path, const char *sql) {
    sqlite3 *db=NULL; sqlite3_stmt *s=NULL; int n;
    CHECK(sqlite3_open(path,&db)==SQLITE_OK);
    CHECK(sqlite3_prepare_v2(db,sql,-1,&s,NULL)==SQLITE_OK);
    CHECK(sqlite3_step(s)==SQLITE_ROW); n=sqlite3_column_int(s,0);
    CHECK(sqlite3_finalize(s)==SQLITE_OK); CHECK(sqlite3_close(db)==SQLITE_OK); return n;
}
static void exec_sql(const char *path, const char *sql) {
    sqlite3 *db=NULL; CHECK(sqlite3_open(path,&db)==SQLITE_OK);
    CHECK(sqlite3_exec(db,sql,NULL,NULL,NULL)==SQLITE_OK);
    CHECK(sqlite3_close(db)==SQLITE_OK);
}
static int words(const char *db) { return query(db,"SELECT COUNT(*) FROM userphrase_v1"); }
static int freq(const char *db) { return query(db,"SELECT user_freq FROM userphrase_v1 WHERE phrase='測試'"); }
int main(void) {
    const char *db="reports/consumer.db", *fault="reports/fault.db";
    InputHost a,b,c; Mailbox ma,mb,mc; uint64_t first,second,rejected,prefix,failed;
    remove(db); remove(fault); open_host(&a,&ma,db); open_host(&b,&mb,db);
    keys(&a,"hk4"); CHECK(chewing_cand_open(a.engine)==0);
    CHECK(chewing_cand_choose_by_index(a.engine,0)==0);
    CHECK(words(db)==0); CHECK(chewing_clean_preedit_buf(a.engine)==0); CHECK(words(db)==0);
    keys(&a,"hk4g4"); CHECK(host_enter(&a)==0); first=ma.id;
    CHECK(strcmp(ma.text,"測試")==0 && words(db)==0);
    keys(&b,"hk4g4"); CHECK(host_commit(&b)==0); second=mb.id;
    CHECK(second!=first && words(db)==0);
    CHECK(chewing_ack_learning(a.engine,second,1)==-1);
    CHECK(chewing_ack_learning(b.engine,second,1)==0 && words(db)==1);
    int f1=freq(db);
    CHECK(chewing_Reset(a.engine)==0);
    CHECK(chewing_ack_learning(a.engine,first,1)==0); int f2=freq(db); CHECK(f2>f1);
    CHECK(chewing_ack_learning(a.engine,first,1)==0 && freq(db)==f2);
    CHECK(chewing_ack_learning(a.engine,first,0)==-1 && freq(db)==f2);
    keys(&a,"hk4g4"); CHECK(host_enter(&a)==0); rejected=ma.id;
    CHECK(rejected!=first && rejected!=second && freq(db)==f2);
    CHECK(chewing_Reset(a.engine)==0);
    CHECK(chewing_ack_learning(a.engine,rejected,0)==0 && freq(db)==f2);
    CHECK(chewing_ack_learning(a.engine,rejected,0)==0 && freq(db)==f2);
    chewing_set_maxChiSymbolLen(a.engine,2); keys(&a,"hk4g4hk4"); prefix=ma.id;
    CHECK(strcmp(ma.text,"測試")==0 && chewing_buffer_Len(a.engine)==1);
    CHECK(chewing_Reset(a.engine)==0);
    CHECK(chewing_ack_learning(a.engine,prefix,1)==0 && words(db)==1 && freq(db)>f2);
    int f3=freq(db); host_close(&a); host_close(&b);
    open_host(&c,&mc,fault); keys(&c,"hk4g4`31hk4");
    CHECK(chewing_buffer_Len(c.engine)==4);
    CHECK(host_enter(&c)==0); failed=mc.id; CHECK(words(fault)==0);
    exec_sql(fault,
      "CREATE TABLE fault_counter(n INTEGER); INSERT INTO fault_counter VALUES(0);"
      "CREATE TRIGGER fail_second BEFORE INSERT ON userphrase_v1 BEGIN "
      "UPDATE fault_counter SET n=n+1; "
      "SELECT CASE WHEN (SELECT n FROM fault_counter)=2 THEN RAISE(ABORT,'second word blocked') END; END;");
    CHECK(chewing_ack_learning(c.engine,failed,1)==-1);
    CHECK(words(fault)==0 && query(fault,"SELECT n FROM fault_counter")==0);
    exec_sql(fault,"DROP TRIGGER fail_second");
    CHECK(chewing_ack_learning(c.engine,failed,1)==0 && words(fault)==2);
    int saved=freq(fault);
    CHECK(chewing_ack_learning(c.engine,failed,1)==0 && words(fault)==2 && freq(fault)==saved);
    host_close(&c);
    FILE *out=fopen("reports/consumer.json","wb"); CHECK(out);
    CHECK(fprintf(out,"{\"shared_frequency\":[%d,%d,%d],\"prefix_words\":1,\"atomic_retry_words\":2}\n",f1,f2,f3)>0);
    CHECK(fclose(out)==0);
    puts("CONFIRMED_LEARNING_CONSUMER shared=latest prefix=isolated atomic-retry=2");
    return 0;
}
