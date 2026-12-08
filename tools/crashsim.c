/*
 * crashsim: power-loss replay harness for the UnQLite key/value store.
 *
 * The harness installs an in-memory VFS (see unqlite_lib_config with
 * UNQLITE_LIB_CONFIG_VFS) that remembers, for every file, the image made
 * durable by the last xSync and which 512-byte sectors were written since.
 * "Pulling the plug" at mutating I/O operation K keeps the durable image plus
 * a random subset of the not-yet-synced sectors.  The database is reopened on
 * that image and must hold exactly the state of the last acknowledged commit
 * (or of the commit that was in flight).  The recovered database is then used
 * for a few more transactions, closed, reopened and checked again.
 *
 * Usage:
 *   crashsim crash <seed> [trials]   replay <trials> random power cuts
 *   crashsim one <seed> <K>          replay a single power cut at op K
 *   crashsim bytes <seed> [mixed|load]
 *                                    crash-free run, prints bytes written
 * Environment:
 *   CRASHSIM_TRACE=<K>  print the I/O operations around op K
 */
#include "unqlite.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <signal.h>
#include <sys/wait.h>

#define SECT 512
#define MAXF 16

static uint64_t rs;
static uint64_t rnd(void){ rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return rs; }
static int rint_(int n){ return (int)(rnd() % (uint64_t)n); }

/* ------------------------------------------------------------------ */
/* simulated file system                                               */
typedef struct SimFile {
  char name[512];
  int used, isJournal;
  unsigned char *cur; int64_t curSz, curCap;   /* what the OS would return */
  unsigned char *dur; int64_t durSz;           /* what survives a power cut */
  unsigned char *dirty; int64_t nDirtyCap;     /* sectors written since sync */
} SimFile;
static SimFile aF[MAXF];
typedef struct SimHandle { unqlite_file base; SimFile *f; } SimHandle;
typedef struct Img { char name[512]; int used; unsigned char *d; int64_t sz; } Img;
static Img aImg[MAXF];

static int64_t g_ops, g_crashAt = -1; static int g_crashed;
static uint64_t g_crashSeed;
static int64_t g_inCommit, g_commits, g_capCommits; static int g_capInCommit;
static int64_t g_wrDb, g_wrJrnl, g_nSync;
static long long g_trLo = -1, g_trHi = -2;
#define TR(fmt,...) do{ if( g_ops>=g_trLo && g_ops<=g_trHi ) printf("    op %lld " fmt "\n",(long long)g_ops,__VA_ARGS__); }while(0)

static void growCur(SimFile *f, int64_t need){
  if( need > f->curCap ){
    int64_t c = f->curCap ? f->curCap : 65536; while( c < need ) c *= 2;
    f->cur = realloc(f->cur, c); memset(f->cur + f->curCap, 0, c - f->curCap); f->curCap = c;
  }
  int64_t ns = (need + SECT - 1)/SECT + 1;
  if( ns > f->nDirtyCap ){
    int64_t c = f->nDirtyCap ? f->nDirtyCap : 256; while( c < ns ) c *= 2;
    f->dirty = realloc(f->dirty, c); memset(f->dirty + f->nDirtyCap, 0, c - f->nDirtyCap); f->nDirtyCap = c;
  }
}
static void capture(void){
  uint64_t save = rs; rs = g_crashSeed | 1;
  for(int i=0;i<MAXF;i++){
    free(aImg[i].d); memset(&aImg[i],0,sizeof(Img));
    SimFile *f = &aF[i]; if( !f->used ) continue;
    Img *m = &aImg[i]; m->used = 1; strcpy(m->name, f->name);
    int64_t cap = f->durSz > f->curSz ? f->durSz : f->curSz;
    m->d = calloc(1, cap + SECT); m->sz = f->durSz;
    if( f->durSz ) memcpy(m->d, f->dur, f->durSz);
    for(int64_t s=0; s*SECT < f->curSz; s++){
      if( s >= f->nDirtyCap || !f->dirty[s] ) continue;
      if( rint_(2) ){
        int64_t off = s*SECT, n = f->curSz - off; if( n > SECT ) n = SECT;
        memcpy(m->d + off, f->cur + off, n);
        if( off + n > m->sz ) m->sz = off + n;
      }
    }
  }
  g_crashed = 1; rs = save;
  g_capCommits = g_commits; g_capInCommit = (int)g_inCommit;
}
static void tick(void){ g_ops++; if( g_ops == g_crashAt && !g_crashed ) capture(); }
static SimFile *findFile(const char *z){
  for(int i=0;i<MAXF;i++) if( aF[i].used && strcmp(aF[i].name,z)==0 ) return &aF[i];
  return 0;
}
static int xClose(unqlite_file *p){ (void)p; return UNQLITE_OK; }
static int xRead(unqlite_file *p, void *b, unqlite_int64 n, unqlite_int64 o){
  SimFile *f = ((SimHandle*)p)->f;
  if( o >= f->curSz ){ memset(b,0,n); return UNQLITE_IOERR; }
  int64_t avail = f->curSz - o;
  if( avail >= n ){ memcpy(b, f->cur + o, n); return UNQLITE_OK; }
  memcpy(b, f->cur + o, avail); memset((char*)b+avail, 0, n-avail); return UNQLITE_IOERR;
}
static int xWrite(unqlite_file *p, const void *b, unqlite_int64 n, unqlite_int64 o){
  SimFile *f = ((SimHandle*)p)->f; tick();
  TR("write %s off=%lld n=%lld", f->isJournal ? "journal" : "db", (long long)o, (long long)n);
  growCur(f, o + n); memcpy(f->cur + o, b, n);
  if( o + n > f->curSz ) f->curSz = o + n;
  for(int64_t s = o/SECT; s*SECT < o+n; s++) f->dirty[s] = 1;
  if( f->isJournal ) g_wrJrnl += n; else g_wrDb += n;
  return UNQLITE_OK;
}
static int xTruncate(unqlite_file *p, unqlite_int64 sz){
  SimFile *f = ((SimHandle*)p)->f; tick();
  TR("truncate %s size=%lld", f->isJournal ? "journal" : "db", (long long)sz);
  growCur(f, sz);
  if( sz < f->curSz ) memset(f->cur + sz, 0, f->curSz - sz);
  else for(int64_t s = f->curSz/SECT; s*SECT < sz; s++) f->dirty[s] = 1;
  f->curSz = sz; return UNQLITE_OK;
}
static int xSync(unqlite_file *p, int fl){
  SimFile *f = ((SimHandle*)p)->f; (void)fl; tick(); g_nSync++;
  TR("sync %s size=%lld", f->isJournal ? "journal" : "db", (long long)f->curSz);
  f->dur = realloc(f->dur, f->curSz + 1); memcpy(f->dur, f->cur, f->curSz); f->durSz = f->curSz;
  memset(f->dirty, 0, f->nDirtyCap); return UNQLITE_OK;
}
static int xFileSize(unqlite_file *p, unqlite_int64 *pSz){ *pSz = ((SimHandle*)p)->f->curSz; return UNQLITE_OK; }
static int xLock(unqlite_file *p, int l){ (void)p; (void)l; return UNQLITE_OK; }
static int xUnlock(unqlite_file *p, int l){ (void)p; (void)l; return UNQLITE_OK; }
static int xCheckRes(unqlite_file *p, int *r){ (void)p; *r = 0; return UNQLITE_OK; }
static int xSectorSize(unqlite_file *p){ (void)p; return SECT; }
static const unqlite_io_methods sIo = { 1, xClose, xRead, xWrite, xTruncate, xSync, xFileSize,
  xLock, xUnlock, xCheckRes, xSectorSize };

static int vOpen(unqlite_vfs *v, const char *z, unqlite_file *pf, unsigned int fl){
  (void)v; SimHandle *h = (SimHandle*)pf; SimFile *f = findFile(z);
  if( !f ){
    if( !(fl & UNQLITE_OPEN_CREATE) ){ pf->pMethods = 0; return UNQLITE_CANTOPEN; }
    for(int i=0;i<MAXF;i++) if( !aF[i].used ){ f = &aF[i]; break; }
    memset(f,0,sizeof(*f)); f->used = 1; snprintf(f->name,sizeof(f->name),"%s",z);
    f->isJournal = strstr(z,"journal") != 0;
  }
  h->f = f; pf->pMethods = &sIo; return UNQLITE_OK;
}
static void dropFile(SimFile *f){ free(f->cur); free(f->dur); free(f->dirty); memset(f,0,sizeof(*f)); }
static int vDelete(unqlite_vfs *v, const char *z, int s){
  (void)v; (void)s; tick(); TR("delete %s", z);
  SimFile *f = findFile(z); if( f ) dropFile(f); return UNQLITE_OK;
}
static int vAccess(unqlite_vfs *v, const char *z, int fl, int *r){ (void)v; (void)fl; *r = findFile(z) != 0; return UNQLITE_OK; }
static int vFull(unqlite_vfs *v, const char *z, int n, char *o){ (void)v; snprintf(o,n,"%s",z); return UNQLITE_OK; }
static int vTmp(unqlite_vfs *v, char *o, int n){ (void)v; snprintf(o,n,"/sim"); return UNQLITE_OK; }
static int vSleep(unqlite_vfs *v, int us){ (void)v; return us; }
static int vTime(unqlite_vfs *v, Sytm *t){ (void)v; memset(t,0,sizeof(*t)); return UNQLITE_OK; }
static int vErr(unqlite_vfs *v, int n, char *z){ (void)v; (void)n; (void)z; return 0; }
static unqlite_vfs sVfs = { "crashsim", 1, sizeof(SimHandle), 512, vOpen, vDelete, vAccess, vFull, vTmp, vSleep, vTime, vErr };

static void resetFs(void){ for(int i=0;i<MAXF;i++) if( aF[i].used ) dropFile(&aF[i]); }
static void installImage(void){
  resetFs();
  for(int i=0;i<MAXF;i++){
    if( !aImg[i].used ) continue;
    SimFile *f = &aF[i]; f->used = 1; strcpy(f->name, aImg[i].name);
    f->isJournal = strstr(f->name,"journal") != 0;
    growCur(f, aImg[i].sz); memcpy(f->cur, aImg[i].d, aImg[i].sz); f->curSz = aImg[i].sz;
    f->dur = malloc(aImg[i].sz + 1); memcpy(f->dur, aImg[i].d, aImg[i].sz); f->durSz = aImg[i].sz;
  }
}

/* ------------------------------------------------------------------ */
/* workload and model                                                  */
#define MAXKEY 1024
static int nKey = 160;
typedef struct St { int ver[MAXKEY]; int len[MAXKEY]; } St;   /* ver 0 = absent */
static St *aSt; static int nSt;
static St live;
static int verCounter;
static unsigned char vbuf[1<<17], rbuf[1<<17];

static void genVal(unsigned char *b, int key, int ver, int len){
  uint64_t x = (uint64_t)key * 0x9E3779B97F4A7C15ull ^ (uint64_t)ver * 0xBF58476D1CE4E5B9ull;
  for(int i=0;i<len;i++){ x ^= x<<13; x ^= x>>7; x ^= x<<17; b[i] = (unsigned char)x; }
}
static int pickLen(void){
  int r = rint_(100);
  if( r < 45 ) return 8 + rint_(300);
  if( r < 80 ) return 4500 + rint_(9000);
  return 16000 + rint_(30000);
}
static int putKey(unqlite *db, int k, int len){
  char key[16]; snprintf(key,sizeof key,"k%04d",k);
  int v = ++verCounter; genVal(vbuf,k,v,len);
  if( unqlite_kv_store(db,key,-1,vbuf,len) != UNQLITE_OK ) return 1;
  live.ver[k] = v; live.len[k] = len; return 0;
}
static int delKey(unqlite *db, int k){
  char key[16]; snprintf(key,sizeof key,"k%04d",k);
  if( unqlite_kv_delete(db,key,-1) != UNQLITE_OK ) return 1;
  live.ver[k] = 0; live.len[k] = 0; return 0;
}
static int commitTxn(unqlite *db){
  g_inCommit = 1; int rc = unqlite_commit(db); g_inCommit = 0;
  if( rc != UNQLITE_OK ) return 1;
  g_commits++; aSt[nSt++] = live; return 0;
}
static int runTxn(unqlite *db, int nOps){
  for(int i=0;i<nOps;i++){
    int k = rint_(nKey);
    if( live.ver[k] && rint_(100) < 40 ){ if( delKey(db,k) ) return 1; }
    else if( putKey(db,k,pickLen()) ) return 1;
  }
  return commitTxn(db);
}
static int checkState(unqlite *db, const St *s){
  int bad = 0;
  for(int k=0;k<nKey;k++){
    char key[16]; snprintf(key,sizeof key,"k%04d",k);
    unqlite_int64 n = sizeof rbuf;
    int rc = unqlite_kv_fetch(db,key,-1,rbuf,&n);
    if( s->ver[k] == 0 ){ if( rc != UNQLITE_NOTFOUND ) bad++; continue; }
    if( rc != UNQLITE_OK || n != s->len[k] ){ bad++; continue; }
    genVal(vbuf,k,s->ver[k],s->len[k]);
    if( memcmp(vbuf,rbuf,n) ) bad++;
  }
  unqlite_kv_cursor *c; int cnt = 0, want = 0;
  for(int k=0;k<nKey;k++) if( s->ver[k] ) want++;
  if( unqlite_kv_cursor_init(db,&c) == UNQLITE_OK ){
    for( unqlite_kv_cursor_first_entry(c); unqlite_kv_cursor_valid_entry(c) && cnt < 100000; unqlite_kv_cursor_next_entry(c) ) cnt++;
    unqlite_kv_cursor_release(db,c);
  }
  if( cnt != want ) bad++;
  return bad;
}
static unqlite *openDb(void){
  unqlite *db = 0;
  if( unqlite_open(&db,"/sim/test.db",UNQLITE_OPEN_CREATE) != UNQLITE_OK ) return 0;
  return db;
}
static void resetModel(void){ memset(&live,0,sizeof live); nSt = 0; verCounter = 0; g_commits = 0; aSt[nSt++] = live; }

typedef struct Plan { int nTxn; int ops[64]; } Plan;
static void makePlan(Plan *p, uint64_t seed){
  rs = seed * 2654435761u + 7;
  p->nTxn = 14 + rint_(6);
  for(int i=0;i<p->nTxn;i++) p->ops[i] = (rint_(3)==0) ? 60 + rint_(80) : 4 + rint_(20);
}
static int runPlan(unqlite *db, const Plan *p, uint64_t seed){
  rs = seed ^ 0x5DEECE66Dull;
  for(int i=0;i<p->nTxn;i++){
    if( runTxn(db,p->ops[i]) ) return 1;
    if( g_crashed ) break;
  }
  return 0;
}
/* bulk load: grow the store with big values, then rewrite part of it */
static int runLoad(unqlite *db, uint64_t seed){
  rs = seed ^ 0xA5A5A5A5ull;
  int next = 0;
  for(int t=0;t<6;t++){
    for(int i=0;i<70 && next<nKey;i++) if( putKey(db,next++,3000 + rint_(20000)) ) return 1;
    if( commitTxn(db) ) return 1;
  }
  for(int t=0;t<3;t++){
    for(int i=0;i<12;i++){
      int k = rint_(next);
      if( rint_(4)==0 && live.ver[k] ){ if( delKey(db,k) ) return 1; }
      else if( putKey(db,k,pickLen()) ) return 1;
    }
    if( commitTxn(db) ) return 1;
  }
  return 0;
}

static int oneTrial(uint64_t seed, int64_t crashAt, int verbose){
  Plan p; makePlan(&p,seed);
  resetFs(); resetModel();
  g_ops = 0; g_crashAt = crashAt; g_crashed = 0; g_crashSeed = seed * 31 + (uint64_t)crashAt;
  unqlite *db = openDb();
  if( !db ){ if( verbose ) printf("  open failed\n"); return 1; }
  runPlan(db,&p,seed);
  if( !g_crashed ) capture();
  unqlite_close(db);
  int64_t C = g_capCommits; int inCommit = g_capInCommit;
  g_crashAt = -1;
  installImage();
  db = openDb();
  if( !db ){ if( verbose ) printf("  power cut at op %lld: reopen failed\n",(long long)crashAt); return 1; }
  int b0 = checkState(db,&aSt[C]);
  int b1 = (inCommit && C+1 < nSt) ? checkState(db,&aSt[C+1]) : b0;
  if( b0 && b1 ){
    if( verbose ) printf("  power cut at op %lld (after %lld acknowledged commits%s): reopened database differs from both sides in %d/%d records\n",
      (long long)crashAt,(long long)C, inCommit ? ", one in flight" : "", b0, b1);
    unqlite_close(db); return 1;
  }
  live = (b0 == 0) ? aSt[C] : aSt[C+1];
  rs = seed * 7 + (uint64_t)crashAt;
  int bad = 0;
  for(int i=0;i<8 && !bad;i++) bad = runTxn(db, 10 + rint_(40));
  unqlite_close(db);
  if( bad ){ if( verbose ) printf("  power cut at op %lld: a later transaction on the recovered database failed\n",(long long)crashAt); return 1; }
  db = openDb(); if( !db ) return 1;
  int b2 = checkState(db,&live);
  unqlite_close(db);
  if( b2 ){ if( verbose ) printf("  power cut at op %lld: after more writes on the recovered database, %d records are wrong\n",(long long)crashAt,b2); return 1; }
  return 0;
}

int main(int argc, char **argv){
  if( argc < 3 ){
    fprintf(stderr,"usage: %s crash <seed> [trials] | one <seed> <K> | bytes <seed> [mixed|load]\n",argv[0]);
    return 2;
  }
  if( getenv("CRASHSIM_TRACE") ){ g_trLo = atoll(getenv("CRASHSIM_TRACE")) - 40; g_trHi = g_trLo + 80; }
  unqlite_lib_config(UNQLITE_LIB_CONFIG_VFS,&sVfs);
  aSt = calloc(4096,sizeof(St));
  uint64_t seed = strtoull(argv[2],0,10);
  if( strcmp(argv[1],"one")==0 && argc > 3 ) return oneTrial(seed, atoll(argv[3]), 1);
  if( strcmp(argv[1],"bytes")==0 ){
    int load = argc > 3 && strcmp(argv[3],"load")==0;
    if( load ) nKey = 400;
    resetFs(); resetModel(); g_wrDb = g_wrJrnl = g_nSync = 0;
    unqlite *db = openDb(); if( !db ) return 1;
    int rc;
    if( load ) rc = runLoad(db,seed);
    else { Plan p; makePlan(&p,seed); rc = runPlan(db,&p,seed); }
    unqlite_close(db);
    int64_t j = g_wrJrnl, d = g_wrDb, sy = g_nSync;
    db = openDb(); int bad = db ? checkState(db,&live) : 1; if( db ) unqlite_close(db);
    printf("commits=%lld journal_bytes=%lld db_bytes=%lld total_bytes=%lld syncs=%lld check=%s\n",
      (long long)g_commits,(long long)j,(long long)d,(long long)(j+d),(long long)sy,(rc||bad)?"FAIL":"ok");
    return (rc||bad) ? 1 : 0;
  }
  if( strcmp(argv[1],"crash")!=0 ) return 2;
  int trials = argc > 3 ? atoi(argv[3]) : 50;
  Plan p; resetFs(); resetModel(); makePlan(&p,seed); g_ops = 0; g_crashAt = -1;
  { unqlite *db = openDb(); if( !db ) return 1; runPlan(db,&p,seed); unqlite_close(db); }
  int64_t total = g_ops;
  int fails = 0;
  for(int t=0;t<trials;t++){
    rs = seed * 1000003 + t + 1; int64_t K = 1 + (int64_t)(rnd() % (uint64_t)total);
    fflush(stdout);
    pid_t pid = fork();
    if( pid == 0 ){ alarm(20); int r = oneTrial(seed,K,1); fflush(stdout); _exit(r); }
    int st = 0; waitpid(pid,&st,0);
    if( !WIFEXITED(st) ){ printf("  power cut at op %lld: process died (signal %d)\n",(long long)K, WIFSIGNALED(st)?WTERMSIG(st):-1); fails++; }
    else if( WEXITSTATUS(st) ) fails++;
  }
  printf("seed=%llu io_ops=%lld trials=%d failed=%d\n",(unsigned long long)seed,(long long)total,trials,fails);
  return fails ? 1 : 0;
}
