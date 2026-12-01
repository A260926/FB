/*
 * progressive_replay.cc
 *
 * Command-line front end for the progressive JPEG structured replay harness.
 *
 *   progressive_replay --generate SEED COUNT DIR
 *   progressive_replay --mutate INPUT SEED OUTPUT
 *   progressive_replay --replay FILE
 *   progressive_replay --self-test
 *
 * Exit status is 0 only when every requested operation succeeds and every
 * accepted description replayed consistently.
 */

#include "progressive_core.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <string>
#include <vector>

namespace {

const char kSeedPrefix[] = "# mutation-seed ";

void usage(FILE* out) {
  fprintf(out,
          "usage:\n"
          "  progressive_replay --generate SEED COUNT DIR\n"
          "  progressive_replay --mutate INPUT SEED OUTPUT\n"
          "  progressive_replay --replay FILE\n"
          "  progressive_replay --self-test\n");
}

bool read_file(const std::string& path, std::string* data, std::string* error) {
  FILE* fp = fopen(path.c_str(), "rb");
  if (fp == NULL) {
    *error = "cannot open " + path + " for reading";
    return false;
  }
  char buffer[65536];
  size_t got;
  data->clear();
  while ((got = fread(buffer, 1, sizeof(buffer), fp)) > 0)
    data->append(buffer, got);
  bool failed = ferror(fp) != 0;
  fclose(fp);
  if (failed) {
    *error = "read error on " + path;
    return false;
  }
  return true;
}

bool write_file(const std::string& path, const std::string& data,
                std::string* error) {
  FILE* fp = fopen(path.c_str(), "wb");
  if (fp == NULL) {
    *error = "cannot open " + path + " for writing";
    return false;
  }
  bool ok = fwrite(data.data(), 1, data.size(), fp) == data.size();
  fclose(fp);
  if (!ok) *error = "short write to " + path;
  return ok;
}

int do_replay(const std::string& path, bool save_failures, bool quiet) {
  std::string text, error;
  uint64_t options_seed = 0;
  bool have_seed = false;
  if (!read_file(path, &text, &error)) {
    fprintf(stderr, "FAIL %s: %s\n", path.c_str(), error.c_str());
    return 1;
  }
  /* A mutated case carries its provenance as a leading comment so the seed
     and source are preserved when the file is replayed on its own. */
  if (text.compare(0, sizeof(kSeedPrefix) - 1, kSeedPrefix) == 0) {
    size_t eol = text.find('\n');
    std::string seed_text = text.substr(sizeof(kSeedPrefix) - 1,
                                        eol == std::string::npos
                                          ? std::string::npos
                                          : eol - (sizeof(kSeedPrefix) - 1));
    options_seed = strtoull(seed_text.c_str(), NULL, 10);
    have_seed = true;
  }
  pjpg::ReplayOptions options;
  options.save_failures = save_failures;
  options.failure_tag = "replay";
  options.mutation_seed = options_seed;
  options.have_mutation_seed = have_seed;
  pjpg::ReplayStats stats;
  pjpg::Divergence div;
  bool description_error = false;
  std::string stem = path;
  size_t slash = stem.find_last_of('/');
  if (slash != std::string::npos) stem = stem.substr(slash + 1);
  size_t dot = stem.find_last_of('.');
  if (dot != std::string::npos) stem = stem.substr(0, dot);

  bool replayed = pjpg::replay_description(text, options, &stats, &error, &div,
                                           &description_error);
  if (!replayed && !description_error) {
    fprintf(stderr, "FAIL %s: %s\n", path.c_str(), error.c_str());
    if (save_failures) {
      std::string saved_error;
      std::string tag = options.failure_tag + "-" + stem;
      std::string saved = pjpg::save_failure_artifacts(
        options.failure_dir.empty() ? std::string(".progressive-failures")
                                    : options.failure_dir,
        tag, text, options, "error: " + error, &saved_error);
      if (!saved.empty()) fprintf(stderr, "  failure saved to %s\n", saved.c_str());
      else fprintf(stderr, "  could not save failure: %s\n", saved_error.c_str());
    }
    return 1;
  }
  if (!replayed) return 1;
  if (div.found) {
    fprintf(stderr, "FAIL %s: DIVERGENCE: %s\n", path.c_str(),
            div.text.c_str());
    if (save_failures) {
      std::string saved_error;
      std::string tag = options.failure_tag + "-" + stem;
      std::string saved = pjpg::save_failure_artifacts(
        options.failure_dir.empty() ? std::string(".progressive-failures")
                                    : options.failure_dir,
        tag, text, options, div.text, &saved_error);
      if (!saved.empty()) fprintf(stderr, "  failure saved to %s\n", saved.c_str());
      else fprintf(stderr, "  could not save failure: %s\n", saved_error.c_str());
    }
    return 1;
  }
  if (!quiet) {
    printf("CONSISTENT %s scans=%zu pauses=%lld suspensions=%lld "
           "blocks=%lld pixels=%lld\n",
           path.c_str(), stats.scans, stats.pauses, stats.suspensions,
           stats.compared_blocks, stats.rgb_pixels);
  }
  return 0;
}

int do_generate(uint64_t seed, unsigned count, const std::string& dir) {
  std::string error;
  std::vector<std::string> cases;
  if (!pjpg::generate_descriptions(seed, count, &cases, &error)) {
    fprintf(stderr, "FAIL generate: %s\n", error.c_str());
    return 1;
  }
  std::string mkdir_error;
  /* Create the destination if needed. */
  std::string cmd = "mkdir -p '" + dir + "'";
  if (system(cmd.c_str()) != 0) {
    fprintf(stderr, "FAIL generate: cannot create %s\n", dir.c_str());
    return 1;
  }
  for (size_t i = 0; i < cases.size(); i++) {
    char name[64];
    snprintf(name, sizeof(name), "/case-%04zu.case", i);
    std::string path = dir + name;
    if (!write_file(path, cases[i], &error)) {
      fprintf(stderr, "FAIL generate: %s\n", error.c_str());
      return 1;
    }
  }
  printf("GENERATED %zu\n", cases.size());
  return 0;
}

int do_mutate(const std::string& input, uint64_t seed,
              const std::string& output) {
  std::string text, error;
  if (!read_file(input, &text, &error)) {
    fprintf(stderr, "FAIL mutate: %s\n", error.c_str());
    return 1;
  }
  std::string mutated;
  if (!pjpg::mutate_description(text, seed, &mutated, &error)) {
    fprintf(stderr, "FAIL mutate: %s\n", error.c_str());
    return 1;
  }
  /* Make the mutated case self-describing: it carries its own seed and its
     source, so a failure can be reproduced by replaying this single file. */
  std::string annotated;
  annotated += kSeedPrefix;
  annotated += std::to_string((unsigned long long)seed);
  annotated += "\n";
  annotated += mutated;
  if (!write_file(output, annotated, &error)) {
    fprintf(stderr, "FAIL mutate: %s\n", error.c_str());
    return 1;
  }
  printf("MUTATED %s seed=%llu\n", output.c_str(), (unsigned long long)seed);
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    usage(stderr);
    return 2;
  }
  std::string mode = argv[1];
  if (mode == "--replay") {
    if (argc != 3) { usage(stderr); return 2; }
    return do_replay(argv[2], true, false);
  }
  if (mode == "--generate") {
    if (argc != 5) { usage(stderr); return 2; }
    uint64_t seed = strtoull(argv[2], NULL, 10);
    unsigned count = (unsigned)strtoul(argv[3], NULL, 10);
    return do_generate(seed, count, argv[4]);
  }
  if (mode == "--mutate") {
    if (argc != 5) { usage(stderr); return 2; }
    uint64_t seed = strtoull(argv[3], NULL, 10);
    return do_mutate(argv[2], seed, argv[4]);
  }
  if (mode == "--self-test") {
    if (argc != 2) { usage(stderr); return 2; }
    std::string summary;
    int rc = pjpg::run_self_test(&summary);
    if (!summary.empty()) {
      if (rc == 0) printf("%s\n", summary.c_str());
      else fprintf(stderr, "%s\n", summary.c_str());
    }
    return rc;
  }
  usage(stderr);
  return 2;
}
