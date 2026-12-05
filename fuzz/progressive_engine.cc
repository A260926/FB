/*
 * progressive_engine.cc - Real libjpeg-turbo encode/decode pipeline plus the
 * custom suspending source manager and all cross-decoder comparisons.
 *
 * Every legal description is:
 *   1. encoded to a progressive JPEG by the production compressor (the scan
 *      script from the description is installed verbatim);
 *   2. decoded twice - once from a complete in-memory source and once through
 *      a custom suspending source manager that replays the byte supply plan;
 *   3. decoded to RGB by both paths and compared pixel-by-pixel;
 *   4. re-encoded as a sequential JPEG, whose quantized DCT coefficients are
 *      compared against the progressive decode (the two progressive paths
 *      could share a bug; the sequential encoder cannot).
 *
 * Only comparable outputs are compared: DCT method (integer ISLOW), sampling
 * factors, quality and colorspace are fixed, and JPEG bytes are never
 * compared across encoding modes.
 */

#include "progressive.h"

#include <csetjmp>
#include <cstdio>
#include <cstring>
#include <memory>

extern "C" {
#include "jpeglib.h"
#include "jerror.h"
}

namespace progressive {

namespace {

/* ---- libjpeg error bridge: turn error_exit() into a C++ longjmp result. */

struct FatalError {
  jmp_buf jump;
  char message[JMSG_LENGTH_MAX];
  bool fired;
};

void error_exit_cb(j_common_ptr cinfo)
{
  FatalError *fe = (FatalError *)cinfo->client_data;
  (*cinfo->err->format_message)(cinfo, fe->message);
  fe->fired = true;
  longjmp(fe->jump, 1);
}

void silent_output(j_common_ptr) {}

struct JpegError {
  jpeg_error_mgr mgr;
  FatalError fatal;
};

void install_error(j_common_ptr cinfo, JpegError &je)
{
  jpeg_std_error(&je.mgr);
  je.mgr.error_exit = error_exit_cb;
  je.mgr.output_message = silent_output;
  cinfo->err = &je.mgr;
  cinfo->client_data = &je.fatal;
  je.fatal.fired = false;
  je.fatal.message[0] = '\0';
}

/* ---- Compression ------------------------------------------------------- */

bool encode_jpeg(const CaseDescription &desc, bool progressive,
                 std::vector<uint8_t> &out, std::string &err)
{
  jpeg_compress_struct cinfo;
  JpegError je;
  install_error((j_common_ptr)&cinfo, je);
  jpeg_create_compress(&cinfo);

  std::vector<uint8_t> rgb = make_image(desc);
  unsigned char *jbuf = NULL;
  unsigned long jsize = 0;
  bool ok = false;

  if (setjmp(je.fatal.jump)) {
    err = std::string("compressor: ") + je.fatal.message;
    jpeg_destroy_compress(&cinfo);
    free(jbuf);
    return false;
  }

  jpeg_mem_dest(&cinfo, &jbuf, &jsize);
  cinfo.image_width = desc.width;
  cinfo.image_height = desc.height;
  cinfo.input_components = 3;
  cinfo.in_color_space = JCS_RGB;
  jpeg_set_defaults(&cinfo);
  jpeg_set_quality(&cinfo, desc.quality, TRUE);
  cinfo.dct_method = JDCT_ISLOW;

  cinfo.comp_info[0].h_samp_factor = desc.sampling[0];
  cinfo.comp_info[0].v_samp_factor = desc.sampling[1];
  cinfo.comp_info[1].h_samp_factor = desc.sampling[2];
  cinfo.comp_info[1].v_samp_factor = desc.sampling[3];
  cinfo.comp_info[2].h_samp_factor = desc.sampling[4];
  cinfo.comp_info[2].v_samp_factor = desc.sampling[5];
  cinfo.restart_interval = desc.restart_interval;

  std::vector<jpeg_scan_info> script;
  if (progressive) {
    script.reserve(desc.scans.size());
    for (const ScanSpec &s: desc.scans) {
      jpeg_scan_info js;
      memset(&js, 0, sizeof(js));
      js.comps_in_scan = (int)s.components.size();
      for (int i = 0; i < (int)s.components.size(); i++)
        js.component_index[i] = s.components[i];
      js.Ss = s.ss;
      js.Se = s.se;
      js.Ah = s.ah;
      js.Al = s.al;
      script.push_back(js);
    }
    cinfo.scan_info = script.data();
    cinfo.num_scans = (int)script.size();
  }

  jpeg_start_compress(&cinfo, TRUE);

  /* Emit an over-long COM marker.  The decoder does not save COM markers by
   * default, so it consumes them through skip_input_data; making the segment
   * larger than any single supplied window forces the suspending source
   * manager to defer part of a skip across a suspension. */
  static const unsigned char com_pad[600] = { 0 };
  jpeg_write_marker(&cinfo, JPEG_COM, com_pad, (unsigned int)sizeof(com_pad));

  JSAMPROW row = rgb.data();
  while (cinfo.next_scanline < cinfo.image_height) {
    JSAMPROW rp = row + (size_t)cinfo.next_scanline * desc.width * 3;
    jpeg_write_scanlines(&cinfo, &rp, 1);
  }
  jpeg_finish_compress(&cinfo);

  if (jsize > kMaxJpegBytes) {
    err = "encoded JPEG exceeds 1 MiB";
    jpeg_destroy_compress(&cinfo);
    free(jbuf);
    return false;
  }
  out.assign(jbuf, jbuf + jsize);
  ok = true;

  jpeg_destroy_compress(&cinfo);
  free(jbuf);
  return ok;
}

/* ---- Coefficient and RGB result holders -------------------------------- */

struct CoefImage {
  int width = 0, height = 0;
  struct Comp {
    int width_blocks = 0, height_blocks = 0;
    std::vector<JCOEF> data;   /* height_blocks * width_blocks * 64 */
  };
  std::vector<Comp> comps;
};

struct RgbImage {
  int width = 0, height = 0;
  std::vector<uint8_t> rgb;
};

/* ---- In-memory full-input decode --------------------------------------- */

bool memory_decode_coefs(const std::vector<uint8_t> &jpeg, CoefImage &img,
                         std::string &err)
{
  jpeg_decompress_struct cinfo;
  JpegError je;
  install_error((j_common_ptr)&cinfo, je);
  jpeg_create_decompress(&cinfo);
  if (setjmp(je.fatal.jump)) {
    err = std::string("memory coef decode: ") + je.fatal.message;
    jpeg_destroy_decompress(&cinfo);
    return false;
  }
  jpeg_mem_src(&cinfo, jpeg.data(), jpeg.size());
  if (jpeg_read_header(&cinfo, TRUE) != JPEG_HEADER_OK)
    ERREXIT(&cinfo, JERR_INPUT_EOF);
  cinfo.dct_method = JDCT_ISLOW;
  jvirt_barray_ptr *coefs = jpeg_read_coefficients(&cinfo);
  if (!coefs)
    ERREXIT(&cinfo, JERR_INPUT_EOF);

  img.width = (int)cinfo.image_width;
  img.height = (int)cinfo.image_height;
  img.comps.resize(cinfo.num_components);
  for (int ci = 0; ci < cinfo.num_components; ci++) {
    jpeg_component_info &comp = cinfo.comp_info[ci];
    CoefImage::Comp &out = img.comps[ci];
    out.width_blocks = (int)comp.width_in_blocks;
    out.height_blocks = (int)comp.height_in_blocks;
    out.data.resize((size_t)comp.height_in_blocks * comp.width_in_blocks *
                    DCTSIZE2);
    for (JDIMENSION row = 0; row < comp.height_in_blocks; row++) {
      JBLOCKARRAY ba = (*cinfo.mem->access_virt_barray)(
        (j_common_ptr)&cinfo, coefs[ci], row, 1, FALSE);
      memcpy(out.data.data() + (size_t)row * comp.width_in_blocks * DCTSIZE2,
             ba[0][0], comp.width_in_blocks * DCTSIZE2 * sizeof(JCOEF));
    }
  }
  jpeg_finish_decompress(&cinfo);
  jpeg_destroy_decompress(&cinfo);
  return true;
}

bool memory_decode_rgb(const std::vector<uint8_t> &jpeg, RgbImage &img,
                       std::string &err)
{
  jpeg_decompress_struct cinfo;
  JpegError je;
  install_error((j_common_ptr)&cinfo, je);
  jpeg_create_decompress(&cinfo);
  if (setjmp(je.fatal.jump)) {
    err = std::string("memory rgb decode: ") + je.fatal.message;
    jpeg_destroy_decompress(&cinfo);
    return false;
  }
  jpeg_mem_src(&cinfo, jpeg.data(), jpeg.size());
  if (jpeg_read_header(&cinfo, TRUE) != JPEG_HEADER_OK)
    ERREXIT(&cinfo, JERR_INPUT_EOF);
  cinfo.dct_method = JDCT_ISLOW;
  cinfo.out_color_space = JCS_RGB;
  jpeg_start_decompress(&cinfo);
  img.width = (int)cinfo.output_width;
  img.height = (int)cinfo.output_height;
  img.rgb.resize((size_t)img.width * img.height * 3);
  while (cinfo.output_scanline < cinfo.output_height) {
    JSAMPROW rp = img.rgb.data() +
                  (size_t)cinfo.output_scanline * img.width * 3;
    jpeg_read_scanlines(&cinfo, &rp, 1);
  }
  jpeg_finish_decompress(&cinfo);
  jpeg_destroy_decompress(&cinfo);
  return true;
}

/* ---- Custom suspending source manager ----------------------------------
 *
 * The whole JPEG lives in one contiguous buffer that stays valid for the
 * lifetime of the decode, so the source manager can expose windows directly
 * into that buffer rather than copying bytes into a private work buffer.
 * A window always begins at the decoder's current restart point
 * (pub.next_input_byte).  The supply plan only limits how many bytes past
 * that point are presented; returning FALSE with the restart point unchanged
 * is exactly the documented suspension contract, and both the marker reader
 * (local pointer reloaded after a successful fill) and the entropy reader
 * (local bit state discarded on FALSE) stay consistent.
 */

struct SuspendingSource {
  jpeg_source_mgr pub;
  const uint8_t *data;
  size_t data_size;
  const std::vector<SupplyPhase> *plan;
  size_t released = 0;        /* stream bytes the plan has released so far */
  size_t plan_index = 0;      /* current supply phase */
  int cycles_left = 0;        /* remaining no-data fill returns */
  int advances = 0;           /* bounded total drive steps */
  int suspensions = 0;        /* JPEG_SUSPENDED (FALSE fill) count */
  long pending_skip = 0;      /* skip distance deferred across suspension */
  bool exhausted = false;     /* plan consumed with no more data */
  bool limit_hit = false;
  int skip_calls = 0;         /* skip_input_data invocations */
  int deferred_skips = 0;     /* skips that had to span a suspension */
  std::vector<size_t> suspend_offsets;
};

extern "C" {

static void susp_init(j_decompress_ptr) {}

static void susp_term(j_decompress_ptr) {}

/* Process exactly one supply phase per call.  FALSE means the decoder must
 * suspend: either an explicit zero-feed/no-data phase (whose cycles are
 * banked and returned one per subsequent call) or plan exhaustion. */
static boolean advance_plan(SuspendingSource *s)
{
  if (s->advances++ >= kMaxAdvanceSteps) {
    s->limit_hit = true;
    return FALSE;
  }
  /* A previously banked suspension cycle fires now, without touching the
   * restart point or releasing any new byte. */
  if (s->cycles_left > 0) {
    s->cycles_left--;
    s->suspensions++;
    s->suspend_offsets.push_back(s->released);
    return FALSE;
  }
  while (s->plan_index < s->plan->size()) {
    const SupplyPhase &ph = (*s->plan)[s->plan_index++];
    if (ph.feed_bytes == 0) {
      if (ph.suspend_cycles > 0) {
        /* Bank the cycles; the first one suspends on this very call. */
        s->cycles_left = ph.suspend_cycles - 1;
        s->suspensions++;
        s->suspend_offsets.push_back(s->released);
        return FALSE;
      }
      /* A {0, 0} phase is a no-op; move to the next phase. */
      continue;
    }
    s->released += ph.feed_bytes;
    if (s->released > s->data_size)
      s->released = s->data_size;
    return TRUE;
  }
  /* The plan is consumed and no more data is scheduled.  Explicitly report
   * exhaustion rather than synthesizing a fake EOI marker. */
  s->exhausted = true;
  return FALSE;
}

static boolean susp_fill(j_decompress_ptr cinfo)
{
  SuspendingSource *s = (SuspendingSource *)cinfo->src;

  /* Honor a skip that was deferred by skip_input_data.  The library never
   * backtracks across a skip, so these not-yet-delivered stream bytes can be
   * discarded permanently: release them and move the restart pointer past
   * them by the same amount. */
  if (s->pending_skip > 0) {
    size_t cur = (size_t)(s->pub.next_input_byte - s->data);
    size_t want = cur + (size_t)s->pending_skip;
    if (want > s->data_size) {
      s->exhausted = true;
      s->pub.bytes_in_buffer = 0;
      return FALSE;
    }
    while (s->released < want) {
      if (!advance_plan(s)) {
        s->pub.bytes_in_buffer = 0;
        return FALSE;
      }
    }
    s->pub.next_input_byte = s->data + want;
    s->pending_skip = 0;
  }

  boolean ok = advance_plan(s);
  if (!ok) {
    /* FALSE means a scheduled suspension, plan exhaustion or the advance
     * limit.  Keep next_input_byte at the decoder's restart point (marker or
     * MCU start) but mark the window empty so the retried operation calls
     * fill again rather than consuming a stale partial window; the explicit
     * exhausted/limit flags then terminate the replay with a precise error. */
    s->pub.bytes_in_buffer = 0;
    return FALSE;
  }

  /* Present every released byte starting at the decoder's restart point.
   * next_input_byte already points into the contiguous JPEG buffer; only the
   * count changes, which keeps the reader's local pointer arithmetic valid.
   * Marker readers sync this pointer before each fill, while entropy readers
   * leave it at the MCU start so a mid-MCU suspension re-reads from there. */
  size_t restart = (size_t)(s->pub.next_input_byte - s->data);
  if (restart > s->released)
    restart = s->released;
  size_t count = s->released - restart;
  if (count == 0) {
    s->exhausted = true;
    s->pub.bytes_in_buffer = 0;
    return FALSE;
  }
  s->pub.next_input_byte = s->data + restart;
  s->pub.bytes_in_buffer = count;
  return TRUE;
}

static void susp_skip(j_decompress_ptr cinfo, long num_bytes)
{
  SuspendingSource *s = (SuspendingSource *)cinfo->src;
  if (num_bytes <= 0)
    return;
  s->skip_calls++;
  /* skip_input_data cannot suspend.  Consume what is available now and defer
   * the remainder; the next fill_input_buffer discards it before resuming. */
  long have = (long)s->pub.bytes_in_buffer;
  if (num_bytes <= have) {
    s->pub.next_input_byte += num_bytes;
    s->pub.bytes_in_buffer -= (size_t)num_bytes;
  } else {
    s->pending_skip += num_bytes - have;
    s->deferred_skips++;
    s->pub.next_input_byte += have;
    s->pub.bytes_in_buffer = 0;
  }
}

}  /* extern "C" */

void install_suspending(jpeg_decompress_struct *cinfo,
                        const std::vector<uint8_t> &jpeg,
                        const std::vector<SupplyPhase> &plan,
                        SuspendingSource &s)
{
  s.data = jpeg.data();
  s.data_size = jpeg.size();
  s.plan = &plan;
  s.released = 0;
  s.plan_index = 0;
  s.cycles_left = 0;
  s.advances = 0;
  s.suspensions = 0;
  s.pending_skip = 0;
  s.exhausted = false;
  s.limit_hit = false;
  s.skip_calls = 0;
  s.deferred_skips = 0;
  s.suspend_offsets.clear();
  s.pub.init_source = susp_init;
  s.pub.fill_input_buffer = susp_fill;
  s.pub.skip_input_data = susp_skip;
  s.pub.resync_to_restart = jpeg_resync_to_restart;
  s.pub.term_source = susp_term;
  s.pub.bytes_in_buffer = 0;
  s.pub.next_input_byte = jpeg.data();
  cinfo->src = &s.pub;
}

bool susp_decode_coefs(const std::vector<uint8_t> &jpeg,
                       const std::vector<SupplyPhase> &plan, CoefImage &img,
                       ReplayReport &report, std::string &err)
{
  jpeg_decompress_struct cinfo;
  JpegError je;
  install_error((j_common_ptr)&cinfo, je);
  jpeg_create_decompress(&cinfo);
  SuspendingSource src;
  install_suspending(&cinfo, jpeg, plan, src);

  if (setjmp(je.fatal.jump)) {
    err = std::string("suspending coef decode: ") + je.fatal.message;
    jpeg_destroy_decompress(&cinfo);
    return false;
  }

  int rc = jpeg_read_header(&cinfo, TRUE);
  while (rc == JPEG_SUSPENDED) {
    if (src.exhausted) {
      err = "supply plan exhausted before header completed";
      jpeg_destroy_decompress(&cinfo);
      return false;
    }
    if (src.limit_hit) {
      err = "advance limit reached during header decode";
      jpeg_destroy_decompress(&cinfo);
      return false;
    }
    rc = jpeg_read_header(&cinfo, TRUE);
  }
  if (rc != JPEG_HEADER_OK)
    ERREXIT(&cinfo, JERR_INPUT_EOF);

  cinfo.dct_method = JDCT_ISLOW;
  jvirt_barray_ptr *coefs = NULL;
  for (;;) {
    coefs = jpeg_read_coefficients(&cinfo);
    if (coefs)
      break;
    if (src.exhausted) {
      err = "supply plan exhausted before coefficient decode completed";
      jpeg_destroy_decompress(&cinfo);
      return false;
    }
    if (src.limit_hit) {
      err = "advance limit reached during coefficient decode";
      jpeg_destroy_decompress(&cinfo);
      return false;
    }
  }

  img.width = (int)cinfo.image_width;
  img.height = (int)cinfo.image_height;
  img.comps.resize(cinfo.num_components);
  for (int ci = 0; ci < cinfo.num_components; ci++) {
    jpeg_component_info &comp = cinfo.comp_info[ci];
    CoefImage::Comp &out = img.comps[ci];
    out.width_blocks = (int)comp.width_in_blocks;
    out.height_blocks = (int)comp.height_in_blocks;
    out.data.resize((size_t)comp.height_in_blocks * comp.width_in_blocks *
                    DCTSIZE2);
    for (JDIMENSION row = 0; row < comp.height_in_blocks; row++) {
      JBLOCKARRAY ba = (*cinfo.mem->access_virt_barray)(
        (j_common_ptr)&cinfo, coefs[ci], row, 1, FALSE);
      memcpy(out.data.data() + (size_t)row * comp.width_in_blocks * DCTSIZE2,
             ba[0][0], comp.width_in_blocks * DCTSIZE2 * sizeof(JCOEF));
    }
  }
  while (!jpeg_finish_decompress(&cinfo)) {
    if (src.exhausted || src.limit_hit) {
      err = "supply plan exhausted during finish_decompress";
      jpeg_destroy_decompress(&cinfo);
      return false;
    }
  }
  report.suspension_count += src.suspensions;
  report.skip_calls += src.skip_calls;
  report.deferred_skips += src.deferred_skips;
  for (size_t off: src.suspend_offsets)
    report.suspend_offsets.push_back(off);
  jpeg_destroy_decompress(&cinfo);
  return true;
}

bool susp_decode_rgb(const std::vector<uint8_t> &jpeg,
                     const std::vector<SupplyPhase> &plan, RgbImage &img,
                     ReplayReport &report, std::string &err)
{
  jpeg_decompress_struct cinfo;
  JpegError je;
  install_error((j_common_ptr)&cinfo, je);
  jpeg_create_decompress(&cinfo);
  SuspendingSource src;
  install_suspending(&cinfo, jpeg, plan, src);

  if (setjmp(je.fatal.jump)) {
    err = std::string("suspending rgb decode: ") + je.fatal.message;
    jpeg_destroy_decompress(&cinfo);
    return false;
  }

  int rc = jpeg_read_header(&cinfo, TRUE);
  while (rc == JPEG_SUSPENDED) {
    if (src.exhausted) {
      err = "supply plan exhausted before header completed";
      jpeg_destroy_decompress(&cinfo);
      return false;
    }
    if (src.limit_hit) {
      err = "advance limit reached during header decode";
      jpeg_destroy_decompress(&cinfo);
      return false;
    }
    rc = jpeg_read_header(&cinfo, TRUE);
  }
  if (rc != JPEG_HEADER_OK)
    ERREXIT(&cinfo, JERR_INPUT_EOF);

  cinfo.dct_method = JDCT_ISLOW;
  cinfo.out_color_space = JCS_RGB;
  while (!jpeg_start_decompress(&cinfo)) {
    if (src.exhausted) {
      err = "supply plan exhausted before start_decompress";
      jpeg_destroy_decompress(&cinfo);
      return false;
    }
    if (src.limit_hit) {
      err = "advance limit reached during start_decompress";
      jpeg_destroy_decompress(&cinfo);
      return false;
    }
  }

  img.width = (int)cinfo.output_width;
  img.height = (int)cinfo.output_height;
  img.rgb.resize((size_t)img.width * img.height * 3);
  while (cinfo.output_scanline < cinfo.output_height) {
    JDIMENSION before = cinfo.output_scanline;
    JSAMPROW rp = img.rgb.data() + (size_t)before * img.width * 3;
    JDIMENSION got = jpeg_read_scanlines(&cinfo, &rp, 1);
    if (got == 0) {
      if (src.exhausted) {
        err = "supply plan exhausted during scanline decode";
        jpeg_destroy_decompress(&cinfo);
        return false;
      }
      if (src.limit_hit) {
        err = "advance limit reached during scanline decode";
        jpeg_destroy_decompress(&cinfo);
        return false;
      }
    }
  }
  while (!jpeg_finish_decompress(&cinfo)) {
    if (src.exhausted || src.limit_hit) {
      err = "supply plan exhausted during rgb finish_decompress";
      jpeg_destroy_decompress(&cinfo);
      return false;
    }
  }
  report.suspension_count += src.suspensions;
  report.skip_calls += src.skip_calls;
  report.deferred_skips += src.deferred_skips;
  for (size_t off: src.suspend_offsets)
    report.suspend_offsets.push_back(off);
  jpeg_destroy_decompress(&cinfo);
  return true;
}

/* ---- Comparisons ------------------------------------------------------- */

bool compare_coefs(const CoefImage &a, const CoefImage &b,
                   std::string &where)
{
  if (a.width != b.width || a.height != b.height) {
    char buf[128];
    snprintf(buf, sizeof(buf), "dimension mismatch %dx%d vs %dx%d", a.width,
             a.height, b.width, b.height);
    where = buf;
    return false;
  }
  if (a.comps.size() != b.comps.size()) {
    where = "component count mismatch";
    return false;
  }
  for (size_t ci = 0; ci < a.comps.size(); ci++) {
    const auto &ca = a.comps[ci];
    const auto &cb = b.comps[ci];
    if (ca.width_blocks != cb.width_blocks ||
        ca.height_blocks != cb.height_blocks) {
      char buf[128];
      snprintf(buf, sizeof(buf), "component %zu block grid mismatch", ci);
      where = buf;
      return false;
    }
    for (int by = 0; by < ca.height_blocks; by++) {
      for (int bx = 0; bx < ca.width_blocks; bx++) {
        for (int k = 0; k < DCTSIZE2; k++) {
          size_t idx = ((size_t)by * ca.width_blocks + bx) * DCTSIZE2 + k;
          if (ca.data[idx] != cb.data[idx]) {
            char buf[160];
            snprintf(buf, sizeof(buf),
                     "component %zu block(%d,%d) coefficient %d: %d vs %d", ci,
                     bx, by, k, (int)ca.data[idx], (int)cb.data[idx]);
            where = buf;
            return false;
          }
        }
      }
    }
  }
  return true;
}

long long count_blocks(const CoefImage &img)
{
  long long n = 0;
  for (const auto &c: img.comps)
    n += (long long)c.width_blocks * c.height_blocks;
  return n;
}

bool compare_rgb(const RgbImage &a, const RgbImage &b, std::string &where)
{
  if (a.width != b.width || a.height != b.height) {
    where = "RGB dimension mismatch";
    return false;
  }
  for (size_t i = 0; i < a.rgb.size(); i++) {
    if (a.rgb[i] != b.rgb[i]) {
      size_t pixel = i / 3;
      int channel = (int)(i % 3);
      char buf[160];
      snprintf(buf, sizeof(buf),
               "pixel(%zu,%zu) channel %d: %d vs %d", pixel % a.width,
               pixel / a.width, channel, (int)a.rgb[i], (int)b.rgb[i]);
      where = buf;
      return false;
    }
  }
  return true;
}

/* Marker segment ranges for classifying where suspensions occurred. */
struct MarkerRange {
  size_t start, end;     /* [start, end) byte offsets of the whole segment */
  bool standalone;
};

std::vector<MarkerRange> marker_ranges(const std::vector<uint8_t> &jpeg)
{
  std::vector<MarkerRange> out;
  size_t i = 0;
  while (i + 1 < jpeg.size()) {
    if (jpeg[i] != 0xFF) {
      i++;
      continue;
    }
    size_t p = i;
    while (p < jpeg.size() && jpeg[p] == 0xFF)
      p++;
    if (p >= jpeg.size())
      break;
    uint8_t code = jpeg[p];
    if (code == 0) {              /* stuffed FF/00 */
      i = p + 1;
      continue;
    }
    bool standalone = (code == 0xD8 || code == 0xD9 ||
                       (code >= 0xD0 && code <= 0xD7));
    if (standalone) {
      out.push_back({ i, p + 1, true });
      i = p + 1;
    } else if (p + 3 < jpeg.size()) {
      size_t len = (size_t)((jpeg[p + 1] << 8) | jpeg[p + 2]);
      size_t end = p + 2 + len;
      if (end > jpeg.size())
        end = jpeg.size();
      out.push_back({ i, end, false });
      i = end;
    } else {
      break;
    }
  }
  return out;
}

}  /* namespace */

ReplayReport run_case(const CaseDescription &desc)
{
  ReplayReport report;
  report.scan_count = (int)desc.scans.size();
  std::string err, where;

  std::string vreason;
  if (!validate_description(desc, vreason)) {
    report.status = Status::FORMAT_ERROR;
    report.message = vreason;
    return report;
  }

  /* 1. Progressive encode through the production compressor. */
  std::vector<uint8_t> jpeg;
  if (!encode_jpeg(desc, true, jpeg, err)) {
    if (err.find("1 MiB") != std::string::npos)
      report.status = Status::SIZE_LIMIT;
    else
      report.status = Status::JPEG_ERROR;
    report.message = err;
    return report;
  }
  report.jpeg_size = jpeg.size();

  /* 2a. In-memory decode: coefficients and RGB. */
  CoefImage mem_coef, susp_coef, seq_coef;
  RgbImage mem_rgb, susp_rgb;
  if (!memory_decode_coefs(jpeg, mem_coef, err)) {
    report.status = Status::JPEG_ERROR;
    report.message = err;
    return report;
  }
  if (!memory_decode_rgb(jpeg, mem_rgb, err)) {
    report.status = Status::JPEG_ERROR;
    report.message = err;
    return report;
  }

  /* 2b. Suspending decode using the description's supply plan. */
  if (!susp_decode_coefs(jpeg, desc.supply, susp_coef, report, err)) {
    report.status = err.find("exhaust") != std::string::npos ?
                    Status::SUPPLY_EXHAUSTED :
                    err.find("limit") != std::string::npos ?
                    Status::ADVANCE_LIMIT : Status::JPEG_ERROR;
    report.message = err;
    return report;
  }
  if (!susp_decode_rgb(jpeg, desc.supply, susp_rgb, report, err)) {
    report.status = err.find("exhaust") != std::string::npos ?
                    Status::SUPPLY_EXHAUSTED :
                    err.find("limit") != std::string::npos ?
                    Status::ADVANCE_LIMIT : Status::JPEG_ERROR;
    report.message = err;
    return report;
  }

  /* 3. Cross-decoder comparisons. */
  if (!compare_coefs(mem_coef, susp_coef, where)) {
    report.status = Status::DIVERGENCE;
    report.message = "memory vs suspending coefficients: " + where;
    return report;
  }
  if (!compare_rgb(mem_rgb, susp_rgb, where)) {
    report.status = Status::DIVERGENCE;
    report.message = "memory vs suspending RGB: " + where;
    return report;
  }

  /* 4. Sequential re-encode of the same image; compare quantized coeffs. */
  std::vector<uint8_t> seq_jpeg;
  if (!encode_jpeg(desc, false, seq_jpeg, err)) {
    report.status = Status::JPEG_ERROR;
    report.message = err;
    return report;
  }
  if (!memory_decode_coefs(seq_jpeg, seq_coef, err)) {
    report.status = Status::JPEG_ERROR;
    report.message = err;
    return report;
  }
  if (!compare_coefs(mem_coef, seq_coef, where)) {
    report.status = Status::DIVERGENCE;
    report.message = "progressive vs sequential coefficients: " + where;
    return report;
  }

  /* Pause classification for the self-test summary. */
  std::vector<MarkerRange> ranges = marker_ranges(jpeg);
  for (size_t off: report.suspend_offsets) {
    bool in_marker = false;
    for (const MarkerRange &r: ranges) {
      if (off >= r.start && off < r.end) {
        in_marker = true;
        break;
      }
    }
    if (in_marker)
      report.marker_pause = true;
    else
      report.entropy_pause = true;
  }

  report.blocks_compared = count_blocks(mem_coef) * 2 +
                           count_blocks(seq_coef);
  report.pixels_compared = (long long)mem_rgb.width * mem_rgb.height;
  report.status = Status::OK;
  return report;
}

bool materialize_supply(CaseDescription &desc, std::string &reason)
{
  std::vector<uint8_t> jpeg;
  if (!encode_jpeg(desc, true, jpeg, reason))
    return false;
  if (jpeg.size() > kMaxJpegBytes) {
    reason = "encoded JPEG exceeds 1 MiB";
    return false;
  }
  uint64_t seed = desc.image_seed ^
                  (0x9e3779b97f4a7c15ULL *
                   (uint64_t)(desc.mutation_seed + desc.scans.size() + 1));
  desc.supply = build_supply_plan(jpeg, seed);
  return true;
}

bool encode_description_jpeg(const CaseDescription &desc, bool progressive,
                             std::vector<uint8_t> &jpeg,
                             std::string &reason)
{
  return encode_jpeg(desc, progressive, jpeg, reason);
}

std::string test_coef_divergence_location()
{
  CoefImage a, b;
  a.width = b.width = 8;
  a.height = b.height = 8;
  CoefImage::Comp ca, cb;
  ca.width_blocks = cb.width_blocks = 1;
  ca.height_blocks = cb.height_blocks = 1;
  ca.data.assign(DCTSIZE2, 0);
  cb.data.assign(DCTSIZE2, 0);
  cb.data[7] = 42;                 /* component 1, block(0,0), coefficient 7 */
  a.comps.push_back(ca);
  a.comps.push_back(ca);
  b.comps.push_back(ca);
  b.comps.push_back(cb);
  std::string where;
  compare_coefs(a, b, where);
  return where;
}

std::string test_pixel_divergence_location()
{
  RgbImage a, b;
  a.width = b.width = 4;
  a.height = b.height = 4;
  a.rgb.assign(48, 100);
  b.rgb = a.rgb;
  b.rgb[((size_t)2 * 4 + 1) * 3 + 1] = 200;  /* pixel(1,2), channel 1 */
  std::string where;
  compare_rgb(a, b, where);
  return where;
}

Status replay_text(const std::string &text, ReplayReport &report,
                   CaseDescription *parsed_out)
{
  CaseDescription desc;
  std::string error;
  if (!parse_description(text, desc, error)) {
    report.status = Status::FORMAT_ERROR;
    report.message = error;
    return report.status;
  }
  if (parsed_out)
    *parsed_out = desc;
  report = run_case(desc);
  return report.status;
}

}  /* namespace progressive */
