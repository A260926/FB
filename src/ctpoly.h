#ifndef NTRU_CTPOLY_H
#define NTRU_CTPOLY_H
#include <stddef.h>
#include <stdint.h>
#include "types.h"
enum NtruCtOp {NTRU_CT_READ=1,NTRU_CT_WRITE,NTRU_CT_BRANCH,NTRU_CT_ADD,NTRU_CT_MUL,NTRU_CT_COMPARE};
typedef void (*NtruCtEvent)(void* context,uint32_t site,uint32_t region,size_t index,enum NtruCtOp op);
typedef struct {NtruCtEvent event;void* context;} NtruCtObserver;
/* Stable observer coordinates of the final validity publication and the
   guarded output commit.  These events belong to the public return
   classification (API.md) and are therefore excluded when comparing
   complete traces across different secret values. */
#define NTRU_CT_SITE_COMMIT 53u
#define NTRU_CT_REGION_OUT 10u
uint8_t ntru_mult_priv_ct(const NtruPrivPoly*,const NtruIntPoly*,NtruIntPoly*,uint16_t mod_mask,const NtruCtObserver*);
uint8_t ntru_decrypt_poly_ct(const NtruIntPoly*,const NtruEncPrivKey*,uint16_t q,NtruIntPoly*,const NtruCtObserver*);
#endif
