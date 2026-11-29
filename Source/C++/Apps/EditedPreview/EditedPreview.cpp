/*****************************************************************
|
|    AP4 - Edited Preview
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
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "Ap4.h"

/*----------------------------------------------------------------------
|   constants
+---------------------------------------------------------------------*/
#define BANNER "Edited Preview - Version 1.0\n"\
               "(Bento4 Version " AP4_VERSION_STRING ")\n"\
               "(c) 2002-2008 Axiomatic Systems, LLC"

/*----------------------------------------------------------------------
|   PrintUsageAndExit
+---------------------------------------------------------------------*/
static void
PrintUsageAndExit()
{
    fprintf(stderr,
            BANNER
            "\n\nusage: editedpreview <input.mp4> <scratch-file> <output.bin> <capacity>\n"
            "\n"
            "Reads the first video track of <input.mp4> through the edited sample\n"
            "reader and writes every MEDIA packet payload to <output.bin>.\n");
    exit(1);
}

/*----------------------------------------------------------------------
|   little endian writers
+---------------------------------------------------------------------*/
static void
WriteU32(FILE* file, AP4_UI32 value)
{
    unsigned char bytes[4];
    bytes[0] = (unsigned char)((value >> 24) & 0xFF);
    bytes[1] = (unsigned char)((value >> 16) & 0xFF);
    bytes[2] = (unsigned char)((value >>  8) & 0xFF);
    bytes[3] = (unsigned char)((value      ) & 0xFF);
    fwrite(bytes, 1, 4, file);
}

static void
WriteU64(FILE* file, AP4_UI64 value)
{
    WriteU32(file, (AP4_UI32)(value >> 32));
    WriteU32(file, (AP4_UI32)(value      ));
}

/*----------------------------------------------------------------------
|   PositionAtFirstMdatPayload
|
|   Walk the top-level atoms using forward reads only, and leave `stream`
|   positioned at the first payload byte of the first mdat atom.
+---------------------------------------------------------------------*/
static AP4_Result
PositionAtFirstMdatPayload(AP4_ByteStream& stream)
{
    AP4_Result result = stream.Seek(0);
    if (AP4_FAILED(result)) return result;

    for (unsigned int i=0; i<4096; i++) {
        AP4_UI32 size = 0;
        AP4_UI32 type = 0;
        result = stream.ReadUI32(size);
        if (AP4_FAILED(result)) return result;
        result = stream.ReadUI32(type);
        if (AP4_FAILED(result)) return result;

        AP4_UI64 payload_size;
        if (size == 1) {
            AP4_UI64 large = 0;
            result = stream.ReadUI64(large);
            if (AP4_FAILED(result)) return result;
            if (large < 16) return AP4_ERROR_INVALID_FORMAT;
            payload_size = large-16;
        } else if (size == 0) {
            AP4_LargeSize stream_size = 0;
            result = stream.GetSize(stream_size);
            if (AP4_FAILED(result)) return result;
            AP4_Position position = 0;
            result = stream.Tell(position);
            if (AP4_FAILED(result)) return result;
            if ((AP4_UI64)position > (AP4_UI64)stream_size) return AP4_ERROR_INVALID_FORMAT;
            payload_size = (AP4_UI64)stream_size-position;
        } else {
            if (size < 8) return AP4_ERROR_INVALID_FORMAT;
            payload_size = size-8;
        }

        if (type == AP4_ATOM_TYPE_MDAT) return AP4_SUCCESS;

        // skip the payload of the atoms before the mdat
        unsigned char buffer[4096];
        while (payload_size) {
            AP4_Size chunk = payload_size > sizeof(buffer) ?
                             (AP4_Size)sizeof(buffer) :
                             (AP4_Size)payload_size;
            result = stream.Read(buffer, chunk);
            if (AP4_FAILED(result)) return result;
            payload_size -= chunk;
        }
    }

    return AP4_ERROR_INVALID_FORMAT;
}

/*----------------------------------------------------------------------
|   main
+---------------------------------------------------------------------*/
int
main(int argc, char** argv)
{
    if (argc != 5) PrintUsageAndExit();

    const char* input_name   = argv[1];
    const char* scratch_name = argv[2];
    const char* output_name  = argv[3];

    char* end = NULL;
    unsigned long long capacity = strtoull(argv[4], &end, 10);
    if (end == argv[4] || (end && *end != '\0')) PrintUsageAndExit();

    // the caller owns the input stream
    AP4_ByteStream* input = NULL;
    AP4_Result result = AP4_FileByteStream::Create(
        input_name, AP4_FileByteStream::STREAM_MODE_READ, input);
    if (AP4_FAILED(result)) {
        fprintf(stderr, "ERROR: cannot open input (%s)\n", AP4_ResultText(result));
        return 1;
    }

    // parse the moov atom
    AP4_File* file = new AP4_File(*input, true);
    AP4_Movie* movie = file->GetMovie();
    if (movie == NULL) {
        fprintf(stderr, "ERROR: no movie found\n");
        delete file;
        input->Release();
        return 1;
    }
    AP4_Track* track = movie->GetTrack(AP4_Track::TYPE_VIDEO);
    if (track == NULL) {
        fprintf(stderr, "ERROR: no video track found\n");
        delete file;
        input->Release();
        return 1;
    }

    // the scratch stream must exist and be seekable/readable/writable
    AP4_ByteStream* scratch = NULL;
    result = AP4_FileByteStream::Create(
        scratch_name, AP4_FileByteStream::STREAM_MODE_WRITE, scratch);
    if (AP4_FAILED(result)) {
        fprintf(stderr, "ERROR: cannot open scratch (%s)\n", AP4_ResultText(result));
        delete file;
        input->Release();
        return 1;
    }

    // position the source at the first mdat payload byte
    result = PositionAtFirstMdatPayload(*input);
    if (AP4_FAILED(result)) {
        fprintf(stderr, "ERROR: cannot locate the media data (%s)\n", AP4_ResultText(result));
        scratch->Release();
        delete file;
        input->Release();
        return 1;
    }

    // create the reader
    AP4_EditedSampleReader* reader = NULL;
    result = AP4_EditedSampleReader::Create(*track,
                                            *input,
                                            *scratch,
                                            capacity,
                                            reader);
    if (AP4_FAILED(result) || reader == NULL) {
        fprintf(stderr, "ERROR: cannot create reader (%s)\n", AP4_ResultText(result));
        scratch->Release();
        delete file;
        input->Release();
        return 1;
    }

    // export the MEDIA payloads
    FILE* output = fopen(output_name, "wb");
    if (output == NULL) {
        fprintf(stderr, "ERROR: cannot open output\n");
        delete reader;
        scratch->Release();
        delete file;
        input->Release();
        return 1;
    }

    AP4_EditedSampleReader::Packet packet;
    AP4_UI64 packet_count = 0;
    while (true) {
        result = reader->ReadNext(packet);
        if (result == AP4_ERROR_EOS) break;
        if (AP4_FAILED(result)) {
            fprintf(stderr, "ERROR: read failed (%s)\n", AP4_ResultText(result));
            fclose(output);
            delete reader;
            scratch->Release();
            delete file;
            input->Release();
            return 1;
        }
        if (packet.kind != AP4_EditedSampleReader::MEDIA) continue;

        WriteU64(output, (AP4_UI64)packet.source_sample_index);
        WriteU64(output, packet.dts);
        WriteU64(output, (AP4_UI64)packet.cts);
        WriteU32(output, packet.duration);
        WriteU64(output, packet.movie_begin);
        WriteU64(output, packet.movie_duration);
        WriteU32(output, packet.payload.GetDataSize());
        if (packet.payload.GetDataSize()) {
            fwrite(packet.payload.GetData(), 1, packet.payload.GetDataSize(), output);
        }
        ++packet_count;
    }
    fclose(output);

    fprintf(stderr, "WROTE %llu MEDIA packets, peak spool = %llu\n",
            (unsigned long long)packet_count,
            (unsigned long long)reader->GetRequiredSpoolBytes());

    delete reader;
    scratch->Release();
    delete file;
    input->Release();
    return 0;
}
