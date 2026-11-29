/*****************************************************************
|
|    AP4 - Edited Sample Reader
|
|    Copyright 2002-2008 Axiomatic Systems, LLC
|
|
|    This file is part of Bento4/AP4 (MP4 Atom Processing Library).
|
|    Unless you have obtained Bento4 under a difference license,
|    this version of Bento4 is Bento4|GPL.
|    Bento4|GPL is free software; you can redistribute it and/or modify
|    it under the terms of the GNU General Public License as published by
|    the Free Software Foundation; either version 2, or (at your option)
|    any later version.
|
|    Bento4|GPL is distributed in the hope that it will be useful,
|    but WITHOUT ANY WARRANTY; without even the implied warranty of
|    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
|    GNU General Public License for more details.
|
|    You should have received a copy of the GNU General Public License
|    along with Bento4|GPL; see the file COPYING.  If not, write to the
|    Free Software Foundation, 59 Temple Place - Suite 330, Boston, MA
|    02111-1307, USA.
|
 ****************************************************************/

#ifndef _AP4_EDITED_SAMPLE_READER_H_
#define _AP4_EDITED_SAMPLE_READER_H_

/*----------------------------------------------------------------------
|   includes
+---------------------------------------------------------------------*/
#include "Ap4Types.h"
#include "Ap4Results.h"
#include "Ap4DataBuffer.h"

/*----------------------------------------------------------------------
|   forward declarations
+---------------------------------------------------------------------*/
class AP4_Track;
class AP4_ByteStream;

/*----------------------------------------------------------------------
|   AP4_EditedSampleReader
|
|   Reads the compressed sample payloads of a single video track in
|   presentation ("edit") order, using only forward reads of the source
|   stream.  Samples that must be delivered later but whose payload has
|   already been passed by the physical read frontier are spooled into a
|   caller supplied scratch stream, bounded by `capacity` bytes.
|
|   The source stream is expected to be positioned at the first byte of
|   the media data (the mdat payload); it is never seeked.  The scratch
|   stream is expected to be empty and seekable; all of its accesses stay
|   within [0, capacity).
+---------------------------------------------------------------------*/
class AP4_EditedSampleReader
{
public:
    // types
    enum Kind {
        MEDIA = 0,
        GAP   = 1
    };

    struct Packet {
        Packet() :
            kind(MEDIA),
            edit_index(0),
            source_sample_index(0),
            dts(0),
            cts(0),
            duration(0),
            description_index(0),
            sync(false),
            movie_begin(0),
            movie_duration(0) {}

        Kind            kind;
        AP4_UI32        edit_index;
        AP4_Ordinal     source_sample_index; // AP4_Ordinal(-1) for a GAP
        AP4_UI64        dts;                 // original media DTS
        AP4_SI64        cts;                 // original media CTS
        AP4_UI32        duration;            // original media duration
        AP4_Ordinal     description_index;   // zero-based
        bool            sync;
        AP4_UI64        movie_begin;         // in the common time scale
        AP4_UI64        movie_duration;      // in the common time scale
        AP4_DataBuffer  payload;             // compressed sample bytes
    };

    // class methods
    static AP4_Result Create(AP4_Track&        track,
                             AP4_ByteStream&   source,
                             AP4_ByteStream&   scratch,
                             AP4_UI64          capacity,
                             AP4_EditedSampleReader*& reader);

    // methods
    AP4_Result ReadNext(Packet& packet);

    /**
     * The time scale of the movie_begin/movie_duration fields: the least
     * common multiple of the movie and media time scales.
     */
    AP4_UI32 GetTimeScale() const;

    /**
     * The peak number of spooled bytes that the planned delivery order
     * requires (computed at creation time, without reading any media).
     */
    AP4_UI64 GetRequiredSpoolBytes() const;

    ~AP4_EditedSampleReader();

private:
    // not copyable
    AP4_EditedSampleReader(const AP4_EditedSampleReader&);
    AP4_EditedSampleReader& operator=(const AP4_EditedSampleReader&);

    AP4_EditedSampleReader();

    struct Impl;
    Impl* m_Impl;
};

#endif // _AP4_EDITED_SAMPLE_READER_H_
