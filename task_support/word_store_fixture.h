#ifndef WORD_STORE_FIXTURE_H
#define WORD_STORE_FIXTURE_H
#include <stdint.h>
/* MOV RCX,0x4241; MOV word [RAX+1],CX; MOV RSP,RAX; RET.
   The second instruction requires the single operand-size prefix 66.
   With RAX=A, returned leaf bytes are InputA(0),0x41,0x42,
   InputA(3)..InputA(7), hence constrained rather than controlled. */
static const uint8_t word_store_fixture[]={
  0x48,0xc7,0xc1,0x41,0x42,0x00,0x00,
  0x66,0x89,0x48,0x01,0x48,0x89,0xc4,0xc3
};
/* MOV RCX,0x1122334455667788; MOV CX,0x4241.
   The 16-bit destination preserves the other six bytes:
   before=0x1122334455667788, after=0x1122334455664241. */
static const uint8_t word_register_fixture[]={
  0x48,0xb9,0x88,0x77,0x66,0x55,0x44,0x33,0x22,0x11,
  0x66,0xb9,0x41,0x42
};
static const uint64_t word_register_before=UINT64_C(0x1122334455667788);
static const uint64_t word_register_after=UINT64_C(0x1122334455664241);
#endif
