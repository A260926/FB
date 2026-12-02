/********************************************************************
 *                                                                  *
 * THIS FILE IS PART OF THE OggTheora SOFTWARE CODEC SOURCE CODE.   *
 * USE, DISTRIBUTION AND REPRODUCTION OF THIS LIBRARY SOURCE IS     *
 * GOVERNED BY A BSD-STYLE SOURCE LICENSE INCLUDED WITH THIS SOURCE *
 * IN 'COPYING'. PLEASE READ THESE TERMS BEFORE DISTRIBUTING.       *
 *                                                                  *
 * THE Theora SOURCE CODE IS COPYRIGHT (C) 2002-2025                *
 * by the Xiph.Org Foundation and contributors                      *
 * https://www.xiph.org/                                            *
 *                                                                  *
 ********************************************************************

  function: direct Huffman codebook rewriting for Theora packets

 ********************************************************************/

/**\file
 * Direct rewriting of the 80 DCT Huffman codebooks in a Theora 3.2.x
 * bitstream.
 *
 * The rewriter works on compressed packets only: it parses the exact token
 * interleaving defined by the bitstream syntax (coefficient position and
 * color plane order, zero runs and EOB runs that cross planes and
 * coefficient positions) and re-encodes every original 32-symbol DCT token
 * with a caller-supplied target codebook.  Quantization parameters,
 * prediction modes, motion vectors, coded flags, QI lists and all extra
 * bits are preserved verbatim; no pixel planes are allocated and no pixel
 * decode/encode entry points are used.
 *
 * The intended use is:
 * - decode the identification and comment headers normally with
 *   th_decode_headerin() and keep those two packets as they are;
 * - pass the parsed \c th_info and \c th_setup_info together with the
 *   target codebooks to th_rehuff_alloc();
 * - call th_rehuff_headerout() once to obtain the replacement setup
 *   packet (identification and comment packets are passed through
 *   unchanged);
 * - call th_rehuff_packetin() for every video data packet in order.
 *
 * The output \c ogg_packet structures returned by the two output
 * interfaces point at memory owned by the \c th_rehuff_ctx.  That memory
 * is borrowed until the next successful output call on the same context
 * or until th_rehuff_free() is called.  A failed output call leaves the
 * caller's \c ogg_packet unchanged and keeps the previous successful
 * result valid.
 */

#if !defined(_theora_rehuff_H)
# define _theora_rehuff_H (1)
# include <ogg/ogg.h>
# include "theora/codec.h"
# include "theora/theoradec.h"

#if defined(__cplusplus)
extern "C" {
#endif

/**An opaque Huffman-codebook rewriter context.*/
typedef struct th_rehuff_ctx th_rehuff_ctx;

/**Allocates a rewriter context.
 *
 * The context copies the header information it needs from \a _info and
 * \a _setup (including the source Huffman decode trees) and copies the
 * 80 target codebooks from \a _codes.  The caller may therefore free the
 * \c th_setup_info (with th_setup_free()) and any storage backing
 * \a _codes immediately after this call returns.
 *
 * Each of the 80 target tables must contain exactly the 32 DCT tokens,
 * every code length must be between 1 and 32 bits, and the codes must
 * form a complete, prefix-free binary tree using the same acceptance
 * rules as the encoder's codebook setter.
 *
 * \param _info  The parsed identification header information.
 * \param _setup The parsed setup header information (source tables and
 *               quantization parameters).
 * \param _codes The target codebooks, indexed as
 *               \c codes[table][token] with \c table in
 *               [0,TH_NHUFFMAN_TABLES) and \c token in
 *               [0,TH_NDCT_TOKENS).
 * \return A new context, or \c NULL if any argument is invalid, the
 *         target codebooks are not acceptable, or memory allocation
 *         fails.*/
extern th_rehuff_ctx *th_rehuff_alloc(const th_info *_info,
 const th_setup_info *_setup,
 const th_huff_code _codes[TH_NHUFFMAN_TABLES][TH_NDCT_TOKENS]);

/**Emits the replacement setup header packet.
 *
 * The returned packet contains the original quantization parameters
 * re-serialized unchanged followed by the 80 target Huffman trees in
 * the standard setup-header tree encoding.  The identification and
 * comment header packets are not produced by this function; the caller
 * keeps and reuses them unchanged.
 *
 * On success \a *_op is filled in and returns 0.  The packet memory is
 * owned by the context and remains valid until the next successful
 * th_rehuff_headerout()/th_rehuff_packetin() call or th_rehuff_free().
 * On failure \a *_op is not modified.
 *
 * \return 0 on success, \c TH_EFAULT if \a _ctx or \a _op is \c NULL,
 *         or \c TH_EFAULT on allocation failure.*/
extern int th_rehuff_headerout(th_rehuff_ctx *_ctx,ogg_packet *_op);

/**Rewrites one video data packet using the target codebooks.
 *
 * Every Huffman-coded DCT token is mapped from the source table selected
 * by the packet's four table-selection nibbles to the corresponding
 * target table entry for the same external 32-symbol token; the token's
 * extra bits are copied bit-for-bit.  All other syntax elements and the
 * packet metadata (\c b_o_s, \c e_o_s, \c granulepos and \c packetno)
 * are preserved.  The output bitstream is padded with zero bits only to
 * the next byte boundary.  Rewriting a packet with target tables equal
 * to the source tables yields the original canonical encoded bytes.
 *
 * A zero-byte packet (an empty repeat/drop frame) is accepted and
 * produces a zero-byte output packet with its metadata copied.
 *
 * On success \a *_out is filled in and returns 0.  The output packet
 * memory is owned by the context and remains valid until the next
 * successful output call or th_rehuff_free().  On failure \a *_out is
 * not modified and the previous successful output remains valid; the
 * same context may be used again for a later, valid packet.
 *
 * \return 0 on success; \c TH_EFAULT if \a _ctx, \a _in or \a _out is
 *         \c NULL or an internal allocation fails; \c TH_EBADPACKET if
 *         the input packet is not a well-formed video data packet
 *         (including header packets, illegal header flags, truncation
 *         or incomplete token/extra-bit data).*/
extern int th_rehuff_packetin(th_rehuff_ctx *_ctx,const ogg_packet *_in,
 ogg_packet *_out);

/**Releases all resources held by a rewriter context.
 *
 * Passing \c NULL is permitted and does nothing.  Any \c ogg_packet
 * returned by an earlier output call references memory freed by this
 * call and must not be used afterwards.*/
extern void th_rehuff_free(th_rehuff_ctx *_ctx);

#if defined(__cplusplus)
}
#endif

#endif
