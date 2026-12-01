/*
 * progressive_core.cc
 *
 * Structured, replayable fuzzing of the libjpeg-turbo progressive encode and
 * decode paths, with emphasis on AC successive-approximation refinement,
 * suspension/rollback and restart handling.
 *
 * The description parser, scan-script validator, deterministic mutator,
 * encoder driver, both decoders and the comparison logic live here so that
 * the replay CLI and the libFuzzer entry points share one implementation.
 */

#include "progressive_core.h"

#include <errno.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>

#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <vector>

extern "C" {
#include "jpeglib.h"
#include "jmorecfg.h"
}

namespace pjpg {

/* ------------------------------------------------------------------ */
/* Small utilities                                                     */
/* ------------------------------------------------------------------ */

static const char* kHeader = "progressive-jpeg-replay";

struct Rng {
  uint64_t state;

  explicit Rng(uint64_t seed) : state(seed ? seed : 0x9e3779b97f4a7c15ULL) {}

  uint64_t next() {
    uint64_t z = (state += 0x9e3779b97f4a7c15ULL);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
  }

  unsigned bounded(unsigned n) {
    return n ? (unsigned)(next() % n) : 0;
  }

  bool chance(unsigned num, unsigned den) {
    return den != 0 && (unsigned)(next() % den) < num;
  }
};

static bool is_space(char c) {
  return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f' ||
         c == '\v';
}

static void split_tokens(const std::string& line,
                         std::vector<std::string>* tokens) {
  tokens->clear();
  size_t i = 0;
  while (i < line.size()) {
    while (i < line.size() && is_space(line[i])) i++;
    size_t start = i;
    while (i < line.size() && !is_space(line[i])) i++;
    if (i > start) tokens->push_back(line.substr(start, i - start));
  }
}

static bool parse_unsigned(const std::string& token, unsigned long* value) {
  if (token.empty()) return false;
  unsigned long v = 0;
  for (size_t i = 0; i < token.size(); i++) {
    if (token[i] < '0' || token[i] > '9') return false;
    if (v > (0xFFFFFFFFUL - (unsigned long)(token[i] - '0')) / 10) return false;
    v = v * 10 + (unsigned long)(token[i] - '0');
  }
  *value = v;
  return true;
}

static int hex_value(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

static bool parse_hex(const std::string& token, std::vector<unsigned char>* out,
                      std::string* error) {
  if (token.size() % 2 != 0) {
    *error = "hex payload has an odd number of digits";
    return false;
  }
  out->resize(token.size() / 2);
  for (size_t i = 0; i < out->size(); i++) {
    int hi = hex_value(token[2 * i]);
    int lo = hex_value(token[2 * i + 1]);
    if (hi < 0 || lo < 0) {
      *error = "hex payload contains a non-hexadecimal digit";
      return false;
    }
    (*out)[i] = (unsigned char)((hi << 4) | lo);
  }
  return true;
}

static std::string to_hex(const std::vector<unsigned char>& bytes) {
  static const char digits[] = "0123456789abcdef";
  std::string out;
  out.resize(bytes.size() * 2);
  for (size_t i = 0; i < bytes.size(); i++) {
    out[2 * i] = digits[bytes[i] >> 4];
    out[2 * i + 1] = digits[bytes[i] & 0x0f];
  }
  return out;
}

static std::string format(const char* fmt, ...) {
  char buffer[512];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(buffer, sizeof(buffer), fmt, ap);
  va_end(ap);
  return std::string(buffer);
}

/* ------------------------------------------------------------------ */
/* libjpeg error handling                                             */
/* ------------------------------------------------------------------ */

struct ErrorManager {
  struct jpeg_error_mgr pub;
  jmp_buf jump;
  char message[JMSG_LENGTH_MAX];
};

static void error_exit_cb(j_common_ptr cinfo) {
  ErrorManager* err = (ErrorManager*)cinfo->err;
  err->message[0] = 0;
  if (cinfo->err->format_message != NULL)
    cinfo->err->format_message(cinfo, err->message);
  if (err->message[0] == 0) snprintf(err->message, sizeof(err->message), "libjpeg error %d", cinfo->err->msg_code);
  longjmp(err->jump, 1);
}

static void ignore_message_cb(j_common_ptr, int) {}
static void ignore_output_cb(j_common_ptr) {}

static void init_error_manager(ErrorManager* err) {
  jpeg_std_error(&err->pub);
  err->pub.error_exit = error_exit_cb;
  err->pub.emit_message = ignore_message_cb;
  err->pub.output_message = ignore_output_cb;
  err->message[0] = 0;
}

/* ------------------------------------------------------------------ */
/* Description parsing                                                */
/* ------------------------------------------------------------------ */

static bool parse_scan_line(const std::vector<std::string>& tokens,
                            ScanSpec* scan, std::string* error) {
  /* scan <comp>[,<comp>...] Ss Se Ah Al */
  if (tokens.size() != 6) {
    *error = "scan line must have the form: scan C[,C...] Ss Se Ah Al";
    return false;
  }
  scan->comps.clear();
  std::string comps = tokens[1];
  size_t pos = 0;
  while (pos <= comps.size()) {
    size_t comma = comps.find(',', pos);
    std::string item = comps.substr(pos, comma == std::string::npos
                                           ? std::string::npos : comma - pos);
    unsigned long value;
    if (!parse_unsigned(item, &value) || value > 9) {
      *error = "invalid component index in scan";
      return false;
    }
    if (!scan->comps.empty() && (int)value <= scan->comps.back()) {
      *error = "component indexes within a scan must be strictly increasing";
      return false;
    }
    scan->comps.push_back((int)value);
    if (comma == std::string::npos) break;
    pos = comma + 1;
  }
  if (scan->comps.empty()) {
    *error = "scan must list at least one component";
    return false;
  }
  unsigned long values[4];
  for (int i = 0; i < 4; i++) {
    if (!parse_unsigned(tokens[2 + i], &values[i])) {
      *error = "invalid numeric scan parameter";
      return false;
    }
  }
  if (values[0] > 63 || values[1] > 63 || values[2] > 15 || values[3] > 15) {
    *error = "scan parameter out of range";
    return false;
  }
  scan->Ss = (int)values[0];
  scan->Se = (int)values[1];
  scan->Ah = (int)values[2];
  scan->Al = (int)values[3];
  return true;
}

bool parse_description(const std::string& text, DescriptionSpec* spec,
                       std::string* error) {
  error->clear();
  if (text.size() > kMaxDescriptionBytes) {
    *error = format("description is larger than %zu bytes", kMaxDescriptionBytes);
    return false;
  }

  *spec = DescriptionSpec();
  bool saw_header = false, saw_image = false, saw_quality = false;
  bool saw_dct = false, saw_sampling = false, saw_restart = false;
  bool saw_pixels = false, saw_supply = false, saw_comment = false;
  bool saw_end = false;
  std::vector<std::string> tokens;

  size_t line_no = 0, pos = 0;
  while (pos <= text.size()) {
    size_t eol = text.find('\n', pos);
    std::string line = text.substr(pos, eol == std::string::npos
                                            ? std::string::npos : eol - pos);
    pos = (eol == std::string::npos) ? text.size() + 1 : eol + 1;
    line_no++;

    /* Strip comments (whole-line '#' comments; no inline comments). */
    bool blank = true;
    for (size_t i = 0; i < line.size(); i++)
      if (!is_space(line[i])) { blank = false; break; }
    if (blank) continue;
    size_t first = 0;
    while (first < line.size() && is_space(line[first])) first++;
    if (line[first] == '#') continue;

    split_tokens(line, &tokens);
    if (tokens.empty()) continue;

    if (!saw_header) {
      if (tokens.size() != 2 || tokens[0] != kHeader) {
        *error = format("line %zu: expected '%s <version>' header", line_no, kHeader);
        return false;
      }
      unsigned long version;
      if (!parse_unsigned(tokens[1], &version)) {
        *error = format("line %zu: invalid format version", line_no);
        return false;
      }
      if (version != kFormatVersion) {
        *error = format("line %zu: unsupported format version %lu (expected %u)",
                        line_no, version, kFormatVersion);
        return false;
      }
      saw_header = true;
      continue;
    }

    const std::string& key = tokens[0];
    if (key == "image") {
      if (saw_image) { *error = format("line %zu: duplicate 'image'", line_no); return false; }
      if (tokens.size() != 3) { *error = format("line %zu: image needs width and height", line_no); return false; }
      unsigned long w, h;
      if (!parse_unsigned(tokens[1], &w) || !parse_unsigned(tokens[2], &h)) {
        *error = format("line %zu: invalid image dimensions", line_no);
        return false;
      }
      spec->width = (unsigned)w;
      spec->height = (unsigned)h;
      saw_image = true;
    } else if (key == "quality") {
      if (saw_quality) { *error = format("line %zu: duplicate 'quality'", line_no); return false; }
      unsigned long q;
      if (tokens.size() != 2 || !parse_unsigned(tokens[1], &q)) {
        *error = format("line %zu: invalid quality", line_no);
        return false;
      }
      spec->quality = (int)q;
      saw_quality = true;
    } else if (key == "dct") {
      if (saw_dct) { *error = format("line %zu: duplicate 'dct'", line_no); return false; }
      if (tokens.size() != 2) { *error = format("line %zu: dct needs one value", line_no); return false; }
      if (tokens[1] != "int" && tokens[1] != "float") {
        *error = format("line %zu: dct must be 'int' or 'float'", line_no);
        return false;
      }
      spec->dct = tokens[1];
      saw_dct = true;
    } else if (key == "sampling") {
      if (saw_sampling) { *error = format("line %zu: duplicate 'sampling'", line_no); return false; }
      if (tokens.size() != 7) {
        *error = format("line %zu: sampling needs three h/v pairs", line_no);
        return false;
      }
      for (int i = 0; i < 3; i++) {
        unsigned long h, v;
        if (!parse_unsigned(tokens[1 + 2 * i], &h) ||
            !parse_unsigned(tokens[2 + 2 * i], &v)) {
          *error = format("line %zu: invalid sampling factor", line_no);
          return false;
        }
        spec->sampling.push_back(std::make_pair((int)h, (int)v));
      }
      saw_sampling = true;
    } else if (key == "restart") {
      if (saw_restart) { *error = format("line %zu: duplicate 'restart'", line_no); return false; }
      unsigned long r;
      if (tokens.size() != 2 || !parse_unsigned(tokens[1], &r)) {
        *error = format("line %zu: invalid restart interval", line_no);
        return false;
      }
      spec->restart = (int)r;
      saw_restart = true;
    } else if (key == "pixels") {
      if (saw_pixels) { *error = format("line %zu: duplicate 'pixels'", line_no); return false; }
      if (tokens.size() != 2) { *error = format("line %zu: pixels needs one hex token", line_no); return false; }
      if (!parse_hex(tokens[1], &spec->pixels, error)) {
        *error = format("line %zu: %s", line_no, error->c_str());
        return false;
      }
      saw_pixels = true;
    } else if (key == "comment") {
      if (saw_comment) { *error = format("line %zu: duplicate 'comment'", line_no); return false; }
      if (tokens.size() != 2) { *error = format("line %zu: comment needs one hex token", line_no); return false; }
      if (!parse_hex(tokens[1], &spec->comment, error)) {
        *error = format("line %zu: %s", line_no, error->c_str());
        return false;
      }
      saw_comment = true;
    } else if (key == "supply") {
      if (saw_supply) { *error = format("line %zu: duplicate 'supply'", line_no); return false; }
      if (tokens.size() < 2) { *error = format("line %zu: supply plan is empty", line_no); return false; }
      for (size_t i = 1; i < tokens.size(); i++) {
        unsigned long n;
        if (!parse_unsigned(tokens[i], &n)) {
          *error = format("line %zu: invalid supply entry", line_no);
          return false;
        }
        spec->supply.push_back(n);
      }
      saw_supply = true;
    } else if (key == "scan") {
      ScanSpec scan;
      if (!parse_scan_line(tokens, &scan, error)) {
        *error = format("line %zu: %s", line_no, error->c_str());
        return false;
      }
      spec->scans.push_back(scan);
    } else if (key == "end") {
      if (tokens.size() != 1) { *error = format("line %zu: unexpected tokens after 'end'", line_no); return false; }
      saw_end = true;
      break;
    } else {
      *error = format("line %zu: unknown key '%s'", line_no, key.c_str());
      return false;
    }
  }

  if (!saw_header) { *error = "missing format header"; return false; }
  if (!saw_image) { *error = "missing 'image' field"; return false; }
  if (!saw_quality) { *error = "missing 'quality' field"; return false; }
  if (!saw_dct) { *error = "missing 'dct' field"; return false; }
  if (!saw_sampling) { *error = "missing 'sampling' field"; return false; }
  if (!saw_restart) { *error = "missing 'restart' field"; return false; }
  if (!saw_pixels) { *error = "missing 'pixels' field"; return false; }
  if (!saw_supply) { *error = "missing 'supply' field"; return false; }
  if (!saw_end) { *error = "missing 'end' terminator (truncated description?)"; return false; }
  if (spec->scans.empty()) { *error = "description contains no scans"; return false; }

  spec->pixels_hex = to_hex(spec->pixels);
  spec->supply_sum = 0;
  for (size_t i = 0; i < spec->supply.size(); i++) spec->supply_sum += spec->supply[i];
  return true;
}

std::string serialize_description(const DescriptionSpec& spec) {
  std::string out;
  out += kHeader;
  out += ' ';
  out += std::to_string(kFormatVersion);
  out += '\n';
  out += format("image %u %u\n", spec.width, spec.height);
  out += format("quality %d\n", spec.quality);
  out += "dct " + spec.dct + "\n";
  out += format("sampling %d %d %d %d %d %d\n",
                spec.sampling[0].first, spec.sampling[0].second,
                spec.sampling[1].first, spec.sampling[1].second,
                spec.sampling[2].first, spec.sampling[2].second);
  out += format("restart %d\n", spec.restart);
  out += "pixels " + (spec.pixels_hex.empty() ? to_hex(spec.pixels)
                                              : spec.pixels_hex) + "\n";
  if (!spec.comment.empty()) out += "comment " + to_hex(spec.comment) + "\n";
  out += "supply";
  for (size_t i = 0; i < spec.supply.size(); i++)
    out += " " + std::to_string(spec.supply[i]);
  out += '\n';
  for (size_t i = 0; i < spec.scans.size(); i++) {
    const ScanSpec& s = spec.scans[i];
    out += "scan ";
    for (size_t c = 0; c < s.comps.size(); c++) {
      if (c) out += ',';
      out += std::to_string(s.comps[c]);
    }
    out += format(" %d %d %d %d\n", s.Ss, s.Se, s.Ah, s.Al);
  }
  out += "end\n";
  return out;
}

/* ------------------------------------------------------------------ */
/* Structural and progressive-script validation                       */
/* ------------------------------------------------------------------ */

bool validate_spec(const DescriptionSpec& spec, std::string* error) {
  error->clear();
  if (spec.width < 1 || spec.width > kMaxImageDim) {
    *error = format("image width %u is outside 1..%u", spec.width, kMaxImageDim);
    return false;
  }
  if (spec.height < 1 || spec.height > kMaxImageDim) {
    *error = format("image height %u is outside 1..%u", spec.height, kMaxImageDim);
    return false;
  }
  if (spec.quality < 1 || spec.quality > 100) {
    *error = format("quality %d is outside 1..100", spec.quality);
    return false;
  }
  if (spec.dct != "int" && spec.dct != "float") {
    *error = "dct method must be 'int' or 'float'";
    return false;
  }
  if (spec.sampling.size() != 3) {
    *error = "sampling must describe exactly three components";
    return false;
  }
  int blocks = 0;
  for (int i = 0; i < 3; i++) {
    int h = spec.sampling[i].first, v = spec.sampling[i].second;
    if (h < 1 || h > MAX_SAMP_FACTOR || v < 1 || v > MAX_SAMP_FACTOR) {
      *error = format("component %d sampling %dx%d is outside 1..%d", i, h, v,
                      MAX_SAMP_FACTOR);
      return false;
    }
    blocks += h * v;
  }
  if (blocks > C_MAX_BLOCKS_IN_MCU) {
    *error = format("sampling factors need %d blocks per MCU (limit %d)",
                    blocks, C_MAX_BLOCKS_IN_MCU);
    return false;
  }
  if (spec.restart < 0 || spec.restart > 65535) {
    *error = format("restart interval %d is outside 0..65535", spec.restart);
    return false;
  }
  size_t expected = (size_t)spec.width * spec.height * 3;
  if (spec.pixels.size() != expected) {
    *error = format("pixel data is %zu bytes, expected %zu for %ux%u RGB",
                    spec.pixels.size(), expected, spec.width, spec.height);
    return false;
  }
  if (spec.comment.size() > kMaxCommentBytes) {
    *error = format("comment is %zu bytes (limit %zu)", spec.comment.size(),
                    kMaxCommentBytes);
    return false;
  }
  if (spec.supply.empty()) {
    *error = "supply plan must contain at least one entry";
    return false;
  }  if (spec.supply.size() > kMaxSupplyEntries) {
    *error = format("supply plan has %zu entries (limit %zu)",
                    spec.supply.size(), kMaxSupplyEntries);
    return false;
  }
  unsigned long long supplied = 0;
  for (size_t i = 0; i < spec.supply.size(); i++) {
    if (spec.supply[i] > kMaxSupplyChunk) {
      *error = format("supply entry %zu is %lu bytes (limit %lu)", i,
                      spec.supply[i], kMaxSupplyChunk);
      return false;
    }
    supplied += spec.supply[i];
  }
  if (supplied == 0) {
    *error = "supply plan never supplies any data";
    return false;
  }
  if (spec.scans.empty()) {
    *error = "scan script is empty";
    return false;
  }
  if (spec.scans.size() > kMaxScans) {
    *error = format("scan script has %zu scans (limit %zu)", spec.scans.size(),
                    kMaxScans);
    return false;
  }

  /* First scan determines whether the datastream is progressive at all. */
  const ScanSpec& first = spec.scans[0];
  if (first.Ss == 0 && first.Se == DCTSIZE2 - 1) {
    *error = "first scan spans the whole spectrum: this is a sequential JPEG "
             "script, not a progressive one";
    return false;
  }
  if (first.Ss != 0 && first.Se == 0) {
    *error = "first scan selects a non-zero Ss with Se=0: lossless scripts are "
             "not supported";
    return false;
  }

  int last[3][DCTSIZE2];
  for (int c = 0; c < 3; c++)
    for (int k = 0; k < DCTSIZE2; k++) last[c][k] = -1;

  for (size_t scanno = 0; scanno < spec.scans.size(); scanno++) {
    const ScanSpec& s = spec.scans[scanno];
    int ncomps = (int)s.comps.size();
    if (ncomps <= 0 || ncomps > MAX_COMPS_IN_SCAN) {
      *error = format("scan %zu has %d components (limit %d)", scanno + 1,
                      ncomps, MAX_COMPS_IN_SCAN);
      return false;
    }
    for (int i = 0; i < ncomps; i++) {
      if (s.comps[i] < 0 || s.comps[i] >= 3) {
        *error = format("scan %zu references component %d (image has 3)",
                        scanno + 1, s.comps[i]);
        return false;
      }
      if (i > 0 && s.comps[i] <= s.comps[i - 1]) {
        *error = format("scan %zu component indexes are not strictly "
                        "increasing", scanno + 1);
        return false;
      }
    }
    if (s.Ss < 0 || s.Ss >= DCTSIZE2 || s.Se < s.Ss || s.Se >= DCTSIZE2) {
      *error = format("scan %zu spectral range %d..%d is invalid", scanno + 1,
                      s.Ss, s.Se);
      return false;
    }
    const int max_ah_al = 10;  /* 8-bit data */
    if (s.Ah < 0 || s.Ah > max_ah_al || s.Al < 0 || s.Al > max_ah_al) {
      *error = format("scan %zu Ah/Al %d/%d is outside 0..%d", scanno + 1,
                      s.Ah, s.Al, max_ah_al);
      return false;
    }
    if (s.Ss == 0) {
      if (s.Se != 0) {
        *error = format("scan %zu mixes DC and AC coefficients (Ss=0, Se=%d)",
                        scanno + 1, s.Se);
        return false;
      }
    } else if (ncomps != 1) {
      *error = format("scan %zu is an AC scan with %d components (AC scans "
                      "must have exactly one)", scanno + 1, ncomps);
      return false;
    }
    if (s.Ah != 0 && s.Al != s.Ah - 1) {
      *error = format("scan %zu refinement must satisfy Al=Ah-1 (Ah=%d, Al=%d)",
                      scanno + 1, s.Ah, s.Al);
      return false;
    }

    for (int i = 0; i < ncomps; i++) {
      int c = s.comps[i];
      if (s.Ss != 0 && last[c][0] < 0) {
        *error = format("scan %zu is an AC scan for component %d before any "
                        "DC scan for that component", scanno + 1, c);
        return false;
      }
      for (int k = s.Ss; k <= s.Se; k++) {
        int prev = last[c][k];
        if (prev < 0) {
          if (s.Ah != 0) {
            *error = format("scan %zu: component %d coefficient %d has no "
                            "predecessor bit plane (Ah=%d)", scanno + 1, c, k,
                            s.Ah);
            return false;
          }
        } else {
          if (s.Ah != prev) {
            *error = format("scan %zu: component %d coefficient %d expects "
                            "Ah=%d but scan has Ah=%d", scanno + 1, c, k, prev,
                            s.Ah);
            return false;
          }
          if (s.Al != s.Ah - 1) {
            *error = format("scan %zu: component %d coefficient %d must refine "
                            "to Al=%d, got Al=%d", scanno + 1, c, k, s.Ah - 1,
                            s.Al);
            return false;
          }
        }
        last[c][k] = s.Al;
      }
    }
  }

  for (int c = 0; c < 3; c++) {
    for (int k = 0; k < DCTSIZE2; k++) {
      if (last[c][k] < 0) {
        *error = format("component %d coefficient %d is never transmitted", c,
                        k);
        return false;
      }
      if (last[c][k] != 0) {
        *error = format("component %d coefficient %d stops at Al=%d instead of "
                        "Al=0", c, k, last[c][k]);
        return false;
      }
    }
  }
  return true;
}

bool validate_description(const std::string& text, std::string* error) {
  DescriptionSpec spec;
  if (!parse_description(text, &spec, error)) return false;
  return validate_spec(spec, error);
}

/* Remove an optional leading "# mutation-seed N" provenance comment. */
static std::string strip_provenance(const std::string& text) {
  if (text.compare(0, 16, "# mutation-seed ") != 0) return text;
  size_t eol = text.find('\n');
  if (eol == std::string::npos) return std::string();
  return text.substr(eol + 1);
}

bool validate_description_text(const std::string& text, std::string* error) {
  /* Reject a file that would be silently changed by a parse/serialise round
     trip.  This catches trailing garbage, stray comments in the middle of a
     datastream, duplicated records and any other structural drift. */
  std::string body = strip_provenance(text);
  DescriptionSpec spec;
  if (!parse_description(body, &spec, error)) return false;
  std::string canonical = serialize_description(spec);
  if (canonical != body) {
    size_t i = 0;
    size_t limit = canonical.size() < body.size() ? canonical.size() : body.size();
    while (i < limit && canonical[i] == body[i]) i++;
    size_t line = 1;
    for (size_t j = 0; j < i; j++) if (body[j] == '\n') line++;
    *error = format("description is not canonical at line %zu (offset %zu); "
                    "replay requires files produced by --generate or --mutate",
                    line, i);
    return false;
  }
  return validate_spec(spec, error);
}

/* ------------------------------------------------------------------ */
/* Encoding                                                           */
/* ------------------------------------------------------------------ */

static bool encode_common(const DescriptionSpec& spec,
                          const std::vector<ScanSpec>* scans,
                          std::vector<unsigned char>* jpeg,
                          std::string* error) {
  struct jpeg_compress_struct cinfo;
  ErrorManager jerr;
  bool created = false;
  unsigned char* out = NULL;
  unsigned long out_size = 0;
  std::vector<jpeg_scan_info> script;
  std::vector<JSAMPROW> rows(spec.height);

  init_error_manager(&jerr);
  cinfo.err = &jerr.pub;
  if (setjmp(jerr.jump)) {
    *error = std::string("encoder rejected the description: ") + jerr.message;
    if (created) jpeg_destroy_compress(&cinfo);
    free(out);
    return false;
  }
  jpeg_create_compress(&cinfo);
  created = true;
  jpeg_mem_dest(&cinfo, &out, &out_size);

  cinfo.image_width = spec.width;
  cinfo.image_height = spec.height;
  cinfo.input_components = 3;
  cinfo.in_color_space = JCS_RGB;
  jpeg_set_defaults(&cinfo);
  jpeg_set_quality(&cinfo, spec.quality, TRUE);
  cinfo.dct_method = spec.dct == "float" ? JDCT_FLOAT : JDCT_ISLOW;
  for (int i = 0; i < 3; i++) {
    cinfo.comp_info[i].h_samp_factor = spec.sampling[i].first;
    cinfo.comp_info[i].v_samp_factor = spec.sampling[i].second;
  }
  cinfo.restart_interval = (unsigned int)spec.restart;

  if (scans != NULL) {
    script.resize(scans->size());
    memset(script.data(), 0, sizeof(jpeg_scan_info) * script.size());
    for (size_t i = 0; i < scans->size(); i++) {
      const ScanSpec& s = (*scans)[i];
      script[i].comps_in_scan = (int)s.comps.size();
      for (size_t c = 0; c < s.comps.size(); c++)
        script[i].component_index[c] = s.comps[c];
      script[i].Ss = s.Ss;
      script[i].Se = s.Se;
      script[i].Ah = s.Ah;
      script[i].Al = s.Al;
    }
    cinfo.scan_info = script.data();
    cinfo.num_scans = (int)script.size();
  }

  jpeg_start_compress(&cinfo, TRUE);
  if (!spec.comment.empty())
    jpeg_write_marker(&cinfo, JPEG_COM, spec.comment.data(),
                      (unsigned int)spec.comment.size());
  for (unsigned y = 0; y < spec.height; y++)
    rows[y] = (JSAMPROW)(spec.pixels.data() + (size_t)y * spec.width * 3);
  while (cinfo.next_scanline < cinfo.image_height) {
    JDIMENSION count =
      jpeg_write_scanlines(&cinfo, &rows[cinfo.next_scanline],
                           cinfo.image_height - cinfo.next_scanline);
    if (count == 0) {
      *error = "encoder made no progress";
      jpeg_destroy_compress(&cinfo);
      free(out);
      return false;
    }
  }
  jpeg_finish_compress(&cinfo);
  jpeg->assign(out, out + out_size);
  jpeg_destroy_compress(&cinfo);
  free(out);
  return true;
}

bool encode_progressive(const DescriptionSpec& spec,
                        std::vector<unsigned char>* jpeg, std::string* error) {
  if (!validate_spec(spec, error)) return false;
  return encode_common(spec, &spec.scans, jpeg, error);
}

bool encode_sequential(const DescriptionSpec& spec,
                       std::vector<unsigned char>* jpeg, std::string* error) {
  if (!validate_spec(spec, error)) return false;
  return encode_common(spec, NULL, jpeg, error);
}

}  // namespace pjpg

namespace pjpg {

/* ------------------------------------------------------------------ */
/* JPEG datastream analysis                                           */
/* ------------------------------------------------------------------ */

struct HuffTable {
  bool present = false;
  int bits[17];
  int huffval[256];
  int count = 0;
  int mincode[17];
  int maxcode[17];
  int valptr[17];

  void build() {
    int code = 0, k = 0;
    for (int l = 1; l <= 16; l++) {
      mincode[l] = code;
      valptr[l] = k;
      for (int i = 0; i < bits[l]; i++) {
        code++;
        k++;
      }
      maxcode[l] = code - 1;
      code <<= 1;
    }
    maxcode[16] = 0x7fffffff;
    count = k;
  }
};

struct BitReader {
  const unsigned char* data;
  size_t size;
  size_t pos = 0;
  unsigned long long buffer = 0;
  int bits = 0;
  bool marker = false;

  void reset() { buffer = 0; bits = 0; marker = false; }

  bool fill_one() {
    if (pos >= size) { marker = true; return false; }
    unsigned char c = data[pos++];
    if (c == 0xFF) {
      if (pos >= size) { marker = true; return false; }
      unsigned char c2 = data[pos];
      if (c2 == 0x00) { pos++; }
      else { marker = true; return false; }
    }
    buffer = (buffer << 8) | c;
    bits += 8;
    return true;
  }

  bool get_bits(int n, int* out) {
    while (bits < n) {
      if (!fill_one()) return false;
    }
    bits -= n;
    *out = (int)((buffer >> bits) & ((1ULL << n) - 1));
    return true;
  }

  bool decode_symbol(const HuffTable& tbl, int* symbol) {
    int code = 0;
    for (int l = 1; l <= 16; l++) {
      int bit;
      if (!get_bits(1, &bit)) return false;
      code = (code << 1) | bit;
      if (tbl.maxcode[l] >= 0 && code <= tbl.maxcode[l]) {
        int index = tbl.valptr[l] + (code - tbl.mincode[l]);
        if (index < 0 || index >= tbl.count) return false;
        *symbol = tbl.huffval[index];
        return true;
      }
    }
    return false;
  }
};

static unsigned read_u16(const std::vector<unsigned char>& j, size_t off) {
  return ((unsigned)j[off] << 8) | j[off + 1];
}

bool analyze_jpeg(const std::vector<unsigned char>& jpeg, JpegAnalysis* out,
                  std::string* error) {
  *out = JpegAnalysis();
  error->clear();
  if (jpeg.size() < 4 || jpeg[0] != 0xFF || jpeg[1] != 0xD8) {
    *error = "not a JPEG datastream";
    return false;
  }
  out->size = jpeg.size();
  HuffTable dc[4], ac[4];
  size_t pos = 2;
  struct ScanInfo {
    int ns;
    int comp_id[4];
    int td[4];
    int ta[4];
    int Ss, Se, Ah, Al;
    size_t entropy_start;
    size_t entropy_end;
  };
  std::vector<ScanInfo> scans;

  while (pos + 1 < jpeg.size()) {
    if (jpeg[pos] != 0xFF) { pos++; continue; }
    size_t marker_pos = pos;
    while (pos < jpeg.size() && jpeg[pos] == 0xFF) pos++;
    if (pos >= jpeg.size()) break;
    int marker = jpeg[pos++];
    if (marker == 0xD8 || marker == 0xD9) {
      if (marker == 0xD9) break;
      continue;
    }
    if (marker >= 0xD0 && marker <= 0xD7) { out->restart_markers++; continue; }
    if (pos + 1 >= jpeg.size()) break;
    size_t length_off = pos;
    unsigned length = read_u16(jpeg, pos);
    if (length < 2 || pos + length > jpeg.size()) {
      *error = format("truncated marker 0x%02x at offset %zu", marker, marker_pos);
      return false;
    }
    out->length_field_offsets.push_back(length_off);
    const unsigned char* payload = jpeg.data() + pos + 2;
    size_t payload_len = length - 2;

    if (marker == 0xC0 || marker == 0xC1 || marker == 0xC2) {
      if (payload_len < 6) { *error = "truncated SOF"; return false; }
      out->height = ((unsigned)payload[1] << 8) | payload[2];
      out->width = ((unsigned)payload[3] << 8) | payload[4];
      out->num_components = payload[5];
      if (out->num_components > 4 || payload_len < (size_t)(6 + 3 * out->num_components)) {
        *error = "invalid SOF component list";
        return false;
      }
      for (int i = 0; i < out->num_components; i++) {
        out->component_ids[i] = payload[6 + 3 * i];
        out->h_samp[i] = payload[6 + 3 * i + 1] >> 4;
        out->v_samp[i] = payload[6 + 3 * i + 1] & 15;
      }
    } else if (marker == 0xC4) {
      size_t p = 0;
      while (p + 17 <= payload_len) {
        int index = payload[p];
        int cls = index >> 4, id = index & 15;
        p++;
        if (id > 3 || cls > 1) { *error = "invalid DHT table id"; return false; }
        HuffTable& tbl = cls == 0 ? dc[id] : ac[id];
        tbl.present = true;
        int total = 0;
        for (int i = 1; i <= 16; i++) { tbl.bits[i] = payload[p + i - 1]; total += tbl.bits[i]; }
        p += 16;
        if (total > 256 || p + total > payload_len) { *error = "invalid DHT payload"; return false; }
        for (int i = 0; i < total; i++) tbl.huffval[i] = payload[p + i];
        p += total;
        tbl.build();
      }
    } else if (marker == 0xDA) {
      if (payload_len < 1) { *error = "truncated SOS"; return false; }
      ScanInfo si;
      memset(&si, 0, sizeof(si));
      si.ns = payload[0];
      if (si.ns < 1 || si.ns > 4 || payload_len < (size_t)(1 + 2 * si.ns + 3)) {
        *error = "invalid SOS header";
        return false;
      }
      for (int i = 0; i < si.ns; i++) {
        si.comp_id[i] = payload[1 + 2 * i];
        si.td[i] = payload[2 + 2 * i] >> 4;
        si.ta[i] = payload[2 + 2 * i] & 15;
      }
      size_t p = 1 + 2 * si.ns;
      si.Ss = payload[p];
      si.Se = payload[p + 1];
      si.Ah = payload[p + 2] >> 4;
      si.Al = payload[p + 2] & 15;
      si.entropy_start = pos + length;
      /* Locate the end of the entropy-coded segment. */
      size_t q = si.entropy_start;
      while (q + 1 < jpeg.size()) {
        if (jpeg[q] != 0xFF) { q++; continue; }
        unsigned char b = jpeg[q + 1];
        if (b == 0x00) { q += 2; continue; }
        if (b >= 0xD0 && b <= 0xD7) { out->restart_markers++; q += 2; continue; }
        break;
      }
      si.entropy_end = q;
      out->entropy_starts.push_back(si.entropy_start);
      out->entropy_ends.push_back(q);
      out->sos_count++;
      scans.push_back(si);
      pos = q;
      continue;
    }
    pos += length;
  }

  if (out->width == 0 || out->height == 0 || out->num_components != 3) {
    *error = "missing or unsupported SOF";
    return false;
  }

  /* Count EOBn runs that cover more than one block in initial AC scans.
     Refinement scans are skipped: their correction bits cannot be walked
     without reconstructing coefficient state, and EOBn runs there are
     already covered by the same entropy structures. */
  int max_h = 1, max_v = 1;
  for (int i = 0; i < out->num_components; i++) {
    max_h = std::max(max_h, (int)out->h_samp[i]);
    max_v = std::max(max_v, (int)out->v_samp[i]);
  }
  for (size_t si = 0; si < scans.size(); si++) {
    const ScanInfo& s = scans[si];
    if (s.Ss == 0 || s.Ah != 0 || s.ns != 1) continue;
    int ci = -1;
    for (int i = 0; i < out->num_components; i++)
      if (s.comp_id[0] == (int)out->component_ids[i]) ci = i;
    if (ci < 0) ci = 0;
    unsigned wb = (out->width * out->h_samp[ci] + max_h * 8 - 1) /
                  (max_h * 8);
    unsigned hb = (out->height * out->v_samp[ci] + max_v * 8 - 1) /
                  (max_v * 8);
    long long blocks_left = (long long)wb * hb;
    const HuffTable& tbl = ac[s.ta[0] & 3];
    if (!tbl.present) continue;
    BitReader br;
    br.data = jpeg.data() + s.entropy_start;
    br.size = s.entropy_end - s.entropy_start;
    while (blocks_left > 0) {
      if (br.marker) break;
      /* One block: decode symbols until EOB or band end. */
      long long covered = 1;
      bool ended = false;
      for (int k = s.Ss; k <= s.Se && !ended; k++) {
        int symbol;
        if (!br.decode_symbol(tbl, &symbol)) { ended = true; break; }
        int r = symbol >> 4, sz = symbol & 15;
        if (sz) {
          k += r;
          int dummy;
          if (!br.get_bits(sz, &dummy)) { ended = true; break; }
        } else if (r == 15) {
          k += 15;
        } else {
          int extra = 0;
          if (r > 0 && !br.get_bits(r, &extra)) { ended = true; break; }
          covered = (1LL << r) + extra;
          if (covered > 1) out->multi_block_eob_runs++;
          ended = true;
        }
      }
      if (blocks_left >= covered) blocks_left -= covered;
      else blocks_left = 0;
      if (br.marker) break;
    }
  }

  out->valid = true;
  return true;
}

}  // namespace pjpg

namespace pjpg {

/* ------------------------------------------------------------------ */
/* Decoding                                                           */
/* ------------------------------------------------------------------ */

/* Pull every valid block out of the decoder's virtual coefficient arrays. */
static bool capture_coefficients(j_decompress_ptr cinfo,
                                 jvirt_barray_ptr* arrays,
                                 CoefficientImage* out, std::string* error) {
  out->num_components = cinfo->num_components;
  out->width = cinfo->image_width;
  out->height = cinfo->image_height;
  out->width_in_blocks.resize(out->num_components);
  out->height_in_blocks.resize(out->num_components);
  out->blocks.resize(out->num_components);
  for (int ci = 0; ci < cinfo->num_components; ci++) {
    jpeg_component_info* comp = &cinfo->comp_info[ci];
    unsigned wb = comp->width_in_blocks;
    unsigned hb = comp->height_in_blocks;
    out->width_in_blocks[ci] = wb;
    out->height_in_blocks[ci] = hb;
    out->blocks[ci].assign((size_t)wb * hb * DCTSIZE2, 0);
    for (unsigned row = 0; row < hb; row++) {
      JBLOCKARRAY buffer = (*cinfo->mem->access_virt_barray)(
        (j_common_ptr)cinfo, arrays[ci], row, 1, FALSE);
      for (unsigned col = 0; col < wb; col++) {
        memcpy(&out->blocks[ci][((size_t)row * wb + col) * DCTSIZE2],
               buffer[0][col], sizeof(JCOEF) * DCTSIZE2);
      }
    }
  }
  return true;
}

/* Decode with the stock in-memory source manager, which never suspends. */
bool decode_full_memory(const std::vector<unsigned char>& jpeg,
                        CoefficientImage* coefficients,
                        std::vector<unsigned char>* rgb,
                        std::string* error) {
  struct jpeg_decompress_struct cinfo;
  ErrorManager jerr;
  bool created = false;
  init_error_manager(&jerr);
  cinfo.err = &jerr.pub;
  if (setjmp(jerr.jump)) {
    *error = std::string("full-memory decoder failed: ") + jerr.message;
    if (created) jpeg_destroy_decompress(&cinfo);
    return false;
  }
  jpeg_create_decompress(&cinfo);
  created = true;
  jpeg_mem_src(&cinfo, jpeg.data(), (unsigned long)jpeg.size());
  if (jpeg_read_header(&cinfo, TRUE) != JPEG_HEADER_OK) {
    *error = "full-memory decoder did not find a JPEG header";
    jpeg_destroy_decompress(&cinfo);
    return false;
  }
  jvirt_barray_ptr* arrays = jpeg_read_coefficients(&cinfo);
  if (arrays == NULL) {
    *error = "full-memory decoder could not read coefficients";
    jpeg_destroy_decompress(&cinfo);
    return false;
  }
  if (!capture_coefficients(&cinfo, arrays, coefficients, error)) {
    jpeg_destroy_decompress(&cinfo);
    return false;
  }
  if (jpeg_finish_decompress(&cinfo) == FALSE) {
    *error = "full-memory decoder suspended unexpectedly";
    jpeg_destroy_decompress(&cinfo);
    return false;
  }

  /* Second pass for the RGB pixels. */
  jpeg_destroy_decompress(&cinfo);
  init_error_manager(&jerr);
  cinfo.err = &jerr.pub;
  if (setjmp(jerr.jump)) {
    *error = std::string("full-memory decoder failed in pixel pass: ") + jerr.message;
    jpeg_destroy_decompress(&cinfo);
    return false;
  }
  jpeg_create_decompress(&cinfo);
  jpeg_mem_src(&cinfo, jpeg.data(), (unsigned long)jpeg.size());
  jpeg_read_header(&cinfo, TRUE);
  cinfo.out_color_space = JCS_RGB;
  cinfo.dct_method = JDCT_ISLOW;
  cinfo.do_fancy_upsampling = FALSE;
  cinfo.do_block_smoothing = FALSE;
  jpeg_start_decompress(&cinfo);
  rgb->resize((size_t)cinfo.output_width * cinfo.output_height * 3);
  while (cinfo.output_scanline < cinfo.output_height) {
    JSAMPROW row = (JSAMPROW)(rgb->data() +
                              (size_t)cinfo.output_scanline *
                              cinfo.output_width * 3);
    jpeg_read_scanlines(&cinfo, &row, 1);
  }
  jpeg_finish_decompress(&cinfo);
  jpeg_destroy_decompress(&cinfo);
  return true;
}

/* A source manager that hands the decoder exactly as many bytes as the
   description's supply plan says, then suspends.  The application owns the
   refill: between decoder calls it retains everything from the library's
   restart point, discards any deferred skip distance, appends the next plan
   chunk and republishes.  No synthetic EOI is ever produced and the decoder
   object is built once. */
struct SuspendingState {
  std::vector<unsigned char> buffer;
  size_t file_pos = 0;
  size_t plan_index = 0;
  const std::vector<unsigned long>* plan = NULL;
  const std::vector<unsigned char>* jpeg = NULL;
  long long deferred_skip = 0;
  long long deferred_total = 0;
  long long pauses = 0;
  long long suspensions = 0;
  long long backtracks = 0;
  size_t buffer_base = 0;   /* absolute file offset of buffer[0] */
  bool initialized = false;
  bool reinitialized = false;
  /* For each suspension: the number of file bytes supplied so far, i.e. the
     end of the data the decoder could have consumed before it had to stop. */
  std::vector<size_t> pause_positions;
};

struct SuspendingSource {
  struct jpeg_source_mgr pub;
  SuspendingState* state;
};

static unsigned char suspend_dummy_byte;

static void suspend_init_source(j_decompress_ptr cinfo) {
  SuspendingSource* src = (SuspendingSource*)cinfo->src;
  SuspendingState* st = src->state;
  /* init_source runs exactly once per decoder object, before the first read.
     Re-entering it would mean the decoder was rebuilt, so only reset on the
     first call. */
  if (st->initialized) {
    st->reinitialized = true;
    return;
  }
  st->initialized = true;
  st->buffer.clear();
  st->file_pos = 0;
  st->plan_index = 0;
  st->deferred_skip = 0;
  st->deferred_total = 0;
  st->buffer_base = 0;
  st->pause_positions.clear();
  src->pub.next_input_byte = &suspend_dummy_byte;
  src->pub.bytes_in_buffer = 0;
}

static boolean suspend_fill_source(j_decompress_ptr cinfo) {
  SuspendingSource* src = (SuspendingSource*)cinfo->src;
  src->state->suspensions++;
  return FALSE;
}

static void suspend_skip_source(j_decompress_ptr cinfo, long count) {
  struct jpeg_source_mgr* pub = cinfo->src;
  SuspendingSource* src = (SuspendingSource*)pub;
  if (count <= 0) return;
  if ((size_t)count <= pub->bytes_in_buffer) {
    pub->next_input_byte += count;
    pub->bytes_in_buffer -= (size_t)count;
    return;
  }
  long rest = count - (long)pub->bytes_in_buffer;
  pub->next_input_byte += pub->bytes_in_buffer;
  pub->bytes_in_buffer = 0;
  /* The library is not allowed to suspend inside skip_input_data.  Record the
     distance instead of faking bytes; the application consumes it before it
     loads the next chunk. */
  src->state->deferred_skip += rest;
  src->state->deferred_total += rest;
}

static boolean suspend_resync(j_decompress_ptr cinfo, int desired) {
  return jpeg_resync_to_restart(cinfo, desired);
}

static void suspend_term_source(j_decompress_ptr) {}

/* Supply the next plan entry.  Returns 1 when bytes were published, 0 for a
   zero-byte pause, -1 when the plan is exhausted. */
static int supply_next_chunk(SuspendingState* st) {
  if (st->plan_index >= st->plan->size()) return -1;
  unsigned long chunk = (*st->plan)[st->plan_index++];
  if (chunk == 0) {
    st->pauses++;
    return 0;
  }
  size_t available = st->jpeg->size() - st->file_pos;
  if (chunk > available) chunk = (unsigned long)available;
  if (chunk == 0) return -1;
  st->buffer.insert(st->buffer.end(),
                    st->jpeg->data() + st->file_pos,
                    st->jpeg->data() + st->file_pos + chunk);
  st->file_pos += chunk;
  return 1;
}

/* Called by the application after the decoder suspended.  It keeps every
   byte from the library's restart point (the decoder may backtrack into
   them), shifts them to the front of the window, drops any deferred skip
   distance, then appends the next chunk of the supply plan. */
static int refill_after_suspension(SuspendingSource* src) {
  SuspendingState* st = src->state;
  struct jpeg_source_mgr* pub = &src->pub;
  size_t restart = st->buffer.size();
  if (pub->next_input_byte >= st->buffer.data() &&
      pub->next_input_byte <= st->buffer.data() + st->buffer.size())
    restart = (size_t)(pub->next_input_byte - st->buffer.data());
  if (restart > st->buffer.size()) restart = st->buffer.size();
  if (restart > 0) {
    st->backtracks++;
    memmove(st->buffer.data(), st->buffer.data() + restart,
            st->buffer.size() - restart);
    st->buffer.resize(st->buffer.size() - restart);
    st->buffer_base += restart;
  }
  if (st->deferred_skip > 0) {
    size_t skip = (size_t)st->deferred_skip;
    size_t available = st->jpeg->size() - st->file_pos;
    if (skip > available) skip = available;
    st->file_pos += skip;
    st->deferred_skip -= (long long)skip;
    if (st->deferred_skip < 0) st->deferred_skip = 0;
  }
  if (st->buffer.empty()) st->buffer_base = st->file_pos;

  int rc = supply_next_chunk(st);
  if (rc <= 0) {
    if (rc == 0 && st->pause_positions.size() < 4096)
      st->pause_positions.push_back(st->file_pos);
    pub->next_input_byte = st->buffer.data();
    pub->bytes_in_buffer = st->buffer.size();
    return rc;
  }
  pub->next_input_byte = st->buffer.data();
  pub->bytes_in_buffer = st->buffer.size();
  return 1;
}

/* Refill until bytes are actually available, counting zero-byte pauses. */
static bool advance_supply(SuspendingSource* src, std::string* error,
                           const char* phase) {
  SuspendingState* st = src->state;
  for (;;) {
    int rc = refill_after_suspension(src);
    if (rc < 0) {
      *error = format("%s: supply plan exhausted after %zu entries", phase,
                      st->plan_index);
      return false;
    }
    if (rc > 0) return true;
  }
}

bool decode_with_suspension(const std::vector<unsigned char>& jpeg,
                            const std::vector<unsigned long>& plan,
                            CoefficientImage* coefficients,
                            std::vector<unsigned char>* rgb,
                            ReplayStats* stats, bool* exhausted,
                            std::string* error) {
  struct jpeg_decompress_struct cinfo;
  ErrorManager jerr;
  SuspendingSource source;
  SuspendingState state;
  bool created = false;
  bool ok = false;
  long long steps = 0;
  *exhausted = false;
  error->clear();

  if (plan.size() > kMaxSupplyEntries) {
    *error = format("supply plan has %zu entries (limit %zu)", plan.size(),
                    kMaxSupplyEntries);
    *exhausted = true;
    return false;
  }
  state.jpeg = &jpeg;
  state.plan = &plan;
  state.initialized = false;
  state.reinitialized = false;
  memset(&source.pub, 0, sizeof(source.pub));
  source.state = &state;

  init_error_manager(&jerr);
  cinfo.err = &jerr.pub;
  if (setjmp(jerr.jump)) {
    *error = std::string("suspending decoder failed: ") + jerr.message;
    if (created) jpeg_destroy_decompress(&cinfo);
    return false;
  }
  jpeg_create_decompress(&cinfo);
  created = true;
  cinfo.src = &source.pub;
  source.pub.init_source = suspend_init_source;
  source.pub.fill_input_buffer = suspend_fill_source;
  source.pub.skip_input_data = suspend_skip_source;
  source.pub.resync_to_restart = suspend_resync;
  source.pub.term_source = suspend_term_source;

  /* Header.  Each JPEG_SUSPENDED return is one refill. */
  int rc;
  long long header_suspensions = 0;
  for (;;) {
    if (++steps > kMaxSuspensionSteps) {
      *error = "header: exceeded the suspension step limit";
      goto done;
    }
    rc = jpeg_read_header(&cinfo, TRUE);
    if (rc != JPEG_SUSPENDED) break;
    header_suspensions++;
    if (!advance_supply(&source, error, "header")) {
      *exhausted = true;
      goto done;
    }
  }
  if (rc != JPEG_HEADER_OK) {
    *error = "suspending decoder did not find a JPEG header";
    goto done;
  }

  /* Buffered-image mode lets one decoder object expose both the coefficient
     arrays and the final RGB image.  It is also the only mode in which the
     whole multi-scan datastream is absorbed before output.  Output options
     must be chosen before start_decompress/start_output, because the master
     modules latch them when an output pass is prepared. */
  cinfo.buffered_image = TRUE;
  cinfo.out_color_space = JCS_RGB;
  cinfo.dct_method = JDCT_ISLOW;
  cinfo.do_fancy_upsampling = FALSE;
  cinfo.do_block_smoothing = FALSE;
  {
    boolean started = jpeg_start_decompress(&cinfo);
    while (!started) {
      if (++steps > kMaxSuspensionSteps) {
        *error = "start_decompress: exceeded the suspension step limit";
        goto done;
      }
      if (!advance_supply(&source, error, "start_decompress")) {
        *exhausted = true;
        goto done;
      }
      started = jpeg_start_decompress(&cinfo);
    }
  }

  /* Absorb all scans so jpeg_read_coefficients can hand out the arrays. */
  {
    while (!jpeg_input_complete(&cinfo)) {
      if (++steps > kMaxSuspensionSteps) {
        *error = "input absorption: exceeded the suspension step limit";
        goto done;
      }
      int r = jpeg_consume_input(&cinfo);
      if (r == JPEG_SUSPENDED) {
        if (!advance_supply(&source, error, "input absorption")) {
          *exhausted = true;
          goto done;
        }
      }
    }
  }

  {
    jvirt_barray_ptr* arrays = jpeg_read_coefficients(&cinfo);
    if (arrays == NULL) {
      *error = "suspending decoder could not read coefficients";
      goto done;
    }
    if (!capture_coefficients(&cinfo, arrays, coefficients, error)) goto done;
  }

  /* Final output pass rendered from the now-complete coefficient buffer. */
  {
    boolean started = jpeg_start_output(&cinfo, cinfo.input_scan_number);
    while (!started) {
      if (++steps > kMaxSuspensionSteps) {
        *error = "start_output: exceeded the suspension step limit";
        goto done;
      }
      if (!advance_supply(&source, error, "start_output")) {
        *exhausted = true;
        goto done;
      }
      started = jpeg_start_output(&cinfo, cinfo.input_scan_number);
    }
    cinfo.out_color_space = JCS_RGB;
    cinfo.do_fancy_upsampling = FALSE;
    cinfo.do_block_smoothing = FALSE;
    rgb->resize((size_t)cinfo.output_width * cinfo.output_height * 3);
    while (cinfo.output_scanline < cinfo.output_height) {
      if (++steps > kMaxSuspensionSteps) {
        *error = "read_scanlines: exceeded the suspension step limit";
        goto done;
      }
      JSAMPROW row = (JSAMPROW)(rgb->data() +
                                (size_t)cinfo.output_scanline *
                                cinfo.output_width * 3);
      JDIMENSION got = jpeg_read_scanlines(&cinfo, &row, 1);
      if (got == 0) {
        (void)0;
        if (!advance_supply(&source, error, "read_scanlines")) {
          *exhausted = true;
          goto done;
        }
      }
    }
    jpeg_finish_output(&cinfo);
  }

  /* Verify the trailer, which also drains the last of the plan. */
  {
    boolean finished = jpeg_finish_decompress(&cinfo);
    while (!finished) {
      if (++steps > kMaxSuspensionSteps) {
        *error = "finish_decompress: exceeded the suspension step limit";
        goto done;
      }
      if (!advance_supply(&source, error, "finish_decompress")) {
        *exhausted = true;
        goto done;
      }
      finished = jpeg_finish_decompress(&cinfo);
    }
  }

  if (state.reinitialized) {
    *error = "suspending decoder re-initialised its source manager";
    goto done;
  }
  if (state.deferred_skip != 0) {
    *error = "suspending decoder left a deferred skip distance unconsumed";
    goto done;
  }
  if (stats != NULL) {
    stats->pauses = state.pauses;
    stats->suspensions = state.suspensions;
    stats->deferred_skips = state.deferred_total;
    stats->backtracks = state.backtracks;
    stats->pause_positions = state.pause_positions;
  }
  if (stats != NULL) stats->header_suspensions = header_suspensions;
  ok = true;

done:
  if (created) jpeg_destroy_decompress(&cinfo);
  return ok;
}

}  // namespace pjpg

namespace pjpg {

/* ------------------------------------------------------------------ */
/* Comparison                                                         */
/* ------------------------------------------------------------------ */

static bool compare_coefficients(const CoefficientImage& a,
                                 const CoefficientImage& b,
                                 long long* compared_blocks,
                                 std::string* divergence) {
  if (a.num_components != b.num_components) {
    *divergence = format("component count differs: %d vs %d",
                         a.num_components, b.num_components);
    return false;
  }
  if (a.width != b.width || a.height != b.height) {
    *divergence = format("image size differs: %ux%u vs %ux%u", a.width,
                         a.height, b.width, b.height);
    return false;
  }
  *compared_blocks = 0;
  for (int ci = 0; ci < a.num_components; ci++) {
    unsigned wb = a.width_in_blocks[ci], hb = a.height_in_blocks[ci];
    for (unsigned row = 0; row < hb; row++) {
      for (unsigned col = 0; col < wb; col++) {
        const JCOEF* pa = &a.blocks[ci][((size_t)row * wb + col) * DCTSIZE2];
        const JCOEF* pb = &b.blocks[ci][((size_t)row * wb + col) * DCTSIZE2];
        for (int k = 0; k < DCTSIZE2; k++) {
          if (pa[k] != pb[k]) {
            *divergence = format(
              "component %d, block (%u,%u), coefficient %d (natural order): "
              "%d vs %d", ci, col, row, k, (int)pa[k], (int)pb[k]);
            return false;
          }
        }
        (*compared_blocks)++;
      }
    }
  }
  return true;
}

static bool compare_rgb(const std::vector<unsigned char>& a,
                        const std::vector<unsigned char>& b,
                        unsigned width, unsigned height,
                        long long* compared_pixels,
                        std::string* divergence) {
  if (a.size() != b.size()) {
    *divergence = format("RGB buffer sizes differ: %zu vs %zu", a.size(),
                         b.size());
    return false;
  }
  *compared_pixels = (long long)width * height;
  for (size_t i = 0; i < a.size(); i++) {
    if (a[i] != b[i]) {
      size_t pixel = i / 3;
      *divergence = format(
        "RGB pixel (%zu,%zu) channel %zu: %u vs %u", pixel % width,
        pixel / width, i % 3, (unsigned)a[i], (unsigned)b[i]);
      return false;
    }
  }
  return true;
}

static uint64_t digest_bytes(const void* data, size_t size, uint64_t basis) {
  const unsigned char* p = (const unsigned char*)data;
  uint64_t h = basis;
  for (size_t i = 0; i < size; i++) {
    h ^= p[i];
    h *= 1099511628211ULL;
  }
  return h;
}

static uint64_t digest_coefficients(const CoefficientImage& img) {
  uint64_t h = 1469598103934665603ULL;
  for (int ci = 0; ci < img.num_components; ci++)
    h = digest_bytes(img.blocks[ci].data(),
                     img.blocks[ci].size() * sizeof(JCOEF), h);
  return h;
}

/* ------------------------------------------------------------------ */
/* Replay                                                             */
/* ------------------------------------------------------------------ */

bool replay_description(const std::string& text, const ReplayOptions& options,
                        ReplayStats* stats, std::string* error,
                        Divergence* div, bool* description_error) {
  DescriptionSpec spec;
  *stats = ReplayStats();
  if (description_error != NULL) *description_error = false;
  div->found = false;
  div->text.clear();
  error->clear();

  std::string body = strip_provenance(text);
  if (!parse_description(body, &spec, error)) {
    if (description_error != NULL) *description_error = true;
    return false;
  }
  if (serialize_description(spec) != body) {
    *error = "description is not in canonical form";
    if (description_error != NULL) *description_error = true;
    return false;
  }
  if (!validate_spec(spec, error)) {
    if (description_error != NULL) *description_error = true;
    return false;
  }

  std::vector<unsigned char> progressive;
  if (!encode_progressive(spec, &progressive, error)) {
    if (description_error != NULL) *description_error = true;
    return false;
  }
  if (progressive.size() > kMaxJpegBytes) {
    *error = format("encoded JPEG is %zu bytes (limit %zu)", progressive.size(),
                    kMaxJpegBytes);
    if (description_error != NULL) *description_error = true;
    return false;
  }
  std::vector<unsigned char> sequential;
  if (!encode_sequential(spec, &sequential, error)) {
    if (description_error != NULL) *description_error = true;
    return false;
  }

  JpegAnalysis analysis;
  if (!analyze_jpeg(progressive, &analysis, error)) return false;
  if (analysis.width != spec.width || analysis.height != spec.height ||
      analysis.num_components != 3) {
    *error = "encoded JPEG does not describe the requested image geometry";
    if (description_error != NULL) *description_error = true;
    return false;
  }
  if (analysis.h_samp[0] != (unsigned)spec.sampling[0].first ||
      analysis.v_samp[0] != (unsigned)spec.sampling[0].second ||
      analysis.h_samp[1] != (unsigned)spec.sampling[1].first ||
      analysis.v_samp[1] != (unsigned)spec.sampling[1].second ||
      analysis.h_samp[2] != (unsigned)spec.sampling[2].first ||
      analysis.v_samp[2] != (unsigned)spec.sampling[2].second) {
    *error = "encoder did not honour the requested sampling factors";
    if (description_error != NULL) *description_error = true;
    return false;
  }

  /* Path 1: full-buffer decode. */
  CoefficientImage full_coefficients;
  std::vector<unsigned char> full_rgb;
  if (!decode_full_memory(progressive, &full_coefficients, &full_rgb, error))
    return false;

  /* Sequential reference coefficients (quantized, same tables). */
  CoefficientImage sequential_coefficients;
  std::vector<unsigned char> sequential_rgb;
  if (!decode_full_memory(sequential, &sequential_coefficients, &sequential_rgb,
                          error))
    return false;

  stats->width = spec.width;
  stats->height = spec.height;
  stats->num_components = full_coefficients.num_components;
  stats->scans = spec.scans.size();
  stats->progressive_bytes = progressive.size();
  stats->sequential_bytes = sequential.size();
  stats->supply_entries = spec.supply.size();
  stats->restart_markers = (long long)analysis.restart_markers;
  stats->multi_block_eob_runs = analysis.multi_block_eob_runs;

  /* Progressive vs sequential quantized coefficients. */
  long long compared = 0;
  std::string why;
  if (!compare_coefficients(full_coefficients, sequential_coefficients,
                            &compared, &why)) {
    div->found = true;
    div->text = "progressive vs sequential coefficients: " + why;
    stats->compared_blocks = compared;
    return true;
  }
  stats->compared_blocks = compared;

  /* Path 2: suspending source manager. */
  CoefficientImage suspended_coefficients;
  std::vector<unsigned char> suspended_rgb;
  ReplayStats suspended_stats;
  bool exhausted = false;
  if (!decode_with_suspension(progressive, spec.supply,
                              &suspended_coefficients, &suspended_rgb,
                              &suspended_stats, &exhausted, error)) {
    if (exhausted && description_error != NULL) *description_error = true;
    return false;
  }
  stats->pauses = suspended_stats.pauses;
  stats->suspensions = suspended_stats.suspensions;
  stats->backtracks = suspended_stats.backtracks;
  stats->deferred_skips = suspended_stats.deferred_skips;
  stats->pause_positions = suspended_stats.pause_positions;

  long long suspended_blocks = 0;
  if (!compare_coefficients(full_coefficients, suspended_coefficients,
                            &suspended_blocks, &why)) {
    div->found = true;
    div->text = "full-memory vs suspending decoder coefficients: " + why;
    stats->compared_blocks = suspended_blocks;
    return true;
  }
  if (suspended_blocks < stats->compared_blocks)
    stats->compared_blocks = suspended_blocks;

  long long pixels = 0;
  if (!compare_rgb(full_rgb, suspended_rgb, spec.width, spec.height, &pixels,
                   &why)) {
    div->found = true;
    div->text = "full-memory vs suspending decoder RGB: " + why;
    return true;
  }
  stats->rgb_pixels = pixels;
  stats->coef_digest = digest_coefficients(full_coefficients);
  stats->rgb_digest = digest_bytes(full_rgb.data(), full_rgb.size(),
                                   1469598103934665603ULL);

  /* Full-memory progressive output must also match the sequential decode. */
  long long seq_pixels = 0;
  if (!compare_rgb(full_rgb, sequential_rgb, spec.width, spec.height,
                   &seq_pixels, &why)) {
    div->found = true;
    div->text = "progressive vs sequential RGB: " + why;
    return true;
  }
  (void)options;
  return true;
}

}  // namespace pjpg

namespace pjpg {

/* ------------------------------------------------------------------ */
/* Mutation                                                           */
/* ------------------------------------------------------------------ */

/* The predecessor bit-plane map: for every component and coefficient, the
   Al of the most recent scan that transmitted it (or -1). */
struct BitPlane {
  int last[3][DCTSIZE2];
  BitPlane() {
    for (int c = 0; c < 3; c++)
      for (int k = 0; k < DCTSIZE2; k++) last[c][k] = -1;
  }
  bool apply(const ScanSpec& s) {
    for (size_t i = 0; i < s.comps.size(); i++) {
      int c = s.comps[i];
      for (int k = s.Ss; k <= s.Se; k++) {
        if (s.Ah == 0) {
          if (last[c][k] >= 0) return false;
        } else if (last[c][k] != s.Ah) {
          return false;
        }
        last[c][k] = s.Al;
      }
    }
    return true;
  }
};

/* A description may only be mutated by editing its scan script.  Every edit
   below either splits/merges a spectral band, reorders scans, or grows /
   shrinks a successive-approximation chain by one layer.  The image, the
   sampling factors, the supply plan and every scan that the edit does not
   touch are preserved byte for byte.  Edits are accepted only if the
   resulting script still passes the same predecessor-bit-plane validation
   that guards the encoder. */

static bool same_band(const ScanSpec& a, const ScanSpec& b) {
  return a.comps == b.comps && a.Ss == b.Ss && a.Se == b.Se;
}

static bool split_band(DescriptionSpec* spec, Rng* rng, std::string* why) {
  std::vector<size_t> candidates;
  for (size_t i = 0; i < spec->scans.size(); i++) {
    const ScanSpec& s = spec->scans[i];
    if (s.Ss != 0 && s.Se > s.Ss) candidates.push_back(i);
  }
  if (candidates.empty()) {
    *why = "no multi-coefficient AC scan to split";
    return false;
  }
  size_t idx = candidates[rng->bounded((unsigned)candidates.size())];
  const ScanSpec& s = spec->scans[idx];
  int cut = s.Ss + (int)rng->bounded((unsigned)(s.Se - s.Ss));
  ScanSpec left = s, right = s;
  left.Se = cut;
  right.Ss = cut + 1;
  spec->scans[idx] = left;
  spec->scans.insert(spec->scans.begin() + (long)idx + 1, right);
  return true;
}

static bool merge_bands(DescriptionSpec* spec, Rng* rng, std::string* why) {
  std::vector<size_t> candidates;
  for (size_t i = 0; i + 1 < spec->scans.size(); i++) {
    const ScanSpec& a = spec->scans[i];
    const ScanSpec& b = spec->scans[i + 1];
    if (a.Ss != 0 && b.Ss != 0 && a.comps == b.comps && a.Ah == b.Ah &&
        a.Al == b.Al && b.Ss == a.Se + 1)
      candidates.push_back(i);
  }
  if (candidates.empty()) {
    *why = "no adjacent AC sub-bands to merge";
    return false;
  }
  size_t idx = candidates[rng->bounded((unsigned)candidates.size())];
  spec->scans[idx].Se = spec->scans[idx + 1].Se;
  spec->scans.erase(spec->scans.begin() + (long)idx + 1);
  return true;
}

static bool reorder_scans(DescriptionSpec* spec, Rng* rng, std::string* why) {
  if (spec->scans.size() < 2) {
    *why = "script is too short to reorder";
    return false;
  }
  /* Pick a contiguous window and permute it deterministically.  Try several
     windows/permutations until one yields a legal progression. */
  for (int attempt = 0; attempt < 24; attempt++) {
    size_t first = rng->bounded((unsigned)spec->scans.size());
    size_t len = 2 + rng->bounded((unsigned)std::min<size_t>(4, spec->scans.size() - 1));
    if (first + len > spec->scans.size()) first = spec->scans.size() - len;
    std::vector<ScanSpec> window(spec->scans.begin() + (long)first,
                                 spec->scans.begin() + (long)first + (long)len);
    for (size_t i = window.size(); i > 1; i--)
      std::swap(window[i - 1], window[rng->bounded((unsigned)i)]);
    std::vector<ScanSpec> trial = spec->scans;
    for (size_t i = 0; i < window.size(); i++) trial[first + i] = window[i];
    BitPlane planes;
    bool good = true;
    for (size_t i = 0; i < trial.size() && good; i++) good = planes.apply(trial[i]);
    if (good) {
      spec->scans = trial;
      return true;
    }
  }
  *why = "no legal reordering of the selected window";
  return false;
}

/* Find the first scan of a band (Ah == 0) and, if possible, the scan that
   refines it directly (same band, Ah == K, Al == K-1). */
static bool find_chain_head(const std::vector<ScanSpec>& scans,
                            const std::vector<size_t>& band_scans,
                            size_t* head, size_t* next) {
  for (size_t i = 0; i < band_scans.size(); i++) {
    const ScanSpec& s = scans[band_scans[i]];
    if (s.Ah != 0) continue;
    *head = band_scans[i];
    *next = (size_t)-1;
    for (size_t j = i + 1; j < band_scans.size(); j++) {
      const ScanSpec& t = scans[band_scans[j]];
      if (t.Ah == s.Al && t.Al == s.Al - 1) {
        *next = band_scans[j];
        break;
      }
      if (t.Ah >= s.Al) break;
    }
    return true;
  }
  return false;
}

static void list_band_scans(const std::vector<ScanSpec>& scans,
                            std::vector<std::vector<size_t> >* groups) {
  groups->clear();
  for (size_t i = 0; i < scans.size(); i++) {
    bool placed = false;
    for (size_t g = 0; g < groups->size(); g++) {
      const ScanSpec& rep = scans[(*groups)[g][0]];
      if (same_band(rep, scans[i])) {
        (*groups)[g].push_back(i);
        placed = true;
        break;
      }
    }
    if (!placed) {
      groups->push_back(std::vector<size_t>());
      groups->back().push_back(i);
    }
  }
}

/* Increase or decrease the number of AC successive-approximation layers by
   one by rewriting the head of one refinement chain. */
static bool change_refinement_layers(DescriptionSpec* spec, Rng* rng,
                                     bool add, std::string* why) {
  std::vector<std::vector<size_t> > groups;
  list_band_scans(spec->scans, &groups);
  std::vector<size_t> usable;
  for (size_t g = 0; g < groups.size(); g++) {
    const ScanSpec& rep = spec->scans[groups[g][0]];
    if (rep.Ss == 0) continue;  /* keep the DC band untouched */
    size_t head, next;
    if (!find_chain_head(spec->scans, groups[g], &head, &next)) continue;
    int k = spec->scans[head].Al;
    if (add && k < 10) usable.push_back(g);
    if (!add && k > 0 && next != (size_t)-1) usable.push_back(g);
  }
  if (usable.empty()) {
    *why = add ? "no refinement chain can grow (all heads at Al=10)"
               : "no refinement chain has a layer that can be removed";
    return false;
  }
  size_t g = usable[rng->bounded((unsigned)usable.size())];
  size_t head, next;
  find_chain_head(spec->scans, groups[g], &head, &next);
  const ScanSpec& base = spec->scans[head];
  int k = base.Al;
  if (add) {
    ScanSpec extra = base;
    extra.Ah = k + 1;
    extra.Al = k;
    spec->scans[head].Al = k + 1;
    spec->scans.insert(spec->scans.begin() + (long)head + 1, extra);
  } else {
    spec->scans[head].Al = k - 1;
    spec->scans.erase(spec->scans.begin() + (long)next);
  }
  return true;
}

static bool apply_mutation_kind(DescriptionSpec* spec, int kind, Rng* rng,
                                std::string* why) {
  switch (kind) {
    case 0: return split_band(spec, rng, why);
    case 1: return merge_bands(spec, rng, why);
    case 2: return reorder_scans(spec, rng, why);
    case 3: return change_refinement_layers(spec, rng, true, why);
    default: return change_refinement_layers(spec, rng, false, why);
  }
}

bool mutate_description(const std::string& input, uint64_t seed,
                        std::string* output, std::string* error) {
  DescriptionSpec original;
  if (!parse_description(input, &original, error)) return false;
  if (!validate_spec(original, error)) return false;

  static const int kKinds = 5;
  Rng rng(seed);
  int first_kind = (int)(seed % (uint64_t)kKinds);
  std::string last_reason;
  /* Try the seed-selected edit first, then the remaining edits.  The seed
     fully determines the outcome, and a mutation is only emitted when the
     resulting script passes validation. */
  for (int attempt = 0; attempt < kKinds; attempt++) {
    int kind = (first_kind + attempt) % kKinds;
    DescriptionSpec candidate = original;
    if (!apply_mutation_kind(&candidate, kind, &rng, &last_reason)) continue;
    if (candidate.scans.size() > kMaxScans) {
      last_reason = "mutation would exceed the scan limit";
      continue;
    }
    if (!validate_spec(candidate, error)) {
      last_reason = "mutation produced an illegal script: " + *error;
      continue;
    }
    /* The edited script may add or remove entropy-coded data, so the
       inherited supply plan can stop short of the new encoding.  Preserve
       the plan's existing pauses and chunks, but append one final chunk if
       it would no longer reach the end. */
    {
      std::vector<unsigned char> encoded;
      std::string encode_error;
      if (encode_progressive(candidate, &encoded, &encode_error)) {
        unsigned long long supplied = 0;
        for (size_t i = 0; i < candidate.supply.size(); i++)
          supplied += candidate.supply[i];
        if (supplied < encoded.size() + 8) {
          candidate.supply.push_back((unsigned long)(encoded.size() + 64));
          candidate.supply_sum = 0;
          for (size_t i = 0; i < candidate.supply.size(); i++)
            candidate.supply_sum += candidate.supply[i];
        }
      }
    }
    *output = serialize_description(candidate);
    error->clear();
    return true;
  }
  *error = "no legal mutation available: " + last_reason;
  return false;
}

/* ------------------------------------------------------------------ */
/* Generation                                                         */
/* ------------------------------------------------------------------ */

/* Build a set of legal progressive scripts that deliberately exercise
   band splitting, at least two AC refinement layers, multi-block EOB runs
   and restart markers. */
static void build_script(unsigned variant, std::vector<ScanSpec>* scans) {
  scans->clear();
  auto add = [&](std::initializer_list<int> comps, int Ss, int Se, int Ah,
                 int Al) {
    ScanSpec s;
    s.comps.assign(comps.begin(), comps.end());
    s.Ss = Ss; s.Se = Se; s.Ah = Ah; s.Al = Al;
    scans->push_back(s);
  };
  switch (variant % 4) {
    case 0:
      /* Full three-component DC, then interleaved AC layers. */
      add({0, 1, 2}, 0, 0, 0, 0);
      add({0}, 1, 63, 0, 2);
      add({1}, 1, 63, 0, 2);
      add({2}, 1, 63, 0, 2);
      add({0}, 1, 63, 2, 1);
      add({1}, 1, 63, 2, 1);
      add({2}, 1, 63, 2, 1);
      add({0}, 1, 63, 1, 0);
      add({1}, 1, 63, 1, 0);
      add({2}, 1, 63, 1, 0);
      break;
    case 1: {
      /* Band-split script: low / mid / high bands, each with two refinement
         layers.  The band edges guarantee distinct predecessor planes. */
      add({0, 1, 2}, 0, 0, 0, 0);
      const int edges[4] = { 1, 10, 30, 63 };
      for (int band = 0; band < 3; band++) {
        int Ss = edges[band], Se = edges[band + 1] - (band == 2 ? 0 : 1);
        if (band == 2) Se = 63;
        for (int c = 0; c < 3; c++) add({c}, Ss, Se, 0, 2);
        for (int c = 0; c < 3; c++) add({c}, Ss, Se, 2, 1);
        for (int c = 0; c < 3; c++) add({c}, Ss, Se, 1, 0);
      }
      break;
    }
    case 2:
      /* DC refinement plus AC refinement, restart-friendly single-block AC
         scans.  Three AC layers (Ah=3,2,1). */
      add({0, 1, 2}, 0, 0, 0, 2);
      add({0, 1, 2}, 0, 0, 2, 1);
      add({0, 1, 2}, 0, 0, 1, 0);
      for (int c = 0; c < 3; c++) add({c}, 1, 63, 0, 3);
      for (int c = 0; c < 3; c++) add({c}, 1, 63, 3, 2);
      for (int c = 0; c < 3; c++) add({c}, 1, 63, 2, 1);
      for (int c = 0; c < 3; c++) add({c}, 1, 63, 1, 0);
      break;
    default:
      /* Interleaved-by-component bands with a shared DC and per-band
         refinement. */
      add({0, 1, 2}, 0, 0, 0, 0);
      add({0}, 1, 5, 0, 1);
      add({1}, 1, 5, 0, 1);
      add({2}, 1, 5, 0, 1);
      add({0}, 6, 63, 0, 1);
      add({1}, 6, 63, 0, 1);
      add({2}, 6, 63, 0, 1);
      add({0}, 1, 5, 1, 0);
      add({1}, 1, 5, 1, 0);
      add({2}, 1, 5, 1, 0);
      add({0}, 6, 63, 1, 0);
      add({1}, 6, 63, 1, 0);
      add({2}, 6, 63, 1, 0);
      break;
  }
}

static void build_pixels(unsigned width, unsigned height, uint64_t seed,
                         std::vector<unsigned char>* pixels) {
  Rng rng(seed);
  pixels->resize((size_t)width * height * 3);
  /* Mix smooth gradients with textured blocks so AC coefficients and EOB
     runs are both exercised. */
  for (unsigned y = 0; y < height; y++) {
    for (unsigned x = 0; x < width; x++) {
      size_t i = ((size_t)y * width + x) * 3;
      unsigned base_r = (x * 255) / (width > 1 ? width - 1 : 1);
      unsigned base_g = (y * 255) / (height > 1 ? height - 1 : 1);
      if (((x ^ y) & 7) == 0) {
        (*pixels)[i + 0] = (unsigned char)rng.bounded(256);
        (*pixels)[i + 1] = (unsigned char)rng.bounded(256);
        (*pixels)[i + 2] = (unsigned char)rng.bounded(256);
      } else {
        (*pixels)[i + 0] = (unsigned char)((base_r + ((x * 13) & 31)) & 0xFF);
        (*pixels)[i + 1] = (unsigned char)((base_g + ((y * 7) & 31)) & 0xFF);
        (*pixels)[i + 2] = (unsigned char)(((x + y) * 3) & 0xFF);
      }
    }
  }
}

static void build_supply(uint64_t seed, size_t jpeg_hint,
                         std::vector<unsigned long>* plan) {
  Rng rng(seed);
  plan->clear();
  /* A deterministic mix of pauses, tiny chunks and moderate chunks.  The
     final entry is large enough to finish the stream; the decoder treats a
     plan that runs dry as an explicit error. */
  plan->push_back(0);
  plan->push_back(0);
  size_t total = 0;
  while (total < jpeg_hint + 64 && plan->size() < 400) {
    unsigned pick = rng.bounded(10);
    unsigned long chunk;
    if (pick < 2) chunk = 0;
    else if (pick < 6) chunk = 1 + rng.bounded(3);
    else if (pick < 9) chunk = 4 + rng.bounded(12);
    else chunk = 16 + rng.bounded(48);
    plan->push_back(chunk);
    total += chunk;
  }
  plan->push_back(0);
  plan->push_back(1024);
  /* The encoder's output size for these tiny images is a few hundred to a
     few thousand bytes, so a final 64 KiB chunk always reaches EOI even if
     the plan was unlucky. */
  plan->push_back(65536);
  if (total == 0) plan->push_back(4096);
}

bool generate_descriptions(uint64_t seed, unsigned count,
                           std::vector<std::string>* out, std::string* error) {
  out->clear();
  error->clear();
  if (count == 0) {
    *error = "requested zero descriptions";
    return false;
  }
  for (unsigned index = 0; index < count; index++) {
    Rng rng(seed + index * 0x9e3779b97f4a7c15ULL);
    DescriptionSpec spec;
    spec.width = 8 + rng.bounded(25);
    spec.height = 8 + rng.bounded(25);
    spec.quality = 40 + rng.bounded(55);
    spec.dct = rng.chance(1, 4) ? "float" : "int";
    /* Sampling: mostly 4:2:0 / 4:2:2 / 4:4:4, occasionally 4:1:1. */
    switch (rng.bounded(4)) {
      case 0: spec.sampling = {{2, 2}, {1, 1}, {1, 1}}; break;
      case 1: spec.sampling = {{2, 1}, {1, 1}, {1, 1}}; break;
      case 2: spec.sampling = {{1, 1}, {1, 1}, {1, 1}}; break;
      default: spec.sampling = {{4, 1}, {1, 1}, {1, 1}}; break;
    }
    /* A non-zero restart interval roughly half the time guarantees RSTn
       markers, so the suspension machinery is exercised across them. */
    spec.restart = rng.chance(1, 2) ? 1 + (int)rng.bounded(3) : 0;
    build_script(index + (unsigned)rng.bounded(4), &spec.scans);
    build_pixels(spec.width, spec.height, rng.next(), &spec.pixels);
    spec.pixels_hex = to_hex(spec.pixels);
    if (rng.chance(1, 3)) {
      size_t n = rng.bounded(24);
      spec.comment.resize(n);
      for (size_t i = 0; i < n; i++)
        spec.comment[i] = (unsigned char)('a' + rng.bounded(26));
    }
    /* Size the supply plan from an actual encode so it always terminates. */
    spec.supply.push_back(kMaxSupplyChunk);
    std::vector<unsigned char> jpeg;
    if (!encode_progressive(spec, &jpeg, error)) return false;
    build_supply(rng.next(), jpeg.size(), &spec.supply);
    spec.supply_sum = 0;
    for (size_t i = 0; i < spec.supply.size(); i++)
      spec.supply_sum += spec.supply[i];
    out->push_back(serialize_description(spec));
  }
  return true;
}

}  // namespace pjpg

namespace pjpg {

/* ------------------------------------------------------------------ */
/* Failure artefacts                                                  */
/* ------------------------------------------------------------------ */

static bool make_directories(const std::string& path) {
  if (path.empty()) return false;
  std::string current;
  for (size_t i = 0; i <= path.size(); i++) {
    if (i == path.size() || path[i] == '/') {
      if (current.empty()) {
        if (i == path.size()) break;
        current.push_back('/');
        continue;
      }
      if (mkdir(current.c_str(), 0755) != 0 && errno != EEXIST) return false;
    }
    if (i < path.size()) current.push_back(path[i]);
  }
  return true;
}

static bool write_file(const std::string& path, const std::string& data,
                       std::string* error) {
  FILE* fp = fopen(path.c_str(), "wb");
  if (fp == NULL) {
    *error = format("cannot open %s for writing: %s", path.c_str(),
                    strerror(errno));
    return false;
  }
  if (fwrite(data.data(), 1, data.size(), fp) != data.size()) {
    *error = format("short write to %s", path.c_str());
    fclose(fp);
    return false;
  }
  fclose(fp);
  return true;
}

std::string save_failure_artifacts(const std::string& dir,
                                   const std::string& tag,
                                   const std::string& failing_text,
                                   const ReplayOptions& options,
                                   const std::string& first_divergence,
                                   std::string* error) {
  error->clear();
  if (!make_directories(dir)) {
    *error = format("cannot create failure directory %s", dir.c_str());
    return std::string();
  }
  std::string base = dir + "/" + tag + "-" +
                     format("%016llx", (unsigned long long)options.mutation_seed);
  std::string case_path = base + ".case";
  std::string meta_path = base + ".txt";
  if (!write_file(case_path, failing_text, error)) return std::string();
  std::string meta;
  meta += "description: " + case_path + "\n";
  if (!options.source_text.empty()) {
    std::string source_path = base + ".source.case";
    if (!write_file(source_path, options.source_text, error)) return std::string();
    meta += "source: " + source_path + "\n";
  }
  meta += format("mutation-seed: %llu\n",
                 (unsigned long long)options.mutation_seed);
  meta += "first-divergence: " + first_divergence + "\n";
  if (!write_file(meta_path, meta, error)) return std::string();
  return case_path;
}

}  // namespace pjpg
