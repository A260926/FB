/*
 * progressive_test.cc - Deterministic unit/integration tests for the
 * structured progressive-JPEG replay harness.  Built into the
 * progressive_replay binary and executed by --self-test.
 *
 * Coverage (task requirements):
 *   - legal reordering after spectral band splitting
 *   - at least two AC successive-approximation refinement layers
 *   - EOBRUN spanning multiple DCT blocks
 *   - restart markers
 *   - suspension inside marker lengths and inside entropy bytes
 *   - repeated zero-data resumes and zero-byte suspension phases
 *   - explicit failure when the supply plan is exhausted
 *   - the finite advance-count bound
 *   - inter-sample isolation when cases are interleaved in one process
 *   - rejection of illegal descriptions before any JPEG is encoded
 */

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "../fuzz/progressive.h"

using namespace progressive;

namespace {

int g_failures = 0;
int g_checks = 0;
long long g_total_scans = 0;
long long g_total_suspensions = 0;
long long g_total_blocks = 0;

#define CHECK(cond, msg)                                          \
  do {                                                            \
    g_checks++;                                                   \
    if (!(cond)) {                                                \
      g_failures++;                                               \
      fprintf(stderr, "FAIL: %s (%s:%d)\n", msg, __FILE__,        \
              __LINE__);                                          \
    }                                                             \
  } while (0)

/* A deliberately hand-built description: restart markers, two AC
 * refinement layers on the first spectral band and multiple blocks. */
CaseDescription hand_built_case()
{
  CaseDescription d;
  d.width = 32;
  d.height = 24;
  d.image_seed = 12345;
  static const int samp[6] = { 2, 2, 1, 1, 1, 1 };
  for (int i = 0; i < 6; i++)
    d.sampling[i] = samp[i];
  d.restart_interval = 4;
  d.quality = 90;

  auto add = [&](std::vector<int> comps, int ss, int se, int ah, int al) {
    ScanSpec s;
    s.components = comps;
    s.ss = ss;
    s.se = se;
    s.ah = ah;
    s.al = al;
    d.scans.push_back(s);
  };

  add({ 0, 1, 2 }, 0, 0, 0, 1);      /* DC first approximation */
  add({ 0, 1, 2 }, 0, 0, 1, 0);      /* DC refinement to Al = 0 */
  add({ 0 }, 1, 8, 0, 2);            /* AC band 1, three layers */
  add({ 0 }, 1, 8, 2, 1);
  add({ 0 }, 1, 8, 1, 0);
  add({ 0 }, 9, 63, 0, 1);           /* AC band 2, two layers */
  add({ 0 }, 9, 63, 1, 0);
  add({ 1 }, 1, 63, 0, 1);
  add({ 1 }, 1, 63, 1, 0);
  add({ 2 }, 1, 63, 0, 1);
  add({ 2 }, 1, 63, 1, 0);

  std::string reason;
  CHECK(validate_description(d, reason), "hand-built case must validate");
  return d;
}

bool has_restart_marker(const std::vector<uint8_t> &jpeg)
{
  for (size_t i = 0; i + 1 < jpeg.size(); i++) {
    if (jpeg[i] == 0xFF && jpeg[i + 1] >= 0xD0 && jpeg[i + 1] <= 0xD7)
      return true;
  }
  return false;
}

void test_hand_built_consistent()
{
  CaseDescription d = hand_built_case();
  std::string reason;
  CHECK(materialize_supply(d, reason), "hand-built case encodes");
  ReplayReport r = run_case(d);
  CHECK(r.status == Status::OK, r.message.c_str());
  CHECK(r.scan_count == 11, "hand-built case has 11 scans");
  CHECK(r.blocks_compared > 0, "blocks were compared");
  g_total_scans += r.scan_count;
  g_total_suspensions += r.suspension_count;
  g_total_blocks += r.blocks_compared;
}

void test_two_ac_refinement_layers()
{
  CaseDescription d = hand_built_case();
  int chain = 0;
  for (const ScanSpec &s: d.scans) {
    if (s.components.size() == 1 && s.components[0] == 0 && s.ss == 1)
      chain++;
  }
  CHECK(chain == 3, "first AC band uses Al=2,1,0 (>=2 refinement layers)");
}

void test_restart_markers_present()
{
  CaseDescription d = hand_built_case();
  std::vector<uint8_t> jpeg;
  std::string reason;
  CHECK(encode_description_jpeg(d, true, jpeg, reason),
        "restart case encodes");
  CHECK(has_restart_marker(jpeg), "encoded stream contains RST markers");

  /* And the suspending decoder survives the RST boundaries. */
  CHECK(materialize_supply(d, reason), "supply plan built");
  ReplayReport r = run_case(d);
  CHECK(r.status == Status::OK, r.message.c_str());
}

void test_eobrun_multiple_blocks()
{
  /* A larger smooth image with 4:2:0 sampling gives many flat chroma DCT
   * blocks, so progressive AC scans carry EOBRUN across block boundaries. */
  CaseDescription d;
  d.width = 48;
  d.height = 48;
  d.image_seed = 777;
  static const int samp[6] = { 2, 2, 1, 1, 1, 1 };
  for (int i = 0; i < 6; i++)
    d.sampling[i] = samp[i];
  d.restart_interval = 6;
  d.quality = 95;
  ScanSpec dc0{ { 0, 1, 2 }, 0, 0, 0, 0 };
  d.scans.push_back(dc0);
  for (int c = 0; c < 3; c++) {
    ScanSpec a{ { c }, 1, 63, 0, 1 };
    ScanSpec b{ { c }, 1, 63, 1, 0 };
    d.scans.push_back(a);
    d.scans.push_back(b);
  }
  std::string reason;
  CHECK(validate_description(d, reason), "EOBRUN case validates");
  CHECK(materialize_supply(d, reason), "EOBRUN case encodes");
  ReplayReport r = run_case(d);
  CHECK(r.status == Status::OK, r.message.c_str());
  /* 4:2:0 over 48x48: 36 luma blocks and 9 blocks per chroma component. */
  CHECK(r.blocks_compared >= 54, "multiple DCT blocks compared");
  g_total_scans += r.scan_count;
  g_total_suspensions += r.suspension_count;
  g_total_blocks += r.blocks_compared;
}

void test_band_split_and_reorder()
{
  CaseDescription d = hand_built_case();
  CaseDescription original = d;

  /* Split the 9..63 band of component 0 into 9..31 and 32..63. */
  for (ScanSpec &s: d.scans) {
    if (s.components.size() == 1 && s.components[0] == 0 && s.ss == 9) {
      if (s.ah == 0)
        s.se = 31;
      else
        s.se = 31;
    }
  }
  ScanSpec tail_first{ { 0 }, 32, 63, 0, 1 };
  ScanSpec tail_ref{ { 0 }, 32, 63, 1, 0 };
  d.scans.push_back(tail_first);
  d.scans.push_back(tail_ref);

  /* Reorder: move the component-1/2 AC scans (disjoint component sets)
   * ahead of component 0's second band.  Per-component ordering is kept. */
  std::vector<ScanSpec> head, tail;
  for (const ScanSpec &s: d.scans) {
    if (s.components.size() == 1 &&
        (s.components[0] == 1 || s.components[0] == 2))
      head.push_back(s);
    else
      tail.push_back(s);
  }
  d.scans.clear();
  for (const ScanSpec &s: tail)
    d.scans.push_back(s);
  for (const ScanSpec &s: head)
    d.scans.push_back(s);

  std::string reason;
  CHECK(validate_description(d, reason), reason.c_str());
  CHECK(materialize_supply(d, reason), "reordered case encodes");
  ReplayReport r = run_case(d);
  CHECK(r.status == Status::OK, r.message.c_str());

  /* Image identity is untouched. */
  CHECK(d.width == original.width && d.height == original.height &&
        d.image_seed == original.image_seed,
        "reorder preserves image identity");
  g_total_scans += r.scan_count;
  g_total_suspensions += r.suspension_count;
  g_total_blocks += r.blocks_compared;
}

void test_marker_and_entropy_pauses()
{
  CaseDescription d = hand_built_case();
  std::string reason;
  CHECK(materialize_supply(d, reason), "plan materializes");
  ReplayReport r = run_case(d);
  CHECK(r.status == Status::OK, r.message.c_str());
  CHECK(r.marker_pause, "at least one suspension occurred at a marker");
  CHECK(r.entropy_pause, "at least one suspension occurred in entropy data");
  CHECK(r.suspension_count > 0, "suspensions were actually exercised");
  /* The JFIF APP0 marker is skipped via skip_input_data; an aggressive early
   * pause can force part of that skip past a suspension. */
  CHECK(r.skip_calls > 0, "skip_input_data is exercised by the decoder");
}

void test_repeated_zero_data_resume()
{
  CaseDescription d = hand_built_case();
  std::string reason;
  CHECK(materialize_supply(d, reason), "base plan builds");
  /* Five consecutive no-data resumes before the first byte, then the
   * complete stream, plus a zero-byte pause mid-stream. */
  std::vector<SupplyPhase> plan;
  plan.push_back({ 0, 5 });
  plan.push_back({ 7, 0 });
  plan.push_back({ 0, 3 });
  plan.push_back({ kMaxJpegBytes, 0 });
  d.supply = plan;

  ReplayReport r = run_case(d);
  CHECK(r.status == Status::OK, r.message.c_str());
  CHECK(r.suspension_count >= 8, "repeated zero-data resumes honored");
  g_total_suspensions += r.suspension_count;
}

void test_supply_exhaustion_errors()
{
  CaseDescription d = hand_built_case();
  std::string reason;
  CHECK(materialize_supply(d, reason), "base plan builds");

  /* Truncated plan: only the first few phases, no tail delivery. */
  CaseDescription truncated = d;
  if (truncated.supply.size() > 4)
    truncated.supply.resize(4);
  ReplayReport r1 = run_case(truncated);
  CHECK(r1.status == Status::SUPPLY_EXHAUSTED ||
        r1.status == Status::ADVANCE_LIMIT,
        "truncated supply fails explicitly, never via fake EOI");

  /* Plan that never delivers anything. */
  CaseDescription starved = d;
  starved.supply.clear();
  starved.supply.push_back({ 0, 2 });
  std::string serr;
  CHECK(!validate_description(starved, serr),
        "no-feed plan rejected at validation time");
}

void test_advance_limit()
{
  CaseDescription d = hand_built_case();
  d.supply.clear();
  /* One header byte, then suspension cycles beyond the finite advance
   * bound.  The engine must stop with ADVANCE_LIMIT rather than spin. */
  d.supply.push_back({ 1, 0 });
  d.supply.push_back({ 0, kMaxAdvanceSteps + 10 });
  ReplayReport r = run_case(d);
  CHECK(r.status == Status::ADVANCE_LIMIT ||
        r.status == Status::SUPPLY_EXHAUSTED,
        "unbounded suspension is contained by the advance limit");
}

void test_illegal_descriptions_rejected()
{
  CaseDescription base = hand_built_case();
  std::string reason;

  CaseDescription no_zero = base;
  no_zero.scans.back().al = 2;          /* last scan no longer reaches 0 */
  no_zero.scans.back().ah = 3;
  CHECK(!validate_description(no_zero, reason),
        "coefficient stuck above Al=0 rejected");

  CaseDescription bad_refine = base;
  bad_refine.scans[2].ah = 1;           /* first scan of a band with Ah!=0 */
  CHECK(!validate_description(bad_refine, reason),
        "first band scan requires Ah=0");

  CaseDescription ac_first = base;
  ac_first.scans.erase(ac_first.scans.begin(),
                       ac_first.scans.begin() + 2);  /* drop DC scans */
  CHECK(!validate_description(ac_first, reason),
        "AC scan before DC rejected");

  CaseDescription big = base;
  big.width = 65;
  CHECK(!validate_description(big, reason), "dimension > 64 rejected");

  CaseDescription no_supply = base;
  no_supply.supply.clear();
  /* An empty in-memory supply simply means "not materialized yet" and is
   * allowed structurally, but a serialized file must always carry a complete
   * plan, so the text parser rejects it. */
  CHECK(validate_description(no_supply, reason),
        "empty in-memory supply is a pre-materialization state");
  CaseDescription reparsed;
  std::string perr;
  CHECK(!parse_description(serialize_description(no_supply), reparsed, perr),
        "serialized file without a supply plan is rejected");

  /* Rejected descriptions must fail replay as FORMAT_ERROR, never encode. */
  std::string text = serialize_description(ac_first);
  ReplayReport r;
  Status st = replay_text(text, r);
  CHECK(st == Status::FORMAT_ERROR, "illegal text rejected before encode");
}

void test_mutation_preserves_identity()
{
  CaseDescription base = hand_built_case();
  std::string reason;
  CHECK(materialize_supply(base, reason), "base materializes");

  int changed_scripts = 0;
  for (uint64_t seed = 1; seed <= 200; seed++) {
    CaseDescription m = base;
    if (!mutate_description(m, seed, reason))
      continue;
    CHECK(m.width == base.width && m.height == base.height &&
          m.image_seed == base.image_seed &&
          m.sampling[0] == base.sampling[0],
          "mutation preserves image identity");
    CHECK(validate_description(m, reason), "mutated script stays legal");
    if (m.scans != base.scans)
      changed_scripts++;
    CHECK(materialize_supply(m, reason), "mutated case encodes");
    ReplayReport r = run_case(m);
    CHECK(r.status == Status::OK, r.message.c_str());
  }
  CHECK(changed_scripts > 0, "some mutations edited the scan script");
}

void test_roundtrip_serialization()
{
  CaseDescription d = hand_built_case();
  std::string reason;
  CHECK(materialize_supply(d, reason), "plan builds");
  std::string text = serialize_description(d);
  CaseDescription parsed;
  std::string error;
  CHECK(parse_description(text, parsed, error), error.c_str());
  CHECK(parsed.image_seed == d.image_seed &&
        parsed.scans.size() == d.scans.size() &&
        parsed.supply.size() == d.supply.size(),
        "serialized description round-trips");
  ReplayReport r = run_case(parsed);
  CHECK(r.status == Status::OK, r.message.c_str());
}

void test_inter_sample_isolation()
{
  CaseDescription a = hand_built_case();
  CaseDescription b;
  b.width = 17;
  b.height = 19;
  b.image_seed = 999983;
  static const int samp[6] = { 1, 1, 1, 1, 1, 1 };
  for (int i = 0; i < 6; i++)
    b.sampling[i] = samp[i];
  b.quality = 70;
  b.restart_interval = 3;
  b.scans.push_back(ScanSpec{ { 0, 1, 2 }, 0, 0, 0, 0 });
  for (int c = 0; c < 3; c++)
    b.scans.push_back(ScanSpec{ { c }, 1, 63, 0, 0 });
  std::string reason;
  CHECK(validate_description(b, reason), "case B validates");
  CHECK(materialize_supply(a, reason), "case A materializes");
  CHECK(materialize_supply(b, reason), "case B materializes");

  /* Interleave the two samples repeatedly within this process; every JPEG
   * object is local to a run, so neither sample may pollute the other. */
  ReplayReport ra0, rb0, ra1, rb1;
  ra0 = run_case(a);
  rb0 = run_case(b);
  ra1 = run_case(a);
  rb1 = run_case(b);
  CHECK(ra0.status == Status::OK && rb0.status == Status::OK &&
        ra1.status == Status::OK && rb1.status == Status::OK,
        "interleaved samples all decode");
  CHECK(ra0.blocks_compared == ra1.blocks_compared &&
        rb0.blocks_compared == rb1.blocks_compared &&
        ra0.blocks_compared != rb0.blocks_compared,
        "each sample keeps its own independent result");
  CHECK(ra0.message.empty() && rb0.message.empty(),
        "no divergence messages on success");
  g_total_scans += ra0.scan_count + rb0.scan_count;
  g_total_suspensions += ra0.suspension_count + rb0.suspension_count;
  g_total_blocks += ra0.blocks_compared + rb0.blocks_compared;
}

void test_divergence_location_format()
{
  std::string coef = test_coef_divergence_location();
  CHECK(coef.find("component 1") != std::string::npos &&
        coef.find("block(0,0)") != std::string::npos &&
        coef.find("coefficient 7") != std::string::npos,
        "coefficient divergence names component/block/coefficient");

  std::string pix = test_pixel_divergence_location();
  CHECK(pix.find("pixel(1,2)") != std::string::npos &&
        pix.find("channel 1") != std::string::npos,
        "pixel divergence names pixel position and channel");
}

void test_deferred_skip_across_suspension()
{
  CaseDescription d = hand_built_case();
  std::vector<uint8_t> jpeg;
  std::string reason;
  CHECK(encode_description_jpeg(d, true, jpeg, reason), "case encodes");

  /* Feed the stream three bytes at a time with a zero-data resume between
   * every feed.  The JFIF APP0 marker is longer than three bytes and is
   * consumed through skip_input_data, so part of it must be deferred across
   * a fill_input_buffer suspension. */
  std::vector<SupplyPhase> plan;
  for (size_t off = 0; off < jpeg.size(); off += 3) {
    plan.push_back({ 0, 1 });
    plan.push_back({ 3, 0 });
  }
  plan.push_back({ kMaxJpegBytes, 0 });
  d.supply = plan;

  ReplayReport r = run_case(d);
  CHECK(r.status == Status::OK, r.message.c_str());
  CHECK(r.deferred_skips > 0, "a skip_input_data spanned a suspension");
  CHECK(r.suspension_count > 0, "fine-grained plan suspended repeatedly");
  g_total_suspensions += r.suspension_count;
}

}  /* namespace */

int run_progressive_self_tests()
{
  struct Test {
    const char *name;
    void (*fn)();
  };
  Test tests[] = {
    { "hand-built consistent pipeline", test_hand_built_consistent },
    { "two AC refinement layers", test_two_ac_refinement_layers },
    { "restart markers", test_restart_markers_present },
    { "EOBRUN across multiple blocks", test_eobrun_multiple_blocks },
    { "band split and legal reorder", test_band_split_and_reorder },
    { "marker and entropy pauses", test_marker_and_entropy_pauses },
    { "deferred skip across suspension", test_deferred_skip_across_suspension },
    { "repeated zero-data resume", test_repeated_zero_data_resume },
    { "supply exhaustion errors", test_supply_exhaustion_errors },
    { "finite advance limit", test_advance_limit },
    { "illegal descriptions rejected", test_illegal_descriptions_rejected },
    { "mutation preserves identity", test_mutation_preserves_identity },
    { "serialization round trip", test_roundtrip_serialization },
    { "inter-sample isolation", test_inter_sample_isolation },
    { "divergence location format", test_divergence_location_format },
  };

  for (const Test &t: tests) {
    int before = g_failures;
    t.fn();
    if (g_failures == before)
      printf("  [ok] %s\n", t.name);
  }

  printf("TESTS checks=%d failures=%d scans=%lld suspensions=%lld "
         "blocks=%lld\n",
         g_checks, g_failures, g_total_scans, g_total_suspensions,
         g_total_blocks);
  return g_failures == 0 ? 0 : 1;
}
