/*
 * progressive_core.h
 *
 * Shared declarations for the progressive JPEG structured replay harness.
 * The parser, validator, mutator, encoder driver, both decoders and the
 * comparison logic live in progressive_core.cc so that the replay CLI
 * (progressive_replay.cc) and the libFuzzer entry points
 * (progressive_fuzzer.cc) use exactly the same code.
 */

#ifndef PROGRESSIVE_CORE_H
#define PROGRESSIVE_CORE_H

#include <stddef.h>
#include <stdint.h>

#include <string>
#include <utility>
#include <vector>

extern "C" {
#include "jpeglib.h"
}

namespace pjpg {

/* Format version written by the canonical serializer. */
static const unsigned kFormatVersion = 1;

/* Hard limits from the task statement (and reasonable parser limits). */
static const unsigned kMaxImageDim = 64;
static const size_t kMaxScans = 128;
static const size_t kMaxJpegBytes = 1024 * 1024;
static const size_t kMaxSupplyEntries = 20000;
static const unsigned long kMaxSupplyChunk = 1048576;
static const size_t kMaxCommentBytes = 4096;
static const size_t kMaxDescriptionBytes = 8 * 1024 * 1024;
static const long long kMaxSuspensionSteps = 1000000;

struct ScanSpec {
  std::vector<int> comps;       /* 0-based component indexes, strictly rising */
  int Ss = 0;
  int Se = 0;
  int Ah = 0;
  int Al = 0;
};

struct DescriptionSpec {
  unsigned width = 0;
  unsigned height = 0;
  /* Interleaved 8-bit RGB samples, width * height * 3 bytes. */
  std::vector<unsigned char> pixels;
  std::string pixels_hex;       /* canonical lowercase hexadecimal form */
  int quality = 0;
  std::string dct = "int";
  std::vector<std::pair<int, int>> sampling; /* one (h, v) per component */
  int restart = -1;
  std::vector<unsigned long> supply;         /* refill plan, 0 = pause */
  std::vector<unsigned char> comment;        /* optional COM payload */
  std::vector<ScanSpec> scans;

  unsigned long long supply_sum = 0;         /* sum of nonzero entries */
};

struct CoefficientImage;

struct ReplayStats {
  unsigned width = 0;
  unsigned height = 0;
  int num_components = 0;
  size_t scans = 0;
  long long pauses = 0;          /* zero-byte supply plan entries hit */
  long long suspensions = 0;     /* decoder calls that returned JPEG_SUSPENDED */
  long long resumes = 0;
  long long deferred_skips = 0;  /* skip_input_data bytes deferred past buffer */
  long long backtracks = 0;      /* refills that retained rollback bytes */
  long long header_suspensions = 0;
  long long entropy_suspensions = 0;
  long long finish_suspensions = 0;
  long long restart_markers = 0; /* RSTn markers in the encoded JPEG */
  long long multi_block_eob_runs = 0; /* EOBn runs covering >= 2 blocks */
  long long compared_blocks = 0; /* valid DCT blocks compared per component */
  long long rgb_pixels = 0;
  size_t progressive_bytes = 0;
  size_t sequential_bytes = 0;
  size_t supply_entries = 0;
  uint64_t coef_digest = 0;
  uint64_t rgb_digest = 0;
  /* File offsets at which a zero-byte supply entry was consumed, capped for
     reporting.  Lets tests assert that suspensions landed inside marker
     length fields and inside entropy-coded segments. */
  std::vector<size_t> pause_positions;
};

/* Lightweight structural analysis of an encoded JPEG, used by the tests to
   prove that interesting structures (restart markers, multi-block EOB runs)
   really occur in the generated datastreams. */
struct JpegAnalysis {
  bool valid = false;
  size_t size = 0;
  unsigned width = 0, height = 0;
  int num_components = 0;
  unsigned component_ids[4] = { 0, 0, 0, 0 };
  unsigned h_samp[4] = { 0, 0, 0, 0 };
  unsigned v_samp[4] = { 0, 0, 0, 0 };
  size_t restart_markers = 0;
  size_t sos_count = 0;
  std::vector<size_t> length_field_offsets;
  std::vector<size_t> entropy_starts;
  long long multi_block_eob_runs = 0;
  /* Where entropy-coded segments and marker length fields live, so the tests
     can aim suspension at precise byte offsets. */
  std::vector<size_t> entropy_ends;
};

bool analyze_jpeg(const std::vector<unsigned char>& jpeg, JpegAnalysis* out,
                  std::string* error);

/* ---- decoding --------------------------------------------------------- */

struct CoefficientImage {
  int num_components = 0;
  unsigned width = 0, height = 0;
  std::vector<unsigned> width_in_blocks;
  std::vector<unsigned> height_in_blocks;
  /* One entry per component, width*height*64 coefficients in natural order. */
  std::vector<std::vector<JCOEF>> blocks;
};

bool decode_full_memory(const std::vector<unsigned char>& jpeg,
                        CoefficientImage* coefficients,
                        std::vector<unsigned char>* rgb,
                        std::string* error);

/* Decode with a custom suspending source manager configured from the
   description's byte-supply plan.  The decoder is created once and driven
   through header, coefficients, buffered output and finish, refilling from
   the plan between calls.  Fills *coefficients and *rgb.  On a supply-plan
   shortfall, *exhausted is set and an explanatory *error is returned. */
bool decode_with_suspension(const std::vector<unsigned char>& jpeg,
                            const std::vector<unsigned long>& plan,
                            CoefficientImage* coefficients,
                            std::vector<unsigned char>* rgb,
                            ReplayStats* stats, bool* exhausted,
                            std::string* error);

struct Divergence {
  bool found = false;
  std::string text;              /* first divergence, fully located */
};

struct ReplayOptions {
  /* When false, encoding or decode failures are reported as errors instead of
     writing artefacts (mutator/fuzzer callers use this). */
  bool save_failures = true;
  std::string failure_dir;       /* empty => .progressive-failures */
  std::string failure_tag;       /* e.g. "replay", "mutate", "selftest" */
  bool have_mutation_seed = false;
  uint64_t mutation_seed = 0;
  std::string source_text;       /* description before mutation, if any */
};

/* ---- parsing / validation -------------------------------------------- */

bool parse_description(const std::string& text, DescriptionSpec* spec,
                       std::string* error);
std::string serialize_description(const DescriptionSpec& spec);

/* Structural validation plus progressive scan-script validation.  The
   script check maintains the predecessor bit plane (last Al) of every
   coefficient of every component.  It never touches the encoder. */
bool validate_description(const std::string& text, std::string* error);
/* Like validate_description, but also requires the text to be the exact
   canonical serialisation, so a hand-edited or concatenated file that would
   be silently normalised is rejected instead. */
bool validate_description_text(const std::string& text, std::string* error);
bool validate_spec(const DescriptionSpec& spec, std::string* error);

/* ---- encoding --------------------------------------------------------- */

/* Encode with the script in spec.scans. */
bool encode_progressive(const DescriptionSpec& spec,
                        std::vector<unsigned char>* jpeg, std::string* error);
/* Encode the same image/parameters as a single-scan sequential JPEG. */
bool encode_sequential(const DescriptionSpec& spec,
                       std::vector<unsigned char>* jpeg, std::string* error);

/* ---- mutation / generation ------------------------------------------- */

/* Deterministically edit one or more scan entries of `input`.  The image,
   quality, DCT method, sampling, restart interval, comment and supply plan
   are preserved.  Scans that are not selected by the mutation keep their
   exact contents. */
bool mutate_description(const std::string& input, uint64_t seed,
                        std::string* output, std::string* error);

/* Generate `count` complete, replayable descriptions. */
bool generate_descriptions(uint64_t seed, unsigned count,
                           std::vector<std::string>* out, std::string* error);

/* ---- replay ----------------------------------------------------------- */

/* Encode the description, decode it with an in-memory source and with a
   suspending source manager, cross-check the quantized coefficients against
   a sequential JPEG of the same image, and compare final RGB output.
   Returns false on a harness/decoder error (error set) or on a real
   divergence (div->found set). */
bool replay_description(const std::string& text, const ReplayOptions& options,
                        ReplayStats* stats, std::string* error,
                        Divergence* div,
                        bool* description_error = NULL);

/* Persist the failing description, its source description, the mutation
   seed and the first divergence in `dir`.  Returns the case path. */
std::string save_failure_artifacts(const std::string& dir,
                                   const std::string& tag,
                                   const std::string& failing_text,
                                   const ReplayOptions& options,
                                   const std::string& first_divergence,
                                   std::string* error);

/* ---- tests ------------------------------------------------------------ */

/* Runs the tests from task_tests/progressive_test.cc.  Returns 0 on
   success.  `summary` receives a one-line report including the number of
   scans, pauses and compared blocks exercised. */
int run_self_test(std::string* summary);

} /* namespace pjpg */

#endif /* PROGRESSIVE_CORE_H */
