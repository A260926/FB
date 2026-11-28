/*****************************************************************
|
|    AP4 - Edited Sample Reader
|
|    Reads the samples of a single self-contained, unencrypted,
|    closed-GOP video track through an edit list, from a source
|    stream that can only be consumed forward (no Seek). The source
|    bytes are read exactly once: samples needed by later or repeated
|    edits are parked in a bounded scratch stream by AP4_SampleSpool.
|
|    All presentation windows are expressed in a common time base C,
|    the least common multiple of the movie and media time scales
|    (no milliseconds, no floating point).
|
*****************************************************************/

#ifndef _AP4_EDITED_SAMPLE_READER_H_
#define _AP4_EDITED_SAMPLE_READER_H_

/*----------------------------------------------------------------------
|   includes
+---------------------------------------------------------------------*/
#include "Ap4Types.h"
#include "Ap4Results.h"
#include "Ap4Array.h"
#include "Ap4DataBuffer.h"
#include "Ap4SampleSpool.h"

/*----------------------------------------------------------------------
|   class references
+---------------------------------------------------------------------*/
class AP4_Track;
class AP4_ByteStream;

/*----------------------------------------------------------------------
|   AP4_EditedSampleReader
+---------------------------------------------------------------------*/
class AP4_EditedSampleReader {
public:
    // types
    struct Packet {
        enum Kind {
            MEDIA = 0,
            GAP   = 1
        };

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
            movie_duration(0),
            payload() {}

        Kind          kind;
        AP4_UI32      edit_index;
        AP4_Ordinal   source_sample_index; // AP4_Ordinal(-1) for GAP packets
        AP4_UI64      dts;                 // original media DTS, media time scale
        AP4_SI64      cts;                 // original media CTS, media time scale
        AP4_UI32      duration;            // original media duration, media time scale
        AP4_Ordinal   description_index;   // zero-based sample description index
        bool          sync;
        AP4_UI64      movie_begin;         // visible window begin, common time base
        AP4_UI64      movie_duration;      // visible window duration, common time base
        AP4_DataBuffer payload;            // empty for GAP packets
    };

    // factory
    // 'source' is positioned at the first byte of the (unique, last) mdat
    // payload; Tell/GetSize are available, Seek is not. 'scratch' is an
    // empty seekable read/write stream. Both streams stay owned by the
    // caller. On failure, *reader is set to NULL and neither stream is
    // read, written or repositioned.
    static AP4_Result Create(AP4_Track&              track,
                             AP4_ByteStream&         source,
                             AP4_ByteStream&         scratch,
                             AP4_UI64                capacity,
                             AP4_EditedSampleReader*& reader);

    // destructor
    ~AP4_EditedSampleReader();

    // Read the next packet in edited presentation order. Returns
    // AP4_ERROR_EOS once, and on every subsequent call. After an I/O
    // failure the session enters a terminal error state and the same
    // error code is returned forever.
    AP4_Result ReadNext(Packet& packet);

    // common time base (LCM of the movie and media time scales)
    AP4_UI64 GetTimeScale() const { return m_CommonTimeScale; }

    // planned peak number of distinct, unreleased referenced sample
    // payload bytes held in scratch, computed at Create() time
    AP4_UI64 GetRequiredSpoolBytes() const { return m_RequiredSpoolBytes; }

private:
    // types
    struct SampleInfo {
        SampleInfo() :
            relative_offset(0), size(0), dts(0), cts(0), duration(0),
            description_index(0), sync(false), remaining_refs(0),
            spool_live(false) {}

        AP4_Position relative_offset; // mdat-relative physical offset
        AP4_Size     size;
        AP4_UI64     dts;
        AP4_SI64     cts;
        AP4_UI32     duration;
        AP4_Ordinal  description_index;
        bool         sync;
        AP4_Cardinal remaining_refs;
        bool         spool_live;
    };

    struct Step {
        Step() :
            is_gap(false), edit_index(0), sample_index(0),
            movie_begin(0), movie_duration(0) {}

        bool         is_gap;
        AP4_UI32     edit_index;
        AP4_Ordinal  sample_index;
        AP4_UI64     movie_begin;
        AP4_UI64     movie_duration;
    };

    // construction
    AP4_EditedSampleReader(AP4_Track&      track,
                           AP4_ByteStream& source,
                           AP4_ByteStream& scratch,
                           AP4_UI64        capacity);

    // this object cannot be copied or assigned
    AP4_EditedSampleReader(const AP4_EditedSampleReader&);
    AP4_EditedSampleReader& operator=(const AP4_EditedSampleReader&);

    // members
    AP4_Track&            m_Track;
    AP4_ByteStream&       m_Source;
    AP4_ByteStream&       m_Scratch;
    AP4_UI64              m_Capacity;
    AP4_UI64              m_CommonTimeScale;
    AP4_UI64              m_RequiredSpoolBytes;
    AP4_Array<SampleInfo> m_Samples;          // decode/index order
    AP4_Array<AP4_Ordinal> m_PhysicalOrder;   // sample indexes, offset sorted
    AP4_Array<Step>       m_Steps;
    AP4_SampleSpool*      m_Spool;
    AP4_Cardinal          m_StepCursor;
    AP4_Cardinal          m_PhysicalCursor;   // next physical sample to ingest
    AP4_Position          m_PhysicalFrontier; // bytes consumed from source
    AP4_Result            m_FatalError;
    bool                  m_Finished;
};

#endif // _AP4_EDITED_SAMPLE_READER_H_
