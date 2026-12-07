// POSIX PTY transport. Does not emulate terminal rendering.
#include <sys/types.h>
#include <sys/wait.h>
#include <sys/ioctl.h>
#ifdef __APPLE__
#include <util.h>
#else
#include <pty.h>
#endif
#include <poll.h>
#include <signal.h>
#include <unistd.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
int main(int argc,char **argv){
 if(argc<3){fprintf(stderr,"usage: pty capture program [args]\n");return 2;}
 int master;struct winsize size={20,80,0,0};pid_t child=forkpty(&master,NULL,NULL,&size);
 if(child<0){perror("forkpty");return 2;}
 if(child==0){setenv("TERM","xterm",1);setenv("LANG","C.UTF-8",1);execvp(argv[2],argv+2);perror("exec");_exit(127);}
 FILE *capture=fopen(argv[1],"wb");if(!capture){kill(child,SIGKILL);return 2;}
 time_t start=time(NULL);int status=0,done=0,failed=0;char buf[8192];
 for(;;){
  struct pollfd p={master,POLLIN,0};int ready=poll(&p,1,100);
  if(ready<0&&errno!=EINTR){failed=1;break;}
  if(ready>0){ssize_t n=read(master,buf,sizeof(buf));if(n>0){if(fwrite(buf,1,n,capture)!=(size_t)n){failed=1;break;}}
   else if(n==0||(n<0&&errno==EIO)){break;}
   else if(n<0&&errno!=EINTR&&errno!=EAGAIN){failed=1;break;}}
  if(!done&&waitpid(child,&status,WNOHANG)==child)done=1;
  if(done&&ready==0)break;
  if(time(NULL)-start>15){fprintf(stderr,"PTY timeout\n");failed=1;break;}
 }
 if(!done){if(failed)kill(child,SIGKILL);if(waitpid(child,&status,0)<0)failed=1;}
 close(master);if(fclose(capture)!=0)failed=1;
 if(failed)return 3;if(!WIFEXITED(status))return 4;return WEXITSTATUS(status);
}
