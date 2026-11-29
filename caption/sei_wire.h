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
#ifndef LIBCAPTION_SEI_WIRE_H
#define LIBCAPTION_SEI_WIRE_H
#ifdef __cplusplus
extern "C" {
#endif

#include "mpeg.h"
#include <stddef.h>
#include <stdint.h>

/*
 * Decode a complete H.264 SEI NAL (including the 0x06 NAL header byte and the
 * rbsp_trailing_bits stop byte) into an independent chain of sei_message_t.
 *
 * `out` must already have been passed to sei_init() and must be empty (head and
 * tail both NULL).  On success the chain receives a timestamp of 0.  On failure
 * the function returns -1 and `out` is left empty.
 */
int caption_sei_decode(sei_t *out, const uint8_t *nal, size_t size);

/*
 * Encode a chain of sei_message_t into an independent H.264 SEI NAL buffer.
 * The returned buffer starts with the 0x06 NAL header byte and ends with the
 * rbsp stop byte, and is owned by the caller (free() it).  An empty chain
 * encodes to the two bytes 06 80.
 *
 * On failure the function returns -1 and sets *out to NULL and *size to 0.
 */
int caption_sei_encode(const sei_t *in, uint8_t **out, size_t *size);

#ifdef __cplusplus
}
#endif
#endif
