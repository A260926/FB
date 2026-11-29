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

/*
 * Example: print the recorded camera timecode for one movie position.
 *
 * Usage: timecode <file.mp4> <video track id> <movie time in movie ticks>
 *
 * The movie time is a position on the movie timeline, not a timecode
 * string; MP4GetVideoTimeCode performs the edit-list and sample projection
 * needed to reach the timecode that was recorded with the visible frame.
 */

#include <mp4v2/mp4v2.h>

#include <cstdio>
#include <cstdlib>

int main( int argc, char** argv )
{
    if( argc != 4 ) {
        std::fprintf( stderr,
                      "usage: %s <file> <video track id> <movie tick>\n",
                      argv[0] );
        return 2;
    }

    const MP4TrackId videoTrack =
        static_cast<MP4TrackId>( std::strtoul( argv[2], NULL, 10 ) );
    const MP4Timestamp movieWhen =
        static_cast<MP4Timestamp>( std::strtoull( argv[3], NULL, 10 ) );

    MP4FileHandle file = MP4Read( argv[1] );
    if( file == MP4_INVALID_FILE_HANDLE ) {
        std::fprintf( stderr, "MP4Read failed for %s\n", argv[1] );
        return 3;
    }

    MP4VideoTimeCode tc;
    const bool ok = MP4GetVideoTimeCode( file, videoTrack, movieWhen, &tc );
    if( !ok ) {
        std::fprintf( stderr,
                      "no recorded timecode covers movie tick %llu\n",
                      static_cast<unsigned long long>( movieWhen ) );
        MP4Close( file );
        return 4;
    }

    std::printf( "timecode %s\n", tc.text );
    std::printf( "videoSampleId=%u timeCodeTrackId=%u timeCodeSampleId=%u "
                 "frameNumber=%llu\n",
                 tc.videoSampleId,
                 tc.timeCodeTrackId,
                 tc.timeCodeSampleId,
                 static_cast<unsigned long long>( tc.frameNumber ) );

    MP4Close( file );
    return 0;
}
