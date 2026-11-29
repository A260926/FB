/* CC0-1.0: finite, hand-checkable input/output data; not a matching algorithm. */
#ifndef IVTC_WITNESS_CONTRACT_H
#define IVTC_WITNESS_CONTRACT_H
struct witness_spec { const char *name,*path; unsigned width,height; unsigned char color[3]; };
static const struct witness_spec witness_specs[2]={
 {"a","fixtures/witness-a.m2v",32,32,{40,88,168}},
 {"b","fixtures/witness-b.m2v",48,32,{96,152,56}}
};
#endif
