/*****************************************************************
|
|   edited_preview_verify
|
|   Independent verifier for EditedPreview output. Reopens the input
|   MP4, rebuilds an AP4_EditedSampleReader over a forward-only view
|   of the mdat payload, and checks the complete packet sequence in
|   the produced .bin file byte for byte.
|
|   Usage: edited_preview_verify <input.mp4> <preview.bin>
|
*****************************************************************/

#include "Ap4.h"
#include "Ap4EditedSampleReader.h"
#include "Ap4FileByteStream.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

/*----------------------------------------------------------------------
|   ForwardOnlyStream
+---------------------------------------------------------------------*/
class ForwardOnlyStream : public AP4_ByteStream {
public:
    ForwardOnlyStream(AP4_ByteStream& delegate) :
        m_Delegate(&delegate), m_ReferenceCount(1), m_Seeks(0) {
        m_Delegate->AddReference();
    }
    AP4_Result ReadPartial(void* b, AP4_Size n, AP4_Size& got) {
        return m_Delegate->ReadPartial(b, n, got);
    }
    AP4_Result WritePartial(const void*, AP4_Size, AP4_Size& w) {
        w = 0; return AP4_ERROR_NOT_SUPPORTED;
    }
    AP4_Result Seek(AP4_Position) { ++m_Seeks; return AP4_ERROR_NOT_SUPPORTED; }
    AP4_Result Tell(AP4_Position& p) { return m_Delegate->Tell(p); }
    AP4_Result GetSize(AP4_LargeSize& s) { return m_Delegate->GetSize(s); }
    unsigned int Seeks() const { return m_Seeks; }
    void AddReference() { ++m_ReferenceCount; }
    void Release() {
        if (--m_ReferenceCount == 0) { m_Delegate->Release(); delete this; }
    }
private:
    ~ForwardOnlyStream() {}
    AP4_ByteStream* m_Delegate;
    AP4_Cardinal    m_ReferenceCount;
    unsigned int    m_Seeks;
};

/*----------------------------------------------------------------------
|   little-endian-free big-endian readers
+---------------------------------------------------------------------*/
static bool ReadU32(std::FILE* f, AP4_UI32& v) {
    unsigned char b[4];
    if (std::fread(b, 1, 4, f) != 4) return false;
    v = ((AP4_UI32)b[0] << 24) | ((AP4_UI32)b[1] << 16) |
        ((AP4_UI32)b[2] << 8)  | (AP4_UI32)b[3];
    return true;
}
static bool ReadU64(std::FILE* f, AP4_UI64& v) {
    unsigned char b[8];
    if (std::fread(b, 1, 8, f) != 8) return false;
    v = 0;
    for (int i = 0; i < 8; i++) v = (v << 8) | b[i];
    return true;
}

/*----------------------------------------------------------------------
|   locate the unique mdat payload in a seekable file stream
+---------------------------------------------------------------------*/
static AP4_Result
LocateMdatPayload(AP4_ByteStream& stream, AP4_Position& origin)
{
    AP4_LargeSize file_size = 0;
    AP4_Result result = stream.GetSize(file_size);
    if (AP4_FAILED(result)) return result;
    result = stream.Seek(0);
    if (AP4_FAILED(result)) return result;

    AP4_Position cursor = 0;
    AP4_Cardinal mdat_count = 0;
    while (cursor < file_size) {
        AP4_UI32 size32 = 0, type = 0;
        if (AP4_FAILED(stream.ReadUI32(size32))) return AP4_ERROR_INVALID_FORMAT;
        if (AP4_FAILED(stream.ReadUI32(type)))  return AP4_ERROR_INVALID_FORMAT;
        AP4_UI64 atom_size = size32;
        AP4_UI32 header = AP4_ATOM_HEADER_SIZE;
        if (size32 == 1) {
            AP4_UI64 size64 = 0;
            if (AP4_FAILED(stream.ReadUI64(size64))) return AP4_ERROR_INVALID_FORMAT;
            atom_size = size64;
            header = AP4_ATOM_HEADER_SIZE_64;
        } else if (size32 == 0) {
            atom_size = file_size - cursor;
        }
        if (atom_size < header || cursor + atom_size > file_size) {
            return AP4_ERROR_INVALID_FORMAT;
        }
        if (type == AP4_ATOM_TYPE_MDAT) {
            origin = cursor + header;
            ++mdat_count;
        }
        cursor = (AP4_Position)(cursor + atom_size);
        if (AP4_FAILED(stream.Seek(cursor))) return AP4_ERROR_INVALID_FORMAT;
    }
    return mdat_count == 1 ? AP4_SUCCESS : AP4_ERROR_INVALID_FORMAT;
}

/*----------------------------------------------------------------------
|   main
+---------------------------------------------------------------------*/
int
main(int argc, char** argv)
{
    if (argc != 3) {
        std::fprintf(stderr,
            "usage: %s <input.mp4> <preview.bin>\n", argv[0]);
        return 2;
    }

    std::FILE* bin = std::fopen(argv[2], "rb");
    if (bin == NULL) {
        std::fprintf(stderr, "cannot open %s\n", argv[2]);
        return 2;
    }

    // ---- file header -------------------------------------------------
    char magic[4];
    if (std::fread(magic, 1, 4, bin) != 4 ||
        std::memcmp(magic, "EPB1", 4) != 0) {
        std::fprintf(stderr, "bad magic\n");
        std::fclose(bin);
        return 1;
    }
    AP4_UI64 bin_timescale = 0, bin_required = 0;
    AP4_UI32 bin_packets = 0, bin_reserved = 0;
    if (!ReadU64(bin, bin_timescale) || !ReadU64(bin, bin_required) ||
        !ReadU32(bin, bin_packets) || !ReadU32(bin, bin_reserved) ||
        bin_packets == 0) {
        std::fprintf(stderr, "bad header\n");
        std::fclose(bin);
        return 1;
    }

    // ---- reopen the input and rebuild the reader ---------------------
    AP4_ByteStream* input = NULL;
    AP4_Result result = AP4_FileByteStream::Create(
        argv[1], AP4_FileByteStream::STREAM_MODE_READ, input);
    if (AP4_FAILED(result)) {
        std::fprintf(stderr, "cannot open input: %d\n", result);
        std::fclose(bin);
        return 1;
    }
    AP4_File file(*input);
    AP4_Movie* movie = file.GetMovie();
    AP4_Track* track = movie ? movie->GetTrack(AP4_Track::TYPE_VIDEO, 0) : NULL;
    if (track == NULL) {
        std::fprintf(stderr, "no video track\n");
        input->Release();
        std::fclose(bin);
        return 1;
    }
    AP4_Position mdat_origin = 0;
    if (AP4_FAILED(LocateMdatPayload(*input, mdat_origin))) {
        std::fprintf(stderr, "mdat lookup failed\n");
        input->Release();
        std::fclose(bin);
        return 1;
    }
    input->Seek(mdat_origin);
    ForwardOnlyStream* source = new ForwardOnlyStream(*input);
    input->Release();

    // an in-memory scratch sized exactly at the recorded planned peak
    AP4_MemoryByteStream* scratch = new AP4_MemoryByteStream();
    AP4_EditedSampleReader* reader = NULL;
    result = AP4_EditedSampleReader::Create(*track, *source, *scratch,
                                            bin_required, reader);
    if (AP4_FAILED(result) || reader == NULL) {
        std::fprintf(stderr, "reader create failed: %d\n", result);
        scratch->Release();
        source->Release();
        std::fclose(bin);
        return 1;
    }

    int status = 0;
    if (reader->GetTimeScale() != bin_timescale) {
        std::fprintf(stderr, "time scale mismatch\n"); status = 1;
    }
    if (reader->GetRequiredSpoolBytes() != bin_required) {
        std::fprintf(stderr, "required spool mismatch\n"); status = 1;
    }

    AP4_UI32 compared = 0;
    std::vector<AP4_UI08> payload;
    while (status == 0) {
        AP4_EditedSampleReader::Packet packet;
        result = reader->ReadNext(packet);
        if (result == AP4_ERROR_EOS) break;
        if (AP4_FAILED(result)) {
            std::fprintf(stderr, "reader error: %d\n", result);
            status = 1; break;
        }
        if (compared >= bin_packets) {
            std::fprintf(stderr, "more packets than header claims\n");
            status = 1; break;
        }

        unsigned char record[56];
        if (std::fread(record, 1, sizeof(record), bin) != sizeof(record)) {
            std::fprintf(stderr, "truncated record %u\n", compared);
            status = 1; break;
        }
        #define F32(off) (((AP4_UI32)record[off]<<24)|((AP4_UI32)record[off+1]<<16) \
                        |((AP4_UI32)record[off+2]<<8)|(AP4_UI32)record[off+3])
        #define F64(off) ( (AP4_UI64)F32(off) << 32 | F32(off+4) )
        AP4_UI32 is_gap      = F32(0);
        AP4_UI32 edit        = F32(4);
        AP4_UI32 idx         = F32(8);
        AP4_UI64 dts         = F64(12);
        AP4_SI64 cts         = (AP4_SI64)F64(20);
        AP4_UI32 duration    = F32(28);
        AP4_UI32 desc        = F32(32);
        AP4_UI32 is_sync     = F32(36);
        AP4_UI64 mb          = F64(40);
        AP4_UI64 md          = F64(48);
        #undef F32
        #undef F64
        AP4_UI32 payload_size = 0;
        if (!ReadU32(bin, payload_size)) {
            std::fprintf(stderr, "missing payload size\n"); status = 1; break;
        }

        if ((AP4_UI32)(packet.kind ==
                AP4_EditedSampleReader::Packet::GAP) != is_gap ||
            packet.edit_index != edit ||
            packet.source_sample_index != idx ||
            packet.dts != dts ||
            packet.cts != cts ||
            packet.duration != duration ||
            packet.description_index != desc ||
            (AP4_UI32)(packet.sync ? 1 : 0) != is_sync ||
            packet.movie_begin != mb ||
            packet.movie_duration != md ||
            packet.payload.GetDataSize() != payload_size) {
            std::fprintf(stderr, "field mismatch at packet %u\n", compared);
            status = 1; break;
        }

        payload.resize(payload_size);
        if (payload_size &&
            std::fread(payload.data(), 1, payload_size, bin) != payload_size) {
            std::fprintf(stderr, "truncated payload %u\n", compared);
            status = 1; break;
        }
        if (payload_size &&
            std::memcmp(packet.payload.GetData(), payload.data(),
                        payload_size) != 0) {
            std::fprintf(stderr, "payload mismatch at packet %u\n", compared);
            status = 1; break;
        }
        ++compared;
    }

    if (status == 0 && compared != bin_packets) {
        std::fprintf(stderr, "packet count mismatch: %u vs %u\n",
                     compared, bin_packets);
        status = 1;
    }
    if (status == 0 && source->Seeks() != 0) {
        std::fprintf(stderr, "source seek was attempted\n");
        status = 1;
    }
    // no trailing bytes
    if (status == 0) {
        int extra = std::fgetc(bin);
        if (extra != EOF) {
            std::fprintf(stderr, "trailing bytes after packet stream\n");
            status = 1;
        }
    }

    std::fclose(bin);
    delete reader;
    scratch->Release();
    source->Release();

    if (status == 0) {
        std::printf("preview_verify: OK packets=%u timescale=%llu "
                    "required_spool=%llu\n",
                    compared,
                    (unsigned long long)bin_timescale,
                    (unsigned long long)bin_required);
    }
    return status;
}
