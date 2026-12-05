/*
 * progressive_format.cc - Versioned text format parsing/serialization and
 * structural validation of progressive scan descriptions.
 *
 * Validation deliberately runs before any JPEG object is created.  It mirrors
 * the rules of jcmaster.c validate_script() and additionally enforces the
 * task requirement that every coefficient of every component is delivered
 * all the way to Al = 0.  The "last bit position" table is exactly the
 * per-component/per-coefficient predecessor bit plane that refinement scans
 * build upon.
 */

#include "progressive.h"

#include <cctype>
#include <cstdio>
#include <sstream>

namespace progressive {

static std::vector<std::string> tokenize(const std::string &line)
{
  std::vector<std::string> out;
  std::istringstream iss(line);
  std::string tok;
  while (iss >> tok)
    out.push_back(tok);
  return out;
}

static bool parse_int(const std::string &s, long long &out)
{
  if (s.empty())
    return false;
  size_t i = 0;
  if (s[0] == '-') {
    if (s.size() == 1)
      return false;
    i = 1;
  }
  for (; i < s.size(); i++)
    if (!std::isdigit((unsigned char)s[i]))
      return false;
  try {
    size_t consumed = 0;
    out = std::stoll(s, &consumed);
    return consumed == s.size();
  } catch (...) {
    return false;
  }
}

static bool parse_uint(const std::string &s, uint64_t &out)
{
  if (s.empty())
    return false;
  for (char c: s)
    if (!std::isdigit((unsigned char)c))
      return false;
  try {
    size_t consumed = 0;
    out = std::stoull(s, &consumed);
    return consumed == s.size();
  } catch (...) {
    return false;
  }
}

bool parse_description(const std::string &text, CaseDescription &desc,
                       std::string &error)
{
  desc = CaseDescription();
  bool have_image = false, have_sampling = false, have_supply = false;
  int scan_seen = 0;
  std::istringstream in(text);
  std::string line;
  int lineno = 0;

  auto fail = [&](const std::string &what) -> bool {
    char buf[128];
    snprintf(buf, sizeof(buf), "line %d: %s", lineno, what.c_str());
    error = buf;
    return false;
  };

  while (std::getline(in, line)) {
    lineno++;
    /* Strip comments and whitespace-only lines. */
    size_t hash = line.find('#');
    if (hash != std::string::npos)
      line.erase(hash);
    std::vector<std::string> t = tokenize(line);
    if (t.empty())
      continue;

    if (t[0] == "FORMAT") {
      if (t.size() != 3 || t[1] != "progressive-replay")
        return fail("expected: FORMAT progressive-replay <version>");
      long long v;
      if (!parse_int(t[2], v) || v != kFormatVersion)
        return fail("unsupported format version");
      desc.version = (int)v;
    } else if (t[0] == "IMAGE") {
      if (t.size() != 4 || t[3].rfind("seed=", 0) != 0)
        return fail("expected: IMAGE <width> <height> seed=<n>");
      long long w, h;
      uint64_t seed;
      if (!parse_int(t[1], w) || !parse_int(t[2], h) ||
          !parse_uint(t[3].substr(5), seed))
        return fail("malformed IMAGE directive");
      desc.width = (int)w;
      desc.height = (int)h;
      desc.image_seed = seed;
      have_image = true;
    } else if (t[0] == "SAMPLING") {
      if (t.size() != 7)
        return fail("expected: SAMPLING <h0> <v0> <h1> <v1> <h2> <v2>");
      long long v[6];
      for (int i = 0; i < 6; i++)
        if (!parse_int(t[i + 1], v[i]))
          return fail("malformed SAMPLING directive");
      for (int i = 0; i < 6; i++)
        desc.sampling[i] = (int)v[i];
      have_sampling = true;
    } else if (t[0] == "RESTART") {
      if (t.size() != 2)
        return fail("expected: RESTART <mcu-interval|0>");
      long long r;
      if (!parse_int(t[1], r) || r < 0 || r > 65535)
        return fail("RESTART out of range");
      desc.restart_interval = (unsigned int)r;
    } else if (t[0] == "QUALITY") {
      if (t.size() != 2)
        return fail("expected: QUALITY <1..100>");
      long long q;
      if (!parse_int(t[1], q))
        return fail("malformed QUALITY directive");
      desc.quality = (int)q;
    } else if (t[0] == "SUPPLY") {
      if (t.size() < 3 || (t.size() - 1) % 2 != 0)
        return fail("expected: SUPPLY <feed> <suspend> [<feed> <suspend> ...]");
      for (size_t i = 1; i + 1 < t.size(); i += 2) {
        long long feed, susp;
        if (!parse_int(t[i], feed) || !parse_int(t[i + 1], susp))
          return fail("malformed SUPPLY phase");
        if (feed < 0 || susp < 0)
          return fail("negative SUPPLY value");
        SupplyPhase phase;
        phase.feed_bytes = (size_t)feed;
        phase.suspend_cycles = (int)susp;
        desc.supply.push_back(phase);
      }
      have_supply = true;
    } else if (t[0] == "SCAN") {
      if (t.size() < 7)
        return fail("expected: SCAN <ncomps> <c...> <Ss> <Se> <Ah> <Al>");
      long long ncomps;
      if (!parse_int(t[1], ncomps) || ncomps < 1 || ncomps > 4)
        return fail("bad SCAN component count");
      size_t need = (size_t)(2 + ncomps + 4);
      if (t.size() != need)
        return fail("SCAN field count does not match ncomps");
      ScanSpec scan;
      long long idx;
      for (int c = 0; c < (int)ncomps; c++) {
        if (!parse_int(t[2 + c], idx))
          return fail("bad SCAN component index");
        scan.components.push_back((int)idx);
      }
      long long ss, se, ah, al;
      if (!parse_int(t[2 + ncomps], ss) ||
          !parse_int(t[3 + ncomps], se) ||
          !parse_int(t[4 + ncomps], ah) ||
          !parse_int(t[5 + ncomps], al))
        return fail("malformed SCAN progression parameters");
      scan.ss = (int)ss;
      scan.se = (int)se;
      scan.ah = (int)ah;
      scan.al = (int)al;
      desc.scans.push_back(scan);
      scan_seen++;
      if (scan_seen > kMaxScans)
        return fail("too many scans");
    } else if (t[0] == "MUTATION") {
      if (t.size() != 2 || t[1].rfind("seed=", 0) != 0)
        return fail("expected: MUTATION seed=<n>");
      uint64_t ms;
      if (!parse_uint(t[1].substr(5), ms))
        return fail("malformed MUTATION directive");
      desc.mutation_seed = ms;
    } else {
      return fail("unknown directive '" + t[0] + "'");
    }
  }

  if (desc.version != kFormatVersion)
    return fail("missing FORMAT directive");
  if (!have_image)
    return fail("missing IMAGE directive");
  if (!have_sampling)
    return fail("missing SAMPLING directive");
  if (!have_supply)
    return fail("missing SUPPLY plan");
  if (desc.scans.empty())
    return fail("at least one SCAN is required");

  std::string reason;
  if (!validate_description(desc, reason)) {
    error = reason;
    return false;
  }
  desc.valid = true;
  return true;
}

std::string serialize_description(const CaseDescription &d)
{
  std::ostringstream o;
  o << "# Progressive JPEG structured replay description (versioned text)\n";
  o << "FORMAT progressive-replay " << kFormatVersion << "\n";
  o << "IMAGE " << d.width << " " << d.height << " seed=" << d.image_seed
    << "\n";
  o << "SAMPLING";
  for (int i = 0; i < 6; i++)
    o << " " << d.sampling[i];
  o << "\n";
  o << "RESTART " << d.restart_interval << "\n";
  o << "QUALITY " << d.quality << "\n";
  o << "SUPPLY";
  for (const SupplyPhase &p: d.supply)
    o << " " << p.feed_bytes << " " << p.suspend_cycles;
  o << "\n";
  for (const ScanSpec &s: d.scans) {
    o << "SCAN " << s.components.size();
    for (int c: s.components)
      o << " " << c;
    o << " " << s.ss << " " << s.se << " " << s.ah << " " << s.al << "\n";
  }
  if (d.mutation_seed != 0)
    o << "MUTATION seed=" << d.mutation_seed << "\n";
  return o.str();
}

bool validate_description(const CaseDescription &d, std::string &reason)
{
  char buf[160];

  if (d.version != kFormatVersion) {
    reason = "unsupported format version";
    return false;
  }
  if (d.width < kMinDimension || d.width > kMaxDimension ||
      d.height < kMinDimension || d.height > kMaxDimension) {
    reason = "image dimensions must be in 1..64";
    return false;
  }
  for (int i = 0; i < 6; i++) {
    if (d.sampling[i] < 1 || d.sampling[i] > kMaxSampFactor) {
      reason = "sampling factors must be in 1..4";
      return false;
    }
  }
  if (d.quality < 1 || d.quality > 100) {
    reason = "quality must be in 1..100";
    return false;
  }
  if (d.scans.empty() || (int)d.scans.size() > kMaxScans) {
    reason = "scan count must be in 1..128";
    return false;
  }
  /* The supply plan is a delivery-time concern.  An empty plan simply means
   * it has not been materialized yet (the generator fills it in after
   * encoding); a non-empty plan must be well-formed and deliver at least one
   * byte.  The text parser additionally requires a complete plan. */
  if (!d.supply.empty()) {
    size_t total_feed = 0;
    for (const SupplyPhase &p: d.supply) {
      if (p.suspend_cycles < 0) {
        reason = "negative suspend count in supply plan";
        return false;
      }
      total_feed += p.feed_bytes;
    }
    if (total_feed == 0) {
      reason = "supply plan never delivers any byte";
      return false;
    }
  }

  /* Predecessor bit plane: last Al seen for component ci, coefficient k.
   * -1 means the coefficient has never appeared in a scan. */
  int last_bitpos[kMaxComponents][kCoefCount];
  for (int ci = 0; ci < kMaxComponents; ci++)
    for (int k = 0; k < kCoefCount; k++)
      last_bitpos[ci][k] = -1;

  for (int si = 0; si < (int)d.scans.size(); si++) {
    const ScanSpec &s = d.scans[si];
    int ncomps = (int)s.components.size();
    snprintf(buf, sizeof(buf), "scan %d rejected: ", si + 1);
    std::string prefix = buf;

    if (ncomps < 1 || ncomps > 4) {
      reason = prefix + "component count out of range";
      return false;
    }
    for (int ci = 0; ci < ncomps; ci++) {
      if (s.components[ci] < 0 || s.components[ci] >= kMaxComponents) {
        reason = prefix + "component index out of range";
        return false;
      }
      if (ci > 0 && s.components[ci] <= s.components[ci - 1]) {
        reason = prefix + "components must be strictly increasing (SOF order)";
        return false;
      }
    }
    if (s.ss < 0 || s.ss >= kCoefCount || s.se < s.ss ||
        s.se >= kCoefCount) {
      reason = prefix + "Ss/Se out of range";
      return false;
    }
    if (s.ah < 0 || s.ah > kMaxAhAl || s.al < 0 || s.al > kMaxAhAl) {
      reason = prefix + "Ah/Al out of range";
      return false;
    }
    if (s.ss == 0 && s.se != 0) {
      reason = prefix + "DC and AC coefficients cannot share a scan";
      return false;
    }
    if (s.ss != 0 && ncomps != 1) {
      reason = prefix + "AC scans must cover exactly one component";
      return false;
    }

    for (int ci = 0; ci < ncomps; ci++) {
      int comp = s.components[ci];
      if (s.ss != 0 && last_bitpos[comp][0] < 0) {
        reason = prefix + "AC scan before any DC scan of the component";
        return false;
      }
      for (int k = s.ss; k <= s.se; k++) {
        if (last_bitpos[comp][k] < 0) {
          if (s.ah != 0) {
            reason = prefix +
                     "first scan of a coefficient must use Ah = 0";
            return false;
          }
        } else {
          if (s.ah != last_bitpos[comp][k] || s.al != s.ah - 1) {
            reason = prefix +
                     "refinement must set Ah to the prior Al and Al = Ah - 1";
            return false;
          }
        }
        last_bitpos[comp][k] = s.al;
      }
    }
  }

  /* Every component must have a DC scan, and every coefficient must be
   * delivered completely (final bit position Al = 0). */
  for (int ci = 0; ci < kMaxComponents; ci++) {
    if (last_bitpos[ci][0] < 0) {
      reason = "component is missing its DC scan";
      return false;
    }
    for (int k = 0; k < kCoefCount; k++) {
      if (last_bitpos[ci][k] != 0) {
        snprintf(buf, sizeof(buf),
                 "component %d coefficient %d never reaches Al = 0", ci, k);
        reason = buf;
        return false;
      }
    }
  }
  return true;
}

const char *status_string(Status st)
{
  switch (st) {
  case Status::OK: return "OK";
  case Status::FORMAT_ERROR: return "FORMAT_ERROR";
  case Status::SUPPLY_EXHAUSTED: return "SUPPLY_EXHAUSTED";
  case Status::ADVANCE_LIMIT: return "ADVANCE_LIMIT";
  case Status::JPEG_ERROR: return "JPEG_ERROR";
  case Status::DIVERGENCE: return "DIVERGENCE";
  case Status::SIZE_LIMIT: return "SIZE_LIMIT";
  }
  return "UNKNOWN";
}

}  /* namespace progressive */
