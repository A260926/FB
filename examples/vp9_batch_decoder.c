/*
 *  Copyright (c) 2025 The WebM project authors. All Rights Reserved.
 *
 *  Use of this source code is governed by a BSD-style license
 *  that can be found in the LICENSE file in the root of the source
 *  tree. An additional intellectual property rights grant can be found
 *  in the file PATENTS.  All contributing project authors may
 *  be found in the AUTHORS file in the root of the source tree.
 */

// Batch Output Decoder
// ====================
//
// A VP9 packet may be an indexed superframe holding up to eight subframes.
// Some of them may be hidden pictures that only refresh reference slots, and
// some may use show_existing_frame to display a reference that an earlier
// subframe produced. By default libvpx hands the caller only the last visible
// picture of such a packet. With the VP9D_SET_BATCH_OUTPUT control enabled
// vpx_codec_get_frame() instead iterates over all visible pictures of the
// packet, in display order.
//
// The control has to be set before the first call to vpx_codec_decode(); the
// mode is latched on the first decode and cannot be changed afterwards. It
// supports a single spatial layer and may not be combined with
// VP9_DECODE_SVC_SPATIAL_LAYER.
//
// The images returned for a batch, and the pixels they point to, stay valid
// until the next call to vpx_codec_decode() or until the decoder is destroyed.
// The decoder keeps the reference frame buffers alive for that whole interval,
// so the application must consume the frames before it starts decoding the
// next packet.
//
// This example reads an IVF file, turns batch output on, and writes every
// visible picture of every packet to an output IVF file.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "./tools_common.h"
#include "./video_reader.h"
#include "./video_writer.h"
#include "vpx/vp8dx.h"
#include "vpx/vpx_decoder.h"

static const char *exec_name;

void usage_exit(void) {
  fprintf(stderr, "Usage: %s <infile.ivf> <outfile.ivf>\n", exec_name);
  exit(EXIT_FAILURE);
}

int main(int argc, char **argv) {
  VpxVideoReader *reader = NULL;
  VpxVideoWriter *writer = NULL;
  const VpxVideoInfo *info = NULL;
  vpx_codec_ctx_t codec;
  vpx_codec_dec_cfg_t cfg;
  const char *infile_name;
  const char *outfile_name;
  int packet_cnt = 0;
  int frame_cnt = 0;
  unsigned char *scratch = NULL;
  size_t scratch_size = 0;

  exec_name = argv[0];
  if (argc != 3) usage_exit();
  infile_name = argv[1];
  outfile_name = argv[2];

  reader = vpx_video_reader_open(infile_name);
  if (reader == NULL) {
    fprintf(stderr, "Failed to open %s for reading.\n", infile_name);
    return EXIT_FAILURE;
  }
  info = vpx_video_reader_get_info(reader);
  if (info == NULL) {
    vpx_video_reader_close(reader);
    return EXIT_FAILURE;
  }
  writer = vpx_video_writer_open(outfile_name, kContainerIVF, info);
  if (writer == NULL) {
    fprintf(stderr, "Failed to open %s for writing.\n", outfile_name);
    vpx_video_reader_close(reader);
    return EXIT_FAILURE;
  }

  memset(&cfg, 0, sizeof(cfg));
  cfg.threads = 1;
  if (vpx_codec_dec_init(&codec, vpx_codec_vp9_dx(), &cfg, 0)) {
    fprintf(stderr, "Failed to initialize decoder.\n");
    goto fail;
  }

  // Turn on batch output before the first decode. The control must be set
  // while the decoder is still uninitialized.
  if (vpx_codec_control(&codec, VP9D_SET_BATCH_OUTPUT, 1)) {
    fprintf(stderr, "Failed to enable batch output.\n");
    goto fail_codec;
  }

  while (vpx_video_reader_read_frame(reader)) {
    size_t frame_size = 0;
    const unsigned char *frame =
        vpx_video_reader_get_frame(reader, &frame_size);
    const vpx_codec_err_t res =
        vpx_codec_decode(&codec, frame, (unsigned int)frame_size, NULL, 0);
    vpx_codec_iter_t iter = NULL;
    vpx_image_t *img;

    if (res != VPX_CODEC_OK) {
      fprintf(stderr, "Failed to decode packet %d: %s\n", packet_cnt,
              vpx_codec_error(&codec));
      goto fail_codec;
    }
    ++packet_cnt;

    // Every visible picture of this packet is returned here, in display
    // order. Hidden subframes take no slot, and show_existing_frame subframes
    // each add their own entry, even when they display the same reference
    // twice.
    while ((img = vpx_codec_get_frame(&codec, &iter)) != NULL) {
      // The image and its pixels stay valid until the next
      // vpx_codec_decode() call, so it can be written directly from the
      // decoder's frame buffer. vpx_video_writer_write_frame() expects a
      // contiguous image, so copy the visible rows plane by plane into a
      // reusable scratch buffer.
      int plane;
      size_t offset = 0;
      if (scratch_size < (size_t)img->d_w * img->d_h * 3 / 2) {
        free(scratch);
        scratch_size = (size_t)img->d_w * img->d_h * 3 / 2;
        scratch = (unsigned char *)malloc(scratch_size);
        if (scratch == NULL) {
          fprintf(stderr, "Failed to allocate scratch buffer.\n");
          goto fail_codec;
        }
      }
      for (plane = 0; plane < 3; ++plane) {
        const int pw = plane ? (int)img->d_w / 2 : (int)img->d_w;
        const int ph = plane ? (int)img->d_h / 2 : (int)img->d_h;
        int y;
        for (y = 0; y < ph; ++y) {
          memcpy(scratch + offset, img->planes[plane] + y * img->stride[plane],
                 (size_t)pw);
          offset += (size_t)pw;
        }
      }
      vpx_video_writer_write_frame(writer, scratch, offset, frame_cnt);
      ++frame_cnt;
    }
  }

  printf("Decoded %d packets into %d visible frames.\n", packet_cnt, frame_cnt);

  vpx_video_writer_close(writer);
  free(scratch);
  if (vpx_codec_destroy(&codec)) {
    fprintf(stderr, "Failed to destroy codec.\n");
    vpx_video_reader_close(reader);
    return EXIT_FAILURE;
  }
  vpx_video_reader_close(reader);

  return EXIT_SUCCESS;

fail_codec:
  vpx_codec_destroy(&codec);
fail:
  free(scratch);
  vpx_video_writer_close(writer);
  vpx_video_reader_close(reader);
  return EXIT_FAILURE;
}
