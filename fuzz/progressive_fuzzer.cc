/*
 * progressive_fuzzer.cc
 *
 * libFuzzer entry points for the progressive JPEG replay harness.
 *
 * LLVMFuzzerTestOneInput treats its input as a description in the versioned
 * text format.  Malformed descriptions are ignored (they are a parser
 * concern, not a decoder concern); a legal description is encoded and
 * replayed exactly like `progressive_replay --replay`, and a real divergence
 * aborts the process so the fuzzer records a crash.  For libFuzzer input the
 * canonical-form requirement is waived: the bytes are parsed and validated
 * but not required to equal the canonical serialisation, so the fuzzer can
 * still explore descriptions that were assembled byte by byte.
 *
 * LLVMFuzzerCustomMutator edits the supplied description with the shared
 * deterministic mutator.  It preserves the image identity and every scan the
 * edit does not select, and returns 0 when the result cannot fit in MaxSize.
 */

#include "progressive_core.h"

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
  if (data == NULL || size == 0) return 0;
  std::string text(reinterpret_cast<const char*>(data), size);

  /* libFuzzer feeds arbitrary bytes, so a non-canonical-but-parseable
     description is normalised first.  Anything the parser or validator
     rejects is a format problem and is ignored. */
  std::string error;
  pjpg::DescriptionSpec spec;
  if (!pjpg::parse_description(text, &spec, &error)) return 0;
  if (!pjpg::validate_spec(spec, &error)) return 0;
  std::string canonical = pjpg::serialize_description(spec);

  pjpg::ReplayOptions options;
  options.save_failures = false;
  options.mutation_seed = 0;
  pjpg::ReplayStats stats;
  pjpg::Divergence div;
  bool description_error = false;
  if (!pjpg::replay_description(canonical, options, &stats, &error, &div,
                                &description_error)) {
    /* Any failure that the replay driver classifies as a description
       problem (including an encoded image over the size budget) is just an
       uninteresting input.  Anything else is a genuine harness error. */
    if (description_error) return 0;
    fprintf(stderr, "progressive_fuzzer: replay error: %s\n", error.c_str());
    abort();
  }
  if (div.found) {
    fprintf(stderr, "progressive_fuzzer: divergence: %s\n", div.text.c_str());
    abort();
  }
  return 0;
}

extern "C" size_t LLVMFuzzerCustomMutator(uint8_t* data, size_t size,
                                          size_t max_size,
                                          unsigned int seed) {
  std::string input(reinterpret_cast<const char*>(data), size);
  std::string output, error;
  if (!pjpg::mutate_description(input, seed, &output, &error)) return 0;
  if (output.size() > max_size) return 0;
  memcpy(data, output.data(), output.size());
  return output.size();
}
