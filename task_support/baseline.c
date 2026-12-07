#include "hv/HttpParser.h"
#include <cassert>
#include <cstdio>
#include <cstring>
int main(){HttpRequest r;HttpParser*p=HttpParser::New(HTTP_SERVER,HTTP_V1);assert(p&&p->InitRequest(&r)==0);const char*w="POST /upload HTTP/1.1\r\nHost: localhost\r\nContent-Length: 5\r\n\r\nhello";int n=p->FeedRecvData(w,strlen(w));assert(n==(int)strlen(w)&&p->IsComplete()&&r.body=="hello"&&r.url=="/upload");delete p;puts("BASELINE case_a081f527 OK");}
