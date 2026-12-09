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

#include <string.h>
#include <stdio.h>

#include "natsp.h"
#include "conn.h"
#include "util.h"
#include "mem.h"

struct slice
{
    char    *start;
    int     len;
};

static natsStatus
_processMsgArgs(natsConnection *nc, char *buf, int bufLen)
{
    natsStatus      s       = NATS_OK;
    int             start   = -1;
    int             index   = 0;
    int             i;
    char            b;
    struct slice    slices[5];
    char            errTxt[256];
    int             indexLimit = 3;
    int             minArgs    = 3;
    int             maxArgs    = 4;
    bool            hasHeaders = (nc->ps->hdr >= 0 ? true : false);
    int64_t         sid        = -1;
    int64_t         hdrSize    = -1;
    int64_t         msgSize    = -1;

    errTxt[0] = '\0';

    // If headers, the content should be:
    // <subject> <sid> [reply] <hdr size> <overall size>
    // otherwise:
    // <subject> <sid> [reply] <overall size>
    if (hasHeaders)
    {
        indexLimit = 4;
        minArgs    = 4;
        maxArgs    = 5;
    }

    for (i = 0; i < bufLen; i++)
    {
        b = buf[i];

        if (((b == ' ') || (b == '\t') || (b == '\r') || (b == '\n')))
        {
            if (start >=0)
            {
                if (index > indexLimit)
                {
                    s = NATS_PROTOCOL_ERROR;
                    break;
                }
                slices[index].start = buf + start;
                slices[index].len   = i - start;
                index++;
                start = -1;
            }
        }
        else if (start < 0)
        {
            start = i;
        }
    }
    if ((s == NATS_OK) && (start >= 0))
    {
        if (index > indexLimit)
        {
            s = NATS_PROTOCOL_ERROR;
        }
        else
        {
            slices[index].start = buf + start;
            slices[index].len   = i - start;
            index++;
        }
    }
    if ((s == NATS_OK) && ((index == minArgs) || (index == maxArgs)))
    {
        int maSizeIndex  = index-1; // position of size is always last.
        int hdrSizeIndex = index-2; // position of hdr size is always before last.

        s = natsBuf_InitWithBackend(&(nc->ps->ma.subjectRec),
                                    slices[0].start,
                                    slices[0].len,
                                    slices[0].len);
        if (s == NATS_OK)
        {
            nc->ps->ma.subject = &(nc->ps->ma.subjectRec);

            sid = nats_ParseInt64(slices[1].start, slices[1].len);

            if (index == minArgs)
            {
                nc->ps->ma.reply = NULL;
            }
            else
            {
                s = natsBuf_InitWithBackend(&(nc->ps->ma.replyRec),
                                            slices[2].start,
                                            slices[2].len,
                                            slices[2].len);
                if (s == NATS_OK)
                    nc->ps->ma.reply = &(nc->ps->ma.replyRec);
            }
        }
        if (s == NATS_OK)
        {
            if (hasHeaders)
                hdrSize = nats_ParseInt64(slices[hdrSizeIndex].start,
                                          slices[hdrSizeIndex].len);

            msgSize = nats_ParseInt64(slices[maSizeIndex].start,
                                      slices[maSizeIndex].len);
        }
    }
    else
    {
        snprintf(errTxt, sizeof(errTxt), "%s", "processMsgArgs Parse Error: wrong number of arguments");
        s = NATS_PROTOCOL_ERROR;
    }
    if ((s == NATS_OK) && (sid < 0))
    {
        snprintf(errTxt, sizeof(errTxt), "processMsgArgs Bad or Missing Sid: '%.*s'",
                 bufLen, buf);
        s = NATS_PROTOCOL_ERROR;
    }
    if ((s == NATS_OK) && ((msgSize < 0) || (msgSize > MAX_MSG_PAYLOAD_SIZE)))
    {
        snprintf(errTxt, sizeof(errTxt), "processMsgArgs Bad or Missing Size: '%.*s'",
                 bufLen, buf);
        s = NATS_PROTOCOL_ERROR;
    }
    if ((s == NATS_OK) && hasHeaders && ((hdrSize < 0) || (hdrSize > msgSize)))
    {
        snprintf(errTxt, sizeof(errTxt), "processMsgArgs Bad or Missing Header Size: '%.*s'",
                 bufLen, buf);
        s = NATS_PROTOCOL_ERROR;
    }

    if (s == NATS_OK)
    {
        nc->ps->ma.sid  = sid;
        nc->ps->ma.size = (int) msgSize;
        nc->ps->ma.hdr  = hasHeaders ? (int) hdrSize : -1;
    }

    if (s != NATS_OK)
    {
        natsConn_Lock(nc);
        snprintf(nc->errStr, sizeof(nc->errStr), "%s", errTxt);
        nc->err = s;
        natsConn_Unlock(nc);
    }

    return s;
}

// _releaseArgBuf frees any heap storage used by the line/payload accumulation
// buffer and detaches it. Between frames the parser holds no heap allocation;
// the next split frame reuses the inline scratch back-end.
static void
_releaseArgBuf(natsParser *ps)
{
    if (ps->argBuf == NULL)
        return;

    natsBuf_Destroy(ps->argBuf);
    ps->argBuf = NULL;
}

// _grow makes room for at least 'needed' bytes. Growth is geometric (x1.6),
// so the number of allocations depends on the line size, not on the number of
// reads, and the final capacity stays below 1.6x the accumulated content.
static natsStatus
_grow(natsBuffer *buf, int needed)
{
    int64_t newSize;

    if (needed <= buf->capacity)
        return NATS_OK;

    newSize = ((int64_t) buf->capacity * 8) / 5; // x1.6
    if (newSize < (int64_t) needed + 64)
        newSize = (int64_t) needed + 64;

    if (newSize >= 0x7FFFFFFF)
        return nats_setDefaultError(NATS_NO_MEMORY);

    return natsBuf_Expand(buf, (int) newSize);
}

// _append appends dataLen bytes to buf, growing geometrically when needed.
// Unlike natsBuf_Append(), this never grows on every small append.
static natsStatus
_append(natsBuffer *buf, const char *data, int dataLen)
{
    natsStatus  s;

    if (dataLen <= 0)
        return NATS_OK;

    s = _grow(buf, buf->len + dataLen);
    if (s == NATS_OK)
    {
        memcpy(buf->pos, data, dataLen);
        buf->pos += dataLen;
        buf->len += dataLen;
    }

    return s;
}

// _appendLineRun copies the bytes of the current control line available in
// 'buf', starting at '*pi', into the accumulation buffer. A trailing '\r'
// immediately before the '\n' is stripped, mirroring the one-shot parsing
// path. On return '*pi' is the index of the last byte consumed, so the outer
// loop's increment lands on the '\n' (or exhausts the buffer).
static natsStatus
_appendLineRun(natsParser *ps, char *buf, int bufLen, int *pi)
{
    natsStatus  s;
    int         i         = *pi;
    char        *nl       = memchr(buf + i, '\n', (size_t) (bufLen - i));
    int         end       = (nl == NULL ? bufLen : (int) (nl - buf));
    int         appendEnd = end;

    if ((end > i) && (buf[end-1] == '\r'))
        appendEnd--;

    s = _append(ps->argBuf, buf + i, appendEnd - i);
    if (s == NATS_OK)
        *pi = appendEnd - 1;

    return s;
}

// _recordViews stores the subject/reply location as offsets inside argBuf so
// that the views can be rebuilt after the accumulation buffer is grown.
static void
_recordViews(natsParser *ps)
{
    char *base = natsBuf_Data(ps->argBuf);

    ps->subjOff  = (int) (natsBuf_Data(ps->ma.subject) - base);
    ps->subjLen  = natsBuf_Len(ps->ma.subject);

    if (ps->ma.reply != NULL)
    {
        ps->replyOff = (int) (natsBuf_Data(ps->ma.reply) - base);
        ps->replyLen = natsBuf_Len(ps->ma.reply);
    }
    else
    {
        ps->replyOff = 0;
        ps->replyLen = 0;
    }
}

// _syncMsgViews rebuilds the subject/reply buffer views from the recorded
// offsets. This must be called after the accumulation buffer may have grown
// and before the upper layer reads ma.subject/ma.reply.
static void
_syncMsgViews(natsParser *ps)
{
    char *base;

    if (ps->argBuf == NULL)
        return;

    base = natsBuf_Data(ps->argBuf);

    if (ps->subjLen > 0)
    {
        natsBuf_Destroy(&(ps->ma.subjectRec));
        natsBuf_InitWithBackend(&(ps->ma.subjectRec),
                                base + ps->subjOff,
                                ps->subjLen, ps->subjLen);
        ps->ma.subject = &(ps->ma.subjectRec);
    }
    else
    {
        ps->ma.subject = NULL;
    }

    if (ps->replyLen > 0)
    {
        natsBuf_Destroy(&(ps->ma.replyRec));
        natsBuf_InitWithBackend(&(ps->ma.replyRec),
                                base + ps->replyOff,
                                ps->replyLen, ps->replyLen);
        ps->ma.reply = &(ps->ma.replyRec);
    }
    else
    {
        ps->ma.reply = NULL;
    }
}

// _deliverMsg hands a complete, exactly-sized payload to the upper layer and
// moves to MSG_END, where the trailing CRLF is consumed.
static natsStatus
_deliverMsg(natsConnection *nc, char *payload, int payloadLen)
{
    natsStatus s;

    // The accumulation buffer may have been grown since the MSG arguments
    // were parsed, so rebuild the views before they are read.
    _syncMsgViews(nc->ps);

    s = natsConn_processMsg(nc, payload, payloadLen);
    if (s == NATS_OK)
    {
        natsBuf_Destroy(nc->ps->ma.subject);
        nc->ps->ma.subject = NULL;
        natsBuf_Destroy(nc->ps->ma.reply);
        nc->ps->ma.reply   = NULL;
        _releaseArgBuf(nc->ps);
        nc->ps->payloadOff = 0;
        nc->ps->state      = MSG_END;
    }

    return s;
}

// parse is the fast protocol parser engine.
natsStatus
natsParser_Parse(natsConnection *nc, char* buf, int bufLen)
{
    natsStatus  s = NATS_OK;
    int         i;
    char        b;
    bool        promoted = false;

    for (i = 0; (s == NATS_OK) && (i < bufLen); i++)
    {
        b = buf[i];

        switch (nc->ps->state)
        {
            case OP_START:
            {
                switch (b)
                {
                    case 'M':
                    case 'm':
                        nc->ps->state  = OP_M;
                        nc->ps->hdr    = -1;
                        nc->ps->ma.hdr = -1;
                        break;
                    case 'H':
                    case 'h':
                        nc->ps->state  = OP_H;
                        nc->ps->hdr    = 0;
                        nc->ps->ma.hdr = 0;
                        break;
                    case 'P':
                    case 'p':
                        nc->ps->state = OP_P;
                        break;
                    case '+':
                        nc->ps->state = OP_PLUS;
                        break;
                    case '-':
                        nc->ps->state = OP_MINUS;
                        break;
                    case 'I':
                    case 'i':
                        nc->ps->state = OP_I;
                        break;
                    default:
                        goto parseErr;
                }
                break;
            }
            case OP_H:
            {
                switch (b)
                {
                    case 'M':
                    case 'm':
                        nc->ps->state = OP_M;
                        break;
                    default:
                        goto parseErr;
                }
                break;
            }
            case OP_M:
            {
                switch (b)
                {
                    case 'S':
                    case 's':
                        nc->ps->state = OP_MS;
                        break;
                    default:
                        goto parseErr;
                }
                break;
            }
            case OP_MS:
            {
                switch (b)
                {
                    case 'G':
                    case 'g':
                        nc->ps->state = OP_MSG;
                        break;
                    default:
                        goto parseErr;
                }
                break;
            }
            case OP_MSG:
            {
                switch (b)
                {
                    case ' ':
                    case '\t':
                        nc->ps->state = OP_MSG_SPC;
                        break;
                    default:
                        goto parseErr;
                }
                break;
            }
            case OP_MSG_SPC:
            {
                switch (b)
                {
                    case ' ':
                    case '\t':
                        continue;
                    default:
                        nc->ps->state      = MSG_ARG;
                        nc->ps->afterSpace = i;
                        nc->ps->lineStart  = i;
                        break;
                }
                break;
            }
            case MSG_ARG:
            {
                switch (b)
                {
                    case '\r':
                        nc->ps->drop = 1;
                        break;
                    case '\n':
                    {
                        char    *start = NULL;
                        int     len    = 0;

                        if (nc->ps->argBuf != NULL)
                        {
                            start = natsBuf_Data(nc->ps->argBuf);
                            len   = natsBuf_Len(nc->ps->argBuf);
                        }
                        else
                        {
                            start = buf + nc->ps->lineStart;
                            len   = (i - nc->ps->drop) - nc->ps->lineStart;
                        }

                        s = _processMsgArgs(nc, start, len);
                        if (s == NATS_OK)
                        {
                            nc->ps->drop       = 0;
                            nc->ps->afterSpace = i+1;
                            nc->ps->state      = MSG_PAYLOAD;

                            if (nc->ps->argBuf != NULL)
                            {
                                // The line was split across reads; payload
                                // bytes accumulate right after the line.
                                _recordViews(nc->ps);
                                nc->ps->payloadOff = natsBuf_Len(nc->ps->argBuf);
                            }
                            else
                            {
                                int64_t jump = (int64_t) (i+1) + nc->ps->ma.size - 1;

                                // Zero-copy fast path: jump over the payload
                                // only if it is fully contained in this read.
                                // Otherwise fall through and let the
                                // end-of-parse handling promote the frame.
                                if ((nc->ps->ma.size == 0) || (jump < bufLen))
                                    i = (int) jump;
                            }
                        }
                        break;
                    }
                    default:
                    {
                        if (nc->ps->argBuf != NULL)
                            s = _appendLineRun(nc->ps, buf, bufLen, &i);
                        break;
                    }
                }
                break;
            }
            case MSG_PAYLOAD:
            {
                if (nc->ps->argBuf != NULL)
                {
                    int buffered = natsBuf_Len(nc->ps->argBuf) - nc->ps->payloadOff;

                    // Completion is detected on re-entry, like the original
                    // parser, so frame delivery order is independent of how
                    // the payload is split across reads.
                    if (buffered >= nc->ps->ma.size)
                    {
                        s = _deliverMsg(nc,
                                        natsBuf_Data(nc->ps->argBuf) + nc->ps->payloadOff,
                                        nc->ps->ma.size);
                    }
                    else
                    {
                        int need   = nc->ps->ma.size - buffered;
                        int avail  = bufLen - i;
                        int toCopy = (need < avail ? need : avail);

                        if (toCopy > 0)
                        {
                            s = _append(nc->ps->argBuf, buf + i, toCopy);
                            i += toCopy - 1;
                        }
                    }
                }
                else if (i-nc->ps->afterSpace >= nc->ps->ma.size)
                {
                    s = _deliverMsg(nc,
                                    buf + nc->ps->afterSpace,
                                    i - nc->ps->afterSpace);
                }
                break;
            }
            case MSG_END:
            {
                switch (b)
                {
                    case '\n':
                        nc->ps->drop        = 0;
                        nc->ps->afterSpace  = i+1;
                        nc->ps->state       = OP_START;
                        break;
                    default:
                        continue;
                }
                break;
            }
            case OP_PLUS:
            {
                switch (b)
                {
                    case 'O':
                    case 'o':
                        nc->ps->state = OP_PLUS_O;
                        break;
                    default:
                        goto parseErr;
                }
                break;
            }
            case OP_PLUS_O:
            {
                switch (b)
                {
                    case 'K':
                    case 'k':
                        nc->ps->state = OP_PLUS_OK;
                        break;
                    default:
                        goto parseErr;
                }
                break;
            }
            case OP_PLUS_OK:
            {
                switch (b)
                {
                    case '\n':
                        natsConn_processOK(nc);
                        nc->ps->drop  = 0;
                        nc->ps->state = OP_START;
                        break;
                }
                break;
            }
            case OP_MINUS:
            {
                switch (b)
                {
                    case 'E':
                    case 'e':
                        nc->ps->state = OP_MINUS_E;
                        break;
                    default:
                        goto parseErr;
                }
                break;
            }
            case OP_MINUS_E:
            {
                switch (b)
                {
                    case 'R':
                    case 'r':
                        nc->ps->state = OP_MINUS_ER;
                        break;
                    default:
                        goto parseErr;
                }
                break;
            }
            case OP_MINUS_ER:
            {
                switch (b)
                {
                    case 'R':
                    case 'r':
                        nc->ps->state = OP_MINUS_ERR;
                        break;
                    default:
                        goto parseErr;
                }
                break;
            }
            case OP_MINUS_ERR:
            {
                switch (b)
                {
                    case ' ':
                    case '\t':
                        nc->ps->state = OP_MINUS_ERR_SPC;
                        break;
                    default:
                        goto parseErr;
                }
                break;
            }
            case OP_MINUS_ERR_SPC:
            {
                switch (b)
                {
                    case ' ':
                    case '\t':
                        continue;
                    default:
                        nc->ps->state       = MINUS_ERR_ARG;
                        nc->ps->afterSpace  = i;
                        nc->ps->lineStart   = i;
                        break;
                }
                break;
            }
            case MINUS_ERR_ARG:
            {
                switch (b)
                {
                    case '\r':
                        nc->ps->drop = 1;
                        break;
                    case '\n':
                    {
                        char    *start = NULL;
                        int     len    = 0;

                        if (nc->ps->argBuf != NULL)
                        {
                            start = natsBuf_Data(nc->ps->argBuf);
                            len   = natsBuf_Len(nc->ps->argBuf);
                        }
                        else
                        {
                            start = buf + nc->ps->lineStart;
                            len   = (i - nc->ps->drop) - nc->ps->lineStart;
                        }

                        natsConn_processErr(nc, start, len);

                        nc->ps->drop       = 0;
                        nc->ps->afterSpace = i+1;
                        _releaseArgBuf(nc->ps);
                        nc->ps->state      = OP_START;
                        break;
                    }
                    default:
                    {
                        if (nc->ps->argBuf != NULL)
                            s = _appendLineRun(nc->ps, buf, bufLen, &i);
                        break;
                    }
                }
                break;
            }
            case OP_P:
            {
                switch (b)
                {
                    case 'I':
                    case 'i':
                        nc->ps->state = OP_PI;
                        break;
                    case 'O':
                    case 'o':
                        nc->ps->state = OP_PO;
                        break;
                    default:
                        goto parseErr;
                }
                break;
            }
            case OP_PO:
            {
                switch (b)
                {
                    case 'N':
                    case 'n':
                        nc->ps->state = OP_PON;
                        break;
                    default:
                        goto parseErr;
                }
                break;
            }
            case OP_PON:
            {
                switch (b)
                {
                    case 'G':
                    case 'g':
                        nc->ps->state = OP_PONG;
                        break;
                    default:
                        goto parseErr;
                }
                break;
            }
            case OP_PONG:
            {
                switch (b)
                {
                    case '\n':
                        natsConn_processPong(nc);

                        nc->ps->drop        = 0;
                        nc->ps->afterSpace  = i+1;
                        nc->ps->state       = OP_START;
                        break;
                }
                break;
            }
            case OP_PI:
            {
                switch (b)
                {
                    case 'N':
                    case 'n':
                        nc->ps->state = OP_PIN;
                        break;
                    default:
                        goto parseErr;
                }
                break;
            }
            case OP_PIN:
            {
                switch (b)
                {
                    case 'G':
                    case 'g':
                        nc->ps->state = OP_PING;
                        break;
                    default:
                        goto parseErr;
                }
                break;
            }
            case OP_PING:
            {
                switch (b)
                {
                    case '\n':
                        natsConn_processPing(nc);

                        nc->ps->drop        = 0;
                        nc->ps->afterSpace  = i+1;
                        nc->ps->state       = OP_START;
                        break;
                }
                break;
            }
            case OP_I:
            {
                switch (b)
                {
                    case 'N':
                    case 'n':
                        nc->ps->state = OP_IN;
                        break;
                    default:
                        goto parseErr;
                }
                break;
            }
            case OP_IN:
            {
                switch (b)
                {
                    case 'F':
                    case 'f':
                        nc->ps->state = OP_INF;
                        break;
                    default:
                        goto parseErr;
                }
                break;
            }
            case OP_INF:
            {
                switch (b)
                {
                    case 'O':
                    case 'o':
                        nc->ps->state = OP_INFO;
                        break;
                    default:
                        goto parseErr;
                }
                break;
            }
            case OP_INFO:
            {
                switch (b)
                {
                    case ' ':
                    case '\t':
                        nc->ps->state = OP_INFO_SPC;
                        break;
                    default:
                        goto parseErr;
                }
                break;
            }
            case OP_INFO_SPC:
            {
                switch (b)
                {
                    case ' ':
                    case '\t':
                        continue;
                    default:
                        nc->ps->state      = INFO_ARG;
                        nc->ps->afterSpace = i;
                        nc->ps->lineStart  = i;
                        break;
                }
                break;
            }
            case INFO_ARG:
            {
                switch (b)
                {
                    case '\r':
                        nc->ps->drop = 1;
                        break;
                    case '\n':
                    {
                        char    *start = NULL;
                        int     len    = 0;

                        if (nc->ps->argBuf != NULL)
                        {
                            start = natsBuf_Data(nc->ps->argBuf);
                            len   = natsBuf_Len(nc->ps->argBuf);
                        }
                        else
                        {
                            start = buf + nc->ps->lineStart;
                            len   = (i - nc->ps->drop) - nc->ps->lineStart;
                        }
                        natsConn_processAsyncINFO(nc, start, len);
                        nc->ps->drop       = 0;
                        nc->ps->afterSpace = i+1;
                        _releaseArgBuf(nc->ps);
                        nc->ps->state      = OP_START;
                        break;
                    }
                    default:
                    {
                        if (nc->ps->argBuf != NULL)
                            s = _appendLineRun(nc->ps, buf, bufLen, &i);
                        break;
                    }
                }
                break;
            }
            default:
                goto parseErr;
        }
    }

    // Split control line: promote the partial line into the accumulation
    // buffer (inline scratch while it fits, geometric heap growth otherwise).
    if ((s == NATS_OK)
        && ((nc->ps->state == MSG_ARG)
                || (nc->ps->state == MINUS_ERR_ARG)
                || (nc->ps->state == INFO_ARG))
        && (nc->ps->argBuf == NULL))
    {
        s = natsBuf_InitWithBackend(&(nc->ps->argBufRec),
                                    nc->ps->scratch,
                                    0,
                                    sizeof(nc->ps->scratch));
        if (s == NATS_OK)
        {
            nc->ps->argBuf = &(nc->ps->argBufRec);
            s = _append(nc->ps->argBuf,
                        buf + nc->ps->lineStart,
                        (i - nc->ps->drop) - nc->ps->lineStart);
        }
    }

    // Split MSG payload whose argument line is fully contained in this read:
    // preserve the line in the accumulation buffer and rebuild the MSG
    // argument views, then copy the payload bytes already available.
    if ((s == NATS_OK)
        && (nc->ps->state == MSG_PAYLOAD) && (nc->ps->argBuf == NULL))
    {
        int lineEnd = nc->ps->afterSpace - 1; // index of the '\n'

        if ((lineEnd > nc->ps->lineStart) && (buf[lineEnd-1] == '\r'))
            lineEnd--;

        s = natsBuf_InitWithBackend(&(nc->ps->argBufRec),
                                    nc->ps->scratch,
                                    0,
                                    sizeof(nc->ps->scratch));
        if (s == NATS_OK)
        {
            nc->ps->argBuf = &(nc->ps->argBufRec);

            s = _append(nc->ps->argBuf,
                        buf + nc->ps->lineStart,
                        lineEnd - nc->ps->lineStart);
        }
        if (s == NATS_OK)
        {
            // The old views point into the read buffer, which may be reused
            // by the next read; re-parse the preserved line instead.
            natsBuf_Destroy(nc->ps->ma.subject);
            nc->ps->ma.subject = NULL;
            natsBuf_Destroy(nc->ps->ma.reply);
            nc->ps->ma.reply   = NULL;

            s = _processMsgArgs(nc,
                                natsBuf_Data(nc->ps->argBuf),
                                natsBuf_Len(nc->ps->argBuf));
        }
        if (s == NATS_OK)
        {
            _recordViews(nc->ps);
            nc->ps->payloadOff = natsBuf_Len(nc->ps->argBuf);
            promoted = true;
        }
    }
    if (promoted)
    {
        int buffered = natsBuf_Len(nc->ps->argBuf) - nc->ps->payloadOff;
        int need     = nc->ps->ma.size - buffered;
        int avail    = bufLen - nc->ps->afterSpace;
        int toCopy   = (need < avail ? need : avail);

        if (toCopy > 0)
            s = _append(nc->ps->argBuf,
                        buf + nc->ps->afterSpace,
                        toCopy);

        if ((s == NATS_OK)
                && ((natsBuf_Len(nc->ps->argBuf) - nc->ps->payloadOff)
                    == nc->ps->ma.size))
        {
            s = _deliverMsg(nc,
                            natsBuf_Data(nc->ps->argBuf) + nc->ps->payloadOff,
                            nc->ps->ma.size);
        }
    }

    if (s != NATS_OK)
    {
        // Let's clear all our pointers...
        _releaseArgBuf(nc->ps);
        natsBuf_Destroy(nc->ps->ma.subject);
        nc->ps->ma.subject = NULL;
        natsBuf_Destroy(nc->ps->ma.reply);
        nc->ps->ma.reply = NULL;
        nc->ps->payloadOff = 0;
    }

    return s;

parseErr:
    if (s == NATS_OK)
        s = NATS_PROTOCOL_ERROR;

    natsMutex_Lock(nc->mu);

    snprintf(nc->errStr, sizeof(nc->errStr),
             "Parse Error [%u]: '%.*s'",
             nc->ps->state,
             bufLen - i,
             buf + i);

    natsMutex_Unlock(nc->mu);

    _releaseArgBuf(nc->ps);
    natsBuf_Destroy(nc->ps->ma.subject);
    nc->ps->ma.subject = NULL;
    natsBuf_Destroy(nc->ps->ma.reply);
    nc->ps->ma.reply = NULL;
    nc->ps->payloadOff = 0;

    return s;
}

natsStatus
natsParser_Create(natsParser **newParser)
{
    natsParser  *parser = (natsParser *) NATS_CALLOC(1, sizeof(natsParser));

    if (parser == NULL)
        return NATS_NO_MEMORY;

    *newParser = parser;

    return NATS_OK;
}

void
natsParser_Destroy(natsParser *parser)
{
    if (parser == NULL)
        return;

    natsBuf_Cleanup(&(parser->ma.subjectRec));
    natsBuf_Cleanup(&(parser->ma.replyRec));
    natsBuf_Cleanup(&(parser->argBufRec));

    NATS_FREE(parser);
}
