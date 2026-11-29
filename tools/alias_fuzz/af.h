#ifndef ALIAS_FUZZ_H
#define ALIAS_FUZZ_H
#include "tommath.h"
#include <stdint.h>
#include <stddef.h>
typedef enum { AF_SET=0,AF_ADD=1,AF_SUB=2,AF_MUL=3,AF_DIV=4 } af_opcode;
typedef enum { AF_CLEAN=0,AF_INVALID=1,AF_MISMATCH=2,AF_SIGNAL=3,AF_TIMEOUT=4,AF_INTERNAL=5 } af_status;
typedef struct {uint64_t node;af_opcode op;unsigned alias_mask;} af_op_info;
typedef void (*af_observer)(const af_op_info*,mp_int*,mp_int*,void*);
typedef struct {size_t max_nodes,max_candidates;unsigned timeout_ms;af_observer after_op;void*user;} af_options;
typedef struct {af_status status;uint64_t node;af_opcode op;unsigned role,alias_mask;int signal;size_t checked_nodes,candidates;int minimal;} af_result;
int af_replay(const char*,size_t,const af_options*,af_result*);
int af_minimize(const char*,size_t,const af_options*,char**,size_t*,af_result*);
int af_generate(uint64_t seed,size_t nodes,char**,size_t*);
void af_free(void*);
#endif
