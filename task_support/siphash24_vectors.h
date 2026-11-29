/* Four public SipHash-2-4/64 reference vectors. CC0-1.0 selected.
 * Source: https://github.com/veorq/SipHash/blob/32d067603b93b47828700880649198e0bfbbcffa/vectors.h
 * Message byte i is i for i in [0, length). Tag is the little-endian u64.
 */
#ifndef TASK_SIPHASH24_VECTORS_H
#define TASK_SIPHASH24_VECTORS_H
#include <stddef.h>
#include <stdint.h>
static const unsigned char task_siphash24_key[16] = {0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15};
static const struct task_siphash24_vector { size_t length; uint64_t tag; } task_siphash24_vectors[] = {
  {0, UINT64_C(0x726fdb47dd0e0e31)},
  {1, UINT64_C(0x74f839c593dc67fd)},
  {15, UINT64_C(0xa129ca6149be45e5)},
  {63, UINT64_C(0x958a324ceb064572)},
};
#define TASK_SIPHASH24_VECTOR_COUNT (sizeof(task_siphash24_vectors)/sizeof(task_siphash24_vectors[0]))
#endif
