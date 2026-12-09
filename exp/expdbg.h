#ifndef EXPDBG_H
#define EXPDBG_H
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
// lulesh.h (no include guard) must already be included before this header.

// Byte-exact FNV-1a checksum of a field array, so any bit-level change shows up.
static inline unsigned long long field_check(const Real_t* p, Index_t n)
{
   const unsigned char* b = reinterpret_cast<const unsigned char*>(p);
   size_t bytes = sizeof(Real_t) * (size_t)n;
   unsigned long long h = 1469598103934665603ULL;
   for (size_t i = 0; i < bytes; ++i) { h ^= b[i]; h *= 1099511628211ULL; }
   return h;
}

static inline int dbg_on()
{
   static int v = (getenv("LULESH_DBG") != NULL);
   return v;
}

#define DBG_FIELD(dom, name, accessor, n) do { \
   if (dbg_on()) { \
      Real_t* tmp = Allocate<Real_t>(n); \
      for (Index_t _i = 0; _i < (n); ++_i) tmp[_i] = (dom).accessor(_i); \
      fprintf(stderr, "c%04d %-8s %016llx\n", (dom).cycle(), name, \
              field_check(tmp, (n))); \
      free(tmp); \
   } } while(0)

#define DBG_SCALAR(dom, name, val) do { \
   if (dbg_on()) { Real_t _v = (val); \
      fprintf(stderr, "c%04d %-8s %016llx\n", (dom).cycle(), name, field_check(&_v, 1)); } } while(0)

static inline void dbg_snapshot(Domain& dom, const char* stage)
{
   if (!dbg_on()) return;
   Index_t ne = dom.numElem(), nn = dom.numNode();
   Real_t* tmp = Allocate<Real_t>(ne > nn ? ne : nn);
   const char* fnames[] = {"e","p","q","ql","qq","v","volo","delv","vdov","vnew","arealg","ss","eMass"};
   for (int f = 0; f < 13; ++f) {
      for (Index_t i = 0; i < ne; ++i) {
         switch (f) {
            case 0: tmp[i] = dom.e(i); break;
            case 1: tmp[i] = dom.p(i); break;
            case 2: tmp[i] = dom.q(i); break;
            case 3: tmp[i] = dom.ql(i); break;
            case 4: tmp[i] = dom.qq(i); break;
            case 5: tmp[i] = dom.v(i); break;
            case 6: tmp[i] = dom.volo(i); break;
            case 7: tmp[i] = dom.delv(i); break;
            case 8: tmp[i] = dom.vdov(i); break;
            case 9: tmp[i] = dom.vnew(i); break;
            case 10: tmp[i] = dom.arealg(i); break;
            case 11: tmp[i] = dom.ss(i); break;
            case 12: tmp[i] = dom.elemMass(i); break;
         }
      }
      fprintf(stderr, "c%04d %s:%-6s %016llx\n", dom.cycle(), stage, fnames[f], field_check(tmp, ne));
   }
   const char* nnames[] = {"x","y","z","xd","yd","zd","xdd","ydd","zdd","fx","fy","fz","nMass"};
   for (int f = 0; f < 13; ++f) {
      for (Index_t i = 0; i < nn; ++i) {
         switch (f) {
            case 0: tmp[i] = dom.x(i); break;
            case 1: tmp[i] = dom.y(i); break;
            case 2: tmp[i] = dom.z(i); break;
            case 3: tmp[i] = dom.xd(i); break;
            case 4: tmp[i] = dom.yd(i); break;
            case 5: tmp[i] = dom.zd(i); break;
            case 6: tmp[i] = dom.xdd(i); break;
            case 7: tmp[i] = dom.ydd(i); break;
            case 8: tmp[i] = dom.zdd(i); break;
            case 9: tmp[i] = dom.fx(i); break;
            case 10: tmp[i] = dom.fy(i); break;
            case 11: tmp[i] = dom.fz(i); break;
            case 12: tmp[i] = dom.nodalMass(i); break;
         }
      }
      fprintf(stderr, "c%04d %s:%-6s %016llx\n", dom.cycle(), stage, nnames[f], field_check(tmp, nn));
   }
   free(tmp);
   fprintf(stderr, "c%04d %s:dt     %016llx\n", dom.cycle(), stage, field_check(&dom.deltatime(), 1));
}

#endif
