/*
    pbrt source code Copyright(c) 1998-2012 Matt Pharr and Greg Humphreys.

    This file is part of pbrt.

    Redistribution and use in source and binary forms, with or without
    modification, are permitted provided that the following conditions are
    met:

    - Redistributions of source code must retain the above copyright
      notice, this list of conditions and the following disclaimer.

    - Redistributions in binary form must reproduce the above copyright
      notice, this list of conditions and the following disclaimer in the
      documentation and/or other materials provided with the distribution.

    THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS
    IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED
    TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A
    PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
    HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
    SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
    LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
    DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
    THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
    (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
    OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

 */

#if defined(_MSC_VER)
#pragma once
#endif

#ifndef PBRT_CORE_REPLAYCAPTURE_H
#define PBRT_CORE_REPLAYCAPTURE_H

// core/replaycapture.h*
//
// Transient geometry provenance for the mirror replay interface in
// integrators/replay.h.  Triangle::Intersect overwrites the source-triangle
// fields on every hit; TransformedPrimitive::Intersect snapshots the whole
// record, restores it if the child misses, and otherwise prepends its instance
// layer.  The replay interface enables this around each Scene::Intersect and
// immediately copies the result into a ReplayRecord, so nothing here points
// into a temporary MemoryArena or survives past the call.
//
// This is a single-threaded transient: replay runs its fixed rays serially.
#include "pbrt.h"
#include "transform.h"
class Primitive;

struct ReplayCapture {
    bool active;
    const Shape *meshShape;            // source TriangleMesh, or NULL
    int triangleIndex;                 // source triangle index, or -1
    int triangleVertex[3];             // source vertex indices into the mesh P
    bool alphaTexture;                 // source mesh had an alpha texture
    int numInstances;                  // TransformedPrimitive chain depth
    const Primitive *instancePrims[8]; // innermost first
    Transform instanceToWorld[8];      // innermost first, local-to-world
    ReplayCapture();
    void Reset();
    void ClearTriangle();
};

extern ReplayCapture gReplayCapture;

#endif // PBRT_CORE_REPLAYCAPTURE_H
