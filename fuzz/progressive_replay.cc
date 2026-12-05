/*
 * progressive_replay.cc - Command line entry point for the structured
 * progressive-JPEG replay harness.
 *
 *   progressive_replay --generate SEED COUNT DIR
 *   progressive_replay --mutate INPUT SEED OUTPUT
 *   progressive_replay --replay FILE
 *   progressive_replay --self-test
 *
 * All artifacts use the versioned text format documented in
 * progressive_format.md, so every generated or mutated file can be replayed
 * directly.  Any failure returns a non-zero exit status.
 */

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <sys/stat.h>
#include <sys/types.h>

#include "progressive.h"

/* Defined by task_tests/progressive_test.cc.  Returns 0 on success. */
int run_progressive_self_tests();

namespace progressive {

static bool ensure_dir(const std::string &path)
{
  struct stat st;
  if (stat(path.c_str(), &st) == 0)
    return (st.st_mode & S_IFDIR) != 0;
  return mkdir(path.c_str(), 0755) == 0;
}

static bool read_file(const std::string &path, std::string &out)
{
  std::ifstream f(path, std::ios::binary);
  if (!f)
    return false;
  std::ostringstream ss;
  ss << f.rdbuf();
  out = ss.str();
  return true;
}

static bool write_file(const std::string &path, const std::string &out)
{
  std::ofstream f(path, std::ios::binary | std::ios::trunc);
  if (!f)
    return false;
  f << out;
  return (bool)f;
}

static int cmd_replay(const std::string &path)
{
  std::string text;
  if (!read_file(path, text)) {
    fprintf(stderr, "cannot read case file: %s\n", path.c_str());
    return 2;
  }
  ReplayReport report;
  CaseDescription parsed;
  Status st = replay_text(text, report, &parsed);
  if (st == Status::OK) {
    printf("CONSISTENT file=%s scans=%d suspensions=%d blocks=%lld "
           "pixels=%lld jpeg=%zu\n",
           path.c_str(), report.scan_count, report.suspension_count,
           report.blocks_compared, report.pixels_compared,
           report.jpeg_size);
    return 0;
  }
  if (st == Status::FORMAT_ERROR) {
    fprintf(stderr, "ILLEGAL DESCRIPTION %s: %s\n", path.c_str(),
            report.message.c_str());
    return 3;
  }

  /* Persist a replayable failure bundle: the exact original description
   * plus the mutation seed and the first divergence location.  The saved
   * .case reproduces this failure deterministically when replayed. */
  std::string base = path + ".failure";
  ensure_dir(base);
  std::string case_path = base + "/description.case";
  std::string meta_path = base + "/failure.txt";
  write_file(case_path, text);
  std::ostringstream meta;
  meta << "source=" << path << "\n";
  meta << "status=" << status_string(st) << "\n";
  meta << "mutation_seed=" << parsed.mutation_seed << "\n";
  meta << "image_seed=" << parsed.image_seed << "\n";
  meta << "first_divergence=" << report.message << "\n";
  meta << "scans=" << report.scan_count << " jpeg_bytes="
       << report.jpeg_size << "\n";
  write_file(meta_path, meta.str());

  fprintf(stderr, "FAILURE %s status=%s: %s\n", path.c_str(),
          status_string(st), report.message.c_str());
  fprintf(stderr, "failure artifact: %s (replay: %s --replay %s)\n",
          meta_path.c_str(), "progressive_replay", case_path.c_str());
  return 1;
}

static int cmd_generate(uint64_t seed, int count, const std::string &dir)
{
  if (count < 1) {
    fprintf(stderr, "COUNT must be positive\n");
    return 2;
  }
  if (!ensure_dir(dir)) {
    fprintf(stderr, "cannot create output directory: %s\n", dir.c_str());
    return 2;
  }
  for (int i = 0; i < count; i++) {
    CaseDescription desc = generate_description(seed, i);
    std::string reason;
    if (!materialize_supply(desc, reason)) {
      fprintf(stderr, "generate %d: cannot encode: %s\n", i, reason.c_str());
      return 1;
    }
    ReplayReport report = run_case(desc);
    if (report.status != Status::OK) {
      fprintf(stderr, "generate %d: %s: %s\n", i,
              status_string(report.status), report.message.c_str());
      return 1;
    }
    char name[64];
    snprintf(name, sizeof(name), "%s/case_%04d.case", dir.c_str(), i);
    if (!write_file(name, serialize_description(desc))) {
      fprintf(stderr, "cannot write %s\n", name);
      return 1;
    }
  }
  printf("GENERATED seed=%llu count=%d dir=%s\n",
         (unsigned long long)seed, count, dir.c_str());
  return 0;
}

static int cmd_mutate(const std::string &in_path, uint64_t seed,
                      const std::string &out_path)
{
  std::string text;
  if (!read_file(in_path, text)) {
    fprintf(stderr, "cannot read case file: %s\n", in_path.c_str());
    return 2;
  }
  CaseDescription desc;
  std::string error;
  if (!parse_description(text, desc, error)) {
    fprintf(stderr, "illegal input description: %s\n", error.c_str());
    return 3;
  }
  std::string reason;
  if (!mutate_description(desc, seed, reason)) {
    fprintf(stderr, "mutation rejected: %s\n", reason.c_str());
    return 3;
  }
  if (!materialize_supply(desc, reason)) {
    fprintf(stderr, "mutated description cannot be encoded: %s\n",
            reason.c_str());
    return 3;
  }
  ReplayReport report = run_case(desc);
  if (report.status != Status::OK) {
    fprintf(stderr, "mutated case failed: %s: %s\n",
            status_string(report.status), report.message.c_str());
    return 1;
  }
  if (!write_file(out_path, serialize_description(desc))) {
    size_t slash = out_path.find_last_of('/');
    if (slash != std::string::npos)
      ensure_dir(out_path.substr(0, slash));
    if (!write_file(out_path, serialize_description(desc))) {
      fprintf(stderr, "cannot write %s\n", out_path.c_str());
      return 1;
    }
  }
  printf("MUTATED input=%s seed=%llu output=%s scans=%d suspensions=%d "
         "blocks=%lld\n",
         in_path.c_str(), (unsigned long long)seed, out_path.c_str(),
         report.scan_count, report.suspension_count,
         report.blocks_compared);
  return 0;
}

static int cmd_self_test()
{
  int rc = run_progressive_self_tests();
  if (rc != 0)
    return rc;
  /* Re-run a representative generated case through the full pipeline so the
   * required summary line is produced by the real entry point too. */
  CaseDescription desc = generate_description(0xC0FFEEULL, 0);
  std::string reason;
  if (!materialize_supply(desc, reason)) {
    fprintf(stderr, "self-test encode failure: %s\n", reason.c_str());
    return 1;
  }
  ReplayReport report = run_case(desc);
  if (report.status != Status::OK) {
    fprintf(stderr, "self-test replay failure: %s: %s\n",
            status_string(report.status), report.message.c_str());
    return 1;
  }
  printf("SELF-TEST scans=%d suspensions=%d blocks=%lld pixels=%lld\n",
         report.scan_count, report.suspension_count,
         report.blocks_compared, report.pixels_compared);
  return 0;
}

}  /* namespace progressive */

int main(int argc, char **argv)
{
  using namespace progressive;
  if (argc < 2) {
    fprintf(stderr,
            "usage:\n"
            "  %s --generate SEED COUNT DIR\n"
            "  %s --mutate INPUT SEED OUTPUT\n"
            "  %s --replay FILE\n"
            "  %s --self-test\n",
            argv[0], argv[0], argv[0], argv[0]);
    return 2;
  }
  std::string cmd = argv[1];
  if (cmd == "--self-test" && argc == 2)
    return cmd_self_test();
  if (cmd == "--replay" && argc == 3)
    return cmd_replay(argv[2]);
  if (cmd == "--generate" && argc == 5) {
    uint64_t seed = strtoull(argv[2], NULL, 10);
    int count = atoi(argv[3]);
    return cmd_generate(seed, count, argv[4]);
  }
  if (cmd == "--mutate" && argc == 5) {
    uint64_t seed = strtoull(argv[3], NULL, 10);
    return cmd_mutate(argv[2], seed, argv[4]);
  }
  fprintf(stderr, "invalid arguments\n");
  return 2;
}
