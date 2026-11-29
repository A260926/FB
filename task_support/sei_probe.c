#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "h264_stream.h"
#include "h264_sei.h"

int main(void)
{
    h264_stream_t *reader = h264_new();
    assert(reader);
    uint8_t nal[] = {6, 200, 4, 0x13, 0x00, 0x00, 0x03, 0x02, 201, 1, 0x69, 0x80};
    uint8_t expected1[] = {0x13, 0x00, 0x00, 0x02};
    assert(read_nal_unit(reader, nal, sizeof(nal)) > 0);
    assert(reader->num_seis == 2);
    assert(reader->seis[0]->payloadType == 200 && reader->seis[0]->payloadSize == 4);
    assert(reader->seis[1]->payloadType == 201 && reader->seis[1]->payloadSize == 1);
    assert(!memcmp(reader->seis[0]->data, expected1, sizeof(expected1)));
    assert(reader->seis[1]->data[0] == 0x69);
    uint8_t output[64] = {0};
    int written = write_nal_unit(reader, output, sizeof(output));
    assert(written == sizeof(nal) + 1);
    assert(output[0] == 0);
    assert(!memcmp(output+1, nal, sizeof(nal)));
    printf("H264_SEI_BASELINE messages=%d bytes=%d unknown_escape_roundtrip=yes\n", reader->num_seis, written);
    h264_free(reader);
}
