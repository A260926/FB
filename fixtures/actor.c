// Fixed local program used by the workbench; not a shell or process manager.
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void report(const char *kind, const char *role) {
 printf("%s role=%s pid=%ld pgid=%ld fg=%ld\n",kind,role,(long)getpid(),(long)getpgrp(),(long)tcgetpgrp(STDIN_FILENO));fflush(stdout);
}
int main(int argc,char **argv) {
 if(argc!=2)return 64;
 const char *role=argv[1];
 int signals[]={SIGINT,SIGQUIT,SIGTSTP,SIGTTIN,SIGTTOU,SIGCONT,SIGTERM,SIGHUP,SIGCHLD};
 for(size_t i=0;i<sizeof(signals)/sizeof(signals[0]);i++)signal(signals[i],SIG_DFL);
 setvbuf(stdout,NULL,_IOLBF,0);report("READY",role);
 if(strcmp(role,"worker")==0){for(;;)pause();}
 if(strcmp(role,"reader")!=0&&strcmp(role,"selfstop")!=0)return 64;
 if(strcmp(role,"selfstop")==0){report("SELFSTOP",role);raise(SIGSTOP);report("RESUMED",role);}
 char line[128];
 while(fgets(line,sizeof line,stdin)!=NULL){
  if(strncmp(line,"exit ",5)==0)return atoi(line+5);
  if(strcmp(line,"stop\n")==0){report("SELFSTOP",role);raise(SIGSTOP);report("RESUMED",role);continue;}
  report("READ",role);
 }
 return ferror(stdin)?74:0;
}
