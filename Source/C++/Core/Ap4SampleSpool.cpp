/*****************************************************************
|
|    AP4 - Sample Spool
|
*****************************************************************/

/*----------------------------------------------------------------------
|   includes
+---------------------------------------------------------------------*/
#include "Ap4SampleSpool.h"
#include "Ap4ByteStream.h"

/*----------------------------------------------------------------------
|   AP4_SampleSpool::AP4_SampleSpool
+---------------------------------------------------------------------*/
AP4_SampleSpool::AP4_SampleSpool(AP4_ByteStream& scratch, AP4_UI64 capacity) :
    m_Scratch(scratch),
    m_Capacity(capacity),
    m_UsedBytes(0),
    m_HighWaterMark(0)
{
}

/*----------------------------------------------------------------------
|   AP4_SampleSpool::~AP4_SampleSpool
+---------------------------------------------------------------------*/
AP4_SampleSpool::~AP4_SampleSpool()
{
}

/*----------------------------------------------------------------------
|   AP4_SampleSpool::FindSlot
+---------------------------------------------------------------------*/
AP4_Result
AP4_SampleSpool::FindSlot(AP4_Ordinal id, Slot*& slot)
{
    for (AP4_Cardinal i = 0; i < m_Slots.ItemCount(); i++) {
        if (m_Slots[i].id == id) {
            slot = &m_Slots[i];
            return AP4_SUCCESS;
        }
    }
    slot = NULL;
    return AP4_ERROR_NO_SUCH_ITEM;
}

/*----------------------------------------------------------------------
|   AP4_SampleSpool::StreamRead
|   Exact read from a forward-only source through ReadPartial only.
|   A short read (EOS or failure before all bytes arrive) is propagated
|   as an error and never silently treated as completion.
+---------------------------------------------------------------------*/
AP4_Result
AP4_SampleSpool::StreamRead(AP4_ByteStream& source, void* buffer, AP4_Size size)
{
    AP4_Byte* out = static_cast<AP4_Byte*>(buffer);
    AP4_Size  remaining = size;
    while (remaining) {
        AP4_Size got = 0;
        AP4_Result result = source.ReadPartial(out, remaining, got);
        if (AP4_FAILED(result)) return result;
        if (got == 0 || got > remaining) return AP4_ERROR_READ_FAILED;
        out       += got;
        remaining -= got;
    }
    return AP4_SUCCESS;
}

/*----------------------------------------------------------------------
|   AP4_SampleSpool::DrainSource
|   Discard bytes that no edit ever references, using a fixed buffer.
+---------------------------------------------------------------------*/
AP4_Result
AP4_SampleSpool::DrainSource(AP4_ByteStream& source, AP4_Size size)
{
    AP4_Size remaining = size;
    while (remaining) {
        AP4_Size chunk = remaining > AP4_SAMPLE_SPOOL_MOVE_BUFFER_SIZE
                       ? AP4_SAMPLE_SPOOL_MOVE_BUFFER_SIZE : remaining;
        AP4_Result result = StreamRead(source, m_MoveBuffer, chunk);
        if (AP4_FAILED(result)) return result;
        remaining -= chunk;
    }
    return AP4_SUCCESS;
}

/*----------------------------------------------------------------------
|   AP4_SampleSpool::Allocate
|   Reserve 'size' bytes inside [0, capacity). First-fit into free
|   regions; if the free space is only fragmented, compact first so
|   that fragmentation alone can never cause a failure.
+---------------------------------------------------------------------*/
AP4_Result
AP4_SampleSpool::Allocate(AP4_Size size, AP4_Position& position)
{
    if ((AP4_UI64)size > m_Capacity - m_UsedBytes) {
        return AP4_ERROR_OUT_OF_RANGE;
    }
    if (size == 0) {
        position = 0;
        return AP4_SUCCESS;
    }

    // first-fit over the free regions surrounding the live slots
    AP4_Position cursor = 0;
    for (AP4_Cardinal i = 0; i < m_Slots.ItemCount(); i++) {
        AP4_Position slot_end = m_Slots[i].position + m_Slots[i].size;
        if (m_Slots[i].position >= cursor &&
            (AP4_UI64)(m_Slots[i].position - cursor) >= size) {
            position = cursor;
            return AP4_SUCCESS;
        }
        if (slot_end > cursor) cursor = slot_end;
    }
    if ((AP4_UI64)(m_Capacity - cursor) >= size) {
        position = cursor;
        return AP4_SUCCESS;
    }

    // enough total room but fragmented: compact and pack at the start
    AP4_Result result = Compact();
    if (AP4_FAILED(result)) return result;
    if ((AP4_UI64)(m_Capacity - m_UsedBytes) < size) return AP4_ERROR_INTERNAL;
    position = m_UsedBytes;
    return AP4_SUCCESS;
}

/*----------------------------------------------------------------------
|   AP4_SampleSpool::Compact
|   Move all live slots toward the start of scratch, in position
|   order, using the bounded move buffer. Every touched address stays
|   within [0, capacity).
+---------------------------------------------------------------------*/
AP4_Result
AP4_SampleSpool::Compact()
{
    AP4_Position destination = 0;
    for (AP4_Cardinal i = 0; i < m_Slots.ItemCount(); i++) {
        Slot& slot = m_Slots[i];
        if (slot.position == destination) {
            destination = slot.position + slot.size;
            continue;
        }
        AP4_Position source_cursor = slot.position;
        AP4_Position dest_cursor   = destination;
        AP4_Size    remaining      = slot.size;
        while (remaining) {
            AP4_Size chunk = remaining > AP4_SAMPLE_SPOOL_MOVE_BUFFER_SIZE
                           ? AP4_SAMPLE_SPOOL_MOVE_BUFFER_SIZE : remaining;
            AP4_Result result = m_Scratch.Seek(source_cursor);
            if (AP4_FAILED(result)) return result;
            result = m_Scratch.Read(m_MoveBuffer, chunk);
            if (AP4_FAILED(result)) return result;
            result = m_Scratch.Seek(dest_cursor);
            if (AP4_FAILED(result)) return result;
            result = m_Scratch.Write(m_MoveBuffer, chunk);
            if (AP4_FAILED(result)) return result;
            source_cursor += chunk;
            dest_cursor   += chunk;
            remaining     -= chunk;
        }
        slot.position = destination;
        destination   = dest_cursor;
    }
    return AP4_SUCCESS;
}

/*----------------------------------------------------------------------
|   AP4_SampleSpool::Ingest
+---------------------------------------------------------------------*/
AP4_Result
AP4_SampleSpool::Ingest(AP4_ByteStream& source,
                        AP4_Ordinal     id,
                        AP4_Size        size,
                        bool            keep)
{
    if (!keep) {
        return DrainSource(source, size);
    }

    Slot* existing = NULL;
    if (AP4_SUCCEEDED(FindSlot(id, existing))) {
        return AP4_ERROR_INVALID_PARAMETERS; // slot already live
    }

    AP4_Position position = 0;
    AP4_Result result = Allocate(size, position);
    if (AP4_FAILED(result)) return result;

    AP4_Size     remaining    = size;
    AP4_Position write_cursor = position;
    while (remaining) {
        AP4_Size chunk = remaining > AP4_SAMPLE_SPOOL_MOVE_BUFFER_SIZE
                       ? AP4_SAMPLE_SPOOL_MOVE_BUFFER_SIZE : remaining;
        result = StreamRead(source, m_MoveBuffer, chunk);
        if (AP4_FAILED(result)) return result;
        result = m_Scratch.Seek(write_cursor);
        if (AP4_FAILED(result)) return result;
        result = m_Scratch.Write(m_MoveBuffer, chunk);
        if (AP4_FAILED(result)) return result;
        write_cursor += chunk;
        remaining    -= chunk;
    }

    // insert the slot, keeping the array sorted by position.
    // cache the pre-grow length: after SetItemCount the valid index
    // range is only [0, old_count], never [0, new_count).
    AP4_Cardinal old_count = m_Slots.ItemCount();
    AP4_Cardinal insert_at = old_count;
    for (AP4_Cardinal i = 0; i < old_count; i++) {
        if (m_Slots[i].position > position) { insert_at = i; break; }
    }
    result = m_Slots.SetItemCount(old_count + 1);
    if (AP4_FAILED(result)) return result;
    for (AP4_Ordinal i = old_count; i > insert_at; i--) {
        m_Slots[i] = m_Slots[i-1];
    }
    Slot slot;
    slot.id       = id;
    slot.position = position;
    slot.size     = size;
    slot.active   = true;
    m_Slots[insert_at] = slot;

    m_UsedBytes += size;
    if (m_UsedBytes > m_HighWaterMark) m_HighWaterMark = m_UsedBytes;
    return AP4_SUCCESS;
}

/*----------------------------------------------------------------------
|   AP4_SampleSpool::Load
+---------------------------------------------------------------------*/
AP4_Result
AP4_SampleSpool::Load(AP4_Ordinal     id,
                      AP4_Size        size,
                      AP4_DataBuffer& buffer)
{
    Slot* slot = NULL;
    AP4_Result result = FindSlot(id, slot);
    if (AP4_FAILED(result)) return result;
    if (slot->size != size) return AP4_ERROR_INVALID_PARAMETERS;
    if (size == 0) {
        return buffer.SetDataSize(0);
    }
    result = buffer.SetDataSize(size);
    if (AP4_FAILED(result)) return result;
    result = m_Scratch.Seek(slot->position);
    if (AP4_FAILED(result)) return result;
    return m_Scratch.Read(buffer.UseData(), size);
}

/*----------------------------------------------------------------------
|   AP4_SampleSpool::Free
+---------------------------------------------------------------------*/
AP4_Result
AP4_SampleSpool::Free(AP4_Ordinal id, AP4_Size size)
{
    for (AP4_Cardinal i = 0; i < m_Slots.ItemCount(); i++) {
        if (m_Slots[i].id == id) {
            if (m_Slots[i].size != size) return AP4_ERROR_INVALID_PARAMETERS;
            AP4_Cardinal count = m_Slots.ItemCount();
            for (AP4_Cardinal j = i + 1; j < count; j++) {
                m_Slots[j-1] = m_Slots[j];
            }
            m_Slots.SetItemCount(count - 1);
            if (m_UsedBytes < size) return AP4_ERROR_INTERNAL;
            m_UsedBytes -= size;
            return AP4_SUCCESS;
        }
    }
    return AP4_ERROR_NO_SUCH_ITEM;
}
