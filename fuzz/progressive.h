/*
 * progressive.h - Shared definitions for the structured progressive-JPEG
 * replay/fuzzing harness.
 *
 * The harness drives the real libjpeg-turbo encode/decode paths with
 * human-readable, versioned scan descriptions (see progressive_format.md).
 * Parsing, mutation, validation and comparison logic live in these modules so
 * that the replay CLI (progressive_replay.cc) and the libFuzzer entry point
 * (progressive_fuzzer.cc) exercise exactly the same code.
 */

#ifndef PROGRESSIVE_H
#define PROGRESSIVE_H

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace progressive {

/* Hard limits imposed by the task specification. */
constexpr int kMinDimension = 1;
constexpr int kMaxDimension = 64;
constexpr int kMaxScans = 128;
constexpr int kMaxComponents = 3;       /* fixed 8-bit RGB/YCoCg-style pipeline */
constexpr int kCoefCount = 64;          /* DCTSIZE2 */
constexpr unsigned long kMaxJpegBytes = 1uL << 20;  /* 1 MiB */
constexpr int kMaxAdvanceSteps = 1000000;
constexpr int kFormatVersion = 1;
constexpr int kMaxSampFactor = 4;
constexpr int kMaxAhAl = 10;

/* One entry of the byte supply plan: feed "feed_bytes" bytes of JPEG data,
 * then refuse "suspend_cycles" consecutive fill requests (zero-byte resumes,
 * i.e. repeated JPEG_SUSPENDED returns) before feeding again.
 * feed_bytes may be 0, which models a zero-byte suspension. */
struct SupplyPhase {
  size_t feed_bytes = 0;
  int suspend_cycles = 0;
};

struct ScanSpec {
  std::vector<int> components;          /* component indices, SOF order */
  int ss = 0;
  int se = 63;
  int ah = 0;
  int al = 0;

  bool operator==(const ScanSpec &o) const
  {
    return components == o.components && ss == o.ss && se == o.se &&
           ah == o.ah && al == o.al;
  }
  bool operator!=(const ScanSpec &o) const { return !(*this == o); }
};

struct CaseDescription {
  int version = kFormatVersion;
  int width = 0;
  int height = 0;
  uint64_t image_seed = 0;              /* deterministic RGB image identity */
  int sampling[6] = { 2, 2, 1, 1 };     /* h0 v0 h1 v1 h2 v2 (filled below) */
  unsigned int restart_interval = 0;    /* MCUs per restart, 0 = disabled */
  int quality = 90;
  std::vector<SupplyPhase> supply;
  std::vector<ScanSpec> scans;
  uint64_t mutation_seed = 0;           /* 0 for freshly generated cases */
  bool valid = false;
};

/* Deterministic PRNG (splitmix64) so every generated/mutated artifact is
 * reproducible from its recorded seed. */
class Rng {
public:
  explicit Rng(uint64_t seed) : state_(seed) {}

  uint64_t next_u64()
  {
    uint64_t z = (state_ += 0x9e3779b97f4a7c15ULL);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
  }

  uint32_t next_u32() { return (uint32_t)(next_u64() >> 32); }

  int bounded(int n)                    /* uniform value in [0, n-1], n > 0 */
  {
    return n <= 0 ? 0 : (int)(next_u64() % (uint64_t)n);
  }

private:
  uint64_t state_;
};

/* Text format parser/serializer.  Parse failures fill "error" with a human
 * readable reason and return false; they never throw. */
bool parse_description(const std::string &text, CaseDescription &desc,
                       std::string &error);
std::string serialize_description(const CaseDescription &desc);

/* Structural validation, mirroring jcmaster.c validate_script() but run
 * before any JPEG object is created.  Maintains the predecessor bit plane
 * (last Al) for every component/coefficient.  On failure "reason" explains
 * the rejecting scan and rule. */
bool validate_description(const CaseDescription &desc, std::string &reason);

/* Replay-result status codes. */
enum class Status {
  OK,                    /* all decoders agree; CONSISTENT */
  FORMAT_ERROR,          /* description illegal; rejected before encoding */
  SUPPLY_EXHAUSTED,      /* supply plan ran out before the image completed */
  ADVANCE_LIMIT,         /* too many suspension/feed advances */
  JPEG_ERROR,            /* libjpeg-turbo reported a fatal error */
  DIVERGENCE,            /* real decoder disagreement */
  SIZE_LIMIT             /* encoded JPEG exceeds 1 MiB */
};

struct ReplayReport {
  Status status = Status::OK;
  std::string message;                  /* reason / divergence location */
  int scan_count = 0;
  int suspension_count = 0;             /* JPEG_SUSPENDED returns observed */
  int skip_calls = 0;                   /* skip_input_data invocations */
  int deferred_skips = 0;               /* skips spanning a suspension */
  long long blocks_compared = 0;
  long long pixels_compared = 0;
  size_t jpeg_size = 0;
  bool marker_pause = false;            /* paused at a marker byte */
  bool entropy_pause = false;           /* paused inside entropy data */
  std::vector<size_t> suspend_offsets;  /* JPEG offsets of each suspension */
};

/* Build the deterministic 8-bit RGB image (width*height*3, R,G,B row order)
 * identified by desc.image_seed.  The image identity never changes under
 * mutation. */
std::vector<uint8_t> make_image(const CaseDescription &desc);

/* Full pipeline: encode the described progressive JPEG with the production
 * compressor, decode it through (1) an in-memory source and (2) the custom
 * suspending source manager, cross-check every valid DCT block, image
 * dimensions and final RGB output, and compare quantized coefficients
 * against a sequential re-encode of the same image. */
ReplayReport run_case(const CaseDescription &desc);

/* Convenience wrapper used by the CLI and tests. */
Status replay_text(const std::string &text, ReplayReport &report,
                   CaseDescription *parsed_out = NULL);

/* Structured mutation: edits the given description in place, preserving the
 * image identity and every unselected scan.  Deterministic via seed.  Only
 * mutations that remain structurally legal are returned; retries internally
 * and reports failure (false) if no legal edit exists. */
bool mutate_description(CaseDescription &desc, uint64_t seed,
                        std::string &reason);

/* Build a supply plan against an actual encoded JPEG byte stream, with
 * pauses in marker lengths, entropy segments, at restart markers and
 * zero-byte / repeated-suspension cases. */
std::vector<SupplyPhase> build_supply_plan(const std::vector<uint8_t> &jpeg,
                                           uint64_t seed);

/* Encode the description once and replace its supply plan with a
 * deterministic, replayable plan derived from the description's identity.
 * Used by --generate, --mutate and the custom fuzzer mutator so every
 * serialized file is directly replayable.  Returns false (and a reason) if
 * the description cannot be encoded. */
bool materialize_supply(CaseDescription &desc, std::string &reason);

/* Encode exactly the JPEG byte stream (progressive when desc uses a script)
 * without running any decoder.  Exposed for tests that inspect markers. */
bool encode_description_jpeg(const CaseDescription &desc, bool progressive,
                             std::vector<uint8_t> &jpeg,
                             std::string &reason);

/* Test seams: synthesize a one-block coefficient image and a one-pixel RGB
 * image, inject a single mismatch, and return the formatted first-divergence
 * location string produced by the real comparison routines.  Used to verify
 * the component/block/coefficient and pixel/channel reporting format without
 * needing a genuine libjpeg bug. */
std::string test_coef_divergence_location();
std::string test_pixel_divergence_location();

/* Generate a legal, replayable description from a master seed and an index.
 * The index is mixed into the seed so a --generate run yields distinct but
 * individually reproducible files. */
CaseDescription generate_description(uint64_t master_seed, int index);

const char *status_string(Status st);

}  /* namespace progressive */

#endif  /* PROGRESSIVE_H */
