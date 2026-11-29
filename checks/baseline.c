#define BUDDY_ALLOC_IMPLEMENTATION
#include "buddy_alloc.h"
#include <assert.h>
#include <stdlib.h>
int main(void) {
 const size_t n=960,a=64;
 unsigned char *arena=(unsigned char*)malloc(n);
 size_t bytes=buddy_sizeof_alignment(n,a);
 unsigned char *meta=(unsigned char*)malloc(bytes);
 struct buddy *b=buddy_init_alignment(meta,arena,n,a);
 assert(b); void *x=buddy_malloc(b,64), *y=buddy_malloc(b,128);
 assert(x&&y); memset(x,0x51,64);memset(y,0x73,128);
 assert(buddy_alloc_size(b,x)==64 && buddy_alloc_size(b,y)==128);
 assert(buddy_arena_free_size(b)==768);
 assert(((unsigned char*)x)[63]==0x51 && ((unsigned char*)y)[127]==0x73);
 printf("HEALTHY allocated=192 free=%zu metadata=%zu\n",buddy_arena_free_size(b),bytes);
 struct buddy_tree *t=buddy_tree_for(b);
 assert(buddy_tree_check_invariant(t,buddy_tree_root())==0);
 unsigned char *saved=(unsigned char*)malloc(bytes);memcpy(saved,meta,bytes);
 struct buddy_tree_pos pos={4,3};
 struct internal_position ip=buddy_tree_internal_position_order(t->order,pos);
 assert(ip.local_offset==3);
 unsigned char *bits=buddy_tree_bits(t);
 bitset_clear_range(bits,to_bitset_range(ip.bitset_location,ip.bitset_location+2));
 bitset_set(bits,ip.bitset_location);bitset_set(bits,ip.bitset_location+2);
 assert(buddy_tree_check_invariant(t,buddy_tree_root())==0);
 puts("GAP noncanonical_deep_node=4 legacy_checker_accepts=1");
 memcpy(meta,saved,bytes);free(saved);
 buddy_free(b,x);buddy_free(b,y);assert(buddy_arena_free_size(b)==n);
 printf("RECOVERY free=%zu\n",buddy_arena_free_size(b));
 free(meta);free(arena);return 0;
}
