/*****************************************************************
|
|    EditedPreview
|
|    Example for AP4_EditedSampleReader. Opens a fast-start MP4
|    (moov before a single trailing mdat), feeds the mdat payload
|    through a forward-only stream, and exports the complete edited
|    packet sequence (MEDIA payloads and GAP markers) to a binary
|    packet file using a bounded scratch file.
|
|    Usage: EditedPreview <input.mp4> <scratch> <out.bin> <capacity>
|
*****************************************************************/

#include "Ap4.h"
#include "Ap4EditedSampleReader.h"
#include "Ap4FileByteStream.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

/*----------------------------------------------------------------------
|   ForwardOnlyStream
|   Exposes a seekable delegate as a stream that refuses to Seek,
|   matching the pipe-like source contract of the edited reader.
+---------------------------------------------------------------------*/
class ForwardOnlyStream : public AP4_ByteStream {
public:
    ForwardOnlyStream(AP4_ByteStream& delegate) :
        m_Delegate(&delegate), m_ReferenceCount(1), m_SeekAttempts(0) {
        m_Delegate->AddReference();
    }

    AP4_Result ReadPartial(void* buffer, AP4_Size n, AP4_Size& got) {
        return m_Delegate->ReadPartial(buffer, n, got);
    }
    AP4_Result WritePartial(const void*, AP4_Size, AP4_Size& wrote) {
        wrote = 0;
        return AP4_ERROR_NOT_SUPPORTED;
    }
    AP4_Result Seek(AP4_Position) {
        ++m_SeekAttempts;
        return AP4_ERROR_NOT_SUPPORTED;
    }
    AP4_Result Tell(AP4_Position& position) {
        return m_Delegate->Tell(position);
    }
    AP4_Result GetSize(AP4_LargeSize& size) {
        return m_Delegate->GetSize(size);
    }
    unsigned int GetSeekAttempts() const { return m_SeekAttempts; }

    void AddReference() { ++m_ReferenceCount; }
    void Release() {
        if (--m_ReferenceCount == 0) {
            m_Delegate->Release();
            delete this;
        }
    }

private:
    ~ForwardOnlyStream() {}
    AP4_ByteStream* m_Delegate;
    AP4_Cardinal    m_ReferenceCount;
    unsigned int    m_SeekAttempts;
};

/*----------------------------------------------------------------------
|   small big-endian writers
+---------------------------------------------------------------------*/
static void PutU32(unsigned char* p, AP4_UI32 v) {
    p[0] = (unsigned char)(v >> 24);
    p[1] = (unsigned char)(v >> 16);
    p[2] = (unsigned char)(v >> 8);
    p[3] = (unsigned char)(v);
}
static void PutU64(unsigned char* p, AP4_UI64 v) {
    for (int i = 0; i < 8; i++) {
        p[i] = (unsigned char)(v >> (56 - 8*i));
    }
}
static void PutS64(unsigned char* p, AP4_SI64 v) {
    PutU64(p, (AP4_UI64)v);
}

/*----------------------------------------------------------------------
|   LocateMdatPayload
|   Scans the top-level atoms of a seekable file and returns the
|   absolute position of the unique mdat payload.
+---------------------------------------------------------------------*/
static AP4_Result
LocateMdatPayload(AP4_ByteStream& stream, AP4_Position& payload_origin)
{
    AP4_LargeSize file_size = 0;
    AP4_Result result = stream.GetSize(file_size);
    if (AP4_FAILED(result)) return result;
    result = stream.Seek(0);
    if (AP4_FAILED(result)) return result;

    AP4_Position cursor = 0;
    AP4_Cardinal mdat_count = 0;
    while (cursor < file_size) {
        AP4_UI32 size32 = 0;
        AP4_UI32 type = 0;
        result = stream.ReadUI32(size32);
        if (AP4_FAILED(result)) return result;
        result = stream.ReadUI32(type);
        if (AP4_FAILED(result)) return result;

        AP4_UI64 atom_size = size32;
        AP4_UI32 header_size = AP4_ATOM_HEADER_SIZE;
        if (size32 == 1) {
            AP4_UI64 size64 = 0;
            result = stream.ReadUI64(size64);
            if (AP4_FAILED(result)) return result;
            atom_size = size64;
            header_size = AP4_ATOM_HEADER_SIZE_64;
        } else if (size32 == 0) {
            atom_size = file_size - cursor;
        }
        if (atom_size < header_size || cursor + atom_size > file_size) {
            return AP4_ERROR_INVALID_FORMAT;
        }

        if (type == AP4_ATOM_TYPE_MDAT) {
            payload_origin = cursor + header_size;
            ++mdat_count;
        }
        cursor = (AP4_Position)(cursor + atom_size);
        result = stream.Seek(cursor);
        if (AP4_FAILED(result)) return result;
    }

    if (mdat_count != 1) return AP4_ERROR_INVALID_FORMAT;
    return AP4_SUCCESS;
}

/*----------------------------------------------------------------------
|   main
+---------------------------------------------------------------------*/
int
main(int argc, char** argv)
{
    if (argc != 5) {
        std::fprintf(stderr,
            "usage: %s <input.mp4> <scratch> <out.bin> <capacity>\n",
            argv[0]);
        return 1;
    }

    // parse the decimal capacity
    char* end = NULL;
    AP4_UI64 capacity = std::strtoull(argv[4], &end, 10);
    if (end == argv[4] || *end != '\0') {
        std::fprintf(stderr, "invalid capacity: %s\n", argv[4]);
        return 1;
    }

    // open the input and parse the moov (the file stream may seek here)
    AP4_ByteStream* input = NULL;
    AP4_Result result = AP4_FileByteStream::Create(
        argv[1], AP4_FileByteStream::STREAM_MODE_READ, input);
    if (AP4_FAILED(result)) {
        std::fprintf(stderr, "cannot open input: %d\n", result);
        return 1;
    }

    AP4_File file(*input);
    AP4_Movie* movie = file.GetMovie();
    if (movie == NULL) {
        std::fprintf(stderr, "no moov in input\n");
        input->Release();
        return 1;
    }
    AP4_Track* track = movie->GetTrack(AP4_Track::TYPE_VIDEO, 0);
    if (track == NULL) {
        std::fprintf(stderr, "no video track\n");
        input->Release();
        return 1;
    }

    AP4_Position mdat_origin = 0;
    result = LocateMdatPayload(*input, mdat_origin);
    if (AP4_FAILED(result)) {
        std::fprintf(stderr, "mdat lookup failed: %d\n", result);
        input->Release();
        return 1;
    }

    // park the delegate on the mdat payload, then expose it forward-only
    result = input->Seek(mdat_origin);
    if (AP4_FAILED(result)) {
        std::fprintf(stderr, "cannot reach mdat payload: %d\n", result);
        input->Release();
        return 1;
    }
    ForwardOnlyStream* source = new ForwardOnlyStream(*input);
    input->Release();

    // empty, seekable read/write scratch
    AP4_ByteStream* scratch = NULL;
    result = AP4_FileByteStream::Create(
        argv[2], AP4_FileByteStream::STREAM_MODE_WRITE, scratch);
    if (AP4_FAILED(result)) {
        std::fprintf(stderr, "cannot open scratch: %d\n", result);
        source->Release();
        return 1;
    }

    AP4_EditedSampleReader* reader = NULL;
    result = AP4_EditedSampleReader::Create(*track, *source, *scratch,
                                            capacity, reader);
    if (AP4_FAILED(result)) {
        std::fprintf(stderr, "reader create failed: %d\n", result);
        scratch->Release();
        source->Release();
        return 1;
    }

    AP4_ByteStream* output = NULL;
    result = AP4_FileByteStream::Create(
        argv[3], AP4_FileByteStream::STREAM_MODE_WRITE, output);
    if (AP4_FAILED(result)) {
        std::fprintf(stderr, "cannot open output: %d\n", result);
        delete reader;
        scratch->Release();
        source->Release();
        return 1;
    }

    AP4_UI32 packet_count = 0;
    AP4_UI64 media_bytes = 0;

    // file header
    unsigned char header[28];
    std::memset(header, 0, sizeof(header));
    header[0] = 'E'; header[1] = 'P'; header[2] = 'B'; header[3] = '1';
    PutU64(header + 4,  reader->GetTimeScale());
    PutU64(header + 12, reader->GetRequiredSpoolBytes());
    PutU32(header + 20, 0); // packet count, filled in below
    PutU32(header + 24, 0); // reserved
    result = output->Write(header, sizeof(header));
    if (AP4_FAILED(result)) goto fail;

    for (;;) {
        AP4_EditedSampleReader::Packet packet;
        result = reader->ReadNext(packet);
        if (result == AP4_ERROR_EOS) break;
        if (AP4_FAILED(result)) goto fail;
        ++packet_count;

        unsigned char record[56];
        PutU32(record + 0,  packet.kind == AP4_EditedSampleReader::Packet::GAP);
        PutU32(record + 4,  packet.edit_index);
        PutU32(record + 8,  packet.source_sample_index);
        PutU64(record + 12, packet.dts);
        PutS64(record + 20, packet.cts);
        PutU32(record + 28, packet.duration);
        PutU32(record + 32, packet.description_index);
        PutU32(record + 36, packet.sync ? 1 : 0);
        PutU64(record + 40, packet.movie_begin);
        PutU64(record + 48, packet.movie_duration);
        // payload length is appended immediately before the payload bytes
        result = output->Write(record, sizeof(record));
        if (AP4_FAILED(result)) goto fail;
        AP4_UI32 payload_size = packet.payload.GetDataSize();
        unsigned char size_bytes[4];
        PutU32(size_bytes, payload_size);
        result = output->Write(size_bytes, 4);
        if (AP4_FAILED(result)) goto fail;
        if (payload_size) {
            result = output->Write(packet.payload.GetData(), payload_size);
            if (AP4_FAILED(result)) goto fail;
            media_bytes += payload_size;
        }
    }

    // patch the packet count
    result = output->Seek(20);
    if (AP4_FAILED(result)) goto fail;
    PutU32(header, packet_count);
    result = output->Write(header, 4);
    if (AP4_FAILED(result)) goto fail;
    result = output->Flush();
    if (AP4_FAILED(result)) goto fail;

    std::printf("EditedPreview: timescale=%llu required_spool=%llu "
                "packets=%u media_bytes=%llu seek_attempts=%u\n",
                (unsigned long long)reader->GetTimeScale(),
                (unsigned long long)reader->GetRequiredSpoolBytes(),
                packet_count,
                (unsigned long long)media_bytes,
                source->GetSeekAttempts());

    output->Release();
    delete reader;
    scratch->Release();
    source->Release();
    return 0;

fail:
    std::fprintf(stderr, "read/export failed: %d\n", result);
    output->Release();
    delete reader;
    scratch->Release();
    source->Release();
    return 1;
}
