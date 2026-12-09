// Copyright (c) 2015, The Regents of the University of California (Regents)
// See LICENSE.txt for license details

#ifndef BUILDER_H_
#define BUILDER_H_

#include <algorithm>
#include <cinttypes>
#include <cstdlib>
#include <cstring>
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

  // Value placed in an inverse neighborhood for an edge sourced at u.
  // Unweighted: the neighbor is just the source node.  Weighted: the inverse
  // carries the same weight as the forward edge (mirrors GetSource in
  // MakeCSR's transpose pass).
  NodeID_ ReverseSource(NodeID_ u, NodeID_) { return u; }
  NodeWeight<NodeID_, WeightT_> ReverseSource(
      NodeID_ u, const NodeWeight<NodeID_, WeightT_>& dst) {
    return NodeWeight<NodeID_, WeightT_>(u, dst.w);
  }

  // Groups Edge records by source node in place with linear counting + cursor
  // swaps (no global sort).  A two-level blocked layout keeps the swap targets
  // cache-resident even when source ids are spread uniformly: level 1 partitions
  // by a coarse block of kFineNodes source ids, then each coarse region is
  // grouped by its fine id.  Returns prefix offsets src_off where bucket n is
  // the Edge-index range [src_off[n], src_off[n+1]).
  static pvector<SGOffset> GroupEdgesBySource(EdgeList &el,
                                             NodeID_ n_nodes) {
    const size_t num_edges = el.size();
    Edge *a = el.data();
    const int kFineBits = 10;
    const int kFineNodes = 1 << kFineBits;
    const int num_coarse = (static_cast<int64_t>(n_nodes) + kFineNodes - 1)
                           / kFineNodes;

    // Level 1: coarse partition by source block.
    pvector<NodeID_> coarse_cnt(num_coarse, 0);
    #pragma omp parallel for
    for (size_t i = 0; i < num_edges; i++)
      fetch_and_add(coarse_cnt[a[i].u >> kFineBits], 1);
    pvector<SGOffset> coarse_off = ParallelPrefixSum(coarse_cnt);
    {
      pvector<SGOffset> cur(coarse_off.begin(), coarse_off.end());
      for (size_t i = 0; i < num_edges; ++i) {
        while (true) {
          int k = static_cast<int>(a[i].u >> kFineBits);
          SGOffset j = cur[k];
          if (j >= coarse_off[k + 1])
            break;
          cur[k] = j + 1;
          if (j == static_cast<SGOffset>(i))
            break;
          std::swap(a[i], a[static_cast<size_t>(j)]);
        }
      }
    }

    // Level 2: group each coarse region by its fine source id and record the
    // global per-node prefix offsets.  Regions are disjoint, so the loop is
    // parallelizable under OpenMP (serial build runs it plainly).
    pvector<SGOffset> src_off(n_nodes + 1);
    #pragma omp parallel for
    for (int c = 0; c < num_coarse; c++) {
      size_t lo = static_cast<size_t>(coarse_off[c]);
      size_t hi = static_cast<size_t>(coarse_off[c + 1]);
      NodeID_ base = static_cast<NodeID_>(
          static_cast<int64_t>(c) * kFineNodes);
      int local_keys = std::min(kFineNodes,
                                static_cast<int>(static_cast<int64_t>(n_nodes)
                                                 - base));
      pvector<NodeID_> fine_cnt(local_keys, 0);
      for (size_t i = lo; i < hi; i++)
        fine_cnt[a[i].u - base]++;
      pvector<SGOffset> fine_off = ParallelPrefixSum(fine_cnt);
      {
        pvector<SGOffset> cur(fine_off.begin(), fine_off.end());
        for (size_t i = lo; i < hi; ++i) {
          while (true) {
            int k = a[i].u - base;
            SGOffset j = cur[k];  // local offset within the region
            if (j >= fine_off[k + 1])
              break;
            cur[k] = j + 1;
            size_t gj = lo + static_cast<size_t>(j);
            if (gj == i)
              break;
            std::swap(a[i], a[gj]);
          }
        }
      }
      for (int k = 0; k <= local_keys; k++)
        src_off[base + k] = static_cast<SGOffset>(lo) + fine_off[k];
    }
    src_off[n_nodes] = static_cast<SGOffset>(num_edges);
    return src_off;
  }

  // Sorts each segment, removes duplicate neighbor nodes and self loops, then
  // compacts survivors to a fresh prefix-sum layout at the front of store.
  // Same per-node operations and survivor ordering as SquishCSR, so the
  // resulting bytes match the default MakeCSR + SquishGraph path.
  pvector<SGOffset> SquishSegmentsInPlace(DestID_ *store,
                                         const pvector<SGOffset> &seg_off) {
    NodeID_ n_nodes = static_cast<NodeID_>(seg_off.size() - 1);
    pvector<NodeID_> deg(n_nodes);
    #pragma omp parallel for
    for (NodeID_ n = 0; n < n_nodes; n++) {
      DestID_ *b = store + seg_off[n];
      DestID_ *e = store + seg_off[n + 1];
      std::sort(b, e);
      DestID_ *ne = std::unique(b, e);
      ne = std::remove(b, ne, n);
      deg[n] = static_cast<NodeID_>(ne - b);
    }
    pvector<SGOffset> compact_off = ParallelPrefixSum(deg);
    for (NodeID_ n = 0; n < n_nodes; n++) {
      if (deg[n] != 0)
        std::memmove(store + compact_off[n], store + seg_off[n],
                     static_cast<size_t>(deg[n]) * sizeof(DestID_));
    }
    return compact_off;
  }

  /*
  In-Place Graph Building Steps (low-memory -m path)
    Reuses the EdgeList buffer as the CSR neighbor storage (an Edge record is
    at least as large as one DestID), keeping peak memory near the EdgeList.
    It avoids the previous implementation's global edge sort and binary
    searches:
      1. count destination degrees (symmetrized layout); source degrees come
         out of the blocked grouping prefix
      2. linear two-level in-place grouping of edges by source (counting swaps)
      3. pack Edge records into DestID slots inside the same buffer
      4a. directed: squish the forward segments, then derive the sorted
          inverse CSR by transposing the compact forward graph
      4b. symmetrized: enlarge segments to hold reverse candidates, move the
          forward entries to segment tails, fill head gaps with reverse
          candidates, then squish each segment once
    The returned CSR is already sorted/deduped/self-loop-free with the exact
    survivor and weight semantics of the default builder.
  */
  void MakeCSRInPlace(EdgeList &el, DestID_*** index, DestID_** neighs,
                      DestID_*** inv_index, DestID_** inv_neighs) {
    const NodeID_ n_nodes = num_nodes_;
    const size_t num_edges = el.size();
    const size_t edge_capacity = el.capacity();
    Edge *a = el.data();

    // Destination counts are needed for the symmetrized segment layout;
    // source counts come from the grouping prefix returned below.
    pvector<NodeID_> in_cnt(n_nodes, 0);
    #pragma omp parallel for
    for (size_t i = 0; i < num_edges; i++)
      fetch_and_add(in_cnt[static_cast<NodeID_>(a[i].v)], 1);

    pvector<SGOffset> src_off = GroupEdgesBySource(el, n_nodes);

    // Pack grouped Edge records into DestID slots at the start of the same
    // buffer.  Each Edge is copied to a local before its destination is read;
    // the sequential DestID write at slot i stays behind the unread Edge
    // records because sizeof(DestID_) <= sizeof(Edge).
    DestID_ *store = reinterpret_cast<DestID_*>(a);
    for (size_t i = 0; i < num_edges; i++) {
      Edge e = a[i];
      store[i] = e.v;
    }
    el.leak();  // ownership of the buffer transfers to `store` and the graph
    if (store == nullptr)
      store = new DestID_[1];  // empty edgelist: keep a valid neighbor block

    if (!symmetrize_) {
      // Directed graph: squish the forward CSR ...
      pvector<SGOffset> out_off = SquishSegmentsInPlace(store, src_off);
      SGOffset num_out = out_off[n_nodes];
      *neighs = store;
      *index = CSRGraph<NodeID_, DestID_, invert>::GenIndex(out_off, store);
      if (invert) {
        // ... and derive the inverse CSR by transposing the compact, sorted
        // forward graph.  Ascending source iteration makes each inverse
        // segment arrive already sorted by source node.
        pvector<NodeID_> inv_cnt(n_nodes, 0);
        for (SGOffset i = 0; i < num_out; i++)
          inv_cnt[static_cast<NodeID_>(store[i])]++;
        pvector<SGOffset> in_off = ParallelPrefixSum(inv_cnt);
        DestID_ *inv_store = new DestID_[in_off[n_nodes]];
        pvector<SGOffset> cur(in_off.begin(), in_off.end());
        for (NodeID_ u = 0; u < n_nodes; u++) {
          for (SGOffset i = out_off[u]; i < out_off[u + 1]; i++) {
            DestID_ fwd = store[i];
            NodeID_ v = static_cast<NodeID_>(fwd);
            inv_store[cur[v]++] = ReverseSource(u, fwd);
          }
        }
        *inv_neighs = inv_store;
        *inv_index = CSRGraph<NodeID_, DestID_, invert>::GenIndex(in_off,
                                                                 inv_store);
      }
    } else {
      // Symmetrized graph: every raw edge contributes a forward candidate to
      // its source bucket and a reverse candidate to its destination bucket.
      pvector<NodeID_> seg_cnt(n_nodes);
      for (NodeID_ n = 0; n < n_nodes; n++)
        seg_cnt[n] = static_cast<NodeID_>(src_off[n + 1] - src_off[n])
                     + in_cnt[n];
      pvector<SGOffset> sym_off = ParallelPrefixSum(seg_cnt);
      SGOffset total = sym_off[n_nodes];  // == 2 * num_edges

      size_t needed_bytes = static_cast<size_t>(total) * sizeof(DestID_);
      size_t have_bytes = edge_capacity * sizeof(Edge);
      if (have_bytes < needed_bytes) {
        store = static_cast<DestID_*>(std::realloc(store, needed_bytes));
        if (store == nullptr) {
          std::cout << "Call to realloc() failed" << std::endl;
          exit(-33);
        }
      }

      // Relocate each bucket's packed forward entries to the TAIL of its
      // enlarged segment, leaving in_cnt[n] head slots for reverse entries.
      // Buckets are processed backwards and memmove handles the right shift.
      for (NodeID_ n = n_nodes - 1; n >= 0; n--) {
        size_t len = static_cast<size_t>(src_off[n + 1] - src_off[n]);
        if (len == 0)
          continue;
        std::memmove(store + sym_off[n] + static_cast<SGOffset>(in_cnt[n]),
                     store + src_off[n], len * sizeof(DestID_));
      }

      // Fill the head gaps with reverse candidates (same weights as the
      // corresponding forward entries).
      pvector<SGOffset> fill_cur(sym_off.begin(), sym_off.end());
      for (NodeID_ u = 0; u < n_nodes; u++) {
        for (SGOffset i = sym_off[u] + static_cast<SGOffset>(in_cnt[u]);
             i < sym_off[u + 1]; i++) {
          DestID_ fwd = store[i];
          NodeID_ v = static_cast<NodeID_>(fwd);
          store[fill_cur[v]++] = ReverseSource(u, fwd);
        }
      }

      // One canonical squish of the full expanded segments reproduces the
      // default symmetrize + SquishCSR result, including duplicate edges,
      // self loops and differing weights on the two directions of a pair.
      pvector<SGOffset> final_off = SquishSegmentsInPlace(store, sym_off);
      *neighs = store;
      *index = CSRGraph<NodeID_, DestID_, invert>::GenIndex(final_off, store);
    }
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
