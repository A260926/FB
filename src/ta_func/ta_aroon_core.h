/* ta_aroon_core.h — sliding-window extrema for AROON / AROONOSC.
 *
 * The window ending at bar t is the inclusive range [t-period, t]
 * (period+1 bars; the public lookback and output start are unchanged).
 * Ties resolve to the most recent bar: the max deque drops back entries
 * whose value is <= the new value, the min deque drops those >=.
 * Each index enters and leaves a deque at most once, so a bar costs
 * amortized O(1) instead of a full window rescan.
 */
#ifndef TA_AROON_CORE_H
#define TA_AROON_CORE_H

#include <string.h>
#include "ta_memory.h"

typedef struct {
   int idx;
   double val;
} TA_AroonDQEntry;

typedef struct {
   TA_AroonDQEntry *e; /* circular storage, capacity mask+1 (power of two) */
   int mask;
   int head;           /* slot of the oldest active entry */
   int cnt;            /* active entries */
} TA_AroonDQ;

typedef struct TA_AroonCore {
   int period;
   double factor;      /* 100.0 / period */
   int nextToday;      /* global coordinate of the next bar to step */
   TA_AroonDQ hi;      /* High maxima, front = newest-tie max index */
   TA_AroonDQ lo;      /* Low minima, front = newest-tie min index */
} TA_AroonCore;

static inline int TA_AroonCore_Init(TA_AroonCore *c, int period)
{
   int cap = 1;
   while( cap < period + 1 ) cap <<= 1;
   c->period = period;
   c->factor = (double)100.0 / (double)period;
   c->nextToday = 0;
   c->hi.e = (TA_AroonDQEntry *)TA_Malloc( sizeof(TA_AroonDQEntry) * (size_t)cap );
   c->lo.e = (TA_AroonDQEntry *)TA_Malloc( sizeof(TA_AroonDQEntry) * (size_t)cap );
   if( !c->hi.e || !c->lo.e )
   {
      TA_Free( c->hi.e );
      TA_Free( c->lo.e );
      c->hi.e = NULL;
      c->lo.e = NULL;
      return -1;
   }
   c->hi.mask = c->lo.mask = cap - 1;
   c->hi.head = c->lo.head = 0;
   c->hi.cnt = c->lo.cnt = 0;
   return 0;
}

static inline void TA_AroonCore_Free( TA_AroonCore *c )
{
   if( !c ) return;
   TA_Free( c->hi.e );
   TA_Free( c->lo.e );
   c->hi.e = NULL;
   c->lo.e = NULL;
}

/* Deep-copy the deque storage of src into dst, whose scalar fields were
 * already copied from src. dst's storage pointers must be NULL on entry. */
static inline int TA_AroonCore_CopyStorage( TA_AroonCore *dst, const TA_AroonCore *src )
{
   int cap = src->hi.mask + 1;
   dst->hi.e = (TA_AroonDQEntry *)TA_Malloc( sizeof(TA_AroonDQEntry) * (size_t)cap );
   dst->lo.e = (TA_AroonDQEntry *)TA_Malloc( sizeof(TA_AroonDQEntry) * (size_t)cap );
   if( !dst->hi.e || !dst->lo.e )
   {
      TA_Free( dst->hi.e );
      TA_Free( dst->lo.e );
      dst->hi.e = NULL;
      dst->lo.e = NULL;
      return -1;
   }
   memcpy( dst->hi.e, src->hi.e, sizeof(TA_AroonDQEntry) * (size_t)cap );
   memcpy( dst->lo.e, src->lo.e, sizeof(TA_AroonDQEntry) * (size_t)cap );
   return 0;
}

/* Advance a max deque with bar (idx, v); left is the new window's left
 * edge (idx - period). Returns the front index = the window's newest max. */
static inline int TA_AroonDQ_StepMax( TA_AroonDQ *q, int idx, double v, int left )
{
   while( q->cnt > 0 && q->e[q->head].idx < left )
   {
      q->head = ( q->head + 1 ) & q->mask;
      q->cnt--;
   }
   while( q->cnt > 0 )
   {
      int back = ( q->head + q->cnt - 1 ) & q->mask;
      if( q->e[back].val <= v )
         q->cnt--;
      else
         break;
   }
   {
      int pos = ( q->head + q->cnt ) & q->mask;
      q->e[pos].idx = idx;
      q->e[pos].val = v;
      q->cnt++;
   }
   return q->e[q->head].idx;
}

/* Advance a min deque; ties keep the newer index. */
static inline int TA_AroonDQ_StepMin( TA_AroonDQ *q, int idx, double v, int left )
{
   while( q->cnt > 0 && q->e[q->head].idx < left )
   {
      q->head = ( q->head + 1 ) & q->mask;
      q->cnt--;
   }
   while( q->cnt > 0 )
   {
      int back = ( q->head + q->cnt - 1 ) & q->mask;
      if( q->e[back].val >= v )
         q->cnt--;
      else
         break;
   }
   {
      int pos = ( q->head + q->cnt ) & q->mask;
      q->e[pos].idx = idx;
      q->e[pos].val = v;
      q->cnt++;
   }
   return q->e[q->head].idx;
}

/* What-if front index after appending a hypothetical bar, without touching
 * the deque. Used by TA_AROON_Peek / TA_AROONOSC_Peek. */
static inline int TA_AroonDQ_PeekMax( const TA_AroonDQ *q, int newIdx, double v, int left )
{
   int head = q->head;
   int cnt = q->cnt;
   while( cnt > 0 && q->e[head].idx < left )
   {
      head = ( head + 1 ) & q->mask;
      cnt--;
   }
   while( cnt > 0 )
   {
      int back = ( head + cnt - 1 ) & q->mask;
      if( q->e[back].val <= v )
         cnt--;
      else
         break;
   }
   return cnt == 0 ? newIdx : q->e[head].idx;
}

static inline int TA_AroonDQ_PeekMin( const TA_AroonDQ *q, int newIdx, double v, int left )
{
   int head = q->head;
   int cnt = q->cnt;
   while( cnt > 0 && q->e[head].idx < left )
   {
      head = ( head + 1 ) & q->mask;
      cnt--;
   }
   while( cnt > 0 )
   {
      int back = ( head + cnt - 1 ) & q->mask;
      if( q->e[back].val >= v )
         cnt--;
      else
         break;
   }
   return cnt == 0 ? newIdx : q->e[head].idx;
}

#endif /* TA_AROON_CORE_H */
