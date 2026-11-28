/********************************************************************************
*  This file is part of CinoLib                                                 *
*  Copyright(C) 2016: Marco Livesu                                              *
*                                                                               *
*  The MIT License                                                              *
*                                                                               *
*  Permission is hereby granted, free of charge, to any person obtaining a      *
*  copy of this software and associated documentation files (the "Software"),   *
*  to deal in the Software without restriction, including without limitation    *
*  the rights to use, copy, modify, merge, publish, distribute, sublicense,     *
*  and/or sell copies of the Software, and to permit persons to whom the        *
*  Software is furnished to do so, subject to the following conditions:         *
*                                                                               *
*  The above copyright notice and this permission notice shall be included in   *
*  all copies or substantial portions of the Software.                          *
*                                                                               *
*  THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR   *
*  IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,     *
*  FITNESS FOR A PARTICULAR PURPOSE AND NON INFRINGEMENT. IN NO EVENT SHALL THE *
*  AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER       *
*  LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING      *
*  FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS *
*  IN THE SOFTWARE.                                                             *
*********************************************************************************/
#ifndef CINO_MESH_EDIT_REPORT_H
#define CINO_MESH_EDIT_REPORT_H

#include <sys/types.h>
#include <vector>

namespace cinolib
{

enum MeshEditEventKind
{
    MEE_ADD    = 0, // an element was born at dense slot `to`
    MEE_REMOVE = 1, // the element occupying dense slot `from` is about to die
    MEE_SWAP   = 2  // elements occupying slots `from` and `to` exchanged ids
};

struct MeshEditEvent
{
    MeshEditEvent() : kind(MEE_ADD), from(0), to(0) {}
    MeshEditEvent(const MeshEditEventKind kind, const uint from, const uint to)
        : kind(kind), from(from), to(to) {}

    MeshEditEventKind kind;
    uint from;
    uint to;
};

// One ordered stream of local dense-id rewrites for a single mesh editing
// call. Vertices, edges and polygons have independent streams; replay each in
// event order:
//   ADD    : a new element occupies slot `to` (always the current tail)
//   REMOVE : the element currently in slot `from` is marked dead
//   SWAP   : elements in slots `from` and `to` exchange slots
// REMOVE events always reference the id requested by the caller, recorded
// before the compaction swap that actually frees the tail slot.
// Calls that pre-date this API keep working unchanged: they pass a null
// report and record nothing.
struct MeshEditReport
{
    void clear()
    {
        vert_events.clear();
        edge_events.clear();
        poly_events.clear();
    }

    std::vector<MeshEditEvent> vert_events;
    std::vector<MeshEditEvent> edge_events;
    std::vector<MeshEditEvent> poly_events;
};

}

#endif // CINO_MESH_EDIT_REPORT_H
