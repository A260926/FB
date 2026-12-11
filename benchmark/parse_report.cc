// Parses a file with a grammar and reports time, diagnostics and peak memory.
//   parse_report <grammar.peg> <input> [--no-packrat]
#include <peglib.h>

#include <chrono>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <sys/resource.h>

static std::string read_file(const char *path) {
  std::ifstream f(path, std::ios::binary);
  std::stringstream ss;
  ss << f.rdbuf();
  return ss.str();
}

int main(int argc, char **argv) {
  if (argc < 3) {
    fprintf(stderr, "usage: %s <grammar.peg> <input> [--no-packrat]\n", argv[0]);
    return 2;
  }
  auto grammar = read_file(argv[1]);
  auto input = read_file(argv[2]);
  peg::parser parser;
  size_t diagnostics = 0;
  std::string first;
  parser.set_logger([&](size_t line, size_t col, const std::string &msg) {
    if (!diagnostics++) {
      first = std::to_string(line) + ":" + std::to_string(col) + ": " + msg;
    }
  });
  if (!parser.load_grammar(grammar)) { return 1; }
  if (!(argc > 3 && std::string(argv[3]) == "--no-packrat")) {
    parser.enable_packrat_parsing();
  }
  auto t0 = std::chrono::steady_clock::now();
  bool ok = parser.parse(input);
  auto t1 = std::chrono::steady_clock::now();
  rusage ru{};
  getrusage(RUSAGE_SELF, &ru);
#ifdef __APPLE__
  double rss_mb = ru.ru_maxrss / 1048576.0;
#else
  double rss_mb = ru.ru_maxrss / 1024.0;
#endif
  printf("%-28s %8zu bytes  ok=%d  diagnostics=%-6zu %9.1f ms  peak RSS %7.1f MiB\n",
         argv[2], input.size(), ok ? 1 : 0, diagnostics,
         std::chrono::duration<double, std::milli>(t1 - t0).count(), rss_mb);
  if (!first.empty()) { printf("  first: %s\n", first.c_str()); }
  return 0;
}
