/*
 * Copyright (c) 2007-2014, Lloyd Hilaiel <me@lloyd.io>
 *
 * Permission to use, copy, modify, and/or distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 *
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
 * WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
 * ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
 * WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
 * ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
 * OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 */

#include "yajl_lex.h"
#include "yajl_buf.h"

#include <stdlib.h>
#include <stdio.h>
#include <assert.h>
#include <string.h>

#ifdef YAJL_LEXER_DEBUG
static const char *
tokToStr(yajl_tok tok)
{
    switch (tok) {
        case yajl_tok_bool: return "bool";
        case yajl_tok_colon: return "colon";
        case yajl_tok_comma: return "comma";
        case yajl_tok_eof: return "eof";
        case yajl_tok_error: return "error";
        case yajl_tok_left_brace: return "brace";
        case yajl_tok_left_bracket: return "bracket";
        case yajl_tok_null: return "null";
        case yajl_tok_integer: return "integer";
        case yajl_tok_double: return "double";
        case yajl_tok_right_brace: return "brace";
        case yajl_tok_right_bracket: return "bracket";
        case yajl_tok_string: return "string";
        case yajl_tok_string_with_escapes: return "string_with_escapes";
        case yajl_tok_comment: return "comment";
    }
    return "unknown";
}
#endif

/* Streaming lexer design
 * ----------------------
 *
 * yajl parses data as it arrives: a single yajl_parse() call may receive
 * only a handful of bytes, and a token (a string with escapes, a number,
 * a keyword, a comment, or a multi-byte UTF-8 sequence) may be split across
 * arbitrarily many calls, including in the middle of an escape sequence or
 * a UTF-8 character.
 *
 * The lexer therefore keeps explicit continuation state for the token it is
 * scanning.  Every byte of the current chunk is fed through the state
 * machine exactly once, so the total work is linear in the input size even
 * when chunks are one byte long.  The raw bytes of tokens whose text is
 * delivered to callbacks (strings, numbers and keywords) are accumulated in
 * lxr->buf; that buffer is reused from token to token and only released
 * when it has grown beyond YAJL_BUF_KEEP_MAX, which keeps allocation churn
 * and retained memory bounded.
 *
 * When a scanner reaches the end of a chunk before its token is complete it
 * returns yajl_tok_eof with lxr->pending still set; the next chunk resumes
 * the same state machine.  Because the state machine is deterministic over
 * the concatenation of all chunks, the result is identical to feeding the
 * whole document in one call.
 */

/* Impact of the stream parsing feature on the lexer:
 *
 * YAJL support stream parsing.  That is, the ability to parse the first
 * bits of a chunk of JSON before the last bits are available (still on
 * the network or disk).  This makes the lexer more complex.  The
 * responsibility of the lexer is to handle transparently the case where
 * a chunk boundary falls in the middle of a token.
 */

struct yajl_lexer_t {
    /* the overal line and char offset into the data */
    size_t lineOff;
    size_t charOff;

    /* error */
    yajl_lex_error error;

    /* accumulation buffer for the token currently being lexed
     * (strings, numbers and keywords keep their raw text here) */
    yajl_buf buf;

    yajl_alloc_funcs * alloc;

    /* shall we allow comments? */
    unsigned int allowComments;

    /* shall we validate utf8 inside strings? */
    unsigned int validateUTF8;

    /* ---- cross-chunk continuation state ---- */

    /* 1 while a token/comment is mid-scan across chunk boundaries */
    unsigned int pending;
    /* what kind of token is pending (enum lex_token_kind) */
    unsigned int kind;

    /* string scanner state (enum string_state) */
    unsigned char strState;
    /* hex digits gathered after a \u escape (0..4) */
    unsigned char uHexCount;
    /* continuation bytes still expected for a multibyte UTF-8 char */
    unsigned char utf8Left;
    /* any backslash has been seen in this string (drives token class) */
    unsigned int hasEscapes;

    /* number scanner state (enum number_state) and integer/double flag */
    unsigned char numState;
    unsigned int isDouble;

    /* keyword scanner state: kwKind selects the tail ("rue"/"alse"/"ull"),
     * kwMatched is how many tail chars have matched, kwTok is the token
     * returned when the keyword is complete. */
    unsigned char kwKind;
    unsigned char kwMatched;
    yajl_tok kwTok;

    /* comment scanner state (enum comment_state) */
    unsigned char cmtState;
};

enum lex_token_kind {
    LK_NONE = 0,
    LK_STRING,
    LK_NUMBER,
    LK_KEYWORD,
    LK_COMMENT
};

enum string_state {
    SS_NORMAL = 0,   /* ordinary string content */
    SS_ESCAPE,       /* a backslash was just consumed; reading escape char */
    SS_UHEX,         /* inside \u, counting four hex digits */
    SS_UTF8          /* inside a multibyte UTF-8 sequence */
};

enum number_state {
    NS_MINUS = 0,     /* leading '-' consumed; a digit must follow */
    NS_ZERO,          /* leading '0' consumed; reading its lookahead char */
    NS_INT,           /* leading digit 1-9; consuming integer digits */
    NS_FRAC_NEED,     /* '.' consumed; at least one fraction digit needed */
    NS_FRAC,         /* consuming fraction digits */
    NS_EXP,           /* 'e'/'E' consumed; sign or exponent digit expected */
    NS_EXP_SIGN,      /* exponent sign consumed; digit required */
    NS_EXP_DIGITS     /* consuming exponent digits */
};

enum comment_state {
    CS_OPEN = 0,      /* opening '/' consumed; reading the second char */
    CS_LINE,          /* // line comment; consume through the '\n' */
    CS_BLOCK,         /* inside a block comment body */
    CS_BLOCK_STAR     /* a '*' was seen inside a block comment */
};

yajl_lexer
yajl_lex_alloc(yajl_alloc_funcs * alloc,
               unsigned int allowComments, unsigned int validateUTF8)
{
    yajl_lexer lxr = (yajl_lexer) YA_MALLOC(alloc, sizeof(struct yajl_lexer_t));
    memset((void *) lxr, 0, sizeof(struct yajl_lexer_t));
    lxr->buf = yajl_buf_alloc(alloc);
    lxr->allowComments = allowComments;
    lxr->validateUTF8 = validateUTF8;
    lxr->alloc = alloc;
    return lxr;
}

void
yajl_lex_free(yajl_lexer lxr)
{
    yajl_buf_free(lxr->buf);
    YA_FREE(lxr->alloc, lxr);
    return;
}

/* a lookup table which lets us quickly determine three things:
 * VEC - valid escaped control char
 * note.  the solidus '/' may be escaped or not.
 * IJC - invalid json char
 * VHC - valid hex char
 * NFP - needs further processing (from a string scanning perspective)
 * NUC - needs utf8 checking when enabled (from a string scanning perspective)
 */
#define VEC 0x01
#define IJC 0x02
#define VHC 0x04
#define NFP 0x08
#define NUC 0x10

static const char charLookupTable[256] =
{
/*00*/ IJC    , IJC    , IJC    , IJC    , IJC    , IJC    , IJC    , IJC    ,
/*08*/ IJC    , IJC    , IJC    , IJC    , IJC    , IJC    , IJC    , IJC    ,
/*10*/ IJC    , IJC    , IJC    , IJC    , IJC    , IJC    , IJC    , IJC    ,
/*18*/ IJC    , IJC    , IJC    , IJC    , IJC    , IJC    , IJC    , IJC    ,

/*20*/ 0      , 0      , NFP|VEC|IJC, 0      , 0      , 0      , 0      , 0      ,
/*28*/ 0      , 0      , 0      , 0      , 0      , 0      , 0      , VEC    ,
/*30*/ VHC    , VHC    , VHC    , VHC    , VHC    , VHC    , VHC    , VHC    ,
/*38*/ VHC    , VHC    , 0      , 0      , 0      , 0      , 0      , 0      ,

/*40*/ 0      , VHC    , VHC    , VHC    , VHC    , VHC    , VHC    , 0      ,
/*48*/ 0      , 0      , 0      , 0      , 0      , 0      , 0      , 0      ,
/*50*/ 0      , 0      , 0      , 0      , 0      , 0      , 0      , 0      ,
/*58*/ 0      , 0      , 0      , 0      , NFP|VEC|IJC, 0      , 0      , 0      ,

/*60*/ 0      , VHC    , VEC|VHC, VHC    , VHC    , VHC    , VEC|VHC, 0      ,
/*68*/ 0      , 0      , 0      , 0      , 0      , 0      , VEC    , 0      ,
/*70*/ 0      , 0      , VEC    , 0      , VEC    , 0      , 0      , 0      ,
/*78*/ 0      , 0      , 0      , 0      , 0      , 0      , 0      , 0      ,

       NUC    , NUC    , NUC    , NUC    , NUC    , NUC    , NUC    , NUC    ,
       NUC    , NUC    , NUC    , NUC    , NUC    , NUC    , NUC    , NUC    ,
       NUC    , NUC    , NUC    , NUC    , NUC    , NUC    , NUC    , NUC    ,
       NUC    , NUC    , NUC    , NUC    , NUC    , NUC    , NUC    , NUC    ,

       NUC    , NUC    , NUC    , NUC    , NUC    , NUC    , NUC    , NUC    ,
       NUC    , NUC    , NUC    , NUC    , NUC    , NUC    , NUC    , NUC    ,
       NUC    , NUC    , NUC    , NUC    , NUC    , NUC    , NUC    , NUC    ,
       NUC    , NUC    , NUC    , NUC    , NUC    , NUC    , NUC    , NUC    ,

       NUC    , NUC    , NUC    , NUC    , NUC    , NUC    , NUC    , NUC    ,
       NUC    , NUC    , NUC    , NUC    , NUC    , NUC    , NUC    , NUC    ,
       NUC    , NUC    , NUC    , NUC    , NUC    , NUC    , NUC    , NUC    ,
       NUC    , NUC    , NUC    , NUC    , NUC    , NUC    , NUC    , NUC    ,

       NUC    , NUC    , NUC    , NUC    , NUC    , NUC    , NUC    , NUC    ,
       NUC    , NUC    , NUC    , NUC    , NUC    , NUC    , NUC    , NUC    ,
       NUC    , NUC    , NUC    , NUC    , NUC    , NUC    , NUC    , NUC    ,
       NUC    , NUC    , NUC    , NUC    , NUC    , NUC    , NUC    , NUC
};

/** scan a string for interesting characters that might need further
 *  review.  return the number of chars that are uninteresting and can
 *  be skipped.
 * (lth) hi world, any thoughts on how to make this routine faster? */
static size_t
yajl_string_scan(const unsigned char * buf, size_t len, int utf8check)
{
    unsigned char mask = IJC|NFP|(utf8check ? NUC : 0);
    size_t skip = 0;
    while (skip < len && !(charLookupTable[buf[skip]] & mask))
    {
        skip++;
    }
    return skip;
}

/* Lex the body of a string.  The opening quote has already been consumed
 * and appended to lxr->buf.  State persists across chunks via lxr->strState
 * and friends.  Returns:
 *   yajl_tok_string(_with_escapes) on completion,
 *   yajl_tok_eof if the chunk ended before the string did (state saved),
 *   yajl_tok_error on an invalid byte/escape (lxr->error set). */
static yajl_tok
string_run(yajl_lexer lxr, const unsigned char * jsonText,
           size_t jsonTextLen, size_t * offset)
{
    for (;;) {
        unsigned char curChar;

        /* Bulk-skip a run of plain, uninteresting content while we are in
         * the normal state and not part of a multibyte sequence. */
        if (lxr->strState == SS_NORMAL && lxr->utf8Left == 0 &&
            *offset < jsonTextLen)
        {
            size_t skip = yajl_string_scan(jsonText + *offset,
                                          jsonTextLen - *offset,
                                          lxr->validateUTF8);
            if (skip > 0) {
                yajl_buf_append(lxr->buf, jsonText + *offset, skip);
                *offset += skip;
            }
        }

        if (*offset >= jsonTextLen) return yajl_tok_eof;

        curChar = jsonText[(*offset)++];
        yajl_buf_append(lxr->buf, &curChar, 1);

        switch (lxr->strState) {
            case SS_NORMAL:
                /* quote terminates */
                if (curChar == '"') {
                    lxr->pending = 0;
                    return lxr->hasEscapes ? yajl_tok_string_with_escapes
                                            : yajl_tok_string;
                }
                /* backslash escapes a set of control chars */
                if (curChar == '\\') {
                    lxr->hasEscapes = 1;
                    lxr->strState = SS_ESCAPE;
                    break;
                }
                /* when not validating UTF8 a simple table lookup determines
                 * if the present character is invalid */
                if (charLookupTable[curChar] & IJC) {
                    /* back up to the offending char */
                    (*offset)--;
                    lxr->error = yajl_lex_string_invalid_json_char;
                    lxr->pending = 0;
                    return yajl_tok_error;
                }
                /* when in validate UTF8 mode we need to do some extra work */
                if (lxr->validateUTF8 && curChar >= 0x80) {
                    if ((curChar >> 5) == 0x6) {
                        /* two byte */
                        lxr->utf8Left = 1;
                    } else if ((curChar >> 4) == 0x0e) {
                        /* three byte */
                        lxr->utf8Left = 2;
                    } else if ((curChar >> 3) == 0x1e) {
                        /* four byte */
                        lxr->utf8Left = 3;
                    } else {
                        /* invalid lead byte */
                        (*offset)--;
                        lxr->error = yajl_lex_string_invalid_utf8;
                        lxr->pending = 0;
                        return yajl_tok_error;
                    }
                    lxr->strState = SS_UTF8;
                }
                /* accept it, and move on */
                break;

            case SS_ESCAPE:
                /* special case \u */
                if (curChar == 'u') {
                    lxr->strState = SS_UHEX;
                    lxr->uHexCount = 0;
                } else if (charLookupTable[curChar] & VEC) {
                    lxr->strState = SS_NORMAL;
                } else {
                    /* back up to offending char */
                    (*offset)--;
                    lxr->error = yajl_lex_string_invalid_escaped_char;
                    lxr->pending = 0;
                    return yajl_tok_error;
                }
                break;

            case SS_UHEX:
                if (charLookupTable[curChar] & VHC) {
                    lxr->uHexCount++;
                    if (lxr->uHexCount == 4) lxr->strState = SS_NORMAL;
                } else {
                    /* back up to offending hex char */
                    (*offset)--;
                    lxr->error = yajl_lex_string_invalid_hex_char;
                    lxr->pending = 0;
                    return yajl_tok_error;
                }
                break;

            case SS_UTF8:
                if ((curChar >> 6) == 0x2) {
                    /* valid continuation byte */
                    lxr->utf8Left--;
                    if (lxr->utf8Left == 0) lxr->strState = SS_NORMAL;
                } else {
                    /* back up to the bad continuation byte */
                    (*offset)--;
                    lxr->error = yajl_lex_string_invalid_utf8;
                    lxr->pending = 0;
                    return yajl_tok_error;
                }
                break;
        }
    }
}

/* Lex a number.  The lead byte ('-' or a digit) has already been consumed
 * and appended to lxr->buf and lxr->numState initialized.  The grammar and
 * the quirky "read one too far, then push the terminator back" behavior of
 * the original lexer are preserved exactly (e.g. "01" lexes as the number
 * "0" followed by a separate "1" token). */
static yajl_tok
number_run(yajl_lexer lxr, const unsigned char * jsonText,
           size_t jsonTextLen, size_t * offset)
{
    for (;;) {
        unsigned char c;

        if (*offset >= jsonTextLen) return yajl_tok_eof;
        c = jsonText[(*offset)++];

        switch (lxr->numState) {
            case NS_MINUS:
                if (c >= '0' && c <= '9') {
                    yajl_buf_append(lxr->buf, &c, 1);
                    lxr->numState = (c == '0') ? NS_ZERO : NS_INT;
                } else {
                    /* back up to offending char */
                    (*offset)--;
                    lxr->error = yajl_lex_missing_integer_after_minus;
                    lxr->pending = 0;
                    return yajl_tok_error;
                }
                break;

            case NS_ZERO:
                /* the single lookahead char after a leading zero */
                if (c == '.') {
                    yajl_buf_append(lxr->buf, &c, 1);
                    lxr->isDouble = 1;
                    lxr->numState = NS_FRAC_NEED;
                } else if (c == 'e' || c == 'E') {
                    yajl_buf_append(lxr->buf, &c, 1);
                    lxr->isDouble = 1;
                    lxr->numState = NS_EXP;
                } else {
                    /* any other char (including another digit) is the
                     * one-too-far lookahead: push it back for the next
                     * token and finish the integer "0" */
                    (*offset)--;
                    lxr->pending = 0;
                    return lxr->isDouble ? yajl_tok_double
                                         : yajl_tok_integer;
                }
                break;

            case NS_INT:
                if (c >= '0' && c <= '9') {
                    yajl_buf_append(lxr->buf, &c, 1);
                } else if (c == '.') {
                    yajl_buf_append(lxr->buf, &c, 1);
                    lxr->isDouble = 1;
                    lxr->numState = NS_FRAC_NEED;
                } else if (c == 'e' || c == 'E') {
                    yajl_buf_append(lxr->buf, &c, 1);
                    lxr->isDouble = 1;
                    lxr->numState = NS_EXP;
                } else {
                    /* terminator: push it back */
                    (*offset)--;
                    lxr->pending = 0;
                    return yajl_tok_integer;
                }
                break;

            case NS_FRAC_NEED:
                if (c >= '0' && c <= '9') {
                    yajl_buf_append(lxr->buf, &c, 1);
                    lxr->numState = NS_FRAC;
                } else {
                    (*offset)--;
                    lxr->error = yajl_lex_missing_integer_after_decimal;
                    lxr->pending = 0;
                    return yajl_tok_error;
                }
                break;

            case NS_FRAC:
                if (c >= '0' && c <= '9') {
                    yajl_buf_append(lxr->buf, &c, 1);
                } else if (c == 'e' || c == 'E') {
                    yajl_buf_append(lxr->buf, &c, 1);
                    lxr->numState = NS_EXP;
                } else {
                    (*offset)--;
                    lxr->pending = 0;
                    return yajl_tok_double;
                }
                break;

            case NS_EXP:
                if (c == '+' || c == '-') {
                    yajl_buf_append(lxr->buf, &c, 1);
                    lxr->numState = NS_EXP_SIGN;
                } else if (c >= '0' && c <= '9') {
                    yajl_buf_append(lxr->buf, &c, 1);
                    lxr->numState = NS_EXP_DIGITS;
                } else {
                    (*offset)--;
                    lxr->error = yajl_lex_missing_integer_after_exponent;
                    lxr->pending = 0;
                    return yajl_tok_error;
                }
                break;

            case NS_EXP_SIGN:
                if (c >= '0' && c <= '9') {
                    yajl_buf_append(lxr->buf, &c, 1);
                    lxr->numState = NS_EXP_DIGITS;
                } else {
                    (*offset)--;
                    lxr->error = yajl_lex_missing_integer_after_exponent;
                    lxr->pending = 0;
                    return yajl_tok_error;
                }
                break;

            case NS_EXP_DIGITS:
                if (c >= '0' && c <= '9') {
                    yajl_buf_append(lxr->buf, &c, 1);
                } else {
                    (*offset)--;
                    lxr->pending = 0;
                    return yajl_tok_double;
                }
                break;
        }
    }
}

/* Lex the tail of a true/false/null keyword.  The lead letter has already
 * been consumed and appended; kwKind/kwMatched carry the continuation. */
static yajl_tok
keyword_run(yajl_lexer lxr, const unsigned char * jsonText,
            size_t jsonTextLen, size_t * offset)
{
    static const char * const wants[3] = { "rue", "alse", "ull" };
    size_t total = strlen(wants[lxr->kwKind]);

    while (lxr->kwMatched < total) {
        unsigned char c;
        if (*offset >= jsonTextLen) return yajl_tok_eof;
        c = jsonText[(*offset)++];
        yajl_buf_append(lxr->buf, &c, 1);
        if (c != (unsigned char) wants[lxr->kwKind][lxr->kwMatched]) {
            /* back up to offending char */
            (*offset)--;
            lxr->error = yajl_lex_invalid_string;
            lxr->pending = 0;
            return yajl_tok_error;
        }
        lxr->kwMatched++;
    }

    lxr->pending = 0;
    return lxr->kwTok;
}

/* Lex a comment after the opening '/'.  Comments never produce a token;
 * yajl_tok_comment means the comment completed and the caller should keep
 * scanning. */
static yajl_tok
comment_run(yajl_lexer lxr, const unsigned char * jsonText,
            size_t jsonTextLen, size_t * offset)
{
    for (;;) {
        unsigned char c;
        if (*offset >= jsonTextLen) return yajl_tok_eof;
        c = jsonText[(*offset)++];

        switch (lxr->cmtState) {
            case CS_OPEN:
                /* either slash or star expected */
                if (c == '/') {
                    /* throw away until end of line */
                    lxr->cmtState = CS_LINE;
                } else if (c == '*') {
                    /* throw away until end of comment */
                    lxr->cmtState = CS_BLOCK;
                } else {
                    lxr->error = yajl_lex_invalid_char;
                    lxr->pending = 0;
                    return yajl_tok_error;
                }
                break;
            case CS_LINE:
                if (c == '\n') {
                    lxr->pending = 0;
                    return yajl_tok_comment;
                }
                break;
            case CS_BLOCK:
                if (c == '*') lxr->cmtState = CS_BLOCK_STAR;
                break;
            case CS_BLOCK_STAR:
                if (c == '/') {
                    lxr->pending = 0;
                    return yajl_tok_comment;
                }
                /* not the end of the comment: re-read this char as body */
                (*offset)--;
                lxr->cmtState = CS_BLOCK;
                break;
        }
    }
}

/* Publish the accumulated token buffer as the lexer output.  String tokens
 * skip their surrounding quotes (matching the historical convention). */
static yajl_tok
publish_token(yajl_lexer lxr, yajl_tok tok,
              const unsigned char ** outBuf, size_t * outLen)
{
    *outBuf = yajl_buf_data(lxr->buf);
    *outLen = yajl_buf_len(lxr->buf);
    if (tok == yajl_tok_string || tok == yajl_tok_string_with_escapes) {
        assert(*outLen >= 2);
        (*outBuf)++;
        *outLen -= 2;
    }
    return tok;
}

yajl_tok
yajl_lex_lex(yajl_lexer lxr, const unsigned char * jsonText,
             size_t jsonTextLen, size_t * offset,
             const unsigned char ** outBuf, size_t * outLen)
{
    yajl_tok tok;
    unsigned char c;

    *outBuf = NULL;
    *outLen = 0;

    /* Continue a token that was cut by the end of the previous chunk. */
    if (lxr->pending && lxr->kind != LK_COMMENT) {
        switch (lxr->kind) {
            case LK_STRING:
                tok = string_run(lxr, jsonText, jsonTextLen, offset);
                break;
            case LK_NUMBER:
                tok = number_run(lxr, jsonText, jsonTextLen, offset);
                break;
            case LK_KEYWORD:
                tok = keyword_run(lxr, jsonText, jsonTextLen, offset);
                break;
            default:
                lxr->pending = 0;
                tok = yajl_tok_error;
                break;
        }
        if (tok == yajl_tok_eof || tok == yajl_tok_error) return tok;
        return publish_token(lxr, tok, outBuf, outLen);
    }

    /* A comment may have completed at the start of this chunk's resume;
     * otherwise there is no pending work and we start a fresh scan.  In
     * both cases recycle the token buffer from the previous token. */
    if (lxr->pending && lxr->kind == LK_COMMENT) {
        tok = comment_run(lxr, jsonText, jsonTextLen, offset);
        if (tok != yajl_tok_comment) return tok; /* eof or error */
        lxr->pending = 0;
    }
    yajl_buf_reuse(lxr->buf, YAJL_BUF_KEEP_MAX);

    for (;;) {
        assert(*offset <= jsonTextLen);

        if (*offset >= jsonTextLen) return yajl_tok_eof;

        c = jsonText[(*offset)++];

        switch (c) {
            case '{':
                return yajl_tok_left_bracket;
            case '}':
                return yajl_tok_right_bracket;
            case '[':
                return yajl_tok_left_brace;
            case ']':
                return yajl_tok_right_brace;
            case ',':
                return yajl_tok_comma;
            case ':':
                return yajl_tok_colon;
            case '\t': case '\n': case '\v': case '\f': case '\r': case ' ':
                continue;
            case 't': {
                yajl_buf_append(lxr->buf, &c, 1);
                lxr->pending = 1;
                lxr->kind = LK_KEYWORD;
                lxr->kwKind = 0;
                lxr->kwMatched = 0;
                lxr->kwTok = yajl_tok_bool;
                tok = keyword_run(lxr, jsonText, jsonTextLen, offset);
                if (tok == yajl_tok_eof || tok == yajl_tok_error) return tok;
                return publish_token(lxr, tok, outBuf, outLen);
            }
            case 'f': {
                yajl_buf_append(lxr->buf, &c, 1);
                lxr->pending = 1;
                lxr->kind = LK_KEYWORD;
                lxr->kwKind = 1;
                lxr->kwMatched = 0;
                lxr->kwTok = yajl_tok_bool;
                tok = keyword_run(lxr, jsonText, jsonTextLen, offset);
                if (tok == yajl_tok_eof || tok == yajl_tok_error) return tok;
                return publish_token(lxr, tok, outBuf, outLen);
            }
            case 'n': {
                yajl_buf_append(lxr->buf, &c, 1);
                lxr->pending = 1;
                lxr->kind = LK_KEYWORD;
                lxr->kwKind = 2;
                lxr->kwMatched = 0;
                lxr->kwTok = yajl_tok_null;
                tok = keyword_run(lxr, jsonText, jsonTextLen, offset);
                if (tok == yajl_tok_eof || tok == yajl_tok_error) return tok;
                return publish_token(lxr, tok, outBuf, outLen);
            }
            case '"': {
                yajl_buf_append(lxr->buf, &c, 1);
                lxr->pending = 1;
                lxr->kind = LK_STRING;
                lxr->strState = SS_NORMAL;
                lxr->uHexCount = 0;
                lxr->utf8Left = 0;
                lxr->hasEscapes = 0;
                tok = string_run(lxr, jsonText, jsonTextLen, offset);
                if (tok == yajl_tok_eof || tok == yajl_tok_error) return tok;
                return publish_token(lxr, tok, outBuf, outLen);
            }
            case '-':
            case '0': case '1': case '2': case '3': case '4':
            case '5': case '6': case '7': case '8': case '9': {
                yajl_buf_append(lxr->buf, &c, 1);
                lxr->pending = 1;
                lxr->kind = LK_NUMBER;
                lxr->isDouble = 0;
                lxr->numState = (c == '-') ? NS_MINUS
                                : (c == '0') ? NS_ZERO : NS_INT;
                tok = number_run(lxr, jsonText, jsonTextLen, offset);
                if (tok == yajl_tok_eof || tok == yajl_tok_error) return tok;
                return publish_token(lxr, tok, outBuf, outLen);
            }
            case '/':
                /* hey, look, a probable comment!  If comments are disabled
                 * it's an error. */
                if (!lxr->allowComments) {
                    /* back up to the slash */
                    (*offset)--;
                    lxr->error = yajl_lex_unallowed_comment;
                    return yajl_tok_error;
                }
                lxr->pending = 1;
                lxr->kind = LK_COMMENT;
                lxr->cmtState = CS_OPEN;
                tok = comment_run(lxr, jsonText, jsonTextLen, offset);
                if (tok == yajl_tok_comment) {
                    /* comments are transparent: keep scanning */
                    lxr->pending = 0;
                    break;
                }
                /* hit error or eof, bail */
                return tok;
            default:
                lxr->error = yajl_lex_invalid_char;
                return yajl_tok_error;
        }
    }
}

const char *
yajl_lex_error_to_string(yajl_lex_error error)
{
    switch (error) {
        case yajl_lex_e_ok:
            return "ok, no error";
        case yajl_lex_string_invalid_utf8:
            return "invalid bytes in UTF8 string.";
        case yajl_lex_string_invalid_escaped_char:
            return "inside a string, '\\' occurs before a character "
                   "which it may not.";
        case yajl_lex_string_invalid_json_char:
            return "invalid character inside string.";
        case yajl_lex_string_invalid_hex_char:
            return "invalid (non-hex) character occurs after '\\u' inside "
                   "string.";
        case yajl_lex_invalid_char:
            return "invalid char in json text.";
        case yajl_lex_invalid_string:
            return "invalid string in json text.";
        case yajl_lex_missing_integer_after_exponent:
            return "malformed number, a digit is required after the exponent.";
        case yajl_lex_missing_integer_after_decimal:
            return "malformed number, a digit is required after the "
                   "decimal point.";
        case yajl_lex_missing_integer_after_minus:
            return "malformed number, a digit is required after the "
                   "minus sign.";
        case yajl_lex_unallowed_comment:
            return "probable comment found in input text, comments are "
                   "not enabled.";
    }
    return "unknown error code";
}


/** allows access to more specific information about the lexical
 *  error when yajl_lex_lex returns yajl_tok_error. */
yajl_lex_error
yajl_lex_get_error(yajl_lexer lexer)
{
    if (lexer == NULL) return (yajl_lex_error) -1;
    return lexer->error;
}

size_t yajl_lex_current_line(yajl_lexer lexer)
{
    return lexer->lineOff;
}

size_t yajl_lex_current_char(yajl_lexer lexer)
{
    return lexer->charOff;
}
