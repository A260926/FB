// libFuzzer entry point for the MQTT5 property decoding path. Shares its
// whole check core with the "fuzz" group of test/mqtt_property_contract.c
// via test/mqtt_property_model.h. The input only maps to a local buffer of
// at most 4096 bytes, a bounded property sequence, and bounded length
// perturbations: no network, no files.
//
// Build with libFuzzer:
//   cc -std=c99 -g -fsanitize=fuzzer,address,undefined -I. \
//      mongoose.c test/mqtt_property_fuzz.c -o mqtt_property_fuzz
// or standalone (runs the fixed seed corpus and exits):
//   cc -std=c99 -g -fsanitize=address,undefined -I. -DMPM_FUZZ_STANDALONE \
//      mongoose.c test/mqtt_property_fuzz.c -o mqtt_property_fuzz
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "mqtt_property_model.h"

#ifdef __cplusplus
extern "C" int LLVMFuzzerTestOneInput(const uint8_t *, size_t);
#endif

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  uint64_t seed = 0xcbf29ce484222325ULL;
  size_t i, n = size > MPM_BUF_MAX ? MPM_BUF_MAX : size;
  struct mpm_vec v;

  for (i = 0; i < size; i++) {
    seed ^= data[i];
    seed *= 0x100000001b3ULL;
  }
  mpm_gen(seed, &v);
  if (mpm_check_vec(&v, seed) != 0) abort();
  if (mpm_check_raw(data, n) != 0) abort();
  return 0;
}

#ifdef MPM_FUZZ_STANDALONE
int main(void) {
  uint64_t seed;
  for (seed = 0; seed < 256; seed++) {
    struct mpm_vec v;
    mpm_gen(seed, &v);
    if (mpm_check_vec(&v, seed) != 0) {
      fprintf(stderr, "standalone failure at seed %llu\n",
              (unsigned long long) seed);
      return 1;
    }
  }
  printf("standalone fuzz core OK, 256 seeds\n");
  return 0;
}
#endif
