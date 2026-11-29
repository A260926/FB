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

/*----------------------------------------------------------------------
|   includes
+---------------------------------------------------------------------*/
#include "Ap4SampleSpool.h"
#include "Ap4ByteStream.h"
#include "Ap4DataBuffer.h"
#include "Ap4Utils.h"
#include <vector>
#include <algorithm>

/*----------------------------------------------------------------------
|   constants
+---------------------------------------------------------------------*/
static const AP4_Size AP4_SAMPLE_SPOOL_MOVE_BUFFER_SIZE = 65536;

/*----------------------------------------------------------------------
|   AP4_SampleSpool::Impl
+---------------------------------------------------------------------*/
struct AP4_SampleSpool::Impl {
    struct Entry {
        AP4_Ordinal m_SampleIndex;
        AP4_UI64    m_Offset;
        AP4_UI64    m_Size;
    };

    Impl(AP4_ByteStream& scratch,
         AP4_UI64        capacity,
         AP4_Byte*       external_buffer,
         AP4_Size        external_buffer_size) :
        m_Scratch(scratch),
        m_Capacity(capacity),
        m_LiveBytes(0),
        m_ExternalBuffer(external_buffer),
        m_ExternalBufferSize(external_buffer_size)
    {
        if (m_ExternalBuffer == NULL || m_ExternalBufferSize == 0) {
            m_OwnBuffer.resize(AP4_SAMPLE_SPOOL_MOVE_BUFFER_SIZE);
            m_ExternalBuffer     = &m_OwnBuffer[0];
            m_ExternalBufferSize = AP4_SAMPLE_SPOOL_MOVE_BUFFER_SIZE;
        }
    }

    AP4_Byte* Buffer() { return m_ExternalBuffer; }
    AP4_Size  BufferSize() const { return m_ExternalBufferSize; }

    Entry* Find(AP4_Ordinal sample_index) {
        for (size_t i=0; i<m_Entries.size(); i++) {
            if (m_Entries[i].m_SampleIndex == sample_index) return &m_Entries[i];
        }
        return NULL;
    }

    AP4_Result MoveBytes(AP4_UI64 from, AP4_UI64 to, AP4_UI64 size) {
        AP4_UI64 done = 0;
        while (done < size) {
            AP4_Size chunk = BufferSize();
            if ((AP4_UI64)chunk > size-done) chunk = (AP4_Size)(size-done);

            AP4_Result result = m_Scratch.Seek(from+done);
            if (AP4_FAILED(result)) return result;
            AP4_Size got = 0;
            result = m_Scratch.ReadPartial(Buffer(), chunk, got);
            if (AP4_FAILED(result)) return result;
            if (got != chunk) return AP4_ERROR_READ_FAILED;

            result = m_Scratch.Seek(to+done);
            if (AP4_FAILED(result)) return result;
            AP4_Size written = 0;
            result = m_Scratch.WritePartial(Buffer(), chunk, written);
            if (AP4_FAILED(result)) return result;
            if (written != chunk) return AP4_ERROR_WRITE_FAILED;

            done += chunk;
        }
        return AP4_SUCCESS;
    }

    // Move all live entries contiguously to the front of the spool.
    AP4_Result Compact() {
        std::sort(m_Entries.begin(), m_Entries.end(), EntryOffsetLess);
        AP4_UI64 new_offset = 0;
        for (size_t i=0; i<m_Entries.size(); i++) {
            Entry& entry = m_Entries[i];
            if (entry.m_Offset != new_offset && entry.m_Size) {
                AP4_Result result = MoveBytes(entry.m_Offset,
                                              new_offset,
                                              entry.m_Size);
                if (AP4_FAILED(result)) return result;
                entry.m_Offset = new_offset;
            } else {
                entry.m_Offset = new_offset;
            }
            new_offset += entry.m_Size;
        }
        return AP4_SUCCESS;
    }

    // Allocate 'size' bytes, compacting if no single free gap is large enough.
    AP4_Result Allocate(AP4_UI64 size, AP4_UI64& offset) {
        if (size == 0) {
            offset = 0;
            return AP4_SUCCESS;
        }
        if (size > m_Capacity || m_LiveBytes > m_Capacity-size) {
            return AP4_ERROR_OUT_OF_RANGE;
        }

        // look for a free gap between / around the live entries
        std::vector<const Entry*> sorted;
        sorted.reserve(m_Entries.size());
        for (size_t i=0; i<m_Entries.size(); i++) sorted.push_back(&m_Entries[i]);
        std::sort(sorted.begin(), sorted.end(), EntryPtrOffsetLess);

        AP4_UI64 cursor = 0;
        for (size_t i=0; i<sorted.size(); i++) {
            AP4_UI64 start = sorted[i]->m_Offset;
            if (start > cursor && start-cursor >= size) {
                offset = cursor;
                return AP4_SUCCESS;
            }
            AP4_UI64 end = start+sorted[i]->m_Size;
            if (end > cursor) cursor = end;
        }
        if (m_Capacity > cursor && m_Capacity-cursor >= size) {
            offset = cursor;
            return AP4_SUCCESS;
        }

        // No gap large enough: compact, then append.
        AP4_Result result = Compact();
        if (AP4_FAILED(result)) return result;
        offset = m_LiveBytes;
        return AP4_SUCCESS;
    }

    static bool EntryOffsetLess(const Entry& a, const Entry& b) {
        return a.m_Offset < b.m_Offset;
    }
    static bool EntryPtrOffsetLess(const Entry* a, const Entry* b) {
        return a->m_Offset < b->m_Offset;
    }

    AP4_ByteStream&    m_Scratch;
    AP4_UI64           m_Capacity;
    AP4_UI64           m_LiveBytes;
    std::vector<Entry> m_Entries;
    std::vector<AP4_Byte> m_OwnBuffer;
    AP4_Byte*          m_ExternalBuffer;
    AP4_Size           m_ExternalBufferSize;
};

/*----------------------------------------------------------------------
|   AP4_SampleSpool::AP4_SampleSpool
+---------------------------------------------------------------------*/
AP4_SampleSpool::AP4_SampleSpool(AP4_ByteStream& scratch_stream,
                                 AP4_UI64        capacity) :
    m_Impl(new Impl(scratch_stream, capacity, NULL, 0))
{
}

/*----------------------------------------------------------------------
|   AP4_SampleSpool::AP4_SampleSpool
+---------------------------------------------------------------------*/
AP4_SampleSpool::AP4_SampleSpool(AP4_ByteStream& scratch_stream,
                                 AP4_UI64        capacity,
                                 AP4_Byte*       transfer_buffer,
                                 AP4_Size        transfer_buffer_size) :
    m_Impl(new Impl(scratch_stream, capacity, transfer_buffer, transfer_buffer_size))
{
}

/*----------------------------------------------------------------------
|   AP4_SampleSpool::~AP4_SampleSpool
+---------------------------------------------------------------------*/
AP4_SampleSpool::~AP4_SampleSpool()
{
    delete m_Impl;
}

/*----------------------------------------------------------------------
|   AP4_SampleSpool::Store
+---------------------------------------------------------------------*/
AP4_Result
AP4_SampleSpool::Store(AP4_Ordinal     sample_index,
                       AP4_UI64        size,
                       AP4_ByteStream& source)
{
    if (m_Impl->Find(sample_index)) return AP4_ERROR_INVALID_STATE;

    AP4_UI64 offset = 0;
    AP4_Result result = m_Impl->Allocate(size, offset);
    if (AP4_FAILED(result)) return result;

    if (size) {
        result = m_Impl->m_Scratch.Seek(offset);
        if (AP4_FAILED(result)) return result;

        AP4_UI64 done = 0;
        while (done < size) {
            AP4_Size chunk = m_Impl->BufferSize();
            if ((AP4_UI64)chunk > size-done) chunk = (AP4_Size)(size-done);

            AP4_Size got = 0;
            result = source.ReadPartial(m_Impl->Buffer(), chunk, got);
            if (AP4_FAILED(result)) {
                // a short source is a read failure, never a clean end of media
                return result == AP4_ERROR_EOS ? AP4_ERROR_READ_FAILED : result;
            }
            if (got != chunk) return AP4_ERROR_READ_FAILED;

            AP4_Size written = 0;
            result = m_Impl->m_Scratch.WritePartial(m_Impl->Buffer(),
                                                    chunk,
                                                    written);
            if (AP4_FAILED(result)) return result;
            if (written != chunk) return AP4_ERROR_WRITE_FAILED;

            done += chunk;
        }
    }

    Impl::Entry entry;
    entry.m_SampleIndex = sample_index;
    entry.m_Offset      = offset;
    entry.m_Size        = size;
    m_Impl->m_Entries.push_back(entry);
    m_Impl->m_LiveBytes += size;

    return AP4_SUCCESS;
}

/*----------------------------------------------------------------------
|   AP4_SampleSpool::Read
+---------------------------------------------------------------------*/
AP4_Result
AP4_SampleSpool::Read(AP4_Ordinal sample_index, AP4_DataBuffer& data)
{
    Impl::Entry* entry = m_Impl->Find(sample_index);
    if (entry == NULL) return AP4_ERROR_INVALID_STATE;

    AP4_Result result = data.SetDataSize((AP4_Size)entry->m_Size);
    if (AP4_FAILED(result)) return result;
    if (entry->m_Size == 0) return AP4_SUCCESS;

    result = m_Impl->m_Scratch.Seek(entry->m_Offset);
    if (AP4_FAILED(result)) return result;

    AP4_UI64 done = 0;
    while (done < entry->m_Size) {
        AP4_Size chunk = (AP4_Size)(entry->m_Size-done);
        AP4_Size got = 0;
        result = m_Impl->m_Scratch.ReadPartial(data.UseData()+done, chunk, got);
        if (AP4_FAILED(result)) return result;
        if (got != chunk) return AP4_ERROR_READ_FAILED;
        done += chunk;
    }

    return AP4_SUCCESS;
}

/*----------------------------------------------------------------------
|   AP4_SampleSpool::IsStored
+---------------------------------------------------------------------*/
bool
AP4_SampleSpool::IsStored(AP4_Ordinal sample_index) const
{
    return const_cast<AP4_SampleSpool*>(this)->m_Impl->Find(sample_index) != NULL;
}

/*----------------------------------------------------------------------
|   AP4_SampleSpool::GetLiveBytes
+---------------------------------------------------------------------*/
AP4_UI64
AP4_SampleSpool::GetLiveBytes() const
{
    return m_Impl->m_LiveBytes;
}

/*----------------------------------------------------------------------
|   AP4_SampleSpool::Release
+---------------------------------------------------------------------*/
void
AP4_SampleSpool::Release(AP4_Ordinal sample_index)
{
    std::vector<Impl::Entry>& entries = m_Impl->m_Entries;
    for (size_t i=0; i<entries.size(); i++) {
        if (entries[i].m_SampleIndex == sample_index) {
            m_Impl->m_LiveBytes -= entries[i].m_Size;
            entries.erase(entries.begin()+i);
            return;
        }
    }
}

/*----------------------------------------------------------------------
|   AP4_SampleSpool::GetCapacity
+---------------------------------------------------------------------*/
AP4_UI64
AP4_SampleSpool::GetCapacity() const
{
    return m_Impl->m_Capacity;
}
