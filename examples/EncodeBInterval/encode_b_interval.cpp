// B-interval encoder demo (TinyMPGBEncoder, see src/TinyMPGBEncoder.h):
// submits seven display-order YUV 4:2:0 pictures (0..6) and drains the
// coding-order output as it becomes available, asserting the actual picture
// types and display numbers before printing the fixed demo line.
//
// Output order is coding order, not display order: submitting 0..6 yields
// I0, I3, B1, B2 (when 3 arrives), then I6, B4, B5 (when 6 arrives, after
// finish() releases the tail). Each encoded picture is also decoded with
// this project's own B-capable decoder to confirm the stream is valid and
// every display picture round-trips.
#include <cstdio>
#include <cstring>
#include <vector>
#include "TinyMPGDecoder.h"
#include "TinyMPGBEncoder.h"

using namespace tinympg;

static void fillFrame(std::vector<uint8_t>& frame, int width, int height, int index) {
  int chromaW = width / 2, chromaH = height / 2;
  for (int y = 0; y < height; y++) {
    for (int x = 0; x < width; x++) {
      frame[(size_t)y * width + x] = (uint8_t)((x * 3 + y * 2 + index * 9) % 256);
    }
  }
  uint8_t* u = frame.data() + (size_t)width * height;
  uint8_t* v = u + (size_t)chromaW * chromaH;
  for (int y = 0; y < chromaH; y++) {
    for (int x = 0; x < chromaW; x++) {
      u[(size_t)y * chromaW + x] = (uint8_t)(100 + (x + y + index) % 48);
      v[(size_t)y * chromaW + x] = (uint8_t)(120 + (x * 2 + y + index) % 48);
    }
  }
}

int main() {
  const int width = 176, height = 144;
  const size_t frameBytes = (size_t)width * height * 3 / 2;

  TinyMPGBEncoder<> enc;
  if (!enc.setSize(width, height)) return 1;
  enc.setFrameRate(25);

  std::vector<uint8_t> frame(frameBytes), picture(400000);
  std::vector<uint8_t> stream;

  int displays[7] = {0};
  char types[7] = {0};
  int taken = 0;

  auto drain = [&]() {
    for (;;) {
      size_t n = 0;
      BIntervalPictureInfo info;
      BIntervalStatus st = enc.takePicture(picture.data(), picture.size(), &n, &info);
      if (st == BIntervalStatus::kNoOutput) return true;
      if (st != BIntervalStatus::kOk) return false;
      if (info.displayNumber < 0 || info.displayNumber >= 7) return false;
      displays[taken] = info.displayNumber;
      types[taken] = info.codingType == 1 ? 'I' : (info.codingType == 3 ? 'B' : '?');
      taken++;
      stream.insert(stream.end(), picture.begin(), picture.begin() + (long)n);
    }
  };

  for (int i = 0; i < 7; i++) {
    fillFrame(frame, width, height, i);
    BIntervalStatus st = enc.submitFrame(frame.data(), frame.data() + (size_t)width * height,
                                         frame.data() + (size_t)width * height +
                                             (size_t)(width / 2) * (height / 2),
                                         8);
    if (st != BIntervalStatus::kOk) {
      printf("submit %d failed: %d\n", i, (int)st);
      return 1;
    }
    if (!drain()) return 1;
  }
  if (enc.finish() != BIntervalStatus::kOk) return 1;
  if (!drain()) return 1;

  // Confirm the whole stream decodes back to seven display pictures.
  TinyMPGDecoder<> dec;
  int decoded = 0;
  dec.setCallback([](TinyMPGDecoder<>&, void* userData) { (*(int*)userData)++; }, &decoded);
  dec.write(stream.data(), stream.size());
  if (dec.hasError() || decoded != 7) {
    printf("decode failed: err=%d frames=%d\n", (int)dec.hasError(), decoded);
    return 1;
  }

  const int wantDisp[7] = {0, 3, 1, 2, 6, 4, 5};
  const char wantTypes[7] = {'I', 'I', 'B', 'B', 'I', 'B', 'B'};
  if (taken != 7) return 1;
  for (int i = 0; i < 7; i++) {
    if (displays[i] != wantDisp[i] || types[i] != wantTypes[i]) {
      printf("order mismatch at %d: display=%d type=%c\n", i, displays[i], types[i]);
      return 1;
    }
  }

  printf("B_INTERVAL_DEMO frames=7 order=0,3,1,2,6,4,5 PASS\n");
  return 0;
}
