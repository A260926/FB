#include <stddef.h>
#include "C/src/libatrac9.h"
int (*task_repack_signature)(const unsigned char*,const unsigned char*,size_t,unsigned,unsigned char*,size_t,size_t*,unsigned char*)=Atrac9Repack;
