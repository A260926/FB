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
*   documentation and/or other materials provided with the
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
* OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
* HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT,
* STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
* ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED
* OF THE POSSIBILITY OF SUCH DAMAGE.
*/

#include <string.h>
#include <math.h>
#include "ta_func.h"
#include "ta_utility.h"
#include "ta_memory.h"
#include "ta_func_stream_private.h"
#include "ta_aroon_core.h"

/* List of contributors:
 *
 *  Initial  Name/description
 *  -------------------------------------------------------------------
 *  MF       Mario Fortier
 *  AM       Adrian Michel <michel@pacbell.net>
 *
 * Change history:
 *
 *  MMDDYY BY   Description
 *  -------------------------------------------------------------------
 *  120802 MF   Template creation.
 *  052603 MF   Adapt code to compile with .NET Managed C++
 *  050703 MF   Fix algorithm base on Adrian Michel bug report #748163
 */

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
   TA_AroonCore c;
   double factor;
   int outIdx = 0;
   int t;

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

   /* The first evaluable bar is index optInTimePeriod: the window ending
    * there covers [0, optInTimePeriod], matching the documented lookback. */
   if( startIdx < optInTimePeriod )
      startIdx = optInTimePeriod;
   if( startIdx > endIdx )
   {
      *outBegIdx= 0;
      *outNBElement= 0;
      return TA_SUCCESS;
   }

   factor = (double)100.0 / (double)optInTimePeriod;
   memset( &c, 0, sizeof(c) );
   if( TA_AroonCore_Init( &c, optInTimePeriod ) != 0 )
      return TA_ALLOC_ERR;

   for( t = startIdx - optInTimePeriod; t <= endIdx; t++ )
   {
      int hiIdx = TA_AroonDQ_StepMax( &c.hi, t, inHigh[t], t - optInTimePeriod );
      int loIdx = TA_AroonDQ_StepMin( &c.lo, t, inLow[t], t - optInTimePeriod );
      if( t >= startIdx )
      {
         outAroonUp[outIdx]   = factor * ( optInTimePeriod - ( t - hiIdx ) );
         outAroonDown[outIdx] = factor * ( optInTimePeriod - ( t - loIdx ) );
         outIdx++;
      }
   }
   TA_AroonCore_Free( &c );

   *outBegIdx = startIdx;
   *outNBElement = outIdx;
   return TA_SUCCESS;
}

TA_LIB_API TA_RetCode TA_S_AROON( int    startIdx,
                                  int    endIdx,
                                  const float  inHigh[],
                                  const float  inLow[],
                                  int optInTimePeriod,
                                  int          *outBegIdx,
                                  int          *outNBElement,
                                  double        outAroonDown[],
                                  double        outAroonUp[] )
{
   TA_AroonCore c;
   double factor;
   int outIdx = 0;
   int t;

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

   factor = (double)100.0 / (double)optInTimePeriod;
   memset( &c, 0, sizeof(c) );
   if( TA_AroonCore_Init( &c, optInTimePeriod ) != 0 )
      return TA_ALLOC_ERR;

   for( t = startIdx - optInTimePeriod; t <= endIdx; t++ )
   {
      int hiIdx = TA_AroonDQ_StepMax( &c.hi, t, (double)inHigh[t], t - optInTimePeriod );
      int loIdx = TA_AroonDQ_StepMin( &c.lo, t, (double)inLow[t], t - optInTimePeriod );
      if( t >= startIdx )
      {
         outAroonUp[outIdx]   = factor * ( optInTimePeriod - ( t - hiIdx ) );
         outAroonDown[outIdx] = factor * ( optInTimePeriod - ( t - loIdx ) );
         outIdx++;
      }
   }
   TA_AroonCore_Free( &c );

   *outBegIdx = startIdx;
   *outNBElement = outIdx;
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
   TA_AroonCore core;
};

/* Private function, not in public API. */
static void TA_AROON_ReleaseImpl( struct TA_AROON_Stream *sp )
{
   if( !sp ) return;
   TA_AroonCore_Free( &sp->core );
   TA_Free( sp );
}

/* Private function, not in public API. */
static void TA_AROON_StepImpl( struct TA_AROON_Stream *sp, double inHigh, double inLow, double *outAroonDown, double *outAroonUp )
{
   int t = sp->core.nextToday;
   int period = sp->core.period;
   int hiIdx = TA_AroonDQ_StepMax( &sp->core.hi, t, inHigh, t - period );
   int loIdx = TA_AroonDQ_StepMin( &sp->core.lo, t, inLow, t - period );
   double up = sp->core.factor * ( period - ( t - hiIdx ) );
   double down = sp->core.factor * ( period - ( t - loIdx ) );

   *outAroonUp = up;
   *outAroonDown = down;
   sp->core.nextToday = t + 1;
   sp->cur_outAroonUp = up;
   sp->cur_outAroonDown = down;
}

static TA_OPEN_INLINE TA_RetCode TA_AROON_OpenBody( struct TA_AROON_Stream **stream, const double inHigh[], const double inLow[], int startIdx, int historyLen, int optInTimePeriod, int *outBegIdx, int *outNBElement, double outAroonDown[], double outAroonUp[], int outStride )
{
   struct TA_AROON_Stream *sp;
   int endIdx = historyLen - 1;
   int firstT = startIdx;
   int outIdx = 0;
   double lastUp = 0.0;
   double lastDown = 0.0;
   int t;

   if( firstT < optInTimePeriod )
      firstT = optInTimePeriod;
   if( firstT > endIdx )
   {
      *outBegIdx= 0;
      *outNBElement= 0;
      return TA_INSUFFICIENT_HISTORY;
   }

   sp = (struct TA_AROON_Stream *)TA_Malloc( sizeof(*sp) );
   if( !sp ) return TA_ALLOC_ERR;
   memset( sp, 0, sizeof(*sp) );
   if( TA_AroonCore_Init( &sp->core, optInTimePeriod ) != 0 )
   {
      TA_Free( sp );
      return TA_ALLOC_ERR;
   }

   sp->core.factor = (double)100.0 / (double)optInTimePeriod;
   for( t = firstT - optInTimePeriod; t <= endIdx; t++ )
   {
      int hiIdx = TA_AroonDQ_StepMax( &sp->core.hi, t, inHigh[t], t - optInTimePeriod );
      int loIdx = TA_AroonDQ_StepMin( &sp->core.lo, t, inLow[t], t - optInTimePeriod );
      if( t >= firstT )
      {
         lastUp = sp->core.factor * ( optInTimePeriod - ( t - hiIdx ) );
         lastDown = sp->core.factor * ( optInTimePeriod - ( t - loIdx ) );
         outAroonUp[outIdx * outStride] = lastUp;
         outAroonDown[outIdx * outStride] = lastDown;
         outIdx++;
      }
   }
   sp->core.nextToday = endIdx + 1;

   *outBegIdx = firstT;
   *outNBElement = outIdx;
   sp->outRangeBegIdx = firstT;
   sp->outRangeCount = outIdx;
   sp->cur_outAroonDown = lastDown;
   sp->cur_outAroonUp = lastUp;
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
   int t;
   int period;
   int hiIdx;
   int loIdx;

   if( !stream || !outAroonDown || !outAroonUp ) return TA_BAD_PARAM;
   if( !TA_IS_FINITE( inHigh ) || !TA_IS_FINITE( inLow ) ) return TA_BAD_PARAM;

   t = sp->core.nextToday;
   period = sp->core.period;
   hiIdx = TA_AroonDQ_PeekMax( &sp->core.hi, t, inHigh, t - period );
   loIdx = TA_AroonDQ_PeekMin( &sp->core.lo, t, inLow, t - period );

   *outAroonUp = sp->core.factor * ( period - ( t - hiIdx ) );
   *outAroonDown = sp->core.factor * ( period - ( t - loIdx ) );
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
   sp->core.hi.e = NULL;
   sp->core.lo.e = NULL;
   if( TA_AroonCore_CopyStorage( &sp->core, &stream->core ) != 0 )
   {
      TA_AROON_Close( sp );
      return TA_ALLOC_ERR;
   }
   *clone = sp;
   return TA_SUCCESS;
}
