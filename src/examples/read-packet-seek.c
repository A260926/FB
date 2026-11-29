/*
   Copyright (C) 2003 Commonwealth Scientific and Industrial Research
   Organisation (CSIRO) Australia

   Redistribution and use in source and binary forms, with or without
   modification, are permitted provided that the following conditions
   are met:

   - Redistributions of source code must retain the above copyright
   notice, this list of conditions and the following disclaimer.

   - Redistributions in binary form must reproduce the above copyright
   notice, this list of conditions and the following disclaimer in the
   documentation and/or other materials provided with the distribution.

   - Neither the name of CSIRO Australia nor the names of its
   contributors may be used to endorse or promote products derived from
   this software without specific prior written permission.

   THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
   ``AS IS'' AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
   LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A
   PARTICULAR PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL THE ORGANISATION OR
   CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
   EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
   PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
   PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF
   LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING
   NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
   SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
*/

/*
 * read-packet-seek.c
 *
 * Demonstrates oggz_seek_packets(): jump directly to a packet ordinal
 * inside one logical bitstream. No codec parser and no time metric are
 * needed, so this works on any Ogg container opened without OGGZ_AUTO.
 * The BOS packet is ordinal 0 and header packets are included in the
 * count; here we skip the first few packets and stream the remainder.
 */

#include "config.h"

#include <stdio.h>
#include <stdlib.h>
#ifdef HAVE_INTTYPES_H
#  include <inttypes.h>
#else
#  define PRId64 "I64d"
#endif

#include <oggz/oggz.h>

/* First ordinal that will actually be printed. 0 means start at BOS. */
#define START_PACKET 3

static long first_serialno = -1;

/* One-shot callback used only to learn the first stream's serialno. */
static int
find_serialno (OGGZ * oggz, oggz_packet * zp, long serialno, void * user_data)
{
  (void)oggz; (void)zp; (void)user_data;
  if (first_serialno == -1)
    first_serialno = serialno;
  return OGGZ_STOP_OK;
}

/* Ordinary read callback used after the seek. */
static int
read_packet (OGGZ * oggz, oggz_packet * zp, long serialno, void * user_data)
{
  ogg_packet * op = &zp->op;
  (void)oggz; (void)user_data;

  printf ("serialno %010ld  packet %04ld  %8ld bytes  granulepos %" PRId64,
          serialno, (long)op->packetno, op->bytes, op->granulepos);
  if (op->b_o_s) printf ("  BOS");
  if (op->e_o_s) printf ("  EOS");
  printf ("\n");

  return OGGZ_CONTINUE;
}

int
main (int argc, char ** argv)
{
  OGGZ * oggz;
  long target;

  if (argc < 2) {
    printf ("usage: %s filename.ogg\n", argv[0]);
    exit (1);
  }

  /* OGGZ_AUTO is deliberately absent: packet seeking needs framing only. */
  if ((oggz = oggz_open (argv[1], OGGZ_READ)) == NULL) {
    printf ("unable to open file %s\n", argv[1]);
    exit (1);
  }

  /* Discover a serialno by reading up to the first packet. */
  oggz_set_read_callback (oggz, -1, find_serialno, NULL);
  while (first_serialno == -1 && oggz_read (oggz, 1024) > 0)
    ;
  if (first_serialno == -1) {
    printf ("file contains no packets\n");
    oggz_close (oggz);
    exit (1);
  }
  printf ("first logical bitstream serialno: %ld\n", first_serialno);

  /*
   * Seek to packet START_PACKET. The first call builds and caches a
   * page/packet index; later calls only re-read the pages needed to
   * recover the target and any packets open at that point. Returns the
   * target ordinal, or -1 if the request cannot be satisfied.
   */
  target = oggz_seek_packets (oggz, first_serialno,
                              START_PACKET, SEEK_SET);
  if (target < 0) {
    printf ("oggz_seek_packets failed (does the stream have %d packets?)\n",
            START_PACKET + 1);
    oggz_close (oggz);
    exit (1);
  }
  printf ("delivering from packet %ld onwards:\n", target);

  oggz_set_read_callback (oggz, -1, read_packet, NULL);
  oggz_run (oggz);

  oggz_close (oggz);
  exit (0);
}
