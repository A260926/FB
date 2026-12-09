/* TA-LIB Copyright (c) 1999-2026, Mario Fortier
* All rights reserved.
*
* Redistribution and use in source and binary forms, with or
* without modification, are permitted provided that the following
* conditions are met:
*
* - Redistributions of source code must retain the above copyright
*   notice, this list of conditions and the following disclaimer.
*
* - Redistributions in binary form must reproduce the above copyright
*   notice, this list of conditions and the following disclaimer in
*   the documentation and/or other materials provided with the
*   distribution.
*
* - Neither name of author nor the names of its contributors
*   may be used to endorse or promote products derived from this
*   software without specific prior written permission.
*
* THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
* ``AS IS'' AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
* LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS
* FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE
* REGENTS OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT,
* INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
* (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS
* OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
* INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY,
* WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE
* OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE,
* EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
*/

#include <string.h>
#include <math.h>
#include "ta_func.h"
#include "ta_utility.h"
#include "ta_memory.h"
#include "ta_func_stream_private.h"
#include "ta_aroon_engine.h"

TA_LIB_API int TA_AROON_Lookback( int optInTimePeriod )
{
   if( (int)optInTimePeriod == TA_INTEGER_DEFAULT )
      optInTimePeriod = 14;
   else if( (int)optInTimePeriod < 2 || (int)optInTimePeriod > 100000 )
      return -1;
   return optInTimePeriod;
}

TA_LIB_API int TA_AROON_DisplayShift( int optInTimePeriod, int outputIdx )
{
   if( TA_AROON_Lookback( optInTimePeriod ) < 0 )
      return INT_MIN;
   if( outputIdx < 0 || outputIdx >= 2 )
      return INT_MIN;
   return 0;
}

TA_LIB_API TA_RetCode TA_AROON( int    startIdx,
                                int    endIdx,
                                const double inHigh[],
                                const double inLow[],
                                int optInTimePeriod,
                                int          *outBegIdx,
                                int          *outNBElement,
                                double        outAroonDown[],
                                double        outAroonUp[] )
{
   TA_AroonEngine e;
   double factor;
   int outIdx;
   int today;
   int allocFail;

   if( (startIdx < 0) || (startIdx > TA_INDEX_MAX) )
      return TA_OUT_OF_RANGE_START_INDEX;
   if( (endIdx < 0) || (endIdx > TA_INDEX_MAX) || (endIdx < startIdx) )
      return TA_OUT_OF_RANGE_END_INDEX;

   if( (int)optInTimePeriod == TA_INTEGER_DEFAULT )
      optInTimePeriod = 14;
   else if( (int)optInTimePeriod < 2 || (int)optInTimePeriod > 100000 )
      return TA_BAD_PARAM;
   if( !inHigh )
      return TA_BAD_PARAM;
   if( !inLow )
      return TA_BAD_PARAM;
   if( !outBegIdx || !outNBElement )
      return TA_BAD_PARAM;
   if( !outAroonDown )
      return TA_BAD_PARAM;
   if( !outAroonUp )
      return TA_BAD_PARAM;
   if( outAroonDown == outAroonUp )
      return TA_BAD_PARAM;

   if( startIdx < optInTimePeriod )
      startIdx = optInTimePeriod;
   if( startIdx > endIdx )
   {
      *outBegIdx= 0;
      *outNBElement= 0;
      return TA_SUCCESS;
   }

   allocFail = TA_AroonEngine_Alloc( &e, optInTimePeriod );
   if( allocFail )
      return TA_ALLOC_ERR;

   factor = (double)100.0 / (double)optInTimePeriod;

   /* Prime the engine with the bars before the first output window; their
    * values are never observed through an output, only through the indices. */
   for( today = startIdx - optInTimePeriod; today < startIdx; today++ )
      TA_AroonEngine_Push( &e, inHigh[today], inLow[today] );

   outIdx = 0;
   while( today <= endIdx )
   {
      int tRel;
      TA_AroonEngine_Push( &e, inHigh[today], inLow[today] );
      /* Engine bar numbering is local to this call, so output from the
       * in-window age, never from the caller's absolute index. */
      tRel = e.today - 1;
      /* Writing the outputs last keeps input/output buffer aliasing legal. */
      outAroonUp[outIdx]   = factor * (optInTimePeriod - (tRel - TA_AroonEngine_HighestIdx( &e )));
      outAroonDown[outIdx] = factor * (optInTimePeriod - (tRel - TA_AroonEngine_LowestIdx( &e )));
      outIdx += 1;
      today += 1;
   }

   TA_AroonEngine_Free( &e );
   *outBegIdx= startIdx;
   *outNBElement= outIdx;
   return TA_SUCCESS;
}

TA_RetCode TA_S_AROON( int    startIdx,
                       int    endIdx,
                       const float inHigh[],
                       const float inLow[],
                       int optInTimePeriod,
                       int          *outBegIdx,
                       int          *outNBElement,
                       double        outAroonDown[],
                       double        outAroonUp[] )
{
   TA_AroonEngine e;
   double factor;
   int outIdx;
   int today;
   int allocFail;

   if( (startIdx < 0) || (startIdx > TA_INDEX_MAX) )
      return TA_OUT_OF_RANGE_START_INDEX;
   if( (endIdx < 0) || (endIdx > TA_INDEX_MAX) || (endIdx < startIdx) )
      return TA_OUT_OF_RANGE_END_INDEX;

   if( (int)optInTimePeriod == TA_INTEGER_DEFAULT )
      optInTimePeriod = 14;
   else if( (int)optInTimePeriod < 2 || (int)optInTimePeriod > 100000 )
      return TA_BAD_PARAM;
   if( !inHigh )
      return TA_BAD_PARAM;
   if( !inLow )
      return TA_BAD_PARAM;
   if( !outBegIdx || !outNBElement )
      return TA_BAD_PARAM;
   if( !outAroonDown )
      return TA_BAD_PARAM;
   if( !outAroonUp )
      return TA_BAD_PARAM;
   if( outAroonDown == outAroonUp )
      return TA_BAD_PARAM;

   if( startIdx < optInTimePeriod )
      startIdx = optInTimePeriod;
   if( startIdx > endIdx )
   {
      *outBegIdx= 0;
      *outNBElement= 0;
      return TA_SUCCESS;
   }

   allocFail = TA_AroonEngine_Alloc( &e, optInTimePeriod );
   if( allocFail )
      return TA_ALLOC_ERR;

   factor = (double)100.0 / (double)optInTimePeriod;

   for( today = startIdx - optInTimePeriod; today < startIdx; today++ )
      TA_AroonEngine_Push( &e, (double)inHigh[today], (double)inLow[today] );

   outIdx = 0;
   while( today <= endIdx )
   {
      int tRel;
      TA_AroonEngine_Push( &e, (double)inHigh[today], (double)inLow[today] );
      tRel = e.today - 1;
      outAroonUp[outIdx]   = factor * (optInTimePeriod - (tRel - TA_AroonEngine_HighestIdx( &e )));
      outAroonDown[outIdx] = factor * (optInTimePeriod - (tRel - TA_AroonEngine_LowestIdx( &e )));
      outIdx += 1;
      today += 1;
   }

   TA_AroonEngine_Free( &e );
   *outBegIdx= startIdx;
   *outNBElement= outIdx;
   return TA_SUCCESS;
}

/**** Streaming API *****/

struct TA_AROON_Stream {
   /* The bars this handle has an output for (see TA_AROON_OutRange). */
   int outRangeBegIdx;
   int outRangeCount;
   /* The value(s) at the last bar the stream counted (see TA_AROON_Value). */
   double cur_outAroonDown;
   double cur_outAroonUp;
   double factor;
   TA_AroonEngine engine;
};

/* Private function, not in public API. */
static void TA_AROON_ReleaseImpl( struct TA_AROON_Stream *sp )
{
   if( !sp ) return;
   TA_AroonEngine_Free( &sp->engine );
   TA_Free( sp );
}

/* Private function, not in public API. */
static void TA_AROON_StepImpl( struct TA_AROON_Stream *sp, double inHigh, double inLow, double *outAroonDown, double *outAroonUp )
{
   int today = sp->engine.today;

   TA_AroonEngine_Push( &sp->engine, inHigh, inLow );
   *outAroonUp   = sp->factor * (sp->engine.period - (today - TA_AroonEngine_HighestIdx( &sp->engine )));
   *outAroonDown = sp->factor * (sp->engine.period - (today - TA_AroonEngine_LowestIdx( &sp->engine )));
   sp->cur_outAroonDown = *outAroonDown;
   sp->cur_outAroonUp   = *outAroonUp;
}

static TA_OPEN_INLINE TA_RetCode TA_AROON_OpenBody( struct TA_AROON_Stream **stream, const double inHigh[], const double inLow[], int startIdx, int historyLen, int optInTimePeriod, int *outBegIdx, int *outNBElement, double outAroonDown[], double outAroonUp[], int outStride )
{
   struct TA_AROON_Stream *sp;
   int endIdx;
   int today;
   int outIdx;
   double factor;

   endIdx = historyLen - 1;

   if( startIdx < optInTimePeriod )
      startIdx = optInTimePeriod;
   if( startIdx > endIdx )
   {
      *outBegIdx= 0;
      *outNBElement= 0;
      return TA_INSUFFICIENT_HISTORY;
   }

   sp = (struct TA_AROON_Stream *)TA_Malloc( sizeof(*sp) );
   if( !sp ) { return TA_ALLOC_ERR; }
   memset( sp, 0, sizeof(*sp) );
   if( TA_AroonEngine_Alloc( &sp->engine, optInTimePeriod ) )
   {
      TA_Free( sp );
      return TA_ALLOC_ERR;
   }
   sp->factor = (double)100.0 / (double)optInTimePeriod;
   factor = sp->factor;

   for( today = startIdx - optInTimePeriod; today < startIdx; today++ )
      TA_AroonEngine_Push( &sp->engine, inHigh[today], inLow[today] );

   outIdx = 0;
   while( today <= endIdx )
   {
      int tRel;
      int highestIdx;
      int lowestIdx;

      TA_AroonEngine_Push( &sp->engine, inHigh[today], inLow[today] );
      tRel = sp->engine.today - 1;
      highestIdx = TA_AroonEngine_HighestIdx( &sp->engine );
      lowestIdx  = TA_AroonEngine_LowestIdx( &sp->engine );
      outAroonUp[outIdx * outStride]   = factor * (optInTimePeriod - (tRel - highestIdx));
      outAroonDown[outIdx * outStride] = factor * (optInTimePeriod - (tRel - lowestIdx));
      outIdx += 1;
      today += 1;
   }

   *outBegIdx= startIdx;
   *outNBElement= outIdx;
   sp->outRangeBegIdx = *outBegIdx;
   sp->outRangeCount = *outNBElement;
   sp->cur_outAroonDown = outAroonDown[(*outNBElement - 1) * outStride];
   sp->cur_outAroonUp   = outAroonUp[(*outNBElement - 1) * outStride];
   *stream = sp;
   return TA_SUCCESS;
}

static TA_OPEN_BODY TA_RetCode TA_AROON_OpenFillFrame( struct TA_AROON_Stream **stream, const double inHigh[], const double inLow[], int startIdx, int historyLen, int optInTimePeriod, int *outBegIdx, int *outNBElement, double outAroonDown[], double outAroonUp[] )
{
   return TA_AROON_OpenBody( stream, inHigh, inLow, startIdx, historyLen, optInTimePeriod, outBegIdx, outNBElement, outAroonDown, outAroonUp, 1 );
}

static TA_OPEN_BODY TA_RetCode TA_AROON_OpenSinkFrame( struct TA_AROON_Stream **stream, const double inHigh[], const double inLow[], int startIdx, int historyLen, int optInTimePeriod, int *outBegIdx, int *outNBElement, double outAroonDown[], double outAroonUp[] )
{
   double sink_outAroonDown = 0;
   double sink_outAroonUp = 0;
   TA_RetCode retCode = TA_AROON_OpenBody( stream, inHigh, inLow, startIdx, historyLen, optInTimePeriod, outBegIdx, outNBElement, &sink_outAroonDown, &sink_outAroonUp, 0 );
   if( retCode == TA_SUCCESS )
   {
      if( outAroonDown ) *outAroonDown = sink_outAroonDown;
      if( outAroonUp ) *outAroonUp = sink_outAroonUp;
   }
   return retCode;
}

static TA_RetCode TA_AROON_OpenImpl( struct TA_AROON_Stream **stream, const double inHigh[], const double inLow[], int startIdx, int historyLen, int optInTimePeriod, int *outBegIdx, int *outNBElement, double outAroonDown[], double outAroonUp[], int outStride )
{
   if( !stream ) return TA_BAD_PARAM;
   *stream = NULL;
   if( historyLen > TA_INDEX_MAX + 1 ) return TA_OUT_OF_RANGE_END_INDEX;
   if( !inHigh || !inLow || !outAroonDown || !outAroonUp ) return TA_BAD_PARAM;
   if( (int)optInTimePeriod == TA_INTEGER_DEFAULT )
      optInTimePeriod = 14;
   else if( (int)optInTimePeriod < 2 || (int)optInTimePeriod > 100000 )
      return TA_BAD_PARAM;
   if( startIdx >= historyLen )
   {
      *outBegIdx = 0;
      *outNBElement = 0;
      return TA_INSUFFICIENT_HISTORY;
   }

   return outStride ? TA_AROON_OpenFillFrame( stream, inHigh, inLow, startIdx, historyLen, optInTimePeriod, outBegIdx, outNBElement, outAroonDown, outAroonUp ) : TA_AROON_OpenSinkFrame( stream, inHigh, inLow, startIdx, historyLen, optInTimePeriod, outBegIdx, outNBElement, outAroonDown, outAroonUp );
}

/* Private function, not in public API. */
TA_RetCode TA_AROON_OpenInternal( struct TA_AROON_Stream **stream, const double inHigh[], const double inLow[], int startIdx, int historyLen, int optInTimePeriod, double *outAroonDown, double *outAroonUp )
{
   TA_RetCode retCode;
   int dummyBegIdx = 0;
   int dummyNBElement = 0;
   double sink_outAroonDown = 0.0;
   double sink_outAroonUp = 0.0;
   retCode = TA_AROON_OpenImpl( stream, inHigh, inLow, startIdx, historyLen, optInTimePeriod, &dummyBegIdx, &dummyNBElement, &sink_outAroonDown, &sink_outAroonUp, 0 );
   if( retCode == TA_SUCCESS )
   {
      *outAroonDown = sink_outAroonDown;
      *outAroonUp = sink_outAroonUp;
   }
   return retCode;
}

TA_LIB_API TA_RetCode TA_AROON_Open( TA_AROON_Stream **stream, const double inHigh[], const double inLow[], int historyLen, int optInTimePeriod, double *outAroonDown, double *outAroonUp )
{
   if( !stream ) return TA_BAD_PARAM;
   *stream = NULL;
   if( historyLen > TA_INDEX_MAX + 1 ) return TA_OUT_OF_RANGE_END_INDEX;
   if( !inHigh || !inLow || !outAroonDown || !outAroonUp ) return TA_BAD_PARAM;
   return TA_AROON_OpenInternal( stream, inHigh, inLow, 0, historyLen, optInTimePeriod, outAroonDown, outAroonUp );
}

TA_LIB_API TA_RetCode TA_AROON_OpenAndFill( TA_AROON_Stream **stream, const double inHigh[], const double inLow[], int historyLen, int optInTimePeriod, int *outBegIdx, int *outNBElement, double outAroonDown[], double outAroonUp[] )
{
   if( !stream ) return TA_BAD_PARAM;
   *stream = NULL;
   if( historyLen > TA_INDEX_MAX + 1 ) return TA_OUT_OF_RANGE_END_INDEX;
   if( !inHigh || !inLow || !outBegIdx || !outNBElement || !outAroonDown || !outAroonUp ) return TA_BAD_PARAM;
   if( (const void *)outAroonDown == (const void *)inHigh || (const void *)outAroonDown == (const void *)inLow || (const void *)outAroonUp == (const void *)inHigh || (const void *)outAroonUp == (const void *)inLow || (const void *)outAroonDown == (const void *)outAroonUp ) return TA_BAD_PARAM;
   return TA_AROON_OpenAndFillInternal( stream, inHigh, inLow, 0, historyLen, optInTimePeriod, outBegIdx, outNBElement, outAroonDown, outAroonUp );
}

/* Private function, not in public API. */
TA_RetCode TA_AROON_OpenAndFillInternal( struct TA_AROON_Stream **stream, const double inHigh[], const double inLow[], int startIdx, int historyLen, int optInTimePeriod, int *outBegIdx, int *outNBElement, double outAroonDown[], double outAroonUp[] )
{
   return TA_AROON_OpenImpl( stream, inHigh, inLow, startIdx, historyLen, optInTimePeriod, outBegIdx, outNBElement, outAroonDown, outAroonUp, 1 );
}

TA_LIB_API TA_RetCode TA_AROON_Update( TA_AROON_Stream *stream, double inHigh, double inLow, double *outAroonDown, double *outAroonUp )
{
   if( !stream ) return TA_BAD_PARAM;
   if( stream->outRangeBegIdx + stream->outRangeCount > TA_INDEX_MAX )
      return TA_OUT_OF_RANGE_END_INDEX;
   if( !outAroonDown || !outAroonUp ) return TA_BAD_PARAM;
   if( !TA_IS_FINITE( inHigh ) || !TA_IS_FINITE( inLow ) ) return TA_BAD_PARAM;
   TA_AROON_StepImpl( stream, inHigh, inLow, outAroonDown, outAroonUp );
   stream->outRangeCount++;
   return TA_SUCCESS;
}

TA_LIB_API TA_RetCode TA_AROON_Peek( const TA_AROON_Stream *stream, double inHigh, double inLow, double *outAroonDown, double *outAroonUp )
{
   const struct TA_AROON_Stream *sp = stream;
   int today;
   int highestIdx;
   int lowestIdx;

   if( !stream || !outAroonDown || !outAroonUp ) return TA_BAD_PARAM;
   if( !TA_IS_FINITE( inHigh ) || !TA_IS_FINITE( inLow ) ) return TA_BAD_PARAM;

   today      = sp->engine.today;
   highestIdx = TA_AroonEngine_PeekHighest( &sp->engine, inHigh );
   lowestIdx  = TA_AroonEngine_PeekLowest( &sp->engine, inLow );
   *outAroonUp   = sp->factor * (sp->engine.period - (today - highestIdx));
   *outAroonDown = sp->factor * (sp->engine.period - (today - lowestIdx));
   return TA_SUCCESS;
}

TA_LIB_API TA_RetCode TA_AROON_Close( TA_AROON_Stream *stream )
{
   TA_AROON_ReleaseImpl( stream );
   return TA_SUCCESS;
}

TA_LIB_API TA_RetCode TA_AROON_Value( const TA_AROON_Stream *stream, double *outAroonDown, double *outAroonUp )
{
   if( !stream || !outAroonDown || !outAroonUp ) return TA_BAD_PARAM;
   *outAroonDown = stream->cur_outAroonDown;
   *outAroonUp = stream->cur_outAroonUp;
   return TA_SUCCESS;
}

TA_LIB_API TA_RetCode TA_AROON_OutRange( const TA_AROON_Stream *stream, int *outBegIdx, int *outNBElement )
{
   if( !stream || !outBegIdx || !outNBElement ) return TA_BAD_PARAM;
   *outBegIdx = stream->outRangeBegIdx;
   *outNBElement = stream->outRangeCount;
   return TA_SUCCESS;
}

TA_LIB_API TA_RetCode TA_AROON_Advance( TA_AROON_Stream *stream )
{
   if( !stream ) return TA_BAD_PARAM;
   if( stream->outRangeBegIdx + stream->outRangeCount > TA_INDEX_MAX )
      return TA_OUT_OF_RANGE_END_INDEX;
   stream->outRangeCount++;
   return TA_SUCCESS;
}

TA_LIB_API TA_RetCode TA_AROON_Clone( const TA_AROON_Stream *stream, TA_AROON_Stream **clone )
{
   struct TA_AROON_Stream *sp;

   if( !clone ) return TA_BAD_PARAM;
   *clone = NULL;
   if( !stream ) return TA_BAD_PARAM;
   sp = (struct TA_AROON_Stream *)TA_Malloc( sizeof(*sp) );
   if( !sp ) return TA_ALLOC_ERR;
   *sp = *stream;
   if( TA_AroonEngine_Copy( &sp->engine, &stream->engine ) )
   {
      TA_Free( sp );
      return TA_ALLOC_ERR;
   }
   *clone = sp;
   return TA_SUCCESS;
}
