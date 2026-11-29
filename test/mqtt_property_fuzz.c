/*
 * Fuzzer entry points for the bounds-checked MQTT5 property decoder.
 *
 * The checking core (independent model, encoder, bounded perturbations and
 * all field comparisons) lives in mqtt_property_fuzz.h and is shared with the
 * "fuzz" group of test/mqtt_property_contract.c. This translation unit only
 * maps an input into the bounded local buffer and drives that core, so it
 * performs no networking and reads no files.
 */
#include "mqtt_property_fuzz.h"

/* Derive a deterministic seed from the (already bounded) input bytes. */
static uint32_t mf_seed_from(const uint8_t *data, size_t size) {
  uint32_t seed = 2166136261u;
  size_t i;
  for (i = 0; i < size; i++) {
    seed ^= data[i];
    seed *= 16777619u;
  }
  if (size == 0) seed = 0x12345678u;
  /* Fold the length in so same-prefix inputs of different sizes differ. */
  seed ^= (uint32_t) size;
  return seed;
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  uint8_t local[MF_MAX_BUF];
  struct mqtt_fuzz_stats st;
  size_t n = size > MF_MAX_BUF ? MF_MAX_BUF : size;
  uint32_t seed;

  /* Map the input into a bounded local buffer; no network or file access. */
  memset(local, 0, sizeof(local));
  if (data != NULL && n) memcpy(local, data, n);
  seed = mf_seed_from(local, n);

  memset(&st, 0, sizeof(st));
  mqtt_fuzz_run_seed(seed, &st);
  if (st.failed) {
    size_t i;
    fprintf(stderr, "mqtt fuzz mismatch seed=%u index=%zu bytes=", st.seed,
            st.byte_index);
    for (i = 0; i < st.snippet_len; i++) fprintf(stderr, "%02x", st.snippet[i]);
    fputc('\n', stderr);
    abort();
  }
  return 0;
}

#ifdef MQTT_FUZZ_MAIN
/* Standalone driver: runs the fixed seed corpus without libFuzzer. */
int main(void) {
  struct mqtt_fuzz_stats st;
  uint32_t seed, i;
  memset(&st, 0, sizeof(st));
  for (i = 0; i < MQTT_FUZZ_SEEDS; i++) {
    seed = 0x9E3779B9u * (uint32_t) (i + 1u) + 0x85EBCA77u;
    mqtt_fuzz_run_seed(seed, &st);
    if (st.failed) {
      size_t j;
      fprintf(stderr, "mqtt fuzz mismatch seed=%u index=%zu bytes=", st.seed,
              st.byte_index);
      for (j = 0; j < st.snippet_len; j++)
        fprintf(stderr, "%02x", st.snippet[j]);
      fputc('\n', stderr);
      return 1;
    }
  }
  printf("MQTT_FUZZ inputs=%zu checks=%zu\n", st.inputs, st.checks);
  return st.inputs == 0;
}
#endif
