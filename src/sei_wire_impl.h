/**********************************************************************************************/
/* The MIT License                                                                            */
/*                                                                                            */
/* Copyright 2016-2017 Twitch Interactive, Inc. or its affiliates. All Rights Reserved.       */
/*                                                                                            */
/* Permission is hereby granted, free of charge, to any person obtaining a copy               */
/* of this software and associated documentation files (the "Software"), to deal              */
/* in the Software without restriction, including without limitation the rights               */
/* to use, copy, modify, merge, publish, distribute, sublicense, and/or sell                  */
/* copies of the Software, and to permit persons to whom the Software is                      */
/* furnished to do so, subject to the following conditions:                                   */
/*                                                                                            */
/* The above copyright notice and this permission notice shall be included in                 */
/* all copies or substantial portions of the Software.                                        */
/*                                                                                            */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR                 */
/* IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,                   */
/* FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE                */
/* AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER                     */
/* LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,              */
/* OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN                  */
/* THE SOFTWARE.                                                                              */
/**********************************************************************************************/
/*
 * Internal SEI wire implementation, shared by mpeg.c (sei_parse/sei_render),
 * sei_wire.c (caption_sei_decode/encode) and flv_splitter.c (message chain
 * construction).  There is exactly one copy of the RBSP escape rules and the
 * message wire format; it lives here and is compiled into each consumer.
 */
#ifndef LIBCAPTION_SEI_WIRE_IMPL_H
#define LIBCAPTION_SEI_WIRE_IMPL_H

#include "mpeg.h"
#include <stdlib.h>
#include <string.h>

////////////////////////////////////////////////////////////////////////////////
// Message chain primitives

static inline void sei_chain_push(sei_message_t** head, sei_message_t** tail, int type, const uint8_t* data, size_t size)
{
    sei_message_t* msg = (sei_message_t*)calloc(1, sizeof(*msg) + size);
    if (!msg) {
        return;
    }
    msg->next = NULL;
    msg->type = (sei_msgtype_t)type;
    msg->size = size;
    if (data && size) {
        memcpy(sei_message_data(msg), data, size);
    }
    if (!*head) {
        *head = msg;
    } else {
        (*tail)->next = msg;
    }
    *tail = msg;
}

static inline int sei_chain_push_checked(sei_message_t** head, sei_message_t** tail, int type, const uint8_t* data, size_t size)
{
    sei_message_t* msg = (sei_message_t*)calloc(1, sizeof(*msg) + size);
    if (!msg) {
        return -1;
    }
    msg->next = NULL;
    msg->type = (sei_msgtype_t)type;
    msg->size = size;
    if (data && size) {
        memcpy(sei_message_data(msg), data, size);
    }
    if (!*head) {
        *head = msg;
    } else {
        (*tail)->next = msg;
    }
    *tail = msg;
    return 0;
}

static inline void sei_chain_remove(sei_message_t** head, sei_message_t** tail, sei_message_t* prev, sei_message_t* msg)
{
    if (!msg) {
        return;
    }
    if (prev) {
        prev->next = msg->next;
    } else {
        *head = msg->next;
    }
    if (*tail == msg) {
        *tail = prev;
    }
    free(msg);
}

static inline void sei_chain_clear(sei_message_t** head)
{
    while (*head) {
        sei_message_t* next = (*head)->next;
        free(*head);
        *head = next;
    }
}

////////////////////////////////////////////////////////////////////////////////
// RBSP emulation prevention

static inline int sei_rbsp_unescape(const uint8_t* src, size_t size, uint8_t** out, size_t* out_size)
{
    size_t i, written = 0;
    uint8_t* dst;

    if (!src && size) {
        return -1;
    }

    dst = (uint8_t*)malloc(size ? size : 1);
    if (!dst) {
        return -1;
    }

    for (i = 0; i < size; ++i) {
        if (i + 2 < size && 0 == src[i] && 0 == src[i + 1] && 3 == src[i + 2]) {
            dst[written++] = 0;
            dst[written++] = 0;
            i += 2; // skip the 0x03
        } else {
            dst[written++] = src[i];
        }
    }

    *out = dst;
    *out_size = written;
    return 0;
}

// A 0x03 is only an emulation prevention byte inside a run of two 0x00 bytes.
// The zero run counter spans message headers and neighbouring payloads.
static inline size_t sei_rbsp_count_escaped(const uint8_t* src, size_t size)
{
    size_t i, total = size;
    int zeros = 0;
    for (i = 0; i < size; ++i) {
        uint8_t v = src[i];
        if (zeros >= 2 && v <= 3) {
            ++total;
            zeros = 0;
        }
        zeros = (0 == v) ? (zeros + 1) : 0;
    }
    return total;
}

static inline size_t sei_rbsp_escape(const uint8_t* src, size_t size, uint8_t* dst)
{
    size_t i, written = 0;
    int zeros = 0;
    for (i = 0; i < size; ++i) {
        uint8_t v = src[i];
        if (zeros >= 2 && v <= 3) {
            dst[written++] = 3;
            zeros = 0;
        }
        dst[written++] = v;
        zeros = (0 == v) ? (zeros + 1) : 0;
    }
    return written;
}

////////////////////////////////////////////////////////////////////////////////
// SEI decode (complete NAL including 0x06 header)

static inline int sei_wire_decode(sei_t* out, const uint8_t* nal, size_t size)
{
    uint8_t* rbsp = NULL;
    size_t rbsp_size = 0, pos = 0;
    sei_message_t *head = NULL, *tail = NULL;

    if (!out || !nal || size < 2 || H264_SEI_PACKET != nal[0]) {
        return -1;
    }

    if (sei_rbsp_unescape(nal + 1, size - 1, &rbsp, &rbsp_size) < 0) {
        return -1;
    }

    while (pos < rbsp_size) {
        size_t payload_type = 0, payload_size = 0;

        // A stop byte (possibly followed by trailing zero alignment bits)
        // ends the message list.  Tolerate sources that omit it.
        if (0x80 == rbsp[pos]) {
            break;
        }

        while (pos < rbsp_size && 0xFF == rbsp[pos]) {
            payload_type += 255;
            ++pos;
        }
        if (pos >= rbsp_size) {
            break;
        }
        payload_type += rbsp[pos++];

        while (pos < rbsp_size && 0xFF == rbsp[pos]) {
            payload_size += 255;
            ++pos;
        }
        if (pos >= rbsp_size) {
            goto fail;
        }
        payload_size += rbsp[pos++];

        if (payload_size > rbsp_size - pos) {
            goto fail;
        }

        if (sei_chain_push_checked(&head, &tail, (int)payload_type, &rbsp[pos], payload_size) < 0) {
            goto fail;
        }
        pos += payload_size;
    }

    free(rbsp);
    out->head = head;
    out->tail = tail;
    out->timestamp = 0;
    return 0;

fail:
    free(rbsp);
    sei_chain_clear(&head);
    return -1;
}

////////////////////////////////////////////////////////////////////////////////
// SEI encode

static inline int sei_wire_encode(const sei_t* in, uint8_t** out, size_t* size)
{
    sei_message_t* msg;
    uint8_t *raw = NULL, *result = NULL;
    size_t raw_cap = 2, raw_size = 0, total, pos = 0;

    if (out) {
        *out = NULL;
    }
    if (size) {
        *size = 0;
    }
    if (!out || !size || !in) {
        return -1;
    }

    raw_cap = 2;
    for (msg = in->head; msg; msg = msg->next) {
        raw_cap += 1 + ((size_t)msg->type / 255) + 1 + (msg->size / 255) + msg->size;
    }

    raw = (uint8_t*)malloc(raw_cap);
    if (!raw) {
        return -1;
    }

    raw[pos++] = H264_SEI_PACKET;

    for (msg = in->head; msg; msg = msg->next) {
        size_t payload_type = (size_t)msg->type;
        size_t payload_size = msg->size;

        while (payload_type >= 255) {
            raw[pos++] = 0xFF;
            payload_type -= 255;
        }
        raw[pos++] = (uint8_t)payload_type;

        while (payload_size >= 255) {
            raw[pos++] = 0xFF;
            payload_size -= 255;
        }
        raw[pos++] = (uint8_t)payload_size;

        if (msg->size) {
            memcpy(&raw[pos], sei_message_data(msg), msg->size);
            pos += msg->size;
        }
    }

    raw[pos++] = 0x80;
    raw_size = pos;

    total = 1 + sei_rbsp_count_escaped(raw + 1, raw_size - 1);
    result = (uint8_t*)malloc(total);
    if (!result) {
        free(raw);
        return -1;
    }

    result[0] = H264_SEI_PACKET;
    pos = 1 + sei_rbsp_escape(raw + 1, raw_size - 1, result + 1);
    free(raw);

    *out = result;
    *size = pos;
    return 0;
}

#endif
