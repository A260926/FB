// Copyright (c) 2015, The Regents of the University of California (Regents)
// See LICENSE.txt for license details

#ifndef BUILDER_H_
#define BUILDER_H_

#include <algorithm>
#include <cinttypes>
#include <fstream>
#include <functional>
#include <type_traits>
#include <utility>

#include "command_line.h"
#include "generator.h"
#include "graph.h"
#include "platform_atomics.h"
#include "pvector.h"
#include "reader.h"
#include "timer.h"
#include "util.h"


/*
GAP Benchmark Suite
Class:  BuilderBase
Author: Scott Beamer

Given arguments from the command line (cli), returns a built graph
 - MakeGraph() will parse cli and obtain edgelist to call
   MakeGraphFromEL(edgelist) to perform the actual graph construction
 - edgelist can be from file (Reader) or synthetically generated (Generator)
 - Common case: BuilderBase typedef'd (w/ params) to be Builder (benchmark.h)
*/


template <typename NodeID_, typename DestID_ = NodeID_,
          typename WeightT_ = NodeID_, bool invert = true>
class BuilderBase {
  typedef EdgePair<NodeID_, DestID_> Edge;
  typedef pvector<Edge> EdgeList;

  const CLBase &cli_;
  bool symmetrize_;
  bool needs_weights_;
  bool in_place_ = false;
  int64_t num_nodes_ = -1;

 public:
  explicit BuilderBase(const CLBase &cli) : cli_(cli) {
    symmetrize_ = cli_.symmetrize();
    needs_weights_ = !std::is_same<NodeID_, DestID_>::value;
    in_place_ = cli_.in_place();
  }

  DestID_ GetSource(EdgePair<NodeID_, NodeID_> e) {
    return e.u;
  }

  DestID_ GetSource(EdgePair<NodeID_, NodeWeight<NodeID_, WeightT_>> e) {
    return NodeWeight<NodeID_, WeightT_>(e.u, e.v.w);
  }

  NodeID_ FindMaxNodeID(const EdgeList &el) {
    NodeID_ max_seen = 0;
    #pragma omp parallel for reduction(max : max_seen)
    for (auto it = el.begin(); it < el.end(); it++) {
      Edge e = *it;
      max_seen = std::max(max_seen, e.u);
      max_seen = std::max(max_seen, (NodeID_) e.v);
    }
    return max_seen;
  }

  pvector<NodeID_> CountDegrees(const EdgeList &el, bool transpose) {
    pvector<NodeID_> degrees(num_nodes_, 0);
    #pragma omp parallel for
    for (auto it = el.begin(); it < el.end(); it++) {
      Edge e = *it;
      if (symmetrize_ || (!symmetrize_ && !transpose))
        fetch_and_add(degrees[e.u], 1);
      if ((symmetrize_ && !in_place_) || (!symmetrize_ && transpose))
        fetch_and_add(degrees[(NodeID_) e.v], 1);
    }
    return degrees;
  }

  static
  pvector<SGOffset> PrefixSum(const pvector<NodeID_> &degrees) {
    pvector<SGOffset> sums(degrees.size() + 1);
    SGOffset total = 0;
    for (size_t n=0; n < degrees.size(); n++) {
      sums[n] = total;
      total += degrees[n];
    }
    sums[degrees.size()] = total;
    return sums;
  }

  static
  pvector<SGOffset> ParallelPrefixSum(const pvector<NodeID_> &degrees) {
    const size_t block_size = 1<<20;
    const size_t num_blocks = (degrees.size() + block_size - 1) / block_size;
    pvector<SGOffset> local_sums(num_blocks);
    #pragma omp parallel for
    for (size_t block=0; block < num_blocks; block++) {
      SGOffset lsum = 0;
      size_t block_end = std::min((block + 1) * block_size, degrees.size());
      for (size_t i=block * block_size; i < block_end; i++)
        lsum += degrees[i];
      local_sums[block] = lsum;
    }
    pvector<SGOffset> bulk_prefix(num_blocks+1);
    SGOffset total = 0;
    for (size_t block=0; block < num_blocks; block++) {
      bulk_prefix[block] = total;
      total += local_sums[block];
    }
    bulk_prefix[num_blocks] = total;
    pvector<SGOffset> prefix(degrees.size() + 1);
    #pragma omp parallel for
    for (size_t block=0; block < num_blocks; block++) {
      SGOffset local_total = bulk_prefix[block];
      size_t block_end = std::min((block + 1) * block_size, degrees.size());
      for (size_t i=block * block_size; i < block_end; i++) {
        prefix[i] = local_total;
        local_total += degrees[i];
      }
    }
    prefix[degrees.size()] = bulk_prefix[num_blocks];
    return prefix;
  }

  // Removes self-loops and redundant edges
  // Side effect: neighbor IDs will be sorted
  void SquishCSR(const CSRGraph<NodeID_, DestID_, invert> &g, bool transpose,
                 DestID_*** sq_index, DestID_** sq_neighs) {
    pvector<NodeID_> diffs(g.num_nodes());
    DestID_ *n_start, *n_end;
    #pragma omp parallel for private(n_start, n_end)
    for (NodeID_ n=0; n < g.num_nodes(); n++) {
      if (transpose) {
        n_start = g.in_neigh(n).begin();
        n_end = g.in_neigh(n).end();
      } else {
        n_start = g.out_neigh(n).begin();
        n_end = g.out_neigh(n).end();
      }
      std::sort(n_start, n_end);
      DestID_ *new_end = std::unique(n_start, n_end);
      new_end = std::remove(n_start, new_end, n);
      diffs[n] = new_end - n_start;
    }
    pvector<SGOffset> sq_offsets = ParallelPrefixSum(diffs);
    *sq_neighs = new DestID_[sq_offsets[g.num_nodes()]];
    *sq_index = CSRGraph<NodeID_, DestID_>::GenIndex(sq_offsets, *sq_neighs);
    #pragma omp parallel for private(n_start)
    for (NodeID_ n=0; n < g.num_nodes(); n++) {
      if (transpose)
        n_start = g.in_neigh(n).begin();
      else
        n_start = g.out_neigh(n).begin();
      std::copy(n_start, n_start+diffs[n], (*sq_index)[n]);
    }
  }

  CSRGraph<NodeID_, DestID_, invert> SquishGraph(
      const CSRGraph<NodeID_, DestID_, invert> &g) {
    DestID_ **out_index, *out_neighs, **in_index, *in_neighs;
    SquishCSR(g, false, &out_index, &out_neighs);
    if (g.directed()) {
      if (invert)
        SquishCSR(g, true, &in_index, &in_neighs);
      return CSRGraph<NodeID_, DestID_, invert>(g.num_nodes(), out_index,
                                                out_neighs, in_index,
                                                in_neighs);
    } else {
      return CSRGraph<NodeID_, DestID_, invert>(g.num_nodes(), out_index,
                                                out_neighs);
    }
  }

  /*
  In-Place Graph Building Steps
    - Count the outgoing degree of every vertex over the raw edge list and
      prefix-sum the counts. This is linear work, like MakeCSR; it replaces
      the old builder's O(E log E) sort of the whole edge list by (source,
      destination), which dominated the -m build time.
    - Scatter each edge's destination into its source's bucket. The
      destinations go to a separate buffer because the edge list is still
      being read and, for weighted graphs, an edge and a destination differ
      in size. That buffer is only edge-sized, so it stays small.
    - Sort each bucket and drop self loops and duplicate destinations.
      Buckets are sorted by (destination, weight) and deduplicated by
      destination alone, so for repeated (u,v) pairs the smallest weight
      survives. This mirrors SquishGraph, which likewise keeps the smallest
      weight. Then compact the survivors to the front.
    - Finish the outgoing CSR, reusing the edge list's allocation for the
      neighbor array when it is large enough (the same trick the original
      builder used). This is what keeps -m's peak below the default
      builder, which holds the edge list and a freshly allocated CSR.
    - If symmetrizing, reserve a reverse of every incoming edge in each
      bucket, scatter those reverses into the reserved space, and squish
      again. Seeding both directions with every edge and keeping the
      minimum weight reproduces non-in-place symmetrization exactly, with
      linear work rather than a binary search per edge.
  */

  // Removes self loops and duplicate destinations from one sorted bucket,
  // returning the end of the surviving range. Duplicates are collapsed by
  // destination; because the bucket is sorted by (destination, weight),
  // std::unique keeps the smallest weight for each destination.
  static DestID_* SquishBucket(DestID_ *start, DestID_ *end, NodeID_ n) {
    std::sort(start, end);
    DestID_ *new_end = std::unique(start, end);
    DestID_ *out = start;
    for (DestID_ *it = start; it < new_end; it++)
      if (static_cast<NodeID_>(*it) != n)
        *out++ = *it;
    return out;
  }

  // Sorts and squishes every bucket in place, writing each vertex's
  // surviving out-degree into degrees.
  void SquishBuckets(DestID_ *neighs, const pvector<SGOffset> &offsets,
                     NodeID_ num_nodes, pvector<NodeID_> &degrees) {
    #pragma omp parallel for
    for (NodeID_ n = 0; n < num_nodes; n++) {
      DestID_ *start = neighs + offsets[n];
      DestID_ *end = SquishBucket(start, neighs + offsets[n+1], n);
      degrees[n] = static_cast<NodeID_>(end - start);
    }
  }

  // Slides every bucket down to a compact set of offsets. Starts only move
  // down and buckets are visited low to high, so a bucket is copied before
  // a later one can overwrite it.
  static void CompactBuckets(DestID_ *neighs, pvector<SGOffset> &offsets,
                             const pvector<NodeID_> &degrees,
                             NodeID_ num_nodes) {
    SGOffset tail = 0;
    for (NodeID_ n = 0; n < num_nodes; n++) {
      SGOffset start = offsets[n];
      NodeID_ deg = degrees[n];
      if (tail != start)
        std::memmove(neighs + tail, neighs + start, deg * sizeof(DestID_));
      offsets[n] = tail;
      tail += deg;
    }
    offsets[num_nodes] = tail;
  }

  // Resizes a malloc-based neighbor array (realloc, never throws).
  static DestID_* ResizeNeighs(DestID_ *neighs, SGOffset num_elems) {
    size_t bytes = num_elems * sizeof(DestID_);
    DestID_ *resized = static_cast<DestID_*>(
        std::realloc(neighs, bytes != 0 ? bytes : sizeof(DestID_)));
    if (resized == nullptr) {
      std::cout << "Call to realloc() failed" << std::endl;
      exit(-33);
    }
    return resized;
  }

  // Allocates num_elems DestIDs from the heap (never zero-sized, which is
  // not portable). These grow via realloc in the symmetrize path, matching
  // the original builder, and are handed to the graph as its neighbor
  // array.
  static DestID_* AllocNeighs(SGOffset num_elems) {
    size_t bytes = num_elems * sizeof(DestID_);
    DestID_ *neighs = static_cast<DestID_*>(
        std::malloc(bytes != 0 ? bytes : sizeof(DestID_)));
    if (neighs == nullptr) {
      std::cout << "Call to malloc() failed" << std::endl;
      exit(-33);
    }
    return neighs;
  }

  // Returns the edge list's buffer as a neighbor array of num_elems, if
  // that buffer is large enough; otherwise releases the edge list first
  // and allocates a fresh array. Reusing the edge list's allocation avoids
  // holding an extra edge-sized block alongside the finished graph.
  static DestID_* TakeNeighborStorage(EdgeList &el, SGOffset num_elems) {
    size_t bytes = num_elems * sizeof(DestID_);
    if (bytes <= el.capacity() * sizeof(Edge)) {
      DestID_ *out = reinterpret_cast<DestID_*>(el.data());
      el.leak();   // the graph now owns the edge list's storage
      return out;
    }
    el = EdgeList();   // free the edge list before allocating the graph
    return AllocNeighs(num_elems);
  }

  // Builds inv_neighs/inv_index (the transpose) from a finished outgoing
  // CSR graph. Outgoing buckets are sorted and are visited in increasing
  // source order, so every incoming bucket comes out sorted as well.
  void BuildInverse(DestID_ *out_neighs, const pvector<SGOffset> &offsets,
                    NodeID_ num_nodes, DestID_ ***inv_index,
                    DestID_ **inv_neighs) {
    pvector<NodeID_> indegrees(num_nodes, 0);
    for (NodeID_ u = 0; u < num_nodes; u++)
      for (SGOffset i = offsets[u]; i < offsets[u+1]; i++)
        indegrees[static_cast<NodeID_>(out_neighs[i])]++;
    pvector<SGOffset> inoffsets = ParallelPrefixSum(indegrees);
    *inv_neighs = AllocNeighs(inoffsets[num_nodes]);
    *inv_index = CSRGraph<NodeID_, DestID_>::GenIndex(inoffsets, *inv_neighs);
    pvector<SGOffset> cursor(inoffsets.begin(), inoffsets.end() - 1);
    for (NodeID_ u = 0; u < num_nodes; u++) {
      for (SGOffset i = offsets[u]; i < offsets[u+1]; i++) {
        DestID_ d = out_neighs[i];
        NodeID_ v = static_cast<NodeID_>(d);
        (*inv_neighs)[cursor[v]++] =
            GetSource(EdgePair<NodeID_, DestID_>(u, d));
      }
    }
  }

  void MakeCSRInPlace(EdgeList &el, DestID_*** index, DestID_** neighs,
                      DestID_*** inv_index, DestID_** inv_neighs) {
    size_t num_edges = el.size();
    pvector<SGOffset> offsets;
    {  // count outgoing degrees, then free the per-vertex counts
      pvector<NodeID_> out_counts(num_nodes_, 0);
      #pragma omp parallel for
      for (size_t i = 0; i < num_edges; i++)
        fetch_and_add(out_counts[el[i].u], 1);
      offsets = ParallelPrefixSum(out_counts);
    }
    // Scatter each destination into its source's bucket.
    DestID_ *dests = AllocNeighs(num_edges);
    #pragma omp parallel for
    for (size_t i = 0; i < num_edges; i++) {
      Edge e = el[i];
      dests[fetch_and_add(offsets[e.u], 1)] = e.v;
    }
    // The scatter advanced offsets to bucket ends; restore bucket starts.
    for (NodeID_ n = num_nodes_; n > 0; n--)
      offsets[n] = offsets[n-1];
    offsets[0] = 0;
    // Squish the forward edges into dests[0..sum(out_degrees)).
    pvector<NodeID_> out_degrees(num_nodes_);
    SquishBuckets(dests, offsets, num_nodes_, out_degrees);
    CompactBuckets(dests, offsets, out_degrees, num_nodes_);
    if (!symmetrize_) {
      // Move the squished edges into the final CSR array.
      DestID_ *out = TakeNeighborStorage(el, offsets[num_nodes_]);
      #pragma omp parallel for
      for (NodeID_ u = 0; u < num_nodes_; u++)
        std::memcpy(out + offsets[u], dests + offsets[u],
                    out_degrees[u] * sizeof(DestID_));
      std::free(dests);
      *neighs = out;
      *index = CSRGraph<NodeID_, DestID_>::GenIndex(offsets, *neighs);
      if (invert)
        BuildInverse(*neighs, offsets, num_nodes_, inv_index, inv_neighs);
      return;
    }
    // Symmetrize. Reserve a reverse for every incoming edge, so each bucket
    // grows by its in-degree.
    pvector<SGOffset> total_offsets;
    {
      pvector<NodeID_> in_counts(num_nodes_, 0);
      for (NodeID_ u = 0; u < num_nodes_; u++)
        for (SGOffset i = offsets[u]; i < offsets[u+1]; i++)
          in_counts[static_cast<NodeID_>(dests[i])]++;
      pvector<NodeID_> total_degrees(num_nodes_);
      for (NodeID_ n = 0; n < num_nodes_; n++)
        total_degrees[n] = out_degrees[n] + in_counts[n];
      total_offsets = ParallelPrefixSum(total_degrees);
    }
    SGOffset total_edges = total_offsets[num_nodes_];
    // If the edge list's buffer can hold the finished graph, build it
    // there; otherwise grow the destination buffer in place with realloc.
    // Either way no more than one edge-sized array is live at a time.
    DestID_ *all;
    bool reuse_el = total_edges * sizeof(DestID_) <= el.capacity() * sizeof(Edge);
    if (reuse_el) {
      // The finished graph fits in the edge list's buffer, so build it
      // there. The forward edges are copied from the separate destination
      // buffer, which is freed right after.
      all = reinterpret_cast<DestID_*>(el.data());
      el.leak();
      #pragma omp parallel for
      for (NodeID_ u = 0; u < num_nodes_; u++)
        std::memcpy(all + total_offsets[u], dests + offsets[u],
                    out_degrees[u] * sizeof(DestID_));
      std::free(dests);
    } else {
      // Otherwise grow the destination buffer in place. The forward edges
      // then live in the same allocation they are moving within, so shift
      // them right high-to-low to avoid overwriting unread edges.
      el = EdgeList();
      all = static_cast<DestID_*>(std::realloc(
          dests, total_edges * sizeof(DestID_)));
      if (all == nullptr) {
        std::cout << "Call to realloc() failed" << std::endl;
        exit(-33);
      }
      for (NodeID_ n = num_nodes_; n > 0; n--) {
        NodeID_ u = n - 1;
        std::memmove(all + total_offsets[u], all + offsets[u],
                     out_degrees[u] * sizeof(DestID_));
      }
    }
    dests = nullptr;
    pvector<SGOffset> cursor(num_nodes_);
    for (NodeID_ n = 0; n < num_nodes_; n++)
      cursor[n] = total_offsets[n] + out_degrees[n];
    for (NodeID_ u = 0; u < num_nodes_; u++) {
      for (SGOffset i = total_offsets[u];
           i < total_offsets[u] + out_degrees[u]; i++) {
        DestID_ d = all[i];
        NodeID_ v = static_cast<NodeID_>(d);
        all[cursor[v]++] = GetSource(EdgePair<NodeID_, DestID_>(u, d));
      }
    }
    pvector<NodeID_> final_degrees(num_nodes_);
    SquishBuckets(all, total_offsets, num_nodes_, final_degrees);
    CompactBuckets(all, total_offsets, final_degrees, num_nodes_);
    if (!reuse_el && total_offsets[num_nodes_] < total_edges)
      all = ResizeNeighs(all, total_offsets[num_nodes_]);
    *neighs = all;
    *index = CSRGraph<NodeID_, DestID_>::GenIndex(total_offsets, *neighs);
  }

  /*
  Graph Building Steps (for CSR):
    - Read edgelist once to determine vertex degrees (CountDegrees)
    - Determine vertex offsets by a prefix sum (ParallelPrefixSum)
    - Allocate storage and set points according to offsets (GenIndex)
    - Copy edges into storage
  */
  void MakeCSR(const EdgeList &el, bool transpose, DestID_*** index,
               DestID_** neighs) {
    pvector<NodeID_> degrees = CountDegrees(el, transpose);
    pvector<SGOffset> offsets = ParallelPrefixSum(degrees);
    *neighs = new DestID_[offsets[num_nodes_]];
    *index = CSRGraph<NodeID_, DestID_>::GenIndex(offsets, *neighs);
    #pragma omp parallel for
    for (auto it = el.begin(); it < el.end(); it++) {
      Edge e = *it;
      if (symmetrize_ || (!symmetrize_ && !transpose))
        (*neighs)[fetch_and_add(offsets[e.u], 1)] = e.v;
      if (symmetrize_ || (!symmetrize_ && transpose))
        (*neighs)[fetch_and_add(offsets[static_cast<NodeID_>(e.v)], 1)] =
            GetSource(e);
    }
  }

  CSRGraph<NodeID_, DestID_, invert> MakeGraphFromEL(EdgeList &el) {
    DestID_ **index = nullptr, **inv_index = nullptr;
    DestID_ *neighs = nullptr, *inv_neighs = nullptr;
    Timer t;
    t.Start();
    if (num_nodes_ == -1)
      num_nodes_ = FindMaxNodeID(el)+1;
    if (needs_weights_)
      Generator<NodeID_, DestID_, WeightT_>::InsertWeights(el);
    if (in_place_) {
      MakeCSRInPlace(el, &index, &neighs, &inv_index, &inv_neighs);
    } else {
      MakeCSR(el, false, &index, &neighs);
      if (!symmetrize_ && invert) {
        MakeCSR(el, true, &inv_index, &inv_neighs);
      }
    }
    t.Stop();
    PrintTime("Build Time", t.Seconds());
    if (symmetrize_)
      return CSRGraph<NodeID_, DestID_, invert>(num_nodes_, index, neighs);
    else
      return CSRGraph<NodeID_, DestID_, invert>(num_nodes_, index, neighs,
                                                inv_index, inv_neighs);
  }

  CSRGraph<NodeID_, DestID_, invert> MakeGraph() {
    CSRGraph<NodeID_, DestID_, invert> g;
    {  // extra scope to trigger earlier deletion of el (save memory)
      EdgeList el;
      if (cli_.filename() != "") {
        Reader<NodeID_, DestID_, WeightT_, invert> r(cli_.filename());
        if ((r.GetSuffix() == ".sg") || (r.GetSuffix() == ".wsg")) {
          return r.ReadSerializedGraph();
        } else {
          el = r.ReadFile(needs_weights_);
        }
      } else if (cli_.scale() != -1) {
        Generator<NodeID_, DestID_> gen(cli_.scale(), cli_.degree());
        el = gen.GenerateEL(cli_.uniform());
      }
      g = MakeGraphFromEL(el);
    }
    if (in_place_)
      return g;
    else
      return SquishGraph(g);
  }

  // Relabels (and rebuilds) graph by order of decreasing degree
  static
  CSRGraph<NodeID_, DestID_, invert> RelabelByDegree(
      const CSRGraph<NodeID_, DestID_, invert> &g) {
    if (g.directed()) {
      std::cout << "Cannot relabel directed graph" << std::endl;
      std::exit(-11);
    }
    Timer t;
    t.Start();
    typedef std::pair<int64_t, NodeID_> degree_node_p;
    pvector<degree_node_p> degree_id_pairs(g.num_nodes());
    #pragma omp parallel for
    for (NodeID_ n=0; n < g.num_nodes(); n++)
      degree_id_pairs[n] = std::make_pair(g.out_degree(n), n);
    std::sort(degree_id_pairs.begin(), degree_id_pairs.end(),
              std::greater<degree_node_p>());
    pvector<NodeID_> degrees(g.num_nodes());
    pvector<NodeID_> new_ids(g.num_nodes());
    #pragma omp parallel for
    for (NodeID_ n=0; n < g.num_nodes(); n++) {
      degrees[n] = degree_id_pairs[n].first;
      new_ids[degree_id_pairs[n].second] = n;
    }
    pvector<SGOffset> offsets = ParallelPrefixSum(degrees);
    DestID_* neighs = new DestID_[offsets[g.num_nodes()]];
    DestID_** index = CSRGraph<NodeID_, DestID_>::GenIndex(offsets, neighs);
    #pragma omp parallel for
    for (NodeID_ u=0; u < g.num_nodes(); u++) {
      for (NodeID_ v : g.out_neigh(u))
        neighs[offsets[new_ids[u]]++] = new_ids[v];
      std::sort(index[new_ids[u]], index[new_ids[u]+1]);
    }
    t.Stop();
    PrintTime("Relabel", t.Seconds());
    return CSRGraph<NodeID_, DestID_, invert>(g.num_nodes(), index, neighs);
  }
};

#endif  // BUILDER_H_
