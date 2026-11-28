// Copyright (c) The HLSL2GLSLFork Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE.txt file.

// Structured source-origin tracking for the preprocessor.
//
// Every token handed to the parser can be described by an hlmojo_Origin:
//   - the ordered spelling fragment(s) that physically produce the token
//     (one for ordinary tokens, several for '##' concatenation),
//   - the macro expansion frame that produced it (NULL for plain source),
//     linked through parent frames so the full outer-to-inner chain can be
//     walked.
//
// All records are allocated through an hlmojo_OriginPool that lives as long as
// the preprocessor instance. Source buffers handed out by include callbacks
// may be released as soon as their include closes, so every fragment copies
// the bytes it needs; file names point at the preprocessor's string cache and
// stay valid for the whole preprocessor lifetime.

#ifndef _PP_ORIGIN_H_
#define _PP_ORIGIN_H_

#ifdef __cplusplus
extern "C" {
#endif

typedef struct hlmojo_OriginPool hlmojo_OriginPool;
typedef struct hlmojo_IncludeState hlmojo_IncludeState;
typedef struct hlmojo_Fragment hlmojo_Fragment;
typedef struct hlmojo_Origin hlmojo_Origin;
typedef struct hlmojo_Expansion hlmojo_Expansion;
typedef struct hlmojo_IncludeLink hlmojo_IncludeLink;

struct hlmojo_Fragment
{
    const char *file;       // logical file name (string cache, not owned here)
    int line;               // logical one-based line (#line adjusted)
    int colBegin;           // one-based UTF-8 byte column on the physical line
    int colEnd;             // half-open end column
    char *text;             // owned copy of the contributed source bytes
    unsigned int textLen;
    hlmojo_IncludeLink *link; // include chain active at this spelling site
};

struct hlmojo_Expansion
{
    char *name;             // owned macro name
    int functionLike;       // non-zero for function-like macros
    hlmojo_Fragment defName; // spelling of the name in its #define
    hlmojo_Fragment callName; // spelling of the invocation name
    hlmojo_Expansion *parent; // enclosing expansion, outer one is NULL
};

struct hlmojo_Origin
{
    int fragCount;          // 1 for ordinary tokens, >=2 for '##' results
    hlmojo_Fragment *frags; // owned array, in source order
    hlmojo_Expansion *expansion; // frame that produced this token, NULL in plain source
};

typedef struct hlmojo_OriginMapEntry
{
    unsigned int start;     // half-open byte range inside the owning source buffer
    unsigned int end;
    hlmojo_Origin *origin;
} hlmojo_OriginMapEntry;

struct hlmojo_IncludeLink
{
    hlmojo_Fragment includeSite; // spelling of the #include directive in the parent
    hlmojo_IncludeLink *parent;
};

hlmojo_OriginPool *hlmojo_origin_pool_create(MOJOSHADER_hlslang_malloc m,
                                             MOJOSHADER_hlslang_free f, void *d);
void hlmojo_origin_pool_destroy(hlmojo_OriginPool *pool);

// Pool-backed allocation; never individually freed.
void *hlmojo_origin_alloc(hlmojo_OriginPool *pool, unsigned int bytes);
char *hlmojo_origin_strndup(hlmojo_OriginPool *pool, const char *s, unsigned int len);
char *hlmojo_origin_strdup(hlmojo_OriginPool *pool, const char *s);

// Build a fragment describing a token physically located in (state)'s current
// source. tok/tokenLen describe the token bytes; the logical position comes
// from the state, columns from its physical line tracking.
hlmojo_Fragment hlmojo_make_fragment(hlmojo_OriginPool *pool, hlmojo_IncludeState *state,
                                     const char *tok, unsigned int tokenLen);

// Origin for a single-fragment token.
hlmojo_Origin *hlmojo_make_token_origin(hlmojo_OriginPool *pool, hlmojo_Fragment frag,
                                        hlmojo_Expansion *expansion);

// Origin for a '##' result: keeps both sides' fragments in order, then any
// further fragments if a side was itself a paste result.
hlmojo_Origin *hlmojo_make_paste_origin(hlmojo_OriginPool *pool,
                                        const hlmojo_Origin *left, const hlmojo_Origin *right,
                                        hlmojo_Expansion *expansion);

// Clone an origin, substituting the expansion frame (fragments are shared
// immutable records).
hlmojo_Origin *hlmojo_clone_origin(hlmojo_OriginPool *pool, const hlmojo_Origin *templ,
                                   hlmojo_Expansion *expansion);

// Read-only accessors used by the parser-side diagnostic copy.
int hlmojo_origin_frag_count(const hlmojo_Origin *origin);
const hlmojo_Fragment *hlmojo_origin_frag(const hlmojo_Origin *origin, int index);
int hlmojo_origin_expansion_depth(const hlmojo_Origin *origin);
const hlmojo_Expansion *hlmojo_origin_expansion_at(const hlmojo_Origin *origin, int index);

int hlmojo_link_depth(const hlmojo_IncludeLink *link);
const hlmojo_IncludeLink *hlmojo_link_at(const hlmojo_IncludeLink *link, int index);

// Growable array of map entries, bump-pool backed. On growth the old array is
// abandoned in the pool; *data/*count/*capacity are updated in place.
// Returns 0 on allocation failure (the pool is then marked failed).
int hlmojo_origin_map_push(hlmojo_OriginPool *pool,
                           hlmojo_OriginMapEntry **data, int *count, int *capacity,
                           unsigned int start, unsigned int end, hlmojo_Origin *origin);

// Find the entry covering offset (half-open ranges). Returns NULL if none.
const hlmojo_OriginMapEntry *hlmojo_origin_map_find(const hlmojo_OriginMapEntry *data,
                                                    int count, unsigned int offset);

#ifdef __cplusplus
}
#endif

#endif // _PP_ORIGIN_H_
