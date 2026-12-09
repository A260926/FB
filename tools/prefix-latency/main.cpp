// Latency report for URL prefix-rule lookups on tsl::htrie_map.
// Builds a synthetic rule table (host/path prefixes plus a few exact long
// URLs), then reports the average cost of longest_prefix() and
// for_each_prefix_of() per request URL length.
#include <tsl/htrie_map.h>

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace {

std::uint64_t g_state = 0x2545F4914F6CDD1DULL;
std::uint64_t next_rand() {
  g_state ^= g_state << 13;
  g_state ^= g_state >> 7;
  g_state ^= g_state << 17;
  return g_state;
}

std::string token(std::size_t lo, std::size_t hi) {
  static const char chars[] = "abcdefghijklmnopqrstuvwxyz0123456789-";
  std::size_t n = lo + next_rand() % (hi - lo + 1);
  std::string s;
  for (std::size_t i = 0; i < n; i++) s.push_back(chars[next_rand() % 37]);
  return s;
}

std::string params(std::size_t len) {
  std::string q = "?";
  while (q.size() < len) q += token(3, 8) + "=" + token(10, 48) + "&";
  q.resize(len);
  return q;
}

}  // namespace

int main() {
  std::vector<std::string> hosts;
  for (int i = 0; i < 300; i++) hosts.push_back(token(4, 10) + ".cdn.example");

  tsl::htrie_map<char, std::int64_t> rules;
  std::vector<std::string> plain;
  for (std::int64_t i = 0; i < 120000; i++) {
    std::string r = hosts[next_rand() % hosts.size()];
    for (std::uint64_t s = next_rand() % 5; s > 0; s--) r += "/" + token(3, 12);
    plain.push_back(r);
    rules.insert(r, i);
  }
  // A few hundred exact long URLs (signed links blocked one by one).
  for (std::int64_t i = 0; i < 600; i++) {
    std::string r = plain[next_rand() % plain.size()] + "/" + token(4, 9);
    r += params(1000 + next_rand() % 2500);
    rules.insert(r, -i);
  }
  std::printf("rules: %zu\n", rules.size());
  std::printf("%10s %16s %20s\n", "url_len", "longest_prefix", "for_each_prefix_of");

  const std::size_t lengths[] = {64, 256, 1024, 2048, 4096, 8192};
  for (std::size_t len : lengths) {
    std::vector<std::string> urls;
    for (int i = 0; i < 200; i++) {
      std::string u = plain[next_rand() % plain.size()] + "/" + token(3, 10);
      if (u.size() < len) u += params(len - u.size());
      urls.push_back(u);
    }
    std::int64_t sink = 0;
    auto t0 = std::chrono::steady_clock::now();
    for (const auto& u : urls) {
      auto it = rules.longest_prefix(u);
      if (it != rules.end()) sink += it.value();
    }
    auto t1 = std::chrono::steady_clock::now();
    for (const auto& u : urls) {
      rules.for_each_prefix_of(u, [&](decltype(rules)::iterator it) { sink += it.value(); });
    }
    auto t2 = std::chrono::steady_clock::now();
    double lp = std::chrono::duration<double, std::micro>(t1 - t0).count() / urls.size();
    double fe = std::chrono::duration<double, std::micro>(t2 - t1).count() / urls.size();
    std::printf("%10zu %13.1f us %17.1f us   (%lld)\n", len, lp, fe, (long long)(sink & 0xff));
  }
  return 0;
}
