// lzstream: tiny command line front end for raw LZHAM streams (no container header).
//   lzstream c <dict_log2> <in> <out>                       compress (level default, adler32 trailer)
//   lzstream d <dict_log2> <in> <out> [opts]                decompress
//      -u            unbuffered decompression (whole output buffer, size from -cap)
//      -chunk N      feed the decoder N input bytes per call (default 65536)
//      -cap N        stop after writing N output bytes (default 1 GiB)
//      -noadler      do not verify the adler32 trailer
#include "lzham_static_lib.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

typedef std::vector<unsigned char> buf;

static bool readf(const char *p, buf &b)
{
   FILE *f = fopen(p, "rb"); if (!f) return false;
   fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
   b.resize(n); bool ok = (n == 0) || fread(b.data(), 1, n, f) == (size_t)n; fclose(f); return ok;
}

static const char *status_name(int s)
{
   static const char *n[] = {"NOT_FINISHED", "HAS_MORE_OUTPUT", "NEEDS_MORE_INPUT", "SUCCESS", "FAILED_INITIALIZING", "FAILED_DEST_BUF_TOO_SMALL",
      "FAILED_EXPECTED_MORE_RAW_BYTES", "FAILED_BAD_CODE", "FAILED_ADLER32", "FAILED_BAD_RAW_BLOCK", "FAILED_BAD_COMP_BLOCK_SYNC_CHECK",
      "FAILED_BAD_ZLIB_HEADER", "FAILED_NEED_SEED_BYTES", "FAILED_BAD_SEED_BYTES", "FAILED_BAD_SYNC_BLOCK", "INVALID_PARAMETER"};
   return (s >= 0 && s < 16) ? n[s] : "?";
}

int main(int argc, char **argv)
{
   if (argc < 5) { fprintf(stderr, "usage: lzstream c|d dict_log2 in out [-u] [-chunk N] [-cap N] [-noadler]\n"); return 2; }
   lzham_static_lib lib; lib.load();
   unsigned dict = atoi(argv[2]);
   buf in; if (!readf(argv[3], in)) { fprintf(stderr, "cannot read %s\n", argv[3]); return 2; }
   FILE *out = fopen(argv[4], "wb"); if (!out) { fprintf(stderr, "cannot write %s\n", argv[4]); return 2; }

   if (argv[1][0] == 'c') {
      lzham_compress_params p; memset(&p, 0, sizeof(p)); p.m_struct_size = sizeof(p);
      p.m_dict_size_log2 = dict; p.m_level = LZHAM_COMP_LEVEL_DEFAULT; p.m_max_helper_threads = 0;
      buf o(in.size() + in.size() / 2 + 1024); size_t olen = o.size(); lzham_uint32 adler = 0;
      lzham_compress_status_t st = lib.lzham_compress_memory(&p, o.data(), &olen, in.data(), in.size(), &adler);
      if (st != LZHAM_COMP_STATUS_SUCCESS) { fprintf(stderr, "compress failed: %d\n", st); return 1; }
      fwrite(o.data(), 1, olen, out); fclose(out);
      printf("compressed %zu -> %zu bytes\n", in.size(), olen);
      return 0;
   }

   bool unbuffered = false, adler = true; size_t chunk = 65536, cap = (size_t)1 << 30;
   for (int i = 5; i < argc; i++) {
      if (!strcmp(argv[i], "-u")) unbuffered = true;
      else if (!strcmp(argv[i], "-noadler")) adler = false;
      else if (!strcmp(argv[i], "-chunk") && i + 1 < argc) chunk = strtoull(argv[++i], NULL, 10);
      else if (!strcmp(argv[i], "-cap") && i + 1 < argc) cap = strtoull(argv[++i], NULL, 10);
   }
   if (!chunk) chunk = 1;
   lzham_decompress_params p; memset(&p, 0, sizeof(p)); p.m_struct_size = sizeof(p);
   p.m_dict_size_log2 = dict; p.m_decompress_flags = (adler ? LZHAM_DECOMP_FLAG_COMPUTE_ADLER32 : 0) | (unbuffered ? LZHAM_DECOMP_FLAG_OUTPUT_UNBUFFERED : 0);

   if (unbuffered) {
      buf o(cap); size_t olen = cap;
      lzham_decompress_status_t st = lib.lzham_decompress_memory(&p, o.data(), &olen, in.data(), in.size(), NULL);
      fwrite(o.data(), 1, olen, out); fclose(out);
      printf("status=%s consumed=%zu written=%zu\n", status_name(st), in.size(), olen);
      return st == LZHAM_DECOMP_STATUS_SUCCESS ? 0 : 1;
   }

   lzham_decompress_state_ptr s = lib.lzham_decompress_init(&p);
   if (!s) { fprintf(stderr, "init failed\n"); return 1; }
   buf ob(65536); size_t ofs = 0, written = 0; int st;
   for (;;) {
      size_t n = in.size() - ofs; if (n > chunk) n = chunk;
      size_t on = ob.size();
      bool last = (ofs + n == in.size());
      st = lib.lzham_decompress(s, in.data() + ofs, &n, ob.data(), &on, last);
      ofs += n;
      if (on) { fwrite(ob.data(), 1, on, out); written += on; }
      if (st >= LZHAM_DECOMP_STATUS_FIRST_SUCCESS_OR_FAILURE_CODE) break;
      if (written >= cap) { printf("stopped: output cap of %zu bytes reached\n", cap); break; }
   }
   lib.lzham_decompress_deinit(s);
   fclose(out);
   printf("status=%s consumed=%zu written=%zu\n", status_name(st), ofs, written);
   return st == LZHAM_DECOMP_STATUS_SUCCESS ? 0 : 1;
}
