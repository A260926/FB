// Copyright 2015-2026 The NATS Authors
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
// http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

#ifndef PARSER_H_
#define PARSER_H_

#include <stdint.h>

//#include "natsp.h"
#include "status.h"
#include "buf.h"

typedef enum
{
    OP_START = 0,
    OP_PLUS,
    OP_PLUS_O,
    OP_PLUS_OK,
    OP_MINUS,
    OP_MINUS_E,
    OP_MINUS_ER,
    OP_MINUS_ERR,
    OP_MINUS_ERR_SPC,
    MINUS_ERR_ARG,
    OP_M,
    OP_MS,
    OP_MSG,
    OP_MSG_SPC,
    MSG_ARG,
    MSG_PAYLOAD,
    MSG_END,
    OP_H,
    OP_P,
    OP_PI,
    OP_PIN,
    OP_PING,
    OP_PO,
    OP_PON,
    OP_PONG,
    OP_I,
    OP_IN,
    OP_INF,
    OP_INFO,
    OP_INFO_SPC,
    INFO_ARG

} natsOp;

typedef struct __natsMsgArg
{
    natsBuffer  subjectRec;
    natsBuffer  *subject;
    natsBuffer  replyRec;
    natsBuffer  *reply;
    int64_t     sid;
    int         hdr;
    int         size;

} natsMsgArg;

// Maximum size, in bytes, of a MSG/HMSG payload (header included). Frames
// declaring a larger size are rejected as protocol errors instead of being
// buffered, which both bounds the parser memory and prevents malformed frames
// from desynchronizing the stream.
#define MAX_MSG_PAYLOAD_SIZE    (64 * 1024 * 1024)

// The parser accumulates partial control lines (INFO/-ERR/MSG arguments) and
// split message payloads in a single growable byte buffer. It starts with a
// small inline back-end so that ordinary traffic performs no heap allocation
// at all; a control line larger than the back-end (for instance a huge INFO)
// causes at most a handful of geometrically growing allocations per frame.
#define PARSER_SCRATCH_SIZE     (4096)

typedef struct __natsParser
{
    natsOp      state;
    int         afterSpace;
    // Index, in the current read buffer, where the argument of the current
    // control line (MSG/-ERR/INFO) starts.
    int         lineStart;
    int         drop;
    int         hdr;
    natsMsgArg  ma;
    natsBuffer  argBufRec;
    natsBuffer  *argBuf;
    // Subject/reply location inside argBuf, kept as offsets so that the
    // views stay valid after the accumulation buffer is grown.
    int         subjOff;
    int         subjLen;
    int         replyOff;
    int         replyLen;
    // Offset, inside argBuf, at which the current message payload starts.
    int         payloadOff;
    char        scratch[PARSER_SCRATCH_SIZE];

} natsParser;

// This is defined in natsp.h, natsp.h includes us. Alternatively, we can move
// all the parser defines in natsp.h
struct __natsConnection;

natsStatus
natsParser_Create(natsParser **newParser);

natsStatus
natsParser_Parse(struct __natsConnection *nc, char *buf, int bufLen);

void
natsParser_Destroy(natsParser *parser);

#endif /* PARSER_H_ */
