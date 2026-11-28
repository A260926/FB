/*****************************************************************
|
|    AP4 - Sample Spool
|
|    Bento4 sample spool: stores referenced sample payloads in a
|    bounded, seekable scratch stream while a forward-only source is
|    consumed exactly once. Freed space is reclaimed, and fragmentation
|    is removed by compaction with a bounded in-memory move buffer so
|    that a spool never fails as long as the live payload fits in the
|    declared capacity.
|
*****************************************************************/

#ifndef _AP4_SAMPLE_SPOOL_H_
#define _AP4_SAMPLE_SPOOL_H_

/*----------------------------------------------------------------------
|   includes
+---------------------------------------------------------------------*/
#include "Ap4Types.h"
#include "Ap4Results.h"
#include "Ap4Array.h"
#include "Ap4DataBuffer.h"

/*----------------------------------------------------------------------
|   class references
+---------------------------------------------------------------------*/
class AP4_ByteStream;

/*----------------------------------------------------------------------
|   constants
+---------------------------------------------------------------------*/
const AP4_Size AP4_SAMPLE_SPOOL_MOVE_BUFFER_SIZE = 65536;

/*----------------------------------------------------------------------
|   AP4_SampleSpool
+---------------------------------------------------------------------*/
class AP4_SampleSpool {
public:
    // constructor and destructor
    // The scratch stream is owned by the caller: it must be seekable,
    // readable and writable, and initially empty. All scratch addresses
    // accessed by the spool are guaranteed to be within [0, capacity).
    AP4_SampleSpool(AP4_ByteStream& scratch, AP4_UI64 capacity);
    ~AP4_SampleSpool();

    // accessors
    AP4_UI64 GetCapacity()     const { return m_Capacity; }
    AP4_UI64 GetUsedBytes()    const { return m_UsedBytes; }
    AP4_UI64 GetHighWaterMark() const { return m_HighWaterMark; }

    // Consume exactly 'size' bytes from the forward-only source.
    // When 'keep' is true, the bytes are stored in scratch under the
    // stable slot id 'id' (which must not be active already). When
    // 'keep' is false, the bytes are discarded through the fixed
    // skip buffer and no slot is created.
    AP4_Result Ingest(AP4_ByteStream& source,
                      AP4_Ordinal     id,
                      AP4_Size        size,
                      bool            keep);

    // Read back a payload previously ingested with keep == true.
    AP4_Result Load(AP4_Ordinal       id,
                    AP4_Size          size,
                    AP4_DataBuffer&   buffer);

    // Release a slot, making its scratch bytes available for reuse.
    AP4_Result Free(AP4_Ordinal id, AP4_Size size);

private:
    // types
    struct Slot {
        Slot() : id(0), position(0), size(0), active(false) {}
        AP4_Ordinal  id;
        AP4_Position position;
        AP4_Size     size;
        bool         active;
    };

    // methods
    AP4_Result FindSlot(AP4_Ordinal id, Slot*& slot);
    AP4_Result Allocate(AP4_Size size, AP4_Position& position);
    AP4_Result Compact();
    AP4_Result DrainSource(AP4_ByteStream& source, AP4_Size size);
    AP4_Result StreamRead(AP4_ByteStream& source, void* buffer, AP4_Size size);

    // members
    AP4_ByteStream&   m_Scratch;
    AP4_UI64          m_Capacity;
    AP4_UI64          m_UsedBytes;
    AP4_UI64          m_HighWaterMark;
    AP4_Array<Slot>   m_Slots; // kept sorted by position while active
    AP4_Byte          m_MoveBuffer[AP4_SAMPLE_SPOOL_MOVE_BUFFER_SIZE];
};

#endif // _AP4_SAMPLE_SPOOL_H_
