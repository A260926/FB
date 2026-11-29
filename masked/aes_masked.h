#ifndef AES_MASKED_H
#define AES_MASKED_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef int (*AES_masked_random)(void *user,uint8_t *out,size_t length);
enum { AES_MASKED_OK=0,AES_MASKED_RANDOM=-1,AES_MASKED_PARAM=-2,AES_MASKED_STATE=-3 };
struct AES_masked_ctx {
 uint8_t round_key[2][176];
 uint8_t counter[16];
 uint8_t stream[2][16];
 size_t used;
 unsigned ready;
};
int AES_masked_init(struct AES_masked_ctx*,const uint8_t key[16],const uint8_t iv[16],AES_masked_random,void*);
int AES_masked_encrypt_block(struct AES_masked_ctx*,const uint8_t in[16],uint8_t out[16],AES_masked_random,void*);
int AES_masked_ctr_xcrypt(struct AES_masked_ctx*,uint8_t *buf,size_t length,AES_masked_random,void*);
/* All XOR encodings are functional inputs. Single-probe privacy additionally
 * requires uniform marginal input shares conditional on the logical tuple;
 * cross-operand masks may be correlated. See contract.md, including raw traces. */
int AES_masked_multiply(uint8_t out[2],const uint8_t a[2],const uint8_t b[2],AES_masked_random,void*);
int AES_masked_subbyte(uint8_t out[2],const uint8_t in[2],AES_masked_random,void*);
void AES_masked_clear(struct AES_masked_ctx*);
#ifdef AES_MASKED_TRACE
void AES_masked_observe(unsigned site,unsigned share,uint8_t value);
#endif
#ifdef __cplusplus
}
#endif
#endif
