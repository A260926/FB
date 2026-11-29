/*
 * The contents of this file are subject to the Mozilla Public
 * License Version 1.1 (the "License"); you may not use this file
 * except in compliance with the License. You may obtain a copy of
 * the License at http://www.mozilla.org/MPL/
 *
 * Software distributed under the License is distributed on an "AS
 * IS" basis, WITHOUT WARRANTY OF ANY KIND, either express or
 * implied. See the License for the specific language governing
 * rights and limitations under the License.
 */
#ifndef MP4V2_TIMECODE_H
#define MP4V2_TIMECODE_H

/**************************************************************************//**
 *
 *  @defgroup mp4_timecode MP4v2 Video Timecode
 *  @{
 *
 *****************************************************************************/

/** Result of a video timecode lookup.
 *
 *  All sample and track identifiers use the same 1-based numbering as the
 *  rest of the API. @ref frameNumber is zero-based and counts frames in the
 *  timecode description's frame rate; it is never wrapped. @ref text is a
 *  NUL-terminated rendering of @ref frameNumber, at most 15 characters plus
 *  the terminating NUL.
 */
typedef struct MP4VideoTimeCode_s {
    /** Video sample (1-based) visible at the queried movie time. */
    MP4SampleId  videoSampleId;

    /** Track id of the associated QuickTime timecode (tmcd) track. */
    MP4TrackId   timeCodeTrackId;

    /** Timecode sample (1-based, aka counter) covering the queried frame. */
    MP4SampleId  timeCodeSampleId;

    /** Absolute, zero-based frame number for the queried frame. */
    uint64_t     frameNumber;

    /** NUL-terminated HH:MM:SS:FF (or HH:MM:SS;FF drop-frame) label. */
    char         text[16];
} MP4VideoTimeCode;

/** Look up the recorded timecode for a video frame.
 *
 *  MP4GetVideoTimeCode resolves a movie timeline position to the timecode
 *  that was recorded alongside the video frame visible at that position.
 *  The movie playback position must not be formatted as a timecode itself:
 *  the value is projected through the video track's edit list and sample
 *  timing (PTS, not DTS), then through the timecode track's own edit list,
 *  and finally combined with the raw counter sample and the governing tmcd
 *  sample description.
 *
 *  The video track must reference exactly one timecode track through a
 *  @c tref.tmcd box. Only ordinary, self-contained, non-fragmented and
 *  unencrypted files are supported. Every time conversion is performed with
 *  exact rational arithmetic; no floating point math is used and no movie
 *  time is truncated to an integer tick early.
 *
 *  Lookups for any movie time inside the same visible video frame return
 *  identical results, because each query is anchored to the left end of the
 *  frame's visible interval.
 *
 *  The tmcd sample payload remains readable with the ordinary
 *  MP4ReadSample() once a typed tmcd sample description is present. This
 *  function never modifies the file, never reopens it, never rescans boxes
 *  and does not use any platform timecode framework.
 *
 *  Supported descriptions:
 *  @li Non-drop-frame integer rates 24, 25, 30, 50 and 60 fps, labeled
 *      HH:MM:SS:FF.
 *  @li Drop-frame 29.97 (timeScale 30000, frameDuration 1001, 30 frames) and
 *      59.94 (60000/1001/60), labeled HH:MM:SS;FF with the standard skipped
 *      frame numbers at non-ten-minute minute boundaries.
 *  @li The 24-hour-max flag only wraps the text label at one day; the
 *      reported frameNumber keeps its full value.
 *
 *  @param hFile handle of file for operation.
 *  @param videoTrack id of the video track carrying the tref.tmcd reference.
 *  @param movieWhen position on the movie timeline, in movie timescale units.
 *  @param out pointer to a caller-provided result structure. On failure the
 *      structure is left completely untouched.
 *
 *  @return <b>true</b> on success. The function returns <b>false</b> (without
 *      touching @p out) for an invalid or non-unique tmcd association, a
 *      query landing in an empty edit or outside every frame or counter,
 *      non-unit edit rates, zero time bases, negative ctts offsets,
 *      unsupported or counter-mode descriptions, external data references,
 *      corrupt tables or arithmetic overflow.
 */
MP4V2_EXPORT
bool MP4GetVideoTimeCode(
    MP4FileHandle       hFile,
    MP4TrackId          videoTrack,
    MP4Timestamp        movieWhen,
    MP4VideoTimeCode*   out );

/** @} ***********************************************************************/

#endif /* MP4V2_TIMECODE_H */
