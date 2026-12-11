// logscan: runs a set of regexes with submatch extraction over a log corpus
// and reports heap activity of the matching loop.
//
//   logscan <patterns> <lines> <rare-patterns> <rare-lines> <results-out> [reps] [stats-out]
//
// patterns / rare-patterns: one per line, "<mode>\t<regex>", mode U|S|B
// (unanchored / anchor start / anchor both).
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <fstream>
#include <string>
#include <thread>
#include <vector>
#include <dlfcn.h>
#include "re2/re2.h"

// Counters live in liballocount.dylib (loaded next to the executable).
typedef long long (*CounterFn)(void);
static CounterFn allocount_allocs, allocount_live;

static void LoadCounters() {
  void* h = dlopen("@executable_path/liballocount.dylib", RTLD_NOW | RTLD_NOLOAD);
  if (!h) { fprintf(stderr, "liballocount.dylib not loaded\n"); exit(2); }
  allocount_allocs = reinterpret_cast<CounterFn>(dlsym(h, "allocount_allocs"));
  allocount_live = reinterpret_cast<CounterFn>(dlsym(h, "allocount_live"));
  if (!allocount_allocs || !allocount_live) { fprintf(stderr, "allocount symbols missing\n"); exit(2); }
}

struct Pat { RE2::Anchor anchor; std::string re; };

static std::vector<std::string> ReadLines(const char* path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) { fprintf(stderr, "cannot open %s\n", path); exit(2); }
  std::vector<std::string> v; std::string s;
  while (std::getline(in, s)) v.push_back(s);
  return v;
}

static std::vector<Pat> ReadPats(const char* path) {
  std::vector<Pat> out;
  for (const std::string& l : ReadLines(path)) {
    if (l.size() < 3 || l[1] != '\t') continue;
    Pat p;
    p.anchor = l[0] == 'S' ? RE2::ANCHOR_START : l[0] == 'B' ? RE2::ANCHOR_BOTH : RE2::UNANCHORED;
    p.re = l.substr(2);
    out.push_back(p);
  }
  return out;
}

struct Compiled {
  std::vector<RE2*> re;
  std::vector<RE2::Anchor> anchor;
  std::vector<std::vector<absl::string_view>> sub;
};

static void Compile(const std::vector<Pat>& pats, Compiled* c) {
  for (const Pat& p : pats) {
    RE2* r = new RE2(p.re);
    if (!r->ok()) { fprintf(stderr, "bad regex: %s\n", p.re.c_str()); exit(2); }
    c->re.push_back(r);
    c->anchor.push_back(p.anchor);
    c->sub.emplace_back(r->NumberOfCapturingGroups() + 1);
  }
}

static void Destroy(Compiled* c) {
  for (RE2* r : c->re) delete r;
  c->re.clear(); c->anchor.clear(); c->sub.clear();
  c->re.shrink_to_fit(); c->anchor.shrink_to_fit(); c->sub.shrink_to_fit();
}

static inline uint64_t Mix(uint64_t h, uint64_t v) { return (h ^ v) * 1099511628211ULL; }

// One pass over all (pattern, line) pairs. Returns a digest of all results.
static uint64_t Pass(Compiled* c, std::vector<std::vector<absl::string_view>>* sub,
                     const std::vector<std::string>& lines, long long* calls,
                     FILE* detail) {
  uint64_t h = 1469598103934665603ULL;
  for (size_t i = 0; i < c->re.size(); i++) {
    std::vector<absl::string_view>& s = (*sub)[i];
    for (size_t j = 0; j < lines.size(); j++) {
      const std::string& t = lines[j];
      bool ok = c->re[i]->Match(t, 0, t.size(), c->anchor[i], s.data(), static_cast<int>(s.size()));
      ++*calls;
      h = Mix(h, ok);
      if (detail) fprintf(detail, "%zu %zu %d", i, j, ok ? 1 : 0);
      if (ok) {
        for (const absl::string_view& g : s) {
          long long b = g.data() ? static_cast<long long>(g.data() - t.data()) : -1;
          long long e = g.data() ? b + static_cast<long long>(g.size()) : -1;
          h = Mix(Mix(h, static_cast<uint64_t>(b)), static_cast<uint64_t>(e));
          if (detail) fprintf(detail, " %lld:%lld", b, e);
        }
      }
      if (detail) fputc('\n', detail);
    }
  }
  return h;
}

int main(int argc, char** argv) {
  if (argc < 6) {
    fprintf(stderr, "usage: logscan <patterns> <lines> <rare-patterns> <rare-lines> <results-out> [reps]\n");
    return 2;
  }
  std::vector<Pat> pats = ReadPats(argv[1]);
  std::vector<std::string> lines = ReadLines(argv[2]);
  std::vector<Pat> rare_pats = ReadPats(argv[3]);
  std::vector<std::string> rare_lines = ReadLines(argv[4]);
  int reps = argc > 6 ? atoi(argv[6]) : 3;
  FILE* so = stdout;
  if (argc > 7 && !(so = fopen(argv[7], "w"))) { perror("stats"); return 2; }
  LoadCounters();

  long long live0 = allocount_live();

  Compiled hot, rare;
  Compile(pats, &hot);
  Compile(rare_pats, &rare);

  // Warm-up pass, also records every result.
  FILE* detail = fopen(argv[5], "w");
  if (!detail) { perror("results"); return 2; }
  long long calls = 0;
  uint64_t ref = Pass(&hot, &hot.sub, lines, &calls, detail);
  uint64_t rref = Pass(&rare, &rare.sub, rare_lines, &calls, detail);
  fclose(detail);

  // Steady state: repeat the hot workload and count allocations.
  long long steady_calls = 0, mism = 0;
  long long a0 = allocount_allocs();
  for (int r = 0; r < reps; r++)
    if (Pass(&hot, &hot.sub, lines, &steady_calls, NULL) != ref) mism++;
  long long steady_allocs = allocount_allocs() - a0;

  // Occasional heavy rule, then back to normal traffic.
  long long rare_calls = 0;
  if (Pass(&rare, &rare.sub, rare_lines, &rare_calls, NULL) != rref) mism++;
  if (Pass(&hot, &hot.sub, lines, &rare_calls, NULL) != ref) mism++;

  // Concurrent use of the same compiled regexes.
  const int kThreads = 4;
  std::vector<std::vector<std::vector<absl::string_view>>> tsub(kThreads, hot.sub);
  std::vector<uint64_t> th(kThreads), trh(kThreads);
  std::vector<long long> tcalls(kThreads);
  {
    std::vector<std::thread> ts;
    for (int k = 0; k < kThreads; k++)
      ts.emplace_back([&, k] {
        std::vector<std::vector<absl::string_view>> rs = rare.sub;
        for (int r = 0; r < 2; r++) {
          th[k] = Pass(&hot, &tsub[k], lines, &tcalls[k], NULL);
          trh[k] = Pass(&rare, &rs, rare_lines, &tcalls[k], NULL);
          if (th[k] != ref || trh[k] != rref) break;
        }
      });
    for (std::thread& t : ts) t.join();
  }
  long long mt_mism = 0;
  for (int k = 0; k < kThreads; k++) mt_mism += (th[k] != ref) + (trh[k] != rref);

  Destroy(&hot);
  Destroy(&rare);
  tsub.clear(); tsub.shrink_to_fit();
  long long retained = allocount_live() - live0;

  fprintf(so, "calls_steady %lld\n", steady_calls);
  fprintf(so, "allocs_steady %lld\n", steady_allocs);
  fprintf(so, "allocs_per_call %.6f\n", steady_calls ? (double)steady_allocs / steady_calls : 0.0);
  fprintf(so, "retained_bytes %lld\n", retained);
  fprintf(so, "digest %016llx %016llx\n", (unsigned long long)ref, (unsigned long long)rref);
  fprintf(so, "repeat_mismatch %lld\n", mism);
  fprintf(so, "thread_mismatch %lld\n", mt_mism);
  if (so != stdout) fclose(so);
  return 0;
}
