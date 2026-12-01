/* Demonstration for the constant-time modular square root.
 *
 * Creates a real context for p = 17, z = 3, width = 2 and checks that
 *   - the input 4 (a square) yields out = 00 02 and is_square = 1,
 *   - the input 3 (a non-residue) yields out = 00 00 and is_square = 0.
 * On success it prints exactly one summary line.
 */
#include "tommath.h"
#include <stdio.h>

int main(void)
{
   mp_int p, z;
   mp_sqrtmod_ct_ctx *ctx = NULL;
   unsigned char in[2];
   unsigned char out[2];
   unsigned is_square = 0xFFFFu;
   int ok = 1;

   if (mp_init_multi(&p, &z, NULL) != MP_OKAY) {
      return 1;
   }
   mp_set_u32(&p, 17u);
   mp_set_u32(&z, 3u);

   if (mp_sqrtmod_ct_create(&p, &z, 2u, &ctx) != MP_OKAY || ctx == NULL) {
      mp_clear_multi(&p, &z, NULL);
      return 1;
   }

   in[0] = 0x00u;
   in[1] = 0x04u;
   out[0] = 0xFFu;
   out[1] = 0xFFu;
   if (mp_sqrtmod_ct_run(ctx, in, 2u, out, &is_square) != MP_OKAY ||
       is_square != 1u || out[0] != 0x00u || out[1] != 0x02u) {
      ok = 0;
   }

   in[0] = 0x00u;
   in[1] = 0x03u;
   out[0] = 0xFFu;
   out[1] = 0xFFu;
   if (mp_sqrtmod_ct_run(ctx, in, 2u, out, &is_square) != MP_OKAY ||
       is_square != 0u || out[0] != 0x00u || out[1] != 0x00u) {
      ok = 0;
   }

   mp_sqrtmod_ct_destroy(ctx);
   mp_clear_multi(&p, &z, NULL);

   if (!ok) {
      fprintf(stderr, "SQRT_CT_DEMO_FAIL\n");
      return 1;
   }
   printf("SQRT_CT_DEMO_OK p=17 root=2 rejected=1\n");
   return 0;
}
