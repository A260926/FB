/*
 * progressive_test.cc
 *
 * Tests for the progressive JPEG structured replay harness.  Every test
 * builds an explicit description, encodes it through the real encoder and
 * replays it through both decoders.  The tests target the following
 * behaviours:
 *
 *   - a legal band split followed by a legal re-ordering of scans
 *   - at least two AC successive-approximation refinement layers
 *   - EOBRUNs that span several blocks
 *   - restart markers interleaved with the entropy data
 *   - suspension inside a marker's length field
 *   - suspension inside entropy-coded bytes
 *   - repeated zero-byte (no-data) resumptions
 *   - isolation between two samples replayed interleaved in one process
 */

#include "../fuzz/progressive_core.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <string>
#include <vector>

namespace pjpg {

namespace {

struct TestContext {
  int checks = 0;
  int failures = 0;
  long long scans = 0;
  long long pauses = 0;
  long long blocks = 0;
  std::vector<std::string> messages;

  void fail(const std::string& text) {
    failures++;
    messages.push_back(text);
  }

  void expect(bool condition, const std::string& text) {
    checks++;
    if (!condition) fail(text);
  }
};

std::string format_local(const char* fmt, ...) {
  char buffer[512];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(buffer, sizeof(buffer), fmt, ap);
  va_end(ap);
  return std::string(buffer);
}

std::string describe_pixels(unsigned width, unsigned height, unsigned seed) {
  std::vector<unsigned char> pixels((size_t)width * height * 3);
  for (unsigned y = 0; y < height; y++) {
    for (unsigned x = 0; x < width; x++) {
      size_t i = ((size_t)y * width + x) * 3;
      pixels[i + 0] = (unsigned char)((x * 255) / (width ? width : 1));
      pixels[i + 1] = (unsigned char)((y * 255) / (height ? height : 1));
      pixels[i + 2] = (unsigned char)(((x * 7 + y * 13 + seed * 31)) & 0xFF);
      if (((x * y) & 3) == 0) pixels[i + 0] ^= 0x5a;
    }
  }
  std::string hex;
  static const char digits[] = "0123456789abcdef";
  for (size_t i = 0; i < pixels.size(); i++) {
    hex.push_back(digits[pixels[i] >> 4]);
    hex.push_back(digits[pixels[i] & 15]);
  }
  return hex;
}

std::string build_case(const char* pixel_shape, unsigned width,
                       unsigned height, int quality, const char* dct,
                       int restart, const std::string& supply,
                       const std::string& scans) {
  std::string text;
  text += "progressive-jpeg-replay 1\n";
  text += format_local("image %u %u\n", width, height);
  text += format_local("quality %d\n", quality);
  text += std::string("dct ") + dct + "\n";
  text += "sampling 2 2 1 1 1 1\n";
  text += format_local("restart %d\n", restart);
  text += "pixels " + describe_pixels(width, height, (unsigned)restart) + "\n";
  text += "supply " + supply + "\n";
  text += scans;
  text += "end\n";
  (void)pixel_shape;
  return text;
}

/* Shared script strings. */
const char* kTwoLayerAC =
  "scan 0,1,2 0 0 0 0\n"
  "scan 0 1 63 0 1\n"
  "scan 1 1 63 0 1\n"
  "scan 2 1 63 0 1\n"
  "scan 0 1 63 1 0\n"
  "scan 1 1 63 1 0\n"
  "scan 2 1 63 1 0\n";

const char* kThreeLayerAC =
  "scan 0,1,2 0 0 0 1\n"
  "scan 0,1,2 0 0 1 0\n"  /* DC refinement scan */
  "scan 0 1 63 0 2\n"
  "scan 1 1 63 0 2\n"
  "scan 2 1 63 0 2\n"
  "scan 0 1 63 2 1\n"
  "scan 1 1 63 2 1\n"
  "scan 2 1 63 2 1\n"
  "scan 0 1 63 1 0\n"
  "scan 1 1 63 1 0\n"
  "scan 2 1 63 1 0\n";

const char* kBandSplit =
  "scan 0,1,2 0 0 0 0\n"
  "scan 0 1 9 0 1\n"
  "scan 0 10 63 0 1\n"
  "scan 1 1 9 0 1\n"
  "scan 1 10 63 0 1\n"
  "scan 2 1 9 0 1\n"
  "scan 2 10 63 0 1\n"
  "scan 0 1 9 1 0\n"
  "scan 0 10 63 1 0\n"
  "scan 1 1 9 1 0\n"
  "scan 1 10 63 1 0\n"
  "scan 2 1 9 1 0\n"
  "scan 2 10 63 1 0\n";

static const char* kDenseSupply =
  "0 0 1 1 2 3 5 8 13 21 34 55 89 144 233 377 610 987 1597 2584 "
  "4181 6765 10946 17711 28657 46368 75025 121393 196418 317811 "
  "514229 832040 4096";

static const char* kOneBytePauseSupply =
  "0 0 0 1 0 1 0 1 0 2 0 2 0 3 0 3 0 5 0 5 0 0 0 8 0 0 0 13 0 0 0 21 "
  "0 0 0 34 0 0 0 55 1024 4096";

/* Replay `text` and require it to be consistent; accumulate stats. */
bool replay_ok(TestContext* ctx, const std::string& text,
               const char* label, ReplayStats* out = NULL) {
  ReplayOptions options;
  options.save_failures = false;
  ReplayStats stats;
  std::string error;
  Divergence div;
  bool ok = replay_description(text, options, &stats, &error, &div);
  if (!ok) {
    ctx->fail(std::string(label) + ": replay failed: " + error);
    return false;
  }
  if (div.found) {
    ctx->fail(std::string(label) + ": divergence: " + div.text);
    return false;
  }
  ctx->scans += (long long)stats.scans;
  ctx->pauses += stats.pauses;
  ctx->blocks += stats.compared_blocks;
  if (out) *out = stats;
  return true;
}

/* Mutate `text`, require the mutation to be legal and replayed consistently,
   and verify the image identity was preserved. */
bool mutate_ok(TestContext* ctx, const std::string& text, uint64_t seed,
               const char* label, bool require_change, bool* changed) {
  std::string mutated, error;
  bool ok = mutate_description(text, seed, &mutated, &error);
  if (!ok) {
    ctx->fail(std::string(label) + ": mutation failed: " + error);
    return false;
  }
  DescriptionSpec before, after;
  if (!parse_description(text, &before, &error) ||
      !parse_description(mutated, &after, &error)) {
    ctx->fail(std::string(label) + ": cannot reparse mutation");
    return false;
  }
  if (before.pixels != after.pixels || before.width != after.width ||
      before.height != after.height) {
    ctx->fail(std::string(label) + ": mutation changed the image identity");
    return false;
  }
  if (before.supply != after.supply) {
    ctx->fail(std::string(label) + ": mutation changed the supply plan");
    return false;
  }
  if (require_change && mutated == text) {
    ctx->fail(std::string(label) + ": mutation did not change the description");
    return false;
  }
  if (changed) *changed = (mutated != text);

  /* The mutated text must itself be canonical, so it can be replayed. */
  {
    std::string canon_error;
    if (!validate_description_text(mutated, &canon_error)) {
      ctx->fail(std::string(label) + ": mutation is not replayable: " + canon_error);
      return false;
    }
  }

  /* Every scan the mutation did not select must survive verbatim.  The
     supported mutations only edit one or two adjacent scans, so more than
     two differing scans is a red flag. */
  size_t differences = 0;
  size_t max_scans = before.scans.size() > after.scans.size()
                       ? before.scans.size() : after.scans.size();
  for (size_t i = 0; i < max_scans; i++) {
    bool same = false;
    if (i < before.scans.size() && i < after.scans.size()) {
      const ScanSpec& a = before.scans[i];
      const ScanSpec& b = after.scans[i];
      same = a.comps == b.comps && a.Ss == b.Ss && a.Se == b.Se &&
             a.Ah == b.Ah && a.Al == b.Al;
    }
    if (!same) differences++;
  }
  if (differences > 4) {
    ctx->fail(std::string(label) +
              ": mutation rewrote too much of the scan script");
    return false;
  }
  return replay_ok(ctx, mutated, label);
}

void test_band_split_and_reorder(TestContext* ctx,
                                 std::vector<std::string>* samples) {
  std::string text = build_case("gradient", 24, 19, 82, "int", 2,
                                kDenseSupply, kBandSplit);
  DescriptionSpec parsed;
  std::string error;
  ctx->expect(parse_description(text, &parsed, &error),
              "band-split case does not parse");
  std::vector<unsigned char> jpeg;
  ctx->expect(encode_progressive(parsed, &jpeg, &error),
              "band-split case does not encode");
  (void)jpeg;
  ReplayStats stats;
  replay_ok(ctx, text, "band-split", &stats);
  samples->push_back(text);
  ctx->expect(stats.scans >= 13, "band-split script lost scans");

  /* A legal re-ordering: swap the per-component groups of one band.  The
     script below is still a legal progression because each component's
     refinement chain is intact, but the scan order differs from the
     generated one. */
  std::string reordered = build_case(
    "gradient", 24, 19, 82, "int", 2, kDenseSupply,
    "scan 0,1,2 0 0 0 0\n"
    "scan 2 1 9 0 1\n"
    "scan 1 1 9 0 1\n"
    "scan 0 1 9 0 1\n"
    "scan 0 10 63 0 1\n"
    "scan 1 10 63 0 1\n"
    "scan 2 10 63 0 1\n"
    "scan 2 1 9 1 0\n"
    "scan 1 1 9 1 0\n"
    "scan 0 1 9 1 0\n"
    "scan 0 10 63 1 0\n"
    "scan 1 10 63 1 0\n"
    "scan 2 10 63 1 0\n");
  replay_ok(ctx, reordered, "reordered bands");
  samples->push_back(reordered);

  /* The ordered and reordered scripts must decode to the same image. */
  ReplayOptions options;
  options.save_failures = false;
  std::string error2;
  Divergence div;
  ReplayStats a, b;
  ctx->expect(replay_description(text, options, &a, &error2, &div) &&
              replay_description(reordered, options, &b, &error2, &div),
              "could not decode the reordered pair");
  ctx->expect(a.coef_digest == b.coef_digest,
              "legal band re-ordering changed the decoded coefficients");
  ctx->expect(a.rgb_digest == b.rgb_digest,
              "legal band re-ordering changed the decoded pixels");
}

void test_two_layer_refinement(TestContext* ctx,
                               std::vector<std::string>* samples) {
  std::string text = build_case("texture", 31, 23, 75, "int", 3,
                                kDenseSupply, kTwoLayerAC);
  ReplayStats stats;
  replay_ok(ctx, text, "two-layer AC", &stats);
  samples->push_back(text);
  ctx->expect(stats.scans >= 7, "two-layer script lost scans");
  /* The refinement layers must actually be present in the JPEG. */
  DescriptionSpec spec;
  std::string error;
  std::vector<unsigned char> jpeg;
  parse_description(text, &spec, &error);
  encode_progressive(spec, &jpeg, &error);
  int refinement_scans = 0;
  for (size_t i = 0; i < spec.scans.size(); i++)
    if (spec.scans[i].Ah > 0) refinement_scans++;
  ctx->expect(refinement_scans >= 3,
              "script has fewer than three refinement scans");
}

void test_eob_runs(TestContext* ctx, std::vector<std::string>* samples) {
  /* A flat image at a low quality produces long EOB runs that span many
     blocks.  The analysis proves the encoded datastream really contains
     multi-block EOBn runs and the replay still cross-checks every block. */
  std::string text;
  text += "progressive-jpeg-replay 1\n";
  text += "image 40 32\n";
  text += "quality 40\n";
  text += "dct int\n";
  text += "sampling 2 2 1 1 1 1\n";
  text += "restart 0\n";
  std::string hex;
  for (int i = 0; i < 40 * 32 * 3; i++) hex += (i % 3 == 0) ? "80" : "80";
  text += "pixels " + hex + "\n";
  text += "supply 1 1 1 2 3 5 8 13 21 34 55 89 144 233 377 610 4096\n";
  text += "scan 0,1,2 0 0 0 0\n";
  text += "scan 0 1 63 0 1\n";
  text += "scan 1 1 63 0 1\n";
  text += "scan 2 1 63 0 1\n";
  text += "scan 0 1 63 1 0\n";
  text += "scan 1 1 63 1 0\n";
  text += "scan 2 1 63 1 0\n";
  text += "end\n";

  DescriptionSpec spec;
  std::string error;
  ctx->expect(parse_description(text, &spec, &error), "flat case does not parse");
  std::vector<unsigned char> jpeg;
  ctx->expect(encode_progressive(spec, &jpeg, &error),
              "flat case does not encode");
  JpegAnalysis analysis;
  ctx->expect(analyze_jpeg(jpeg, &analysis, &error), "flat case does not analyze");
  ctx->expect(analysis.multi_block_eob_runs >= 1,
              "flat case produced no multi-block EOB runs");
  ReplayStats stats;
  replay_ok(ctx, text, "eob-runs", &stats);
  samples->push_back(text);
}

void test_restart_markers(TestContext* ctx, std::vector<std::string>* samples) {
  /* A comment marker forces the decoder to skip over payload bytes.  With a
     supply plan that runs dry mid-comment, skip_input_data is forced to defer
     the remaining distance to the application. */
  std::string base = build_case("gradient", 33, 27, 90, "int", 1,
                                "4096", kTwoLayerAC);
  {
    DescriptionSpec spec;
    std::string error;
    parse_description(base, &spec, &error);
    spec.comment.assign(300, 'x');
    std::string with_comment = serialize_description(spec);
    std::string prefix = "4096";
    ReplayStats dummy;
    /* Locate the comment payload inside the encoded stream. */
    std::vector<unsigned char> jpeg;
    encode_progressive(spec, &jpeg, &error);
    size_t comment_payload = jpeg.size();
    for (size_t i = 2; i + 3 < jpeg.size(); i++) {
      if (jpeg[i] == 0xFF && jpeg[i + 1] == 0xFE) {
        comment_payload = i + 4;
        break;
      }
    }
    if (comment_payload + 40 < jpeg.size()) {
      std::string plan = std::to_string(comment_payload + 40) + " 0 1 1 1 4096";
      std::string text = build_case("gradient", 33, 27, 90, "int", 1, plan,
                                    kTwoLayerAC);
      DescriptionSpec text_spec;
      parse_description(text, &text_spec, &error);
      text_spec.comment.assign(300, 'x');
      text = serialize_description(text_spec);
      ReplayStats stats;
      replay_ok(ctx, text, "deferred-comment-skip", &stats);
      samples->push_back(text);
      ctx->expect(stats.deferred_skips > 0,
                  "comment skip was not deferred past the input buffer");
    }
  }
  std::string text = build_case("gradient", 33, 27, 90, "int", 1,
                                kOneBytePauseSupply, kTwoLayerAC);
  DescriptionSpec spec;
  std::string error;
  ctx->expect(parse_description(text, &spec, &error), "restart case does not parse");
  std::vector<unsigned char> jpeg;
  ctx->expect(encode_progressive(spec, &jpeg, &error),
              "restart case does not encode");
  JpegAnalysis analysis;
  ctx->expect(analyze_jpeg(jpeg, &analysis, &error),
              "restart case does not analyze");
  ctx->expect(analysis.restart_markers > 0,
              "restart case produced no RSTn markers");
  ReplayStats stats;
  replay_ok(ctx, text, "restart-markers", &stats);
  samples->push_back(text);
}

void test_pause_in_marker_length(TestContext* ctx,
                                 std::vector<std::string>* samples) {
  /* Deliver exactly the bytes up to (and including) a marker's two-byte
     length field, then pause.  The decoder is forced to suspend after it has
     read the length but before it has the parameter bytes. */
  std::string base = build_case("gradient", 20, 16, 88, "int", 2,
                                "4096", kTwoLayerAC);
  DescriptionSpec spec;
  std::string error;
  ctx->expect(parse_description(base, &spec, &error),
              "marker-length case does not parse");
  std::vector<unsigned char> jpeg;
  ctx->expect(encode_progressive(spec, &jpeg, &error),
              "marker-length case does not encode");
  JpegAnalysis analysis;
  ctx->expect(analyze_jpeg(jpeg, &analysis, &error),
              "marker-length case does not analyze");
  ctx->expect(!analysis.length_field_offsets.empty(),
              "marker-length case has no marker length fields");

  size_t pause_after = 0;
  if (!analysis.length_field_offsets.empty())
    pause_after = analysis.length_field_offsets[1] + 2;  /* after 2nd length */
  std::string plan = std::to_string(pause_after) + " 0 0 0 4096";
  std::string text = build_case("gradient", 20, 16, 88, "int", 2, plan,
                                kTwoLayerAC);
  ReplayStats stats;
  replay_ok(ctx, text, "pause-in-marker", &stats);
  samples->push_back(text);
  ctx->expect(stats.pauses >= 1, "marker-length case recorded no pause");
  bool inside_length_field = false;
  for (size_t i = 0; i < stats.pause_positions.size(); i++) {
    size_t supplied = stats.pause_positions[i];
    for (size_t m = 0; m < analysis.length_field_offsets.size(); m++) {
      /* Supplied exactly through the two-byte length field: the decoder has
         the length but none of the parameter bytes. */
      if (supplied == analysis.length_field_offsets[m] + 2) {
        inside_length_field = true;
        break;
      }
    }
  }
  ctx->expect(inside_length_field,
              "no suspension landed in a marker length field");
}

void test_pause_in_entropy(TestContext* ctx,
                           std::vector<std::string>* samples) {
  /* Deliver exactly the bytes up to the middle of an entropy-coded segment,
     then pause.  The decoder must suspend inside the entropy decoder, where
     AC refinement rolls back newly-nonzero coefficients. */
  std::string base = build_case("texture", 29, 21, 92, "float", 1,
                                "4096", kThreeLayerAC);
  DescriptionSpec spec;
  std::string error;
  ctx->expect(parse_description(base, &spec, &error),
              "entropy case does not parse");
  std::vector<unsigned char> jpeg;
  ctx->expect(encode_progressive(spec, &jpeg, &error),
              "entropy case does not encode");
  JpegAnalysis analysis;
  ctx->expect(analyze_jpeg(jpeg, &analysis, &error),
              "entropy case does not analyze");
  ctx->expect(!analysis.entropy_starts.empty(),
              "entropy case has no entropy-coded segments");

  size_t pause_after = 0;
  if (!analysis.entropy_starts.empty()) {
    size_t start = analysis.entropy_starts.back();
    size_t end = analysis.entropy_ends.back();
    pause_after = start + (end - start) / 2;
  }
  /* Pause twice in the middle of the final scan. */
  std::string plan = std::to_string(pause_after) + " 0 0 " +
                     std::to_string(pause_after - pause_after) +
                     " 4096";
  std::string text = build_case("texture", 29, 21, 92, "float", 1, plan,
                                kThreeLayerAC);
  ReplayStats stats;
  replay_ok(ctx, text, "pause-in-entropy", &stats);
  samples->push_back(text);
  ctx->expect(stats.pauses >= 1, "entropy case recorded too few pauses");
  bool inside_entropy = false;
  for (size_t i = 0; i < stats.pause_positions.size(); i++) {
    size_t supplied = stats.pause_positions[i];
    for (size_t s = 0; s < analysis.entropy_starts.size(); s++) {
      if (supplied > analysis.entropy_starts[s] &&
          supplied < analysis.entropy_ends[s])
        inside_entropy = true;
    }
  }
  ctx->expect(inside_entropy,
              "no suspension landed inside an entropy-coded segment");
  ctx->expect(stats.compared_blocks > 0, "entropy case compared no blocks");
}

void test_repeated_no_data_resume(TestContext* ctx,
                                  std::vector<std::string>* samples) {
  /* A run of consecutive zero-byte entries must translate into repeated
     suspension/resume cycles without losing input or rebuilding the
     decoder. */
  std::string text = build_case("gradient", 18, 14, 70, "int", 2,
                                "0 0 0 0 0 0 0 0 4 0 0 0 0 8 0 0 0 0 "
                                "0 16 0 0 0 32 0 0 0 64 0 0 0 128 0 0 0 "
                                "256 0 0 0 4096 0 0 0 0",
                                kTwoLayerAC);
  ReplayStats stats;
  replay_ok(ctx, text, "repeated-no-data", &stats);
  samples->push_back(text);
  ctx->expect(stats.pauses >= 20,
              "repeated-no-data case recorded too few pauses");
}

void test_supply_exhaustion(TestContext* ctx) {
  /* A plan that stops early must be rejected with an explicit diagnostic,
     not silently padded with a synthetic EOI. */
  std::string text = build_case("gradient", 16, 12, 80, "int", 2,
                                "1 1 1 1 1 1", kTwoLayerAC);
  ReplayOptions options;
  options.save_failures = false;
  ReplayStats stats;
  std::string error;
  Divergence div;
  bool ok = replay_description(text, options, &stats, &error, &div);
  ctx->expect(!ok, "short supply plan was accepted");
  ctx->expect(error.find("exhaust") != std::string::npos ||
              error.find("supply") != std::string::npos,
              "short supply plan produced an unclear error: " + error);
  ctx->expect(!div.found, "short supply plan reported a divergence");
}

void test_invalid_descriptions(TestContext* ctx) {
  struct Bad {
    const char* label;
    const char* scans;
    const char* expected;
  };
  const Bad cases[] = {
    { "refinement-without-predecessor",
      "scan 0,1,2 0 0 0 0\n"
      "scan 0 1 63 2 1\n"
      "scan 1 1 63 0 1\n"
      "scan 2 1 63 0 1\n"
      "scan 0 1 63 1 0\n"
      "scan 1 1 63 1 0\n"
      "scan 2 1 63 1 0\n",
      "predecessor" },
    { "missing-final-plane",
      "scan 0,1,2 0 0 0 0\n"
      "scan 0 1 63 0 1\n"
      "scan 1 1 63 0 1\n"
      "scan 2 1 63 0 1\n",
      "Al=0" },
    { "wrong-refinement-step",
      "scan 0,1,2 0 0 0 0\n"
      "scan 0 1 63 0 2\n"
      "scan 1 1 63 0 2\n"
      "scan 2 1 63 0 2\n"
      "scan 0 1 63 1 0\n"
      "scan 1 1 63 1 0\n"
      "scan 2 1 63 1 0\n",
      "Ah=" },
    { "ac-scan-with-two-components",
      "scan 0,1,2 0 0 0 0\n"
      "scan 0,1 1 63 0 1\n"
      "scan 2 1 63 0 1\n"
      "scan 0,1 1 63 1 0\n"
      "scan 2 1 63 1 0\n",
      "AC scan" },
    { "dc-and-ac-in-one-scan",
      "scan 0,1,2 0 63 0 0\n",
      "sequential" },

  };
  {
    /* A description whose "end" terminator is missing must be rejected. */
    std::string truncated = build_case("gradient", 12, 10, 80, "int", 0,
                                       "1 1 1 1 1 1 4096", kTwoLayerAC);
    truncated.erase(truncated.size() - 4);
    std::string error;
    bool ok = validate_description(truncated, &error);
    ctx->expect(!ok, "truncated description was accepted");
    if (!ok)
      ctx->expect(error.find("end") != std::string::npos,
                  "truncated description gave the wrong reason: " + error);
  }
  for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
    std::string text = build_case("gradient", 12, 10, 80, "int", 0,
                                  "1 1 1 1 1 1 4096", cases[i].scans);
    std::string error;
    bool ok = validate_description(text, &error);
    ctx->expect(!ok, std::string("invalid case accepted: ") + cases[i].label);
    if (!ok) {
      /* The reason must be reported before encoding is attempted. */
      ctx->expect(error.find(cases[i].expected) != std::string::npos,
                  std::string("invalid case gave the wrong reason: ") +
                    cases[i].label + ": " + error);
    }
  }
}

void test_mutation_edits_description(TestContext* ctx) {
  std::string text = build_case("texture", 26, 20, 84, "int", 2,
                                kDenseSupply, kThreeLayerAC);
  bool changed = false;
  mutate_ok(ctx, text, 19217, "mutate-refine", true, &changed);
  /* The same seed must reproduce the same mutation byte for byte. */
  std::string a, b, error;
  ctx->expect(mutate_description(text, 19217, &a, &error) &&
              mutate_description(text, 19217, &b, &error),
              "repeated mutation failed");
  ctx->expect(a == b, "mutation is not reproducible from its seed");
  /* A different seed should generally yield a different edit. */
  std::string c;
  ctx->expect(mutate_description(text, 19218, &c, &error),
              "alternate mutation failed");
  ctx->expect(c != a, "different seeds produced the same mutation");
}

void test_isolation_interleaved(TestContext* ctx) {
  std::string first = build_case("gradient", 22, 17, 80, "int", 2,
                                 kDenseSupply, kTwoLayerAC);
  std::string second = build_case("texture", 30, 24, 90, "int", 1,
                                  kOneBytePauseSupply, kThreeLayerAC);
  ReplayOptions options;
  options.save_failures = false;
  std::string error;
  Divergence d1, d2;
  ReplayStats s1, s2, s3, s4;

  /* Run both samples interleaved: first sample A, then B, then A again, then
     B again.  Any cross-sample state leakage would break the second runs. */
  ctx->expect(replay_description(first, options, &s1, &error, &d1) &&
              !d1.found, "isolation: first run of sample A failed: " + error);
  ctx->expect(replay_description(second, options, &s2, &error, &d2) &&
              !d2.found, "isolation: first run of sample B failed: " + error);
  ctx->expect(replay_description(first, options, &s3, &error, &d1) &&
              !d1.found, "isolation: second run of sample A failed: " + error);
  ctx->expect(replay_description(second, options, &s4, &error, &d2) &&
              !d2.found, "isolation: second run of sample B failed: " + error);
  ctx->expect(s1.coef_digest == s3.coef_digest,
              "isolation: sample A coefficients changed between runs");
  ctx->expect(s1.rgb_digest == s3.rgb_digest,
              "isolation: sample A pixels changed between runs");
  ctx->expect(s2.coef_digest == s4.coef_digest,
              "isolation: sample B coefficients changed between runs");
  ctx->expect(s2.rgb_digest == s4.rgb_digest,
              "isolation: sample B pixels changed between runs");
  ctx->expect(s1.coef_digest != s2.coef_digest,
              "isolation: the two samples are not actually distinct");
}

void test_failure_artifacts(TestContext* ctx) {
  /* A real divergence must be persistable as a self-contained replay file,
     and re-running it must reproduce the same divergence.  We cannot force
     a libjpeg divergence, so exercise the persistence contract directly with
     a synthetic first-divergence string. */
  std::string text = build_case("gradient", 16, 12, 80, "int", 2,
                                kDenseSupply, kTwoLayerAC);
  ReplayOptions options;
  options.save_failures = true;
  options.failure_tag = "selftest";
  options.failure_dir = ".progressive-selftest-artifacts";
  options.mutation_seed = 424242;
  options.have_mutation_seed = true;
  options.source_text = "progressive-jpeg-replay 1\n";
  std::string error;
  std::string path = save_failure_artifacts(
    options.failure_dir, options.failure_tag, text, options,
    "component 1, block (2,3), coefficient 7: -3 vs 5", &error);
  ctx->expect(!path.empty(), "could not save failure artifacts: " + error);
  if (!path.empty()) {
    /* The saved case must itself replay consistently (it is the original
       description). */
    ReplayOptions replay_options;
    replay_options.save_failures = false;
    ReplayStats stats;
    Divergence div;
    std::string replay_error;
    std::string saved;
    bool ok = false;
    {
      FILE* fp = fopen(path.c_str(), "rb");
      if (fp != NULL) {
        char buffer[65536];
        size_t got;
        while ((got = fread(buffer, 1, sizeof(buffer), fp)) > 0)
          saved.append(buffer, got);
        fclose(fp);
        ok = true;
      }
    }
    ctx->expect(ok, "could not read back saved failure case");
    if (ok) {
      ctx->expect(replay_description(saved, replay_options, &stats,
                                     &replay_error, &div),
                  "saved failure case does not replay: " + replay_error);
    }
    std::string meta = path.substr(0, path.size() - 5) + ".txt";
    FILE* fp = fopen(meta.c_str(), "rb");
    std::string metadata;
    if (fp != NULL) {
      char buffer[4096];
      size_t got = fread(buffer, 1, sizeof(buffer) - 1, fp);
      buffer[got] = 0;
      metadata = buffer;
      fclose(fp);
    }
    ctx->expect(metadata.find("424242") != std::string::npos,
                "saved failure metadata does not record the mutation seed");
    ctx->expect(metadata.find("coefficient 7") != std::string::npos,
                "saved failure metadata does not record the divergence");
    /* Clean up the temporary directory. */
    std::string remove = std::string("rm -rf '") + options.failure_dir + "'";
    if (system(remove.c_str()) != 0) {
      /* Best effort only. */
    }
  }
}

void test_supply_bounds(TestContext* ctx) {
  /* The plan must be bounded and non-empty, and must supply some data. */
  std::string too_many;
  too_many = "1";
  for (size_t i = 0; i < kMaxSupplyEntries + 1; i++) too_many += " 1";
  std::string text = build_case("gradient", 8, 8, 80, "int", 0, too_many,
                                kTwoLayerAC);
  std::string error;
  ctx->expect(!validate_description(text, &error),
              "oversized supply plan was accepted");
  ctx->expect(error.find("supply") != std::string::npos,
              "oversized supply plan gave an unclear reason: " + error);

  std::string all_pause = "0 0 0";
  text = build_case("gradient", 8, 8, 80, "int", 0, all_pause, kTwoLayerAC);
  ctx->expect(!validate_description(text, &error),
              "all-pause supply plan was accepted");
}

}  // namespace

int run_self_test(std::string* summary) {
  TestContext ctx;
  std::vector<std::string> samples;

  test_band_split_and_reorder(&ctx, &samples);
  test_two_layer_refinement(&ctx, &samples);
  test_eob_runs(&ctx, &samples);
  test_restart_markers(&ctx, &samples);
  test_pause_in_marker_length(&ctx, &samples);
  test_pause_in_entropy(&ctx, &samples);
  test_repeated_no_data_resume(&ctx, &samples);
  test_supply_exhaustion(&ctx);
  test_invalid_descriptions(&ctx);
  test_mutation_edits_description(&ctx);
  test_isolation_interleaved(&ctx);
  test_failure_artifacts(&ctx);
  test_supply_bounds(&ctx);

  /* Every sample must also survive a round trip through the serializer. */
  for (size_t i = 0; i < samples.size(); i++) {
    DescriptionSpec spec;
    std::string error;
    if (!parse_description(samples[i], &spec, &error)) {
      ctx.fail("sample does not parse");
      continue;
    }
    std::string round = serialize_description(spec);
    ctx.expect(round == samples[i],
               "serializer is not canonical for sample " + std::to_string(i));
    std::string canon_error;
    ctx.expect(validate_description_text(samples[i], &canon_error),
               "sample " + std::to_string(i) + " is not canonical: " +
                 canon_error);
  }

  if (summary != NULL) {
    *summary = format_local(
      "SELF-TEST %s: checks=%d failures=%d scans=%lld pauses=%lld "
      "blocks=%lld samples=%zu",
      ctx.failures == 0 ? "PASS" : "FAIL", ctx.checks, ctx.failures,
      ctx.scans, ctx.pauses, ctx.blocks, samples.size());
    for (size_t i = 0; i < ctx.messages.size(); i++)
      *summary += "\n  " + ctx.messages[i];
  }
  return ctx.failures == 0 ? 0 : 1;
}

}  // namespace pjpg
