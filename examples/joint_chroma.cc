/******************************************************************************
* Joint chroma lifting example for xvc.
*
* Usage: joint_chroma <bitstream_path> <reconstruction_yuv_path>
*
* Generates 5 frames of 64x64 8-bit I420 non-grey motion video, encodes them
* with the optional joint chroma tool enabled (xvc bitstream version 3.0),
* writes the offline NAL record format used by task_support (each NAL is
* prefixed with a native uint32_t byte length) to the first path and the
* display-order compact I420 encoder reconstruction (5 * 64*64*3/2 bytes) to
* the second path. The example decodes the produced NALs itself and actually
* checks frame count, dimensions and encoder/decoder reconstruction
* consistency before writing the artifacts.
******************************************************************************/

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <vector>

#include "xvc_enc_lib/xvcenc.h"
#include "xvc_dec_lib/xvcdec.h"
#include "xvc_common_lib/joint_chroma.h"

namespace {

const int kWidth = 64;
const int kHeight = 64;
const int kChromaWidth = kWidth / 2;
const int kChromaHeight = kHeight / 2;
const size_t kFrameSize =
  static_cast<size_t>(kWidth) * kHeight * 3 / 2;  // 6144 for 4:2:0
const int kNumFrames = 5;

void fail(const char *message) {
  std::cerr << "joint_chroma: " << message << std::endl;
  std::exit(1);
}

void check(bool condition, const char *message) {
  if (!condition) {
    fail(message);
  }
}

static unsigned char ClipByte(int value) {
  if (value < 0) return 0;
  if (value > 255) return 255;
  return static_cast<unsigned char>(value);
}

// Deterministic non-grey moving I420 picture: a moving luma gradient plus
// correlated / slightly decorrelated chroma patterns with motion shift.
void MakeFrame(int frame_index, std::vector<unsigned char> *yuv) {
  yuv->assign(kFrameSize, 128);
  unsigned char *y_plane = yuv->data();
  unsigned char *u_plane = y_plane + kWidth * kHeight;
  unsigned char *v_plane = u_plane + kChromaWidth * kChromaHeight;

  for (int y = 0; y < kHeight; y++) {
    for (int x = 0; x < kWidth; x++) {
      int value = 40 + ((x + 3 * frame_index + 2 * y) % 48) * 4;
      y_plane[y * kWidth + x] = ClipByte(value);
    }
  }
  for (int cy = 0; cy < kChromaHeight; cy++) {
    for (int cx = 0; cx < kChromaWidth; cx++) {
      const int shifted_x = (cx + 2 * frame_index) & (kChromaWidth - 1);
      const int shifted_y = (cy + frame_index) & (kChromaHeight - 1);
      const int pattern = (shifted_x + shifted_y) % 40;
      // U and V share the correlated moving structure but differ by a
      // small spatially varying offset so the content is not grey.
      int u = 128 + pattern - 20 + ((cx + cy + frame_index) % 7) - 3;
      int v = 128 + pattern - 20 + ((cx - cy + 2 * frame_index + 64) % 7) - 3;
      u_plane[cy * kChromaWidth + cx] = ClipByte(u);
      v_plane[cy * kChromaWidth + cx] = ClipByte(v);
    }
  }
}

struct EncodedResult {
  std::vector<std::vector<unsigned char> > nals;
  std::vector<std::vector<unsigned char> > reconstructed;
};

EncodedResult EncodeJoint() {
  const xvc_encoder_api *api = xvc_encoder_api_get();
  check(api != 0, "encoder api unavailable");

  xvc_encoder_parameters *params = api->parameters_create();
  check(params != 0, "parameters create failed");
  check(api->parameters_set_default(params) == XVC_ENC_OK,
        "parameters set default failed");

  params->width = kWidth;
  params->height = kHeight;
  params->input_bitdepth = 8;
  params->internal_bitdepth = 8;
  params->chroma_format = XVC_ENC_CHROMA_FORMAT_420;
  params->sub_gop_length = 4;
  params->max_keypic_distance = 64;
  params->num_ref_pics = 2;
  params->threads = 0;  // single-threaded path supported by the tool
  params->simd_mask = 0;
  params->qp = 32;
  params->speed_mode = 2;
  params->leading_pictures = 0;

  // The new optional tool must be enabled through the new setter.
  check(xvc_encoder_set_joint_chroma(params, 1) == XVC_ENC_OK,
        "xvc_encoder_set_joint_chroma(...,1) failed");
  check(xvc_encoder_set_joint_chroma(params, 2) ==
          XVC_ENC_INVALID_ARGUMENT,
        "invalid setter value must be rejected");
  check(xvc_encoder_set_joint_chroma(NULL, 1) ==
          XVC_ENC_INVALID_ARGUMENT,
        "null parameter must be rejected");
  check(api->parameters_check(params) == XVC_ENC_OK,
        "parameters check failed for joint chroma configuration");

  xvc_encoder *encoder = api->encoder_create(params);
  check(encoder != 0, "encoder create failed");

  EncodedResult result;
  std::vector<unsigned char> input(kFrameSize);
  for (int frame = 0; frame < kNumFrames; frame++) {
    MakeFrame(frame, &input);
    xvc_enc_nal_unit *nal_units = NULL;
    int num_nal_units = 0;
    xvc_enc_pic_buffer rec_pic = {NULL, 0};
    xvc_enc_return_code rc =
      api->encoder_encode(encoder, input.data(), &nal_units, &num_nal_units,
                          &rec_pic);
    check(rc == XVC_ENC_OK, "encoder encode failed");
    for (int i = 0; i < num_nal_units; i++) {
      check(nal_units[i].size > 0, "empty NAL produced");
      result.nals.push_back(
        std::vector<unsigned char>(nal_units[i].bytes,
                                   nal_units[i].bytes + nal_units[i].size));
    }
    if (rec_pic.size != 0) {
      check(rec_pic.size == kFrameSize, "unexpected encoder reconstruction size");
      result.reconstructed.push_back(
        std::vector<unsigned char>(rec_pic.pic, rec_pic.pic + rec_pic.size));
    }
  }

  bool flushed = false;
  for (int k = 0; k < 32; k++) {
    xvc_enc_nal_unit *nal_units = NULL;
    int num_nal_units = 0;
    xvc_enc_pic_buffer rec_pic = {NULL, 0};
    xvc_enc_return_code rc =
      api->encoder_flush(encoder, &nal_units, &num_nal_units, &rec_pic);
    check(rc == XVC_ENC_OK || rc == XVC_ENC_NO_MORE_OUTPUT,
          "encoder flush failed");
    for (int i = 0; i < num_nal_units; i++) {
      result.nals.push_back(
        std::vector<unsigned char>(nal_units[i].bytes,
                                   nal_units[i].bytes + nal_units[i].size));
    }
    if (rec_pic.size != 0) {
      check(rec_pic.size == kFrameSize, "unexpected flush reconstruction size");
      result.reconstructed.push_back(
        std::vector<unsigned char>(rec_pic.pic, rec_pic.pic + rec_pic.size));
    }
    if (rc == XVC_ENC_NO_MORE_OUTPUT) {
      flushed = true;
      break;
    }
  }
  check(flushed, "encoder flush did not finish");
  check(result.reconstructed.size() ==
          static_cast<size_t>(kNumFrames),
        "encoder did not return five reconstructed frames");
  check(result.nals.size() >= static_cast<size_t>(kNumFrames + 1),
        "expected segment header plus picture NALs");

  api->encoder_destroy(encoder);
  api->parameters_destroy(params);
  return result;
}

void DecodeAndVerify(const EncodedResult &encoded) {
  const xvc_decoder_api *api = xvc_decoder_api_get();
  check(api != 0, "decoder api unavailable");
  xvc_decoder_parameters *params = api->parameters_create();
  check(params != 0, "decoder parameters create failed");
  check(api->parameters_set_default(params) == XVC_DEC_OK,
        "decoder parameters set default failed");
  params->threads = 0;
  params->simd_mask = 0;
  params->output_bitdepth = 8;
  params->output_width = kWidth;
  params->output_height = kHeight;
  params->output_chroma_format = XVC_DEC_CHROMA_FORMAT_420;
  params->dither = 0;

  xvc_decoder *decoder = api->decoder_create(params);
  check(decoder != 0, "decoder create failed");

  size_t decoded_frames = 0;
  auto drain = [&]() {
    for (;;) {
      xvc_decoded_picture picture;
      std::memset(&picture, 0, sizeof(picture));
      xvc_dec_return_code rc = api->decoder_get_picture(decoder, &picture);
      if (rc == XVC_DEC_NO_DECODED_PIC) {
        break;
      }
      check(rc == XVC_DEC_OK, "decoder get picture failed");
      check(picture.stats.width == kWidth &&
              picture.stats.height == kHeight,
            "decoded dimensions mismatch");
      check(picture.stats.conforming != 0, "decoded picture not conforming");
      check(picture.size == kFrameSize, "decoded picture size mismatch");
      check(decoded_frames < encoded.reconstructed.size(),
            "more decoded frames than encoder reconstructions");
      check(std::memcmp(picture.bytes,
                        encoded.reconstructed[decoded_frames].data(),
                        kFrameSize) == 0,
            "encoder/decoder reconstruction pixels differ");
      ++decoded_frames;
    }
  };

  for (size_t i = 0; i < encoded.nals.size(); i++) {
    xvc_dec_return_code rc = api->decoder_decode_nal(
      decoder, encoded.nals[i].data(), encoded.nals[i].size(), 0);
    check(rc == XVC_DEC_OK, "decoder decode nal failed");
    drain();
  }
  check(api->decoder_flush(decoder) == XVC_DEC_OK, "decoder flush failed");
  drain();
  check(decoded_frames == static_cast<size_t>(kNumFrames),
        "decoder did not output five frames");

  api->decoder_destroy(decoder);
  api->parameters_destroy(params);
}

void WriteArtifacts(const char *bitstream_path, const char *yuv_path,
                    const EncodedResult &encoded) {
  std::ofstream bitstream(bitstream_path, std::ios::binary | std::ios::out);
  check(bitstream.good(), "cannot open bitstream output path");
  for (const std::vector<unsigned char> &nal : encoded.nals) {
    uint32_t length = static_cast<uint32_t>(nal.size());  // native uint32
    bitstream.write(reinterpret_cast<const char *>(&length), sizeof(length));
    bitstream.write(reinterpret_cast<const char *>(nal.data()),
                    static_cast<std::streamsize>(nal.size()));
  }
  check(bitstream.good(), "failed writing bitstream records");
  bitstream.close();

  std::ofstream yuv(yuv_path, std::ios::binary | std::ios::out);
  check(yuv.good(), "cannot open reconstruction output path");
  for (const std::vector<unsigned char> &frame : encoded.reconstructed) {
    check(frame.size() == kFrameSize, "bad reconstruction frame size");
    yuv.write(reinterpret_cast<const char *>(frame.data()),
              static_cast<std::streamsize>(frame.size()));
  }
  check(yuv.good(), "failed writing reconstruction YUV");
  yuv.close();
}

}  // namespace

int main(int argc, char **argv) {
  if (argc != 3) {
    std::cerr << "usage: " << (argc > 0 ? argv[0] : "joint_chroma")
              << " <bitstream_path> <reconstruction_yuv_path>\n";
    return 2;
  }

  // Self-check of the shared integer lifting core, including negative odd
  // floor rounding.
  int a = 0;
  int b = 0;
  int u = 0;
  int v = 0;
  xvc::JointChromaForward(-5, 2, &a, &b);
  if (a != -7 || b != -2) {
    fail("JointChromaForward negative floor mismatch");
  }
  xvc::JointChromaInverse(a, b, &u, &v);
  if (u != -5 || v != 2) {
    fail("JointChromaInverse round trip mismatch");
  }

  EncodedResult encoded = EncodeJoint();
  DecodeAndVerify(encoded);
  WriteArtifacts(argv[1], argv[2], encoded);

  const xvc::JointChromaStats &stats = xvc::JointChromaGetStats();
  std::cout << "JOINT_EXAMPLE_OK frames=" << kNumFrames
            << " nals=" << encoded.nals.size()
            << " encoder_choices independent="
            << stats.encoder_decisions[0]
            << " joint=" << stats.encoder_decisions[1]
            << " decoder_modes independent=" << stats.decoder_modes[0]
            << " joint=" << stats.decoder_modes[1] << "\n";
  return 0;
}
