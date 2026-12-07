#define _DARWIN_C_SOURCE 1
#define _DEFAULT_SOURCE 1
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <sys/time.h>
#include <signal.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <time.h>
static pid_t proxy_pid=-1, origins[2]={-1,-1};
static char config_path[256], log_path[256], work[128];
static void cleanup(void){
 if(proxy_pid>0){kill(proxy_pid,SIGTERM); for(int i=0;i<30;i++){if(waitpid(proxy_pid,NULL,WNOHANG)==proxy_pid){proxy_pid=-1;break;} struct timespec t={0,100000000};nanosleep(&t,NULL);} if(proxy_pid>0){kill(proxy_pid,SIGKILL);waitpid(proxy_pid,NULL,0);}}
 for(int i=0;i<2;i++)if(origins[i]>0){kill(-origins[i],SIGKILL);waitpid(origins[i],NULL,0);}
 if(*config_path)unlink(config_path); if(*log_path)unlink(log_path); if(*work)rmdir(work);
}
static void die(const char *s){perror(s);exit(1);}
static int listener(unsigned short *port){
 int fd=socket(AF_INET,SOCK_STREAM,0);if(fd<0)die("socket");int one=1;setsockopt(fd,SOL_SOCKET,SO_REUSEADDR,&one,sizeof one);
 struct sockaddr_in a={0};a.sin_family=AF_INET;a.sin_addr.s_addr=htonl(0x7f000001UL);
 if(bind(fd,(struct sockaddr*)&a,sizeof a)||listen(fd,16))die("listen");socklen_t n=sizeof a;if(getsockname(fd,(struct sockaddr*)&a,&n))die("getsockname");*port=ntohs(a.sin_port);return fd;
}
static int sendall(int fd,const char *b,size_t n){while(n){ssize_t k=send(fd,b,n,0);if(k<=0)return -1;b+=k;n-=(size_t)k;}return 0;}
static pid_t origin(unsigned short *port,char tag){
 int fd=listener(port);pid_t p=fork();if(p<0)die("fork");if(!p){setpgid(0,0);signal(SIGCHLD,SIG_IGN);for(;;){int c=accept(fd,NULL,NULL);if(c<0)continue;pid_t k=fork();if(!k){close(fd);char b[4096];ssize_t n;while((n=recv(c,b,sizeof b,0))>0){if(sendall(c,&tag,1)||sendall(c,b,(size_t)n))break;}close(c);_exit(0);}close(c);}}close(fd);setpgid(p,p);return p;
}
static int connect_port(unsigned short port){
 int fd=socket(AF_INET,SOCK_STREAM,0);if(fd<0)return -1;struct timeval tv={1,0};setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&tv,sizeof tv);setsockopt(fd,SOL_SOCKET,SO_SNDTIMEO,&tv,sizeof tv);
 struct sockaddr_in a={0};a.sin_family=AF_INET;a.sin_addr.s_addr=htonl(0x7f000001UL);a.sin_port=htons(port);
 if(connect(fd,(struct sockaddr*)&a,sizeof a)){close(fd);return -1;}return fd;
}
static int exchange(int fd,char tag){char out[3];if(sendall(fd,"ok",2))return 0;size_t n=0;while(n<3){ssize_t k=recv(fd,out+n,3-n,0);if(k<=0)return 0;n+=(size_t)k;}return out[0]==tag&&out[1]=='o'&&out[2]=='k';}
static void config(unsigned short port,unsigned short target){FILE *f=fopen(config_path,"w");if(!f)die("fopen");fprintf(f,"log\ninternal 127.0.0.1\nauth none\nnoforce\ntimeouts 1 5 5 5 5 5 5 5 5 5\ntcppm %u 127.0.0.1 %u\n",port,target);if(fclose(f))die("fclose");}
static int wait_target(unsigned short port,char target){for(int i=0;i<100;i++){int fd=connect_port(port);if(fd>=0){if(exchange(fd,target))return fd;close(fd);}int status;if(waitpid(proxy_pid,&status,WNOHANG)==proxy_pid){proxy_pid=-1;fprintf(stderr,"proxy exited\n");return -1;}struct timespec t={0,50000000};nanosleep(&t,NULL);}return -1;}
int main(void){
 signal(SIGPIPE,SIG_IGN);atexit(cleanup);alarm(30);strcpy(work,"/tmp/workbench-baseline-XXXXXX");if(!mkdtemp(work))die("mkdtemp");snprintf(config_path,sizeof config_path,"%s/proxy.cfg",work);snprintf(log_path,sizeof log_path,"%s/proxy.log",work);
 unsigned short pa,pb,front;origins[0]=origin(&pa,'A');origins[1]=origin(&pb,'B');int temporary=listener(&front);close(temporary);config(front,pa);
 proxy_pid=fork();if(proxy_pid<0)die("fork proxy");if(!proxy_pid){FILE *f=freopen(log_path,"w",stdout);if(!f)_exit(120);dup2(STDOUT_FILENO,STDERR_FILENO);execl("bin/3proxy","3proxy",config_path,(char*)NULL);_exit(121);}
 int old=wait_target(front,'A');if(old<0){fprintf(stderr,"initial forwarding failed; log=%s\n",log_path);return 1;}puts("BASELINE_TCP_FORWARD_A_OK");
 config(front,pb);if(kill(proxy_pid,SIGUSR1))die("SIGUSR1");int fresh=wait_target(front,'B');if(fresh<0){fprintf(stderr,"successful reload failed\n");return 1;}puts("BASELINE_RELOAD_NEW_TARGET_B_OK");
 if(!exchange(old,'A')){fprintf(stderr,"existing tunnel changed or closed\n");return 1;}puts("BASELINE_OLD_TUNNEL_A_OK");close(old);close(fresh);puts("BASELINE_COMPLETE observations=3");return 0;
}
