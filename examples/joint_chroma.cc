// Offline joint chroma example.
//
// Generates 5 frames of 64x64 8-bit I420 non-gray moving video, encodes them
// with the optional joint chroma tool enabled, decodes the result and writes:
//   argv[1]: bitstream, each NAL preceded by a native uint32_t byte length
//   argv[2]: decoded display-order reconstruction, compact YUV (I420)
//
// The length-prefixed record format is only used by this offline example. It
// does not change the NAL format of the codec itself.

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

#include "xvc_dec_lib/xvcdec.h"
#include "xvc_enc_lib/xvcenc.h"

namespace {

const int kWidth = 64;
const int kHeight = 64;
const int kNumFrames = 5;
const size_t kFrameSize = kWidth * kHeight * 3 / 2;

void Fail(const char *message) {
  std::fprintf(stderr, "joint_chroma example: %s\n", message);
  std::exit(2);
}

void Need(bool condition, const char *message) {
  if (!condition) {
    Fail(message);
  }
}

unsigned char ClipByte(int value) {
  if (value < 0) return 0;
  if (value > 255) return 255;
  return static_cast<unsigned char>(value);
}

// A non-gray, moving color pattern. Luma moves diagonally, U and V are a
// correlated pair that benefits from joint residual coding.
void FillFrame(int frame, std::vector<unsigned char> *input) {
  unsigned char *luma = &(*input)[0];
  unsigned char *u = &(*input)[kWidth * kHeight];
  unsigned char *v = &(*input)[kWidth * kHeight + (kWidth / 2) * (kHeight / 2)];
  for (int y = 0; y < kHeight; y++) {
    for (int x = 0; x < kWidth; x++) {
      const int value = 24 + ((x + 2 * frame + 3 * y) % 40) * 5;
      luma[y * kWidth + x] = ClipByte(value);
    }
  }
  const int chroma_width = kWidth / 2;
  const int chroma_height = kHeight / 2;
  for (int y = 0; y < chroma_height; y++) {
    for (int x = 0; x < chroma_width; x++) {
      const int base = 30 + ((x * 2 + frame + y * 3) % 36) * 5;
      u[y * chroma_width + x] = ClipByte(base);
      v[y * chroma_width + x] = ClipByte(base + ((x + y + frame) % 5) - 2);
    }
  }
}

struct EncodedFrame {
  std::vector<std::vector<unsigned char> > nals;
  std::vector<unsigned char> rec;
};

std::vector<EncodedFrame> EncodeFrames() {
  const xvc_encoder_api *api = xvc_encoder_api_get();
  Need(api != nullptr, "encoder api");
  xvc_encoder_parameters *param = api->parameters_create();
  Need(param != nullptr, "encoder parameters");
  Need(api->parameters_set_default(param) == XVC_ENC_OK, "encoder defaults");
  param->width = kWidth;
  param->height = kHeight;
  param->input_bitdepth = 8;
  param->internal_bitdepth = 8;
  param->chroma_format = XVC_ENC_CHROMA_FORMAT_420;
  param->sub_gop_length = 4;
  param->max_keypic_distance = 64;
  param->num_ref_pics = 2;
  param->threads = 0;
  param->simd_mask = 0;
  param->speed_mode = 2;
  param->leading_pictures = 0;
  param->qp = 22;
  Need(xvc_encoder_set_joint_chroma(param, 1) == XVC_ENC_OK,
       "enable joint chroma");
  Need(api->parameters_check(param) == XVC_ENC_OK, "encoder parameters check");
  xvc_encoder *encoder = api->encoder_create(param);
  Need(encoder != nullptr, "encoder create");

  std::vector<EncodedFrame> frames;
  std::vector<unsigned char> input(kFrameSize);
  const auto collect = [&frames](xvc_enc_nal_unit *nals, int count,
                                 const xvc_enc_pic_buffer &pic) {
    EncodedFrame frame;
    for (int i = 0; i < count; i++) {
      frame.nals.push_back(std::vector<unsigned char>(
        nals[i].bytes, nals[i].bytes + nals[i].size));
    }
    if (pic.size) {
      Need(pic.size == kFrameSize, "encoder reconstruction size");
      frame.rec.assign(pic.pic, pic.pic + pic.size);
    }
    frames.push_back(frame);
  };

  for (int i = 0; i < kNumFrames; i++) {
    FillFrame(i, &input);
    xvc_enc_nal_unit *nals = nullptr;
    int count = 0;
    xvc_enc_pic_buffer pic = { nullptr, 0 };
    Need(api->encoder_encode(encoder, input.data(), &nals, &count, &pic) ==
         XVC_ENC_OK, "encoder encode");
    collect(nals, count, pic);
  }
  bool done = false;
  for (int i = 0; i < 64 && !done; i++) {
    xvc_enc_nal_unit *nals = nullptr;
    int count = 0;
    xvc_enc_pic_buffer pic = { nullptr, 0 };
    xvc_enc_return_code code = api->encoder_flush(encoder, &nals, &count, &pic);
    Need(code == XVC_ENC_OK || code == XVC_ENC_NO_MORE_OUTPUT, "encoder flush");
    collect(nals, count, pic);
    done = code == XVC_ENC_NO_MORE_OUTPUT;
  }
  Need(done, "encoder flush completion");
  api->encoder_destroy(encoder);
  api->parameters_destroy(param);

  // The example itself verifies the frame count and reconstructed size.
  size_t rec_frames = 0;
  for (size_t i = 0; i < frames.size(); i++) {
    if (!frames[i].rec.empty()) {
      rec_frames++;
    }
  }
  Need(rec_frames == kNumFrames, "encoder frame count");
  return frames;
}

std::vector<std::vector<unsigned char> > DecodeFrames(
  const std::vector<EncodedFrame> &frames) {
  const xvc_decoder_api *api = xvc_decoder_api_get();
  Need(api != nullptr, "decoder api");
  xvc_decoder_parameters *param = api->parameters_create();
  Need(param != nullptr, "decoder parameters");
  Need(api->parameters_set_default(param) == XVC_DEC_OK, "decoder defaults");
  param->threads = 0;
  param->simd_mask = 0;
  param->output_bitdepth = 8;
  param->output_width = kWidth;
  param->output_height = kHeight;
  param->output_chroma_format = XVC_DEC_CHROMA_FORMAT_420;
  param->dither = 0;
  xvc_decoder *decoder = api->decoder_create(param);
  Need(decoder != nullptr, "decoder create");

  std::vector<std::vector<unsigned char> > decoded;
  const auto drain = [&decoded, api, decoder]() {
    for (;;) {
      xvc_decoded_picture pic = {};
      xvc_dec_return_code code = api->decoder_get_picture(decoder, &pic);
      if (code == XVC_DEC_NO_DECODED_PIC) {
        break;
      }
      Need(code == XVC_DEC_OK, "decoder get picture");
      Need(pic.stats.width == kWidth && pic.stats.height == kHeight,
           "decoded dimensions");
      decoded.push_back(std::vector<unsigned char>(pic.bytes,
                                                   pic.bytes + pic.size));
    }
  };
  for (size_t i = 0; i < frames.size(); i++) {
    for (size_t n = 0; n < frames[i].nals.size(); n++) {
      Need(api->decoder_decode_nal(decoder, frames[i].nals[n].data(),
                                   frames[i].nals[n].size(), 0) == XVC_DEC_OK,
           "decoder decode nal");
      drain();
    }
  }
  Need(api->decoder_flush(decoder) == XVC_DEC_OK, "decoder flush");
  drain();
  api->decoder_destroy(decoder);
  api->parameters_destroy(param);
  Need(decoded.size() == kNumFrames, "decoded frame count");
  return decoded;
}

}   // namespace

int main(int argc, char **argv) {
  if (argc != 3) {
    std::fprintf(stderr, "usage: %s <bitstream output> <yuv output>\n", argv[0]);
    return 1;
  }
  const std::vector<EncodedFrame> frames = EncodeFrames();
  const std::vector<std::vector<unsigned char> > decoded = DecodeFrames(frames);

  // Verify that the decoder reproduces the encoder reconstruction exactly.
  size_t rec_index = 0;
  for (size_t i = 0; i < frames.size(); i++) {
    if (frames[i].rec.empty()) {
      continue;
    }
    Need(rec_index < decoded.size(), "reconstruction index");
    Need(decoded[rec_index].size() == kFrameSize, "decoded frame size");
    Need(std::memcmp(decoded[rec_index].data(), frames[i].rec.data(),
                     kFrameSize) == 0, "encoder/decoder reconstruction");
    rec_index++;
  }
  Need(rec_index == kNumFrames, "reconstruction frame count");

  std::ofstream bitstream(argv[1], std::ios::binary);
  Need(bitstream.good(), "bitstream file");
  size_t nal_count = 0;
  for (size_t i = 0; i < frames.size(); i++) {
    for (size_t n = 0; n < frames[i].nals.size(); n++) {
      const uint32_t length =
        static_cast<uint32_t>(frames[i].nals[n].size());
      bitstream.write(reinterpret_cast<const char *>(&length),
                      sizeof(length));
      bitstream.write(reinterpret_cast<const char *>(frames[i].nals[n].data()),
                      length);
      nal_count++;
    }
  }
  Need(bitstream.good(), "bitstream write");

  std::ofstream raw(argv[2], std::ios::binary);
  Need(raw.good(), "yuv file");
  for (size_t i = 0; i < decoded.size(); i++) {
    raw.write(reinterpret_cast<const char *>(decoded[i].data()),
              static_cast<std::streamsize>(decoded[i].size()));
  }
  Need(raw.good(), "yuv write");
  bitstream.close();
  raw.close();

  std::printf("JOINT_CHROMA_EXAMPLE_COMPLETE frames=%d nals=%zu\n",
              kNumFrames, nal_count);
  return 0;
}
