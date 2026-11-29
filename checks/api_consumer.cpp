#include "buddy_alloc.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
int main() {
 const size_t bytes=buddy_sizeof_alignment(960,64);
 auto *m=static_cast<unsigned char*>(std::malloc(bytes));
 auto *a=static_cast<unsigned char*>(std::malloc(960));
 struct buddy *b=buddy_init_alignment(m,a,960,64);assert(b);
 assert(buddy_malloc(b,64)); assert(buddy_malloc(b,128));
 auto *image=static_cast<unsigned char*>(std::malloc(bytes+1));
 std::memcpy(image+1,m,bytes);
 buddy_audit_report r{};
 assert(buddy_audit_image(image+1,bytes,960,64,nullptr,0,&r)==BUDDY_AUDIT_NO_SPACE);
 assert(r.required>1&&r.allocated_bytes==192&&r.free_bytes==768);
 auto *sp=static_cast<buddy_audit_span*>(std::calloc(r.required,sizeof(buddy_audit_span)));
 assert(buddy_audit_image(image+1,bytes,960,64,sp,r.required,&r)==BUDDY_AUDIT_OK);
 size_t end=0,allocated=0,objects=0;
 for(size_t i=0;i<r.required;++i){assert(sp[i].offset==end&&sp[i].size);end+=sp[i].size;
 if(sp[i].kind==BUDDY_AUDIT_ALLOCATED){allocated+=sp[i].size;++objects;}}
 assert(end==960&&allocated==192&&objects==2);
 std::free(sp);std::free(image);std::free(a);std::free(m);
 std::puts("AUDIT_API_OK allocated=192 free=768 objects=2");
}
