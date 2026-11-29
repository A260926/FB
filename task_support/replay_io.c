#include "replay.h"
#include "hal_time.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
struct byte { uint64_t at; uint8_t value; };
struct sSocket { struct byte data[4096]; size_t count,pos; uint64_t eof; unsigned closed,reads; };
struct sServerSocket { int live; };
struct sHandleSet { Socket sockets[16]; unsigned count; };
static uint64_t clock_ms;
static Socket selected,pending;
static unsigned max_wait,wait_count;
void replay_reset(uint64_t now){clock_ms=now;selected=pending=NULL;max_wait=wait_count=0;}
void replay_time(uint64_t now){assert(now>=clock_ms);clock_ms=now;}
uint64_t replay_now(void){return clock_ms;}
Socket replay_socket(void){Socket s=calloc(1,sizeof(*s));assert(s);s->eof=UINT64_MAX;return s;}
void replay_use(Socket s){selected=s;}
void replay_feed(Socket s,const uint8_t *b,size_t n,uint64_t at){assert(s->count+n<=4096);for(size_t i=0;i<n;i++){s->data[s->count].at=at;s->data[s->count++].value=b[i];}}
void replay_accept(Socket s){assert(!pending);pending=s;}
void replay_eof_at(Socket s,uint64_t at){s->eof=at;}
unsigned replay_closed(Socket s){return s->closed;}
unsigned replay_reads(Socket s){return s->reads;}
unsigned replay_max_wait(void){return max_wait;}
void replay_free(Socket s){free(s);}
uint64_t Hal_getTimeInMs(void){return clock_ms;}
uint64_t Hal_getMonotonicTimeInMs(void){return clock_ms;}
uint64_t Hal_getTimeInNs(void){return clock_ms*1000000;}
uint64_t Hal_getMonotonicTimeInNs(void){return clock_ms*1000000;}
bool Hal_setTimeInNs(nsSinceEpoch n){clock_ms=n/1000000;return true;}
Socket TcpSocket_create(void){assert(selected);return selected;}
void Socket_setConnectTimeout(Socket s,uint32_t n){(void)s;(void)n;}
bool Socket_connect(Socket s,const char *a,int p){(void)a;(void)p;return s&&!s->closed;}
bool Socket_connectAsync(Socket s,const char *a,int p){return Socket_connect(s,a,p);}
SocketState Socket_checkAsyncConnectState(Socket s){return s&&!s->closed?SOCKET_STATE_CONNECTED:SOCKET_STATE_FAILED;}
bool Socket_bind(Socket s,const char *a,int p){return Socket_connect(s,a,p);}
void Socket_activateTcpKeepAlive(Socket s,int a,int b,int c){(void)s;(void)a;(void)b;(void)c;}
int Socket_read(Socket s,uint8_t *out,int n){
    assert(s&&n>=0);s->reads++;
    if(s->closed||clock_ms>=s->eof)return -1;
    int k=0;while(k<n&&s->pos<s->count&&s->data[s->pos].at<=clock_ms)out[k++]=s->data[s->pos++].value;
    return k;
}
int Socket_write(Socket s,uint8_t *b,int n){(void)b;return s&&!s->closed?n:-1;}
void Socket_destroy(Socket s){if(s)s->closed++;}
char *Socket_getLocalAddress(Socket s){(void)s;char *p=malloc(10);memcpy(p,"127.0.0.1",10);return p;}
char *Socket_getPeerAddress(Socket s){return Socket_getLocalAddress(s);}
char *Socket_getPeerAddressStatic(Socket s,char *p){(void)s;strcpy(p,"127.0.0.1");return p;}
HandleSet Handleset_new(void){return calloc(1,sizeof(struct sHandleSet));}
void Handleset_reset(HandleSet h){h->count=0;}
void Handleset_addSocket(HandleSet h,const Socket s){assert(h->count<16);h->sockets[h->count++]=s;}
void Handleset_removeSocket(HandleSet h,const Socket s){for(unsigned i=0;i<h->count;i++)if(h->sockets[i]==s)h->sockets[i]=NULL;}
int Handleset_waitReady(HandleSet h,unsigned timeoutMs){
    if(timeoutMs>max_wait)max_wait=timeoutMs;
    assert(++wait_count<10000); /* fail runaway workers instead of hanging */
    uint64_t next=clock_ms+timeoutMs;
    for(unsigned i=0;i<h->count;i++){Socket s=h->sockets[i];if(!s)continue;
        if(s->closed||clock_ms>=s->eof||(s->pos<s->count&&s->data[s->pos].at<=clock_ms))return 1;
        if(s->pos<s->count&&s->data[s->pos].at<next)next=s->data[s->pos].at;
        if(s->eof<next)next=s->eof;
    }
    clock_ms=next;
    for(unsigned i=0;i<h->count;i++){Socket s=h->sockets[i];if(s&&(clock_ms>=s->eof||(s->pos<s->count&&s->data[s->pos].at<=clock_ms)))return 1;}
    return 0;
}
void Handleset_destroy(HandleSet h){free(h);}
ServerSocket TcpServerSocket_create(const char *a,int p){(void)a;(void)p;return calloc(1,sizeof(struct sServerSocket));}
void ServerSocket_listen(ServerSocket s){s->live=1;}
void ServerSocket_setBacklog(ServerSocket s,int n){(void)s;(void)n;}
Socket ServerSocket_accept(ServerSocket s){(void)s;Socket p=pending;pending=NULL;return p;}
void ServerSocket_destroy(ServerSocket s){free(s);}
