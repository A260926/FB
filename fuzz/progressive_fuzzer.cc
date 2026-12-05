/*
 * progressive_fuzzer.cc - libFuzzer entry point for structured progressive
 * JPEG fuzzing.
 *
 * Both the test function and the custom mutator speak the same versioned
 * text description as the replay CLI (see progressive_format.md) and call
 * into the shared parser, structured mutator and comparison engine.  This is
 * not random-bytes fuzzing: the mutator edits legal descriptions while
 * preserving image identity and unselected scans.
 *
 * Malformed descriptions are ignored.  A genuine decoder divergence aborts,
 * which fails the fuzzing run.  Mutation results that do not fit MaxSize
 * return 0.
 */

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "progressive.h"

using namespace progressive;

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
  std::string text((const char *)data, size);
  CaseDescription desc;
  std::string error;
  if (!parse_description(text, desc, error))
    return 0;                     /* format errors are ignored */

  ReplayReport report = run_case(desc);
  if (report.status == Status::DIVERGENCE) {
    /* Real disagreement between the two decoders, the sequential cross-check
     * or their output dimensions/pixels: surface it as a fuzzing failure. */
    fprintf(stderr, "PROGRESSIVE DIVERGENCE: %s\n", report.message.c_str());
    abort();
  }
  return 0;
}

extern "C" size_t LLVMFuzzerCustomMutator(uint8_t *data, size_t size,
                                          size_t max_size, unsigned int seed)
{
  std::string text((const char *)data, size);
  CaseDescription desc;
  std::string error;

  if (!parse_description(text, desc, error)) {
    /* Bootstrap an empty/garbage corpus with a fresh legal description. */
    desc = generate_description((uint64_t)seed ^ 0x5eed5eedULL,
                                (int)(seed & 0xffff));
  } else {
    std::string reason;
    if (!mutate_description(desc, (uint64_t)seed * 0x9e3779b97f4a7c15ULL + 1,
                            reason))
      return 0;
  }

  std::string reason;
  if (!materialize_supply(desc, reason))
    return 0;

  std::string out = serialize_description(desc);
  if (out.size() > max_size)
    return 0;                     /* result does not fit: reject mutation */
  memcpy(data, out.data(), out.size());
  return out.size();
}
