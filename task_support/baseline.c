#include "civetweb.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
static void require(int ok,const char *why){if(!ok){fprintf(stderr,"BASELINE_FAIL %s\n",why);exit(1);}}
static struct mg_context *server;
static int port;
struct Reply{int status;char body[8192];char token[256];char nonce[256];};
static struct Reply request(const char *method,const char *uri,const char *extra,const char *body,const char *auth){
 char err[256];struct Reply r;struct mg_connection *c;const struct mg_response_info *info;const char *h;int n,used=0;
 memset(&r,0,sizeof r);
 c=mg_download("127.0.0.1",port,0,err,sizeof err,"%s %s HTTP/1.1\r\nHost: 127.0.0.1:%d\r\nConnection: close\r\nContent-Length: %lu\r\n%s%s\r\n%s",method,uri,port,(unsigned long)strlen(body),extra,auth,body);
 require(c!=NULL,err);info=mg_get_response_info(c);require(info!=NULL,"response info");r.status=info->status_code;
 h=mg_get_header(c,"Lock-Token");if(h)snprintf(r.token,sizeof r.token,"%s",h);
 h=mg_get_header(c,"WWW-Authenticate");if(h){h=strstr(h,"nonce=\"");if(h){const char *e;h+=7;e=strchr(h,'"');if(e&&(size_t)(e-h)<sizeof r.nonce){memcpy(r.nonce,h,(size_t)(e-h));}}}
 while((n=mg_read(c,r.body+used,sizeof r.body-1-used))>0){
  used+=n;require(used<(int)sizeof r.body-1,"response capacity");r.body[used]=0;
  /* The existing client reader reports -1 after a close-delimited body.
     For DAV XML, stop only after a complete root closing tag is present. */
  if(!mg_get_header(c,"Content-Length") &&
    ((!strcmp(method,"LOCK") && r.status==200 && strstr(r.body,"</d:prop>")) ||
     (!strcmp(method,"PROPFIND") && r.status==207 && strstr(r.body,"</d:multistatus>"))))break;
 }
 require(n>=0,"response read");r.body[used]=0;mg_close_connection(c);return r;
}
static struct Reply authenticated(const char *method,const char *uri,const char *extra,const char *body){
 struct Reply challenge=request(method,uri,extra,body,"");char a1[33],a2[33],response[33],auth[1024];
 require(challenge.status==401&&challenge.nonce[0],"digest challenge");
 mg_md5(a1,"alice:test.local:secret",NULL);mg_md5(a2,method,":",uri,NULL);
 mg_md5(response,a1,":",challenge.nonce,":00000001:baseline:auth:",a2,NULL);
 snprintf(auth,sizeof auth,"Authorization: Digest username=\"alice\", realm=\"test.local\", nonce=\"%s\", uri=\"%s\", qop=auth, nc=00000001, cnonce=\"baseline\", response=\"%s\"\r\n",challenge.nonce,uri,response);
 return request(method,uri,extra,body,auth);
}
int main(void){
 char root[]="/tmp/runtime-dav.XXXXXX",path[1024],passwords[1024];FILE *file;struct mg_server_port ports[2];struct Reply r;int count;
 require(mkdtemp(root)!=NULL,"mkdtemp");snprintf(path,sizeof path,"%s/item.txt",root);file=fopen(path,"wb");require(file!=NULL,"fixture");require(fwrite("0123456789",1,10,file)==10,"fixture bytes");fclose(file);
 snprintf(passwords,sizeof passwords,"%s/auth.txt",root);mg_init_library(0);require(mg_modify_passwords_file(passwords,"test.local","alice","secret")==1,"password file");
 {const char *options[]={"listening_ports","127.0.0.1:0","document_root",root,"authentication_domain","test.local","global_auth_file",passwords,"put_delete_auth_file",passwords,"enable_webdav","yes","num_threads","3",NULL};server=mg_start(NULL,NULL,options);}
 require(server!=NULL,"mg_start");count=mg_get_server_ports(server,2,ports);require(count==1,"ports");port=ports[0].port;
 r=authenticated("GET","/item.txt","","");require(r.status==200,"GET status");require(strlen(r.body)==10&&!memcmp(r.body,"0123456789",10),"GET bytes");
 printf("BASELINE_DAV get_status=%d bytes=%lu\n",r.status,(unsigned long)strlen(r.body));
 r=authenticated("GET","/item.txt","Range: bytes=2-5\r\n","");require(r.status==206&&!strcmp(r.body,"2345"),"range bytes");
 printf("BASELINE_DAV range_status=%d range_bytes=%lu\n",r.status,(unsigned long)strlen(r.body));
 r=authenticated("LOCK","/item.txt","Depth: 0\r\n","<d:lockinfo xmlns:d=\"DAV:\"><d:lockscope><d:exclusive/></d:lockscope><d:locktype><d:write/></d:locktype></d:lockinfo>");require(r.status==200&&r.token[0],"existing LOCK response");
 printf("BASELINE_DAV lock_status=%d token_present=%d\n",r.status,!!r.token[0]);
 r=authenticated("PROPFIND","/item.txt","Depth: 0\r\n","");require(r.status==207&&strstr(r.body,"lockdiscovery")&&strstr(r.body,"activelock"),"lock discovery");
 printf("BASELINE_DAV propfind_status=%d active_lock=1\n",r.status);
 mg_stop(server);mg_exit_library();unlink(path);unlink(passwords);rmdir(root);return 0;
}
