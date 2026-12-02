/*
 * Independent CLPF reference oracle.
 *
 * This file deliberately shares NO code with the production filter
 * (common/common_block.c clpf_block() / common/common_frame.c clpf_frame()).
 * It re-derives the constrained low-pass math from the documented neighbour
 * tap weights and the damping constraint, operating on plain int arrays so it
 * is bit-depth agnostic.
 *
 * Neighbour tap layout (weights in 16ths):
 *
 *        A(1)
 *   C(1) D(3) x E(3) F(1)        x = current sample X
 *        B(3) ... G(3) H(1)      vertical neighbours B,G weight 3, A,H weight 1
 *
 * constrain(diff, s, dmp) = sign(diff) * min(|diff|,
 *                                   max(0, s - (|diff| >> (dmp - log2(s)))))
 *
 * delta = ( 1*c(A)+3*c(B)+1*c(C)+3*c(D)+3*c(E)+1*c(F)+3*c(G)+1*c(H) ) / 16
 * out   = X + delta, with division rounded toward zero.
 */
#ifndef CLPF_ORACLE_H
#define CLPF_ORACLE_H

#include <stdint.h>

/* Plain-int plane descriptor so one implementation serves 8-bit and HBD. */
typedef struct {
  int *px;          /* row-major samples, values in [0, 2^bitdepth - 1]      */
  int width;        /* visible width in samples                              */
  int height;       /* visible height in samples                             */
  int stride;       /* row stride in samples                                 */
  int inner_bs;     /* inner filter block size (luma 8, chroma 4)            */
  int fb_log2;      /* log2 of the per-block control filter block size       */
} oracle_plane_t;

/*
 * Independent reference result for one plane.
 *
 * skip_inner[] : one flag per inner block (inner_bs grid), row-major.
 *                A set flag models deblock_data mode == MODE_SKIP (no filter).
 * fb_enable[]  : one flag per filter block (fb_log2 grid), row-major, or NULL
 *                to mean "every filter block enabled" (chroma behaviour).
 * strength     : already scaled to the working bit depth.
 * damping      : damping exponent used by the constrain() term.
 * clamp_edges  : non-zero -> neighbour coordinates are clamped to the visible
 *                frame (the production behaviour). Zero -> a deliberately
 *                buggy model that keeps sampling +/-2 past the visible edge,
 *                used only to prove the test can detect such a bug.
 */
void oracle_clpf_plane(const oracle_plane_t *pl,
                       const unsigned char *skip_inner,
                       const unsigned char *fb_enable,
                       int strength, unsigned damping,
                       int clamp_edges,
                       int *out);

/* Number of inner blocks / filter blocks in a plane (for index reporting). */
int oracle_inner_blocks_per_row(const oracle_plane_t *pl);
int oracle_filter_blocks_per_row(const oracle_plane_t *pl);
int oracle_filter_block_count(const oracle_plane_t *pl);
/* Map a visible coordinate to its inner-block and filter-block linear index. */
int oracle_inner_block_index(const oracle_plane_t *pl, int x, int y);
int oracle_filter_block_index(const oracle_plane_t *pl, int x, int y);

#endif
