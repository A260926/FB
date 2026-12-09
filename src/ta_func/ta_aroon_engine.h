/* Sliding-window extrema for AROON / AROONOSC.
 *
 * AROON needs the index of the highest high and lowest low inside the last
 * (period+1) bars; on a tie the most recent bar wins. Each side is a
 * strictly monotone deque over bar indices: the front holds the extremum and
 * the back the freshest survivor. A new bar pops every back entry it
 * dominates, including equal values — an equal newer bar makes the older one
 * unanswerable for as long as the newer one is in the window, so the front is
 * always the newest bar among those holding the extreme value.
 *
 * Amortized O(1) per bar: every index enters and leaves each deque once.
 *
 * head/tail are absolute counters (size = tail-head); the index storage is
 * circular, so its size stays bounded by the window even though tail grows
 * for the life of the stream. A bar remains in a deque only while it is
 * inside the live window, hence size never exceeds period+1 entries and the
 * power-of-two slot array (>= period+2) never wraps onto a live entry.
 */
#ifndef TA_AROON_ENGINE_H
#define TA_AROON_ENGINE_H

#include <string.h>
#include "ta_memory.h"

typedef struct
{
   int head;
   int tail;
   int mask;
   int *idx;
} TA_AroonDeque;

typedef struct
{
   int period;
   /* Next bar position to be written; also the count of bars consumed. */
   int today;
   int xPhys;
   int xMask;
   /* One allocation, owned block below; the four working arrays are carved
    * out of it, so teardown is a single free. */
   void *block;
   double *x_inHigh;
   double *x_inLow;
   TA_AroonDeque hi;
   TA_AroonDeque lo;
} TA_AroonEngine;

static TA_OPEN_INLINE int TA_AroonEngine_Alloc( TA_AroonEngine *e, int period )
{
   int cap = period + 2;
   int phys = 1;
   size_t bytes;
   char *p;

   while( phys < cap ) phys <<= 1;

   e->period  = period;
   e->xPhys   = phys;
   e->xMask   = phys - 1;
   e->today   = 0;
   e->hi.head = e->hi.tail = 0;
   e->lo.head = e->lo.tail = 0;
   e->hi.mask = e->lo.mask = phys - 1;
   e->block = NULL;
   e->x_inHigh = e->x_inLow = NULL;
   e->hi.idx = e->lo.idx = NULL;

   /* doubles first, ints after: the double prefix keeps the whole block aligned. */
   bytes = (size_t)phys * (2 * sizeof(double) + 2 * sizeof(int));
   p = (char *)TA_Malloc( bytes );
   if( !p )
      return -1;
   e->block     = p;
   e->x_inHigh  = (double *)(p);
   e->x_inLow   = (double *)(p + (size_t)phys * sizeof(double));
   e->hi.idx    = (int *)(p + (size_t)phys * 2 * sizeof(double));
   e->lo.idx    = (int *)(p + (size_t)phys * (2 * sizeof(double) + sizeof(int)));
   return 0;
}

static TA_OPEN_INLINE void TA_AroonEngine_Free( TA_AroonEngine *e )
{
   TA_Free( e->block );
   e->block = NULL;
   e->x_inHigh = e->x_inLow = NULL;
   e->hi.idx = e->lo.idx = NULL;
}

/* Append one bar and age out everything before the window's trailing edge.
 * The window after the push is [today-period, today]. */
static TA_OPEN_INLINE void TA_AroonEngine_Push( TA_AroonEngine *e, double inHigh, double inLow )
{
   const int xmask = e->xMask;
   const int dmask = e->hi.mask;
   const int t    = e->today;
   const int cut  = t - e->period;

   e->x_inHigh[t & xmask] = inHigh;
   e->x_inLow[t & xmask]  = inLow;

   while( e->lo.tail > e->lo.head && e->x_inLow[e->lo.idx[(e->lo.tail - 1) & dmask] & xmask] >= inLow )
      e->lo.tail--;
   e->lo.idx[e->lo.tail & dmask] = t;
   e->lo.tail++;
   if( e->lo.idx[e->lo.head & dmask] < cut )
      e->lo.head++;

   while( e->hi.tail > e->hi.head && e->x_inHigh[e->hi.idx[(e->hi.tail - 1) & dmask] & xmask] <= inHigh )
      e->hi.tail--;
   e->hi.idx[e->hi.tail & dmask] = t;
   e->hi.tail++;
   if( e->hi.idx[e->hi.head & dmask] < cut )
      e->hi.head++;

   e->today = t + 1;
}

/* Bar positions of the current window's lowest low and highest high. */
static TA_OPEN_INLINE int TA_AroonEngine_LowestIdx( const TA_AroonEngine *e )
{
   return e->lo.idx[e->lo.head & e->lo.mask];
}

static TA_OPEN_INLINE int TA_AroonEngine_HighestIdx( const TA_AroonEngine *e )
{
   return e->hi.idx[e->hi.head & e->hi.mask];
}

/* Bar positions the extrema would take if the next bar were pushed.
 * The head/tail walk stays on local copies, so nothing is mutated. */
static TA_OPEN_INLINE int TA_AroonEngine_PeekLowest( const TA_AroonEngine *e, double inLow )
{
   const int xmask = e->xMask;
   const int dmask = e->lo.mask;
   const int t    = e->today;
   const int cut  = t - e->period;
   int head = e->lo.head;
   int k    = e->lo.tail;

   if( head < k && e->lo.idx[head & dmask] < cut )
      head++;
   while( k > head && e->x_inLow[e->lo.idx[(k - 1) & dmask] & xmask] >= inLow )
      k--;
   return ( k == head ) ? t : e->lo.idx[head & dmask];
}

static TA_OPEN_INLINE int TA_AroonEngine_PeekHighest( const TA_AroonEngine *e, double inHigh )
{
   const int xmask = e->xMask;
   const int dmask = e->hi.mask;
   const int t    = e->today;
   const int cut  = t - e->period;
   int head = e->hi.head;
   int k    = e->hi.tail;

   if( head < k && e->hi.idx[head & dmask] < cut )
      head++;
   while( k > head && e->x_inHigh[e->hi.idx[(k - 1) & dmask] & xmask] <= inHigh )
      k--;
   return ( k == head ) ? t : e->hi.idx[head & dmask];
}

/* Deep copy; dst must not hold allocations. */
static TA_OPEN_INLINE int TA_AroonEngine_Copy( TA_AroonEngine *dst, const TA_AroonEngine *src )
{
   size_t bytes = (size_t)src->xPhys * (2 * sizeof(double) + 2 * sizeof(int));
   char *p;

   *dst = *src;
   p = (char *)TA_Malloc( bytes );
   if( !p )
   {
      dst->block = NULL;
      dst->x_inHigh = dst->x_inLow = NULL;
      dst->hi.idx = dst->lo.idx = NULL;
      return -1;
   }
   dst->block    = p;
   dst->x_inHigh = (double *)(p);
   dst->x_inLow  = (double *)(p + (size_t)src->xPhys * sizeof(double));
   dst->hi.idx   = (int *)(p + (size_t)src->xPhys * 2 * sizeof(double));
   dst->lo.idx   = (int *)(p + (size_t)src->xPhys * (2 * sizeof(double) + sizeof(int)));
   memcpy( dst->x_inHigh, src->x_inHigh, sizeof(double) * (size_t)src->xPhys );
   memcpy( dst->x_inLow,  src->x_inLow,  sizeof(double) * (size_t)src->xPhys );
   memcpy( dst->hi.idx, src->hi.idx, sizeof(int) * (size_t)src->xPhys );
   memcpy( dst->lo.idx, src->lo.idx, sizeof(int) * (size_t)src->xPhys );
   return 0;
}

#endif
