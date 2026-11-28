// Copyright (c) The HLSL2GLSLFork Project Authors. All rights reserved.
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE.txt file.

#define __MOJOSHADER_INTERNAL__ 1
#include "mojoshader_internal.h"
#include "pp_origin.h"

#include <new>

// Bump allocator: individual allocations are never freed, everything is
// released when the pool is destroyed. This keeps origin records valid for the
// whole preprocessor run regardless of macro stack pops, #undef or the
// recycling of pooled IncludeState/Define records.

namespace
{
struct OriginBlock
{
    OriginBlock *next;
    unsigned int used;
    unsigned int capacity;
    char data[1];
};
}

struct hlmojo_OriginPool
{
    MOJOSHADER_hlslang_malloc m;
    MOJOSHADER_hlslang_free f;
    void *d;
    OriginBlock *blocks;
    int failed;
};

static const unsigned int kDefaultBlockSize = 4096;

hlmojo_OriginPool *hlmojo_origin_pool_create(MOJOSHADER_hlslang_malloc m,
                                             MOJOSHADER_hlslang_free f, void *d)
{
    hlmojo_OriginPool *pool = static_cast<hlmojo_OriginPool *>(m(sizeof(hlmojo_OriginPool), d));
    if (!pool)
        return NULL;
    pool->m = m;
    pool->f = f;
    pool->d = d;
    pool->blocks = NULL;
    pool->failed = 0;
    return pool;
}

void hlmojo_origin_pool_destroy(hlmojo_OriginPool *pool)
{
    if (!pool)
        return;
    OriginBlock *block = pool->blocks;
    while (block)
    {
        OriginBlock *next = block->next;
        pool->f(block, pool->d);
        block = next;
    }
    pool->f(pool, pool->d);
}

void *hlmojo_origin_alloc(hlmojo_OriginPool *pool, unsigned int bytes)
{
    if (!pool || bytes == 0)
        return NULL;

    if (pool->failed)
        return NULL;

    // Keep allocations naturally aligned.
    bytes = (bytes + sizeof(void *) - 1) & ~(unsigned int)(sizeof(void *) - 1);

    OriginBlock *block = pool->blocks;
    if (!block || block->used + bytes > block->capacity)
    {
        unsigned int blockCapacity = kDefaultBlockSize;
        if (bytes + sizeof(OriginBlock) > blockCapacity)
            blockCapacity = bytes + sizeof(OriginBlock);
        block = static_cast<OriginBlock *>(
            pool->m(sizeof(OriginBlock) + blockCapacity, pool->d));
        if (!block)
        {
            pool->failed = 1;
            return NULL;
        }
        block->next = pool->blocks;
        block->used = 0;
        block->capacity = blockCapacity;
        pool->blocks = block;
    }

    void *ptr = block->data + block->used;
    block->used += bytes;
    return ptr;
}

char *hlmojo_origin_strndup(hlmojo_OriginPool *pool, const char *s, unsigned int len)
{
    if (!pool || !s)
        return NULL;
    char *copy = static_cast<char *>(hlmojo_origin_alloc(pool, len + 1));
    if (!copy)
        return NULL;
    memcpy(copy, s, len);
    copy[len] = '\0';
    return copy;
}

char *hlmojo_origin_strdup(hlmojo_OriginPool *pool, const char *s)
{
    if (!s)
        return NULL;
    return hlmojo_origin_strndup(pool, s, (unsigned int) strlen(s));
}

hlmojo_Fragment hlmojo_make_fragment(hlmojo_OriginPool *pool, hlmojo_IncludeState *state,
                                     const char *tok, unsigned int tokenLen)
{
    hlmojo_Fragment frag;
    memset(&frag, 0, sizeof(frag));

    if (!state || !tok)
        return frag;

    const unsigned char *base = reinterpret_cast<const unsigned char *>(state->source_base);
    const unsigned char *start = reinterpret_cast<const unsigned char *>(tok);
    const unsigned char *lineStart = state->line_start;
    if (!lineStart || lineStart < base || lineStart > start)
        lineStart = base;

    frag.file = state->filename;
    frag.line = (int) state->line;
    frag.colBegin = (int) (start - lineStart) + 1;
    frag.colEnd = frag.colBegin + (int) tokenLen;
    frag.text = hlmojo_origin_strndup(pool, tok, tokenLen);
    frag.textLen = tokenLen;
    frag.link = state->include_link;
    if (!frag.text)
        pool->failed = 1;
    return frag;
}

hlmojo_Origin *hlmojo_make_token_origin(hlmojo_OriginPool *pool, hlmojo_Fragment frag,
                                        hlmojo_Expansion *expansion)
{
    hlmojo_Origin *origin = static_cast<hlmojo_Origin *>(
        hlmojo_origin_alloc(pool, sizeof(hlmojo_Origin)));
    hlmojo_Fragment *frags = static_cast<hlmojo_Fragment *>(
        hlmojo_origin_alloc(pool, sizeof(hlmojo_Fragment)));
    if (!origin || !frags)
        return NULL;
    frags[0] = frag;
    origin->fragCount = 1;
    origin->frags = frags;
    origin->expansion = expansion;
    return origin;
}

hlmojo_Origin *hlmojo_make_paste_origin(hlmojo_OriginPool *pool,
                                        const hlmojo_Origin *left, const hlmojo_Origin *right,
                                        hlmojo_Expansion *expansion)
{
    if (!left || !right)
        return NULL;

    const int total = left->fragCount + right->fragCount;
    hlmojo_Origin *origin = static_cast<hlmojo_Origin *>(
        hlmojo_origin_alloc(pool, sizeof(hlmojo_Origin)));
    hlmojo_Fragment *frags = static_cast<hlmojo_Fragment *>(
        hlmojo_origin_alloc(pool, sizeof(hlmojo_Fragment) * total));
    if (!origin || !frags)
        return NULL;

    for (int i = 0; i < left->fragCount; ++i)
        frags[i] = left->frags[i];
    for (int i = 0; i < right->fragCount; ++i)
        frags[left->fragCount + i] = right->frags[i];

    origin->fragCount = total;
    origin->frags = frags;
    origin->expansion = expansion;
    return origin;
}

hlmojo_Origin *hlmojo_clone_origin(hlmojo_OriginPool *pool, const hlmojo_Origin *templ,
                                   hlmojo_Expansion *expansion)
{
    if (!templ)
        return NULL;
    hlmojo_Origin *origin = static_cast<hlmojo_Origin *>(
        hlmojo_origin_alloc(pool, sizeof(hlmojo_Origin)));
    hlmojo_Fragment *frags = static_cast<hlmojo_Fragment *>(
        hlmojo_origin_alloc(pool, sizeof(hlmojo_Fragment) * templ->fragCount));
    if (!origin || !frags)
        return NULL;
    for (int i = 0; i < templ->fragCount; ++i)
        frags[i] = templ->frags[i];
    origin->fragCount = templ->fragCount;
    origin->frags = frags;
    origin->expansion = expansion;
    return origin;
}

int hlmojo_origin_frag_count(const hlmojo_Origin *origin)
{
    return origin ? origin->fragCount : 0;
}

const hlmojo_Fragment *hlmojo_origin_frag(const hlmojo_Origin *origin, int index)
{
    if (!origin || index < 0 || index >= origin->fragCount)
        return NULL;
    return &origin->frags[index];
}

int hlmojo_origin_expansion_depth(const hlmojo_Origin *origin)
{
    if (!origin)
        return 0;
    int depth = 0;
    for (const hlmojo_Expansion *frame = origin->expansion; frame; frame = frame->parent)
        ++depth;
    return depth;
}

const hlmojo_Expansion *hlmojo_origin_expansion_at(const hlmojo_Origin *origin, int index)
{
    if (!origin || index < 0)
        return NULL;
    const int depth = hlmojo_origin_expansion_depth(origin);
    if (index >= depth)
        return NULL;
    // Frames chain inner-to-outer via parent; index 0 is the outermost frame.
    const hlmojo_Expansion *frame = origin->expansion;
    for (int i = 0; i < depth - 1 - index; ++i)
        frame = frame->parent;
    return frame;
}

int hlmojo_link_depth(const hlmojo_IncludeLink *link)
{
    int depth = 0;
    for (; link; link = link->parent)
        ++depth;
    return depth;
}

const hlmojo_IncludeLink *hlmojo_link_at(const hlmojo_IncludeLink *link, int index)
{
    if (index < 0)
        return NULL;
    const int depth = hlmojo_link_depth(link);
    if (index >= depth)
        return NULL;
    for (int i = 0; i < depth - 1 - index; ++i)
        link = link->parent;
    return link;
}

int hlmojo_origin_map_push(hlmojo_OriginPool *pool,
                           hlmojo_OriginMapEntry **data, int *count, int *capacity,
                           unsigned int start, unsigned int end, hlmojo_Origin *origin)
{
    if (!pool || !data || !count || !capacity)
        return 0;

    if (*count >= *capacity)
    {
        int newCapacity = (*capacity == 0) ? 8 : (*capacity * 2);
        hlmojo_OriginMapEntry *grown = static_cast<hlmojo_OriginMapEntry *>(
            hlmojo_origin_alloc(pool, sizeof(hlmojo_OriginMapEntry) * newCapacity));
        if (!grown)
            return 0;
        if (*data && *count)
            memcpy(grown, *data, sizeof(hlmojo_OriginMapEntry) * *count);
        *data = grown;
        *capacity = newCapacity;
    }

    hlmojo_OriginMapEntry *entry = &(*data)[(*count)++];
    entry->start = start;
    entry->end = end;
    entry->origin = origin;
    return 1;
}

const hlmojo_OriginMapEntry *hlmojo_origin_map_find(const hlmojo_OriginMapEntry *data,
                                                    int count, unsigned int offset)
{
    const hlmojo_OriginMapEntry *fallback = NULL;
    for (int i = 0; i < count; ++i)
    {
        const hlmojo_OriginMapEntry *entry = &data[i];
        if (offset >= entry->start && offset < entry->end)
            return entry;
        // Tokens produced by '##' span several entries; remember the latest
        // entry that started at or before this offset as a paste fallback.
        if (entry->start <= offset)
            fallback = entry;
    }
    return fallback;
}
