#include "cplusplus/demangle.h"
#include "deep_fixture.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int main(void){
 char symbol[1024],expected[1024];char *text=cp_demangle_v3("_Z1fi",DEM_OPT_PARAMS|DEM_OPT_ANSI);
 assert(text&&strcmp(text,"f(int)")==0);printf("NORMAL text=%s bytes=%zu\n",text,strlen(text));free(text);
 assert(deep_fixture(symbol,sizeof symbol,expected,sizeof expected,32));
 text=cp_demangle_v3(symbol,DEM_OPT_PARAMS|DEM_OPT_ANSI);
 assert(text&&strcmp(text,expected)==0&&strlen(text)==102);puts("LEGACY_SHALLOW depth=32 bytes=102 complete=1");free(text);
 assert(deep_fixture(symbol,sizeof symbol,expected,sizeof expected,128));
 text=cp_demangle_v3(symbol,DEM_OPT_PARAMS|DEM_OPT_ANSI);
 assert(text&&strlen(expected)==390&&strlen(text)==258&&strcmp(text,expected)!=0);
 printf("LEGACY_DEEP depth=128 expected=%zu observed=%zu nonnull=1\n",strlen(expected),strlen(text));free(text);return 0;
}
