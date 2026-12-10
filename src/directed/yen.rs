//! Compute k-shortest paths using [Yen's search
//! algorithm](https://en.wikipedia.org/wiki/Yen%27s_algorithm).
#![expect(
    clippy::cast_possible_truncation,
    reason = "node ids and offsets are u32 while tables are indexed by usize, and hashes are \
              truncated to a slot index; the tables only grow as far as the reachable graph"
)]

use num_traits::Zero;
use std::cmp::{Ordering, Reverse};
use std::collections::BinaryHeap;
use std::hash::{Hash, Hasher};

use rustc_hash::FxHasher;

/// A representation of a path.
#[derive(Eq, PartialEq, Debug)]
struct Path<N: Eq + Hash + Clone, C: Zero + Ord + Copy> {
    /// The nodes along the path
    nodes: Vec<N>,
    /// The total cost of the path
    cost: C,
    /// Index of the node at which this path leaves the path it was derived from. Every
    /// deviation before that point belongs to an ancestor and has already been considered.
    spur_index: usize,
}

impl<N, C> PartialOrd for Path<N, C>
where
    N: Eq + Hash + Clone,
    C: Zero + Ord + Copy,
{
    fn partial_cmp(&self, other: &Self) -> Option<Ordering> {
        Some(self.cmp(other))
    }
}

impl<N, C> Ord for Path<N, C>
where
    N: Eq + Hash + Clone,
    C: Zero + Ord + Copy,
{
    fn cmp(&self, other: &Self) -> Ordering {
        // Compare costs first, then amount of nodes
        let cmp = self.cost.cmp(&other.cost);
        match cmp {
            Ordering::Equal => self.nodes.len().cmp(&other.nodes.len()),
            _ => cmp,
        }
    }
}

/// Compute the k-shortest paths using the [Yen's search
/// algorithm](https://en.wikipedia.org/wiki/Yen%27s_algorithm).
///
/// The `k`-shortest paths starting from `start` up to a node for which `success` returns `true`
/// are computed along with their total cost. The result is return as a vector of (path, cost).
///
/// - `start` is the starting node.
/// - `successors` returns a list of successors for a given node, along with the cost of moving from
///   the node to the successor. Costs MUST be positive.
/// - `success` checks weather the goal has been reached.
/// - `k` is the amount of paths requests, including the shortest one.
///
/// The returned paths include both the start and the end node and are ordered by their costs
/// starting with the lowest cost (paths of equal cost are ordered by number of nodes). If there
/// exist less paths than requested, only the existing ones (if any) are returned.
///
/// The whole search reuses internal workspaces: the successor function is called at most once
/// per distinct node, and the search allocates a small, bounded number of blocks regardless of
/// `k` or of how large the graph is.
///
/// # Example
/// We will search the 3 shortest paths from node C to node H. See
/// <https://en.wikipedia.org/wiki/Yen's_algorithm#Example> for a visualization.
///
/// ```
/// use pathfinding::prelude::yen;
/// // Find 3 shortest paths from 'c' to 'h'
/// let paths = yen(
///     &'c',
///     |c| match c {
///         'c' => vec![('d', 3), ('e', 2)],
///         'd' => vec![('f', 4)],
///         'e' => vec![('d', 1), ('f', 2), ('g', 3)],
///         'f' => vec![('g', 2), ('h', 1)],
///         'g' => vec![('h', 2)],
///         'h' => vec![],
///         _ => panic!(""),
///         },
///         |c| *c == 'h',
/// 3);
/// assert_eq!(paths.len(), 3);
/// assert_eq!(paths[0], (vec!['c', 'e', 'f', 'h'], 5));
/// assert_eq!(paths[1], (vec!['c', 'e', 'g', 'h'], 7));
/// assert_eq!(paths[2], (vec!['c', 'd', 'f', 'h'], 8));
///
/// // An example of a graph that has no path from 'c' to 'h'.
/// let empty = yen(
///     &'c',
///     |c| match c {
///         'c' => vec![('d', 3)],
///         'd' => vec![],
///         _ => panic!(""),
///     },
///     |c| *c == 'h',
///     2);
/// assert!(empty.is_empty());
/// ```
///
/// # Parallel edges
///
/// A path is a sequence of nodes, so two routes differing only in which of several edges
/// between the same pair of nodes they take are the same path. Where more than one edge joins
/// two nodes, the cheaper one is the one taken, and the others are never reported: on the graph
/// below there is one path from `A` to `B`, not two, and asking for `k = 2` returns one.
///
/// ```
/// use pathfinding::prelude::yen;
///
/// let two_roads = |c: &char| match c {
///     'A' => vec![('B', 3), ('B', 2)],
///     _ => vec![],
/// };
/// let routes = yen(&'A', two_roads, |c| *c == 'B', 2);
/// assert_eq!(routes, vec![(vec!['A', 'B'], 2)]);
/// ```
///
/// When the edges themselves matter, put enough into the node to tell them apart. Carrying the
/// edge a node was reached by makes the two routes different paths, and both are then found:
///
/// ```
/// use pathfinding::prelude::yen;
///
/// // Two roads from A to B, costing 3 and 2. A node is a town plus the road reached it by,
/// // which the starting town has none of.
/// let roads = [('A', 'B', 3), ('A', 'B', 2)];
/// let successors = |&(town, _): &(char, Option<usize>)| {
///     roads
///         .iter()
///         .enumerate()
///         .filter(move |(_, (from, _, _))| *from == town)
///         .map(|(road, &(_, to, cost))| ((to, Some(road)), cost))
///         .collect::<Vec<_>>()
/// };
///
/// let routes = yen(&('A', None), successors, |&(town, _)| town == 'B', 2);
/// assert_eq!(routes.len(), 2);
/// assert_eq!(routes[0], (vec![('A', None), ('B', Some(1))], 2));
/// assert_eq!(routes[1], (vec![('A', None), ('B', Some(0))], 3));
/// ```
#[must_use]
pub fn yen<N, C, FN, IN, FS>(
    start: &N,
    mut successors: FN,
    mut success: FS,
    k: usize,
) -> Vec<(Vec<N>, C)>
where
    N: Eq + Hash + Clone,
    C: Zero + Ord + Copy,
    FN: FnMut(&N) -> IN,
    IN: IntoIterator<Item = (N, C)>,
    FS: FnMut(&N) -> bool,
{
    if k == 0 {
        return vec![];
    }
    let mut search = Search::new(k);
    let start_id = search.intern(start.clone());
    let Some(cost) = search.dijkstra(start_id, &mut successors, &mut success, None) else {
        return vec![];
    };
    search.push_initial_route(cost);

    for ki in 0..(k - 1) {
        if search.route_count() <= ki || search.route_count() == k {
            // We have no more routes to explore, or we have found enough.
            break;
        }
        search.explore_route(ki, &mut successors, &mut success);
    }

    search.into_routes()
}

/// Sentinel used in place of a parent index or adjacency offset that has not been set yet.
const NONE: u32 = u32::MAX;

/// Value marking an adjacency range that has not been fetched from `successors` yet.
const EMPTY_RANGE: u64 = u64::MAX;

/// Initial capacities for the reusable workspaces. They are only starting points; every
/// container grows as needed, including on graphs with no bound on the number of nodes.
const NODE_CAPACITY: usize = 2_048;
const SLOT_CAPACITY: usize = 8_192;
const EDGE_CAPACITY: usize = 16_384;
const HEAP_CAPACITY: usize = 8_192;
const PATH_CAPACITY: usize = 256;
const ARENA_CAPACITY: usize = 8_192;
const SET_SLOT_CAPACITY: usize = 8_192;
const SET_ENTRY_CAPACITY: usize = 1_024;
const SCRATCH_CAPACITY: usize = 32;

/// Hash a node exactly once when it is interned, so later lookups never call the caller's
/// `Hash` implementation again.
#[inline]
fn node_hash<N: Hash>(node: &N) -> u64 {
    let mut hasher = FxHasher::default();
    node.hash(&mut hasher);
    hasher.finish()
}

/// Map from node names to dense `u32` ids, and back. Open addressing over a power-of-two
/// table, with the hash stored next to each name so lookups compare hashes first.
struct Interner<N> {
    entries: Vec<(N, u64)>,
    /// Slot `i` holds `id + 1`, or zero when empty.
    slots: Vec<u32>,
}

impl<N: Eq + Hash + Clone> Interner<N> {
    fn new() -> Self {
        Self {
            entries: Vec::with_capacity(NODE_CAPACITY),
            slots: vec![0; SLOT_CAPACITY],
        }
    }

    #[inline]
    fn find(&self, name: &N, hash: u64) -> Option<u32> {
        let mask = self.slots.len() - 1;
        let mut slot = (hash as usize) & mask;
        loop {
            let entry = self.slots[slot];
            if entry == 0 {
                return None;
            }
            let id = entry - 1;
            let (existing, existing_hash) = &self.entries[id as usize];
            if *existing_hash == hash && existing == name {
                return Some(id);
            }
            slot = (slot + 1) & mask;
        }
    }

    fn intern(&mut self, name: N) -> u32 {
        let hash = node_hash(&name);
        if let Some(id) = self.find(&name, hash) {
            return id;
        }
        let id = self.entries.len() as u32;
        if (self.entries.len() + 1) * 4 >= self.slots.len() * 3 {
            self.grow();
        }
        self.entries.push((name, hash));
        let mask = self.slots.len() - 1;
        let mut slot = (hash as usize) & mask;
        while self.slots[slot] != 0 {
            slot = (slot + 1) & mask;
        }
        self.slots[slot] = id + 1;
        id
    }

    fn grow(&mut self) {
        let new_len = self.slots.len() * 2;
        self.slots.clear();
        self.slots.resize(new_len, 0);
        let mask = new_len - 1;
        for (id, (_, hash)) in self.entries.iter().enumerate() {
            let mut slot = (*hash as usize) & mask;
            while self.slots[slot] != 0 {
                slot = (slot + 1) & mask;
            }
            self.slots[slot] = id as u32 + 1;
        }
    }

    #[inline]
    fn name(&self, id: u32) -> &N {
        &self.entries[id as usize].0
    }

    /// Get the name of an interned id without bounds checks.
    ///
    /// # Safety
    ///
    /// `id` must have been returned by [`Interner::intern`] on this interner.
    #[inline]
    unsafe fn name_unchecked(&self, id: u32) -> &N {
        // SAFETY: the caller guarantees `id` is an interned id, so it indexes `entries`.
        &unsafe { self.entries.get_unchecked(id as usize) }.0
    }
}

/// Per-node adjacency descriptor and Yen filtering marks.
///
/// The adjacency range (offset and length into the edge arrays) is packed into one word so
/// the inner search loop touches a single cache line per node.
#[derive(Clone, Copy)]
struct Node {
    range: u64,
    /// Generation at which this node was on the current root path.
    root_mark: u32,
    /// Generation at which this node was a filtered target of the current spur node.
    target_mark: u32,
}

impl Node {
    const fn new() -> Self {
        Self {
            range: EMPTY_RANGE,
            root_mark: 0,
            target_mark: 0,
        }
    }

    #[inline]
    fn set_range(&mut self, start: u32, len: u32) {
        self.range = (u64::from(len) << 32) | u64::from(start);
    }
}

/// Per-node Dijkstra state: best known cost, parent, and the search generation that last
/// touched it, so a search can reset lazily instead of clearing the whole array.
#[derive(Clone, Copy)]
struct Visit<C> {
    cost: C,
    parent: u32,
    generation: u32,
}

impl<C: Zero> Visit<C> {
    fn new() -> Self {
        Self {
            cost: C::zero(),
            parent: NONE,
            generation: 0,
        }
    }
}

/// Heap entry: cost first, as that is what is compared; ties keep the standard library's
/// heap order, which the returned routes' order depends on.
#[derive(Clone)]
struct Holder<C> {
    cost: C,
    id: u32,
}

impl<C: PartialEq> PartialEq for Holder<C> {
    #[inline]
    fn eq(&self, other: &Self) -> bool {
        self.cost == other.cost
    }
}
impl<C: PartialEq> Eq for Holder<C> {}

impl<C: Ord> PartialOrd for Holder<C> {
    #[inline]
    fn partial_cmp(&self, other: &Self) -> Option<Ordering> {
        Some(self.cmp(other))
    }
}

impl<C: Ord> Ord for Holder<C> {
    #[inline]
    fn cmp(&self, other: &Self) -> Ordering {
        other.cost.cmp(&self.cost)
    }
}

/// A candidate route waiting in the heap. `offset` and `len` locate its nodes in the arena.
#[derive(Clone, Copy)]
struct Candidate<C> {
    cost: C,
    len: u32,
    offset: u32,
    spur: u32,
}

impl<C: PartialEq> PartialEq for Candidate<C> {
    fn eq(&self, other: &Self) -> bool {
        self.cost == other.cost && self.len == other.len
    }
}
impl<C: Eq> Eq for Candidate<C> {}

impl<C: Ord> PartialOrd for Candidate<C> {
    fn partial_cmp(&self, other: &Self) -> Option<Ordering> {
        Some(self.cmp(other))
    }
}

impl<C: Ord> Ord for Candidate<C> {
    fn cmp(&self, other: &Self) -> Ordering {
        // Compare costs first, then amount of nodes
        let order = self.cost.cmp(&other.cost);
        match order {
            Ordering::Equal => self.len.cmp(&other.len),
            _ => order,
        }
    }
}

/// A route kept in the result, pointing into the arena.
#[derive(Clone, Copy)]
struct Route<C> {
    offset: u32,
    len: u32,
    cost: C,
    spur: u32,
}

/// Deduplicating set of node-id sequences stored in the shared arena.
struct PathSet {
    /// Slot `i` holds `entry index + 1`, or zero when empty.
    slots: Vec<u32>,
    entries: Vec<(u64, u32, u32)>,
}

impl PathSet {
    fn new() -> Self {
        Self {
            slots: vec![0; SET_SLOT_CAPACITY],
            entries: Vec::with_capacity(SET_ENTRY_CAPACITY),
        }
    }

    fn find(&self, arena: &[u32], hash: u64, offset: u32, len: u32) -> bool {
        let mask = self.slots.len() - 1;
        let mut slot = (hash as usize) & mask;
        loop {
            let entry = self.slots[slot];
            if entry == 0 {
                return false;
            }
            let (entry_hash, entry_offset, entry_len) = self.entries[entry as usize - 1];
            if entry_hash == hash
                && entry_len == len
                && arena[entry_offset as usize..(entry_offset + entry_len) as usize]
                    == arena[offset as usize..(offset + len) as usize]
            {
                return true;
            }
            slot = (slot + 1) & mask;
        }
    }

    fn insert(&mut self, hash: u64, offset: u32, len: u32) {
        if (self.entries.len() + 1) * 4 >= self.slots.len() * 3 {
            let new_len = self.slots.len() * 2;
            self.slots.clear();
            self.slots.resize(new_len, 0);
            let mask = new_len - 1;
            for (index, (entry_hash, _, _)) in self.entries.iter().enumerate() {
                let mut slot = (*entry_hash as usize) & mask;
                while self.slots[slot] != 0 {
                    slot = (slot + 1) & mask;
                }
                self.slots[slot] = index as u32 + 1;
            }
        }
        let mask = self.slots.len() - 1;
        let mut slot = (hash as usize) & mask;
        while self.slots[slot] != 0 {
            slot = (slot + 1) & mask;
        }
        self.entries.push((hash, offset, len));
        self.slots[slot] = self.entries.len() as u32;
    }
}

/// All state for one `yen` call, reused across its Dijkstra searches.
struct Search<N, C> {
    interner: Interner<N>,
    nodes: Vec<Node>,
    visits: Vec<Visit<C>>,
    edge_ids: Vec<u32>,
    edge_costs: Vec<C>,
    scratch: Vec<(N, C)>,
    heap: BinaryHeap<Holder<C>>,
    path: Vec<u32>,
    epoch: u32,
    root_generation: u32,
    target_generation: u32,
    routes: Vec<Route<C>>,
    arena: Vec<u32>,
    candidates: BinaryHeap<Reverse<Candidate<C>>>,
    visited_paths: PathSet,
    previous: Vec<u32>,
    prefix: Vec<C>,
    prefix_hash: Vec<u64>,
    k: usize,
}

impl<N, C> Search<N, C>
where
    N: Eq + Hash + Clone,
    C: Zero + Ord + Copy,
{
    fn new(k: usize) -> Self {
        Self {
            interner: Interner::new(),
            nodes: Vec::with_capacity(NODE_CAPACITY),
            visits: Vec::with_capacity(NODE_CAPACITY),
            edge_ids: Vec::with_capacity(EDGE_CAPACITY),
            edge_costs: Vec::with_capacity(EDGE_CAPACITY),
            scratch: Vec::with_capacity(SCRATCH_CAPACITY),
            heap: BinaryHeap::with_capacity(HEAP_CAPACITY),
            path: Vec::with_capacity(PATH_CAPACITY),
            epoch: 0,
            root_generation: 0,
            target_generation: 0,
            routes: Vec::with_capacity(k.min(1_024)),
            arena: Vec::with_capacity(ARENA_CAPACITY),
            candidates: BinaryHeap::with_capacity(k.min(1_024)),
            visited_paths: PathSet::new(),
            previous: Vec::with_capacity(PATH_CAPACITY),
            prefix: Vec::with_capacity(PATH_CAPACITY),
            prefix_hash: Vec::with_capacity(PATH_CAPACITY),
            k,
        }
    }

    fn intern(&mut self, name: N) -> u32 {
        let id = self.interner.intern(name);
        while self.nodes.len() <= id as usize {
            self.nodes.push(Node::new());
            self.visits.push(Visit::new());
        }
        id
    }

    const fn route_count(&self) -> usize {
        self.routes.len()
    }

    fn push_initial_route(&mut self, cost: C) {
        self.arena.extend_from_slice(&self.path);
        self.routes.push(Route {
            offset: 0,
            len: self.path.len() as u32,
            cost,
            spur: 0,
        });
    }

    /// Increment the search generation, clearing the visit array only on wraparound.
    fn next_search_generation(&mut self) -> u32 {
        self.epoch = self.epoch.wrapping_add(1);
        if self.epoch == 0 {
            for visit in &mut self.visits {
                visit.generation = 0;
            }
            self.epoch = 1;
        }
        self.epoch
    }

    fn next_root_generation(&mut self) -> u32 {
        self.root_generation = self.root_generation.wrapping_add(1);
        if self.root_generation == 0 {
            for node in &mut self.nodes {
                node.root_mark = 0;
            }
            self.root_generation = 1;
        }
        self.root_generation
    }

    fn next_target_generation(&mut self) -> u32 {
        self.target_generation = self.target_generation.wrapping_add(1);
        if self.target_generation == 0 {
            for node in &mut self.nodes {
                node.target_mark = 0;
            }
            self.target_generation = 1;
        }
        self.target_generation
    }

    /// Cheapest cached edge from `from` to `to`, if such an edge has been seen.
    fn cost_of_edge(&self, from: u32, to: u32) -> Option<C> {
        let range = self.nodes[from as usize].range;
        if range == EMPTY_RANGE {
            return None;
        }
        let start = range as u32 as usize;
        let len = (range >> 32) as usize;
        let ids = &self.edge_ids[start..start + len];
        let costs = &self.edge_costs[start..start + len];
        let mut best: Option<C> = None;
        for (id, &cost) in ids.iter().zip(costs) {
            if *id == to {
                best = Some(match best {
                    None => cost,
                    Some(current) => current.min(cost),
                });
            }
        }
        best
    }

    /// Run Dijkstra from `start`, storing the node ids of the path in `self.path` and
    /// returning its cost.
    ///
    /// With `filter` set to `(spur, root_generation, target_generation)`, edges into nodes
    /// marked with the root generation, and edges leaving the spur node into nodes marked
    /// with the target generation, are skipped. This is the `filtered_successor` closure
    /// of the original algorithm, evaluated without rebuilding a closure per spur.
    fn dijkstra<FN, IN, FS>(
        &mut self,
        start: u32,
        successors: &mut FN,
        success: &mut FS,
        filter: Option<(u32, u32, u32)>,
    ) -> Option<C>
    where
        FN: FnMut(&N) -> IN,
        IN: IntoIterator<Item = (N, C)>,
        FS: FnMut(&N) -> bool,
    {
        let search_generation = self.next_search_generation();
        // Split the state so the loop can hold direct references to the hot arrays while
        // still calling the successor function through `expand`.
        let Self {
            interner,
            nodes,
            visits,
            edge_ids,
            edge_costs,
            scratch,
            heap,
            path,
            ..
        } = self;
        heap.clear();
        {
            let visit = &mut visits[start as usize];
            visit.generation = search_generation;
            visit.cost = C::zero();
            visit.parent = NONE;
        }
        heap.push(Holder {
            cost: C::zero(),
            id: start,
        });
        let mut target = None;
        // Unfiltered searches use a root generation of `NONE`, which no node ever holds, and
        // a zero target generation, which is also never assigned.
        let (spur, root_generation, target_generation) = filter.unwrap_or((NONE, NONE, 0));
        while let Some(Holder { cost, id }) = heap.pop() {
            let id_index = id as usize;
            // SAFETY: the heap only ever holds interned ids, so `visits`, `nodes` and
            // `interner` all have an entry for each of them.
            if cost > unsafe { visits.get_unchecked(id_index).cost } {
                continue;
            }
            if success(unsafe { interner.name_unchecked(id) }) {
                target = Some(id);
                break;
            }
            expand(
                interner, nodes, visits, edge_ids, edge_costs, scratch, id, successors,
            );
            let range = unsafe { nodes.get_unchecked(id_index).range };
            let base = range as u32 as usize;
            let edge_count = (range >> 32) as usize;
            // Only the spur node itself filters by target; generation zero is never
            // assigned, so `target_mark == 0` means "do not filter by target".
            let target_mark = if id == spur { target_generation } else { 0 };
            for k in 0..edge_count {
                // SAFETY: `base` and `edge_count` describe the adjacency range of `id`,
                // inside the edge arrays; neighbour ids were interned earlier and so have
                // entries in `visits` and `nodes`.
                let neighbour = unsafe { *edge_ids.get_unchecked(base + k) };
                let edge_cost = unsafe { *edge_costs.get_unchecked(base + k) };
                let node = unsafe { nodes.get_unchecked(neighbour as usize) };
                if node.root_mark == root_generation
                    || (target_mark != 0 && node.target_mark == target_mark)
                {
                    continue;
                }
                let new_cost = cost + edge_cost;
                let visit = unsafe { visits.get_unchecked_mut(neighbour as usize) };
                if visit.generation != search_generation || visit.cost > new_cost {
                    visit.generation = search_generation;
                    visit.cost = new_cost;
                    visit.parent = id;
                    heap.push(Holder {
                        cost: new_cost,
                        id: neighbour,
                    });
                }
            }
        }
        let target = target?;
        path.clear();
        let mut current = target;
        loop {
            path.push(current);
            let parent = visits[current as usize].parent;
            if parent == NONE {
                break;
            }
            current = parent;
        }
        path.reverse();
        Some(visits[target as usize].cost)
    }

    /// Consider the route at index `ki` and push a candidate for every spur along it, then
    /// promote the cheapest candidate (and any equally cheap ones) to a found route.
    fn explore_route<FN, IN, FS>(&mut self, ki: usize, successors: &mut FN, success: &mut FS)
    where
        FN: FnMut(&N) -> IN,
        IN: IntoIterator<Item = (N, C)>,
        FS: FnMut(&N) -> bool,
    {
        let first_spur = self.routes[ki].spur as usize;
        let previous_len = self.routes[ki].len as usize;
        let previous_offset = self.routes[ki].offset as usize;
        self.previous.clear();
        self.previous
            .extend_from_slice(&self.arena[previous_offset..previous_offset + previous_len]);
        // Cost of every prefix of the route, so a spur path can be extended without
        // recomputing the whole cost from the graph.
        self.prefix.clear();
        self.prefix.push(C::zero());
        // `prefix_hash[i]` is the Fx hash of the first `i` nodes of this route, so each
        // candidate can be hashed from two precomputed pieces.
        self.prefix_hash.clear();
        self.prefix_hash.push(0);
        let mut running = FxHasher::default();
        let mut total = C::zero();
        for j in 0..previous_len.saturating_sub(1) {
            running.write_u32(self.previous[j]);
            self.prefix_hash.push(running.finish());
            let step = self
                .cost_of_edge(self.previous[j], self.previous[j + 1])
                .unwrap_or_else(C::zero);
            total = total + step;
            self.prefix.push(total);
        }
        let root_generation = self.next_root_generation();
        for pos in 0..first_spur {
            self.nodes[self.previous[pos] as usize].root_mark = root_generation;
        }
        for i in first_spur..previous_len.saturating_sub(1) {
            if i > first_spur {
                self.nodes[self.previous[i - 1] as usize].root_mark = root_generation;
            }
            let spur_node = self.previous[i];
            // Routes already found that share this root path and spur node must not be
            // reproduced by taking the same edge out of the spur node again.
            let target_generation = self.next_target_generation();
            for ri in 0..self.routes.len() {
                let route = self.routes[ri];
                let offset = route.offset as usize;
                let len = route.len as usize;
                if len > i + 1
                    && self.arena[offset + i] == spur_node
                    && self.arena[offset..offset + i] == self.previous[..i]
                {
                    let target = self.arena[offset + i + 1];
                    self.nodes[target as usize].target_mark = target_generation;
                }
            }
            let Some(spur_cost) = self.dijkstra(
                spur_node,
                successors,
                success,
                Some((spur_node, root_generation, target_generation)),
            ) else {
                continue;
            };
            self.push_candidate(i, spur_cost);
        }
        self.promote_best();
    }

    /// Build the full path for the spur at index `root_len`, deduplicate it, and queue it.
    fn push_candidate(&mut self, root_len: usize, spur_cost: C) {
        let path_len = self.path.len();
        let total_len = root_len + path_len;
        let offset = self.arena.len() as u32;
        // The prefix hash cannot be extended with the spur, so it is mixed in as a word;
        // equality is still decided by comparing the full node sequences below.
        let mut hasher = FxHasher::default();
        hasher.write_u32(total_len as u32);
        hasher.write_u64(self.prefix_hash[root_len]);
        for &id in &self.path {
            hasher.write_u32(id);
        }
        let hash = hasher.finish();
        // Append tentatively so the set can compare in place, and roll back on a repeat.
        self.arena.extend_from_slice(&self.previous[..root_len]);
        self.arena.extend_from_slice(&self.path);
        if self
            .visited_paths
            .find(&self.arena, hash, offset, total_len as u32)
        {
            self.arena.truncate(offset as usize);
            return;
        }
        self.visited_paths.insert(hash, offset, total_len as u32);
        self.candidates.push(Reverse(Candidate {
            cost: self.prefix[root_len] + spur_cost,
            len: total_len as u32,
            offset,
            spur: root_len as u32,
        }));
    }

    /// Pop the cheapest candidate and promote it, along with every candidate of the same
    /// cost, to a found route.
    fn promote_best(&mut self) {
        let Some(Reverse(candidate)) = self.candidates.pop() else {
            return;
        };
        let cost = candidate.cost;
        self.routes.push(Route {
            offset: candidate.offset,
            len: candidate.len,
            cost,
            spur: candidate.spur,
        });
        // If we have other potential best routes with the same cost, we can insert
        // them in the found routes since we will not find a better alternative.
        while self.routes.len() < self.k {
            let Some(Reverse(next)) = self.candidates.peek() else {
                break;
            };
            if next.cost == cost {
                let Reverse(next) = self.candidates.pop().unwrap();
                self.routes.push(Route {
                    offset: next.offset,
                    len: next.len,
                    cost: next.cost,
                    spur: next.spur,
                });
            } else {
                break;
            }
        }
    }

    /// Materialize the routes in result order: by cost, then by number of nodes. Identical
    /// keys keep the order a single `sort_unstable` over the path list would produce.
    fn into_routes(self) -> Vec<(Vec<N>, C)> {
        let Self {
            interner,
            routes,
            arena,
            ..
        } = self;
        let mut paths: Vec<Path<N, C>> = routes
            .iter()
            .map(|route| {
                let offset = route.offset as usize;
                let nodes = arena[offset..offset + route.len as usize]
                    .iter()
                    .map(|&id| interner.name(id).clone())
                    .collect();
                Path {
                    nodes,
                    cost: route.cost,
                    spur_index: route.spur as usize,
                }
            })
            .collect();
        paths.sort_unstable();
        paths
            .into_iter()
            .map(|Path { nodes, cost, .. }| (nodes, cost))
            .collect()
    }
}

/// Fetch the successors of `id` from the caller and cache them as interned edges, while the
/// search loop holds borrows of the rest of the workspace.
#[expect(clippy::too_many_arguments)]
fn expand<N, C, FN, IN>(
    interner: &mut Interner<N>,
    nodes: &mut Vec<Node>,
    visits: &mut Vec<Visit<C>>,
    edge_ids: &mut Vec<u32>,
    edge_costs: &mut Vec<C>,
    scratch: &mut Vec<(N, C)>,
    id: u32,
    successors: &mut FN,
) where
    N: Eq + Hash + Clone,
    C: Zero + Ord + Copy,
    FN: FnMut(&N) -> IN,
    IN: IntoIterator<Item = (N, C)>,
{
    if nodes[id as usize].range != EMPTY_RANGE {
        return;
    }
    scratch.clear();
    {
        let name = &interner.entries[id as usize].0;
        scratch.extend(successors(name));
    }
    let base = edge_ids.len() as u32;
    let mut buffer = std::mem::take(scratch);
    for (name, cost) in buffer.drain(..) {
        let neighbour = interner.intern(name);
        while nodes.len() <= neighbour as usize {
            nodes.push(Node::new());
            visits.push(Visit::new());
        }
        edge_ids.push(neighbour);
        edge_costs.push(cost);
    }
    *scratch = buffer;
    nodes[id as usize].set_range(base, edge_ids.len() as u32 - base);
}
