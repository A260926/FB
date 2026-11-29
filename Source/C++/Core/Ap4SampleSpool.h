/*****************************************************************
|
|    AP4 - Bounded Sample Spool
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

#ifndef _AP4_SAMPLE_SPOOL_H_
#define _AP4_SAMPLE_SPOOL_H_

/*----------------------------------------------------------------------
|   includes
+---------------------------------------------------------------------*/
#include "Ap4Types.h"
#include "Ap4Results.h"

/*----------------------------------------------------------------------
|   forward declarations
+---------------------------------------------------------------------*/
class AP4_ByteStream;
class AP4_DataBuffer;

/*----------------------------------------------------------------------
|   AP4_SampleSpool
|
|   A byte-addressed spool that keeps at most `capacity` bytes of sample
|   payload in a caller supplied scratch stream.  Only the bookkeeping
|   (one offset/size pair per live sample) is kept in memory: all payload
|   bytes live in the scratch stream.  Live entries are packed whenever
|   free space would otherwise be fragmented, using a bounded (64 KiB)
|   move buffer.  Every read and write is confined to [0, capacity).
+---------------------------------------------------------------------*/
class AP4_SampleSpool
{
public:
    AP4_SampleSpool(AP4_ByteStream& scratch_stream, AP4_UI64 capacity);

    /**
     * Variant that uses a caller supplied transfer buffer instead of allocating
     * its own.  The buffer must stay valid for the lifetime of the spool.
     * This lets a caller share one bounded buffer between the spool and other
     * forward-only copying operations.
     */
    AP4_SampleSpool(AP4_ByteStream& scratch_stream,
                    AP4_UI64        capacity,
                    AP4_Byte*       transfer_buffer,
                    AP4_Size        transfer_buffer_size);
    ~AP4_SampleSpool();

    /**
     * Copy exactly `size` bytes from `source` (which is positioned at the
     * first payload byte) into the spool for `sample_index`.
     * The entry must not be stored yet.
     */
    AP4_Result Store(AP4_Ordinal     sample_index,
                     AP4_UI64        size,
                     AP4_ByteStream& source);

    /**
     * Read the stored payload for `sample_index` into `data`.
     */
    AP4_Result Read(AP4_Ordinal     sample_index,
                    AP4_DataBuffer& data);

    /**
     * Ask whether the sample is currently stored.
     */
    bool IsStored(AP4_Ordinal sample_index) const;

    /**
     * Number of payload bytes currently stored.
     */
    AP4_UI64 GetLiveBytes() const;

    /**
     * Drop a stored sample, making its bytes available for reuse.
     */
    void Release(AP4_Ordinal sample_index);

    AP4_UI64 GetCapacity() const;

private:
    // not copyable
    AP4_SampleSpool(const AP4_SampleSpool&);
    AP4_SampleSpool& operator=(const AP4_SampleSpool&);

    struct Impl;
    Impl* m_Impl;
};

#endif // _AP4_SAMPLE_SPOOL_H_
