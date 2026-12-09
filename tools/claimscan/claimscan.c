/* claimscan: decode CWT/EAT-style claims sets with QCBOR and report what
 * the string allocator did.
 *
 *   claimscan claims <file>...   look up the usual claims (spiffy map API)
 *   claimscan walk   <file>...   plain pre-order traversal of every item
 *
 * Strings are requested through a malloc-backed allocator with
 * bAllStrings=true so they stay valid after the input buffer is gone.
 * The caller frees every string it is handed; the last line per input
 * shows allocator calls, peak live bytes and bytes still held afterwards.
 */
#include "qcbor/qcbor_decode.h"
#include "qcbor/qcbor_spiffy_decode.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---------------- tracking allocator ---------------- */
#define TAB (1u << 22)
#define TOMB ((void *)1)
static void  *tab_p[TAB];
static size_t tab_s[TAB];
static unsigned long long n_calls, n_free_by_decoder, n_bad_free, n_foreign, n_ret, b_ret;
static long long live, peak;

static unsigned h(const void *p) { return (unsigned)(((uintptr_t)p >> 4) * 2654435761u) & (TAB - 1); }
static void tab_put(void *p, size_t s) {
   unsigned i = h(p);
   while(tab_p[i] && tab_p[i] != TOMB) i = (i + 1) & (TAB - 1);
   tab_p[i] = p; tab_s[i] = s;
   live += (long long)s; if(live > peak) peak = live;
}
static long tab_find(const void *p) {
   unsigned i = h(p);
   while(tab_p[i]) {
      if(tab_p[i] == p) return (long)i;
      i = (i + 1) & (TAB - 1);
   }
   return -1;
}
static int tab_del(const void *p) {
   long i = tab_find(p);
   if(i < 0) return 0;
   live -= (long long)tab_s[i];
   tab_p[i] = TOMB;
   return 1;
}

static UsefulBuf track_alloc(void *ctx, void *old, size_t size) {
   (void)ctx;
   UsefulBuf r = {NULL, 0};
   if(old == NULL && size == 0) return r;            /* destruct */
   if(size == 0) {                                   /* free */
      n_free_by_decoder++;
      if(tab_del(old)) free(old); else n_bad_free++;
      return r;
   }
   n_calls++;
   if(old == NULL) {
      void *p = malloc(size);
      if(!p) return r;
      tab_put(p, size);
      r.ptr = p; r.len = size; return r;
   }
   long oi = tab_find(old);
   if(oi < 0) { n_bad_free++; return r; }
   /* old and new block coexist while copying */
   if(live + (long long)size > peak) peak = live + (long long)size;
   tab_del(old);
   void *p = realloc(old, size);
   if(!p) return r;
   tab_put(p, size);
   r.ptr = p; r.len = size; return r;
}

static void caller_free(const void *p) {
   if(p == NULL) return;
   long i = tab_find(p);
   n_ret++; b_ret += i >= 0 ? tab_s[i] : 0;
   if(tab_del(p)) free((void *)(uintptr_t)p); else n_foreign++;
}

/* ---------------- output helpers ---------------- */
static unsigned fnv(const void *p, size_t n, unsigned hh) {
   const unsigned char *c = p;
   for(size_t i = 0; i < n; i++) { hh ^= c[i]; hh *= 16777619u; }
   return hh;
}
#define FNV0 2166136261u

static void pstr(UsefulBufC s) { printf("s %zu %08x", s.len, fnv(s.ptr, s.len, FNV0)); }

static void plabel(const QCBORItem *it) {
   switch(it->uLabelType) {
   case QCBOR_TYPE_NONE: printf("-"); break;
   case QCBOR_TYPE_INT64: printf("i%lld", (long long)it->label.int64); break;
   case QCBOR_TYPE_UINT64: printf("u%llu", (unsigned long long)it->label.uint64); break;
   case QCBOR_TYPE_TEXT_STRING: case QCBOR_TYPE_BYTE_STRING:
      printf("L"); pstr(it->label.string); break;
   default: printf("lt%d", it->uLabelType);
   }
}

static void pval(const QCBORItem *it) {
   switch(it->uDataType) {
   case QCBOR_TYPE_INT64: printf("i %lld", (long long)it->val.int64); break;
   case QCBOR_TYPE_UINT64: printf("u %llu", (unsigned long long)it->val.uint64); break;
   case QCBOR_TYPE_ARRAY: case QCBOR_TYPE_MAP: case QCBOR_TYPE_MAP_AS_ARRAY:
      printf("c%d %u", it->uDataType, (unsigned)it->val.uCount); break;
   case QCBOR_TYPE_BYTE_STRING: case QCBOR_TYPE_TEXT_STRING:
      printf("t%d ", it->uDataType); pstr(it->val.string); break;
   case QCBOR_TYPE_DOUBLE: printf("d %.17g", it->val.dfnum); break;
   case QCBOR_TYPE_FLOAT: printf("f %.9g", (double)it->val.fnum); break;
   default: printf("y%d", it->uDataType);
   }
}

/* ---------------- walk ---------------- */
static int do_walk(QCBORDecodeContext *dc) {
   QCBORItem it;
   QCBORError e = QCBOR_SUCCESS;
   for(int i = 0; i < 2000000; i++) {
      e = QCBORDecode_GetNext(dc, &it);
      if(e != QCBOR_SUCCESS) break;
      printf("%u>%u ", it.uNestingLevel, it.uNextNestLevel);
      plabel(&it); printf(" "); pval(&it);
      for(uint32_t t = 0; t < 4; t++) {
         uint64_t tg = QCBORDecode_GetNthTag(dc, &it, t);
         if(tg == CBOR_TAG_INVALID64) break;
         printf(" #%llu", (unsigned long long)tg);
      }
      printf("\n");
      /* every string must come from the allocator (bAllStrings) */
      if(it.uLabelType == QCBOR_TYPE_TEXT_STRING || it.uLabelType == QCBOR_TYPE_BYTE_STRING) {
         if(it.uLabelAlloc) caller_free(it.label.string.ptr); else n_foreign++;
      }
      if(it.uDataType == QCBOR_TYPE_TEXT_STRING || it.uDataType == QCBOR_TYPE_BYTE_STRING) {
         if(it.uDataAlloc) caller_free(it.val.string.ptr); else n_foreign++;
      }
   }
   printf("end e %d", e);
   return 0;
}

/* ---------------- claims ---------------- */
static void ind(int d) { for(int i = 0; i < d; i++) printf("  "); }

static void show_str(QCBORDecodeContext *dc, int d, const char *nm, UsefulBufC s) {
   QCBORError e = QCBORDecode_GetAndResetError(dc);
   ind(d); printf("%s: ", nm);
   if(e) { printf("e %d\n", e); return; }
   pstr(s); printf("\n");
   caller_free(s.ptr);
}

static void claims(QCBORDecodeContext *dc, int d) {
   UsefulBufC s; int64_t v; double dv; QCBORError e;

   QCBORDecode_GetTextStringInMapN(dc, 1, &s);  show_str(dc, d, "iss", s);
   QCBORDecode_GetTextStringInMapN(dc, 2, &s);  show_str(dc, d, "sub", s);
   QCBORDecode_GetInt64InMapN(dc, 4, &v);
   e = QCBORDecode_GetAndResetError(dc);
   ind(d); if(e) printf("exp: e %d\n", e); else printf("exp: i %lld\n", (long long)v);
   QCBORDecode_GetByteStringInMapN(dc, 10, &s); show_str(dc, d, "nonce", s);
   QCBORDecode_GetDoubleInMapN(dc, 268, &dv);
   e = QCBORDecode_GetAndResetError(dc);
   ind(d); if(e) printf("temp: e %d\n", e); else printf("temp: d %.17g\n", dv);
   QCBORDecode_GetTextStringInMapSZ(dc, "profile", &s); show_str(dc, d, "profile", s);

   /* measurements: array of byte strings */
   QCBORDecode_EnterArrayFromMapN(dc, 267);
   e = QCBORDecode_GetAndResetError(dc);
   ind(d);
   if(e) {
      printf("meas: e %d\n", e);
   } else {
      unsigned n = 0, hh = FNV0;
      for(;;) {
         QCBORDecode_GetByteString(dc, &s);
         e = QCBORDecode_GetAndResetError(dc);
         if(e) break;
         n++; hh = fnv(s.ptr, s.len, hh);
         caller_free(s.ptr);
      }
      printf("meas: n %u %08x stop %d", n, hh, e);
      QCBORDecode_ExitArray(dc);
      printf(" exit %d\n", QCBORDecode_GetAndResetError(dc));
   }

   /* submods: map of name -> claims map */
   QCBORDecode_EnterMapFromMapN(dc, 266);
   e = QCBORDecode_GetAndResetError(dc);
   ind(d);
   if(e) {
      printf("submods: e %d\n", e);
   } else {
      printf("submods:\n");
      for(int k = 0; k < 1000; k++) {
         QCBORItem it;
         QCBORDecode_EnterMap(dc, &it);
         e = QCBORDecode_GetAndResetError(dc);
         if(e) { ind(d + 1); printf("stop %d\n", e); break; }
         ind(d + 1); printf("name "); plabel(&it); printf("\n");
         if(it.uLabelType == QCBOR_TYPE_TEXT_STRING || it.uLabelType == QCBOR_TYPE_BYTE_STRING) {
            if(it.uLabelAlloc) caller_free(it.label.string.ptr); else n_foreign++;
         }
         claims(dc, d + 2);
         QCBORDecode_ExitMap(dc);
         e = QCBORDecode_GetAndResetError(dc);
         if(e) { ind(d + 1); printf("exit %d\n", e); }
      }
      QCBORDecode_ExitMap(dc);
      ind(d); printf("submods exit %d\n", QCBORDecode_GetAndResetError(dc));
   }
}

static int do_claims(QCBORDecodeContext *dc) {
   QCBORDecode_EnterMap(dc, NULL);
   QCBORError e = QCBORDecode_GetAndResetError(dc);
   if(e) { printf("top: e %d\n", e); }
   else {
      claims(dc, 0);
      QCBORDecode_ExitMap(dc);
      printf("top exit %d\n", QCBORDecode_GetAndResetError(dc));
   }
   printf("end");
   return 0;
}

static void run_one(const char *mode, const char *path) {
   FILE *f = fopen(path, "rb");
   if(!f) { perror(path); exit(2); }
   static uint8_t buf[1 << 24];
   size_t n = fread(buf, 1, sizeof buf, f);
   fclose(f);
   /* copy to an exact-size heap block so overreads are caught */
   uint8_t *in = malloc(n ? n : 1);
   memcpy(in, buf, n);
   n_calls = n_free_by_decoder = n_bad_free = n_foreign = n_ret = b_ret = 0;
   live = peak = 0;
   const char *base = strrchr(path, '/');
   printf("== %s\n", base ? base + 1 : path);

   QCBORDecodeContext dc;
   QCBORDecode_Init(&dc, (UsefulBufC){in, n}, QCBOR_DECODE_MODE_NORMAL);
   QCBORDecode_SetUpAllocator(&dc, track_alloc, NULL, true);
   if(strcmp(mode, "walk") == 0) do_walk(&dc); else do_claims(&dc);
   QCBORError fin = QCBORDecode_Finish(&dc);
   printf(" fin %d\n", fin);
   /* strings handed to the caller must outlive the input buffer */
   memset(in, 0xEE, n);
   free(in);
   printf("alloc calls %llu peak %lld leaked %lld badfree %llu foreign %llu ret %llu retbytes %llu\n",
          n_calls, peak, live, n_bad_free, n_foreign, n_ret, b_ret);
   /* release whatever the decoder left behind so the next input starts clean */
   for(unsigned i = 0; i < TAB; i++) { if(tab_p[i] && tab_p[i] != TOMB) free(tab_p[i]); tab_p[i] = NULL; }
   live = 0;
   fflush(stdout);
}

int main(int argc, char **argv) {
   if(argc < 3) { fprintf(stderr, "usage: %s walk|claims file...\n", argv[0]); return 2; }
   for(int i = 2; i < argc; i++) run_one(argv[1], argv[i]);
   return 0;
}
