#include "replxx.hxx"
#ifdef __APPLE__
#include <util.h>
#else
#include <pty.h>
#endif
#include <sys/wait.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <poll.h>
#include <cassert>
#include <csignal>
#include <iostream>
#include <string>
int main(int argc,char** argv){
 if(argc>1){setenv("TERM","xterm-256color",1);replxx::Replxx rx;rx.set_no_color(true);char const* result=rx.input("TASK> ");if(!result||std::string(result)!="abD")return 2;rx.print("\nPTY_ACCEPTED=abD\n");return 0;}
 int master=-1; winsize ws={24,80,0,0};pid_t pid=forkpty(&master,nullptr,nullptr,&ws);assert(pid>=0);
 if(pid==0){execl(argv[0],argv[0],"--child",nullptr);_exit(127);}
 std::string out;bool sent=false;size_t answered=0;char buf[4096];int status=0;bool exited=false;
 for(int tick=0;tick<100&&!exited;++tick){pollfd fd={master,POLLIN,0};if(poll(&fd,1,50)>0){int n=read(master,buf,sizeof buf);if(n>0)out.append(buf,n);}
 while(out.find("\x1b[6n",answered)!=std::string::npos){answered=out.find("\x1b[6n",answered)+4;assert(write(master,"\x1b[1;1R",6)==6);}
 if(!sent&&out.find("TASK> ")!=std::string::npos){std::string keys="abc\x7f" "D\r";assert(write(master,keys.data(),keys.size())==static_cast<ssize_t>(keys.size()));sent=true;}
 exited=waitpid(pid,&status,WNOHANG)==pid;}
 if(!exited){kill(pid,SIGKILL);waitpid(pid,&status,0);}close(master);
 if(!exited)std::cerr<<"PTY timeout captured="<<out<<"\n";
 assert(exited);assert(WIFEXITED(status)&&WEXITSTATUS(status)==0);assert(sent);assert(out.find("PTY_ACCEPTED=abD")!=std::string::npos);
 std::cout<<"PTY_BASELINE accepted=abD cursor_delete=1 checks=5\n";
}
