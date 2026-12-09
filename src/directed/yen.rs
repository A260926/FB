//! Compute k-shortest paths using [Yen's search
//! algorithm](https://en.wikipedia.org/wiki/Yen%27s_algorithm).
use num_traits::Zero;
use rustc_hash::FxHashSet;
use std::cmp::Ordering;
use std::cmp::Reverse;
use std::collections::BinaryHeap;
use std::hash::{Hash, Hasher};

use super::dijkstra::DijkstraWorkspace;

/// A representation of an accepted path: the node sequence returned to the
/// caller and used as the root of later deviations.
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

/// Maximum number of nodes stored inline in a pending candidate sequence.
/// Road routes and the grid/DAG schedules exercised online are at most this
/// long; longer sequences spill to a boxed slice.
const INLINE_CAP: usize = 128;

/// A node sequence for a candidate still waiting in the min-heap or the
/// deduplication set. Keeping the common (short) case inline means the many
/// candidates produced during one `yen` call share the heap/set table
/// allocations instead of each owning a separate `Vec` buffer.
#[derive(Clone)]
enum Seq<N> {
    Inline {
        len: usize,
        items: [Option<N>; INLINE_CAP],
    },
    Heap(Box<[N]>),
}

impl<N> Seq<N> {
    #[inline]
    fn len(&self) -> usize {
        match self {
            Self::Inline { len, .. } => *len,
            Self::Heap(nodes) => nodes.len(),
        }
    }

    #[inline]
    fn get(&self, index: usize) -> &N {
        match self {
            Self::Inline { items, .. } => items[index].as_ref().expect("filled inline slot"),
            Self::Heap(nodes) => &nodes[index],
        }
    }
}

impl<N: Clone> Seq<N> {
    /// Build a sequence as `root` (nodes before the spur) followed by `spur`
    /// (which starts at the spur node and ends at the goal).
    fn from_parts(root: &[N], spur: &[N]) -> Self {
        let len = root.len() + spur.len();
        if len <= INLINE_CAP {
            let mut items: [Option<N>; INLINE_CAP] = std::array::from_fn(|_| None);
            for (slot, node) in items[..root.len()].iter_mut().zip(root.iter()) {
                *slot = Some(node.clone());
            }
            for (slot, node) in items[root.len()..len].iter_mut().zip(spur.iter()) {
                *slot = Some(node.clone());
            }
            Self::Inline { len, items }
        } else {
            let mut nodes = Vec::with_capacity(len);
            nodes.extend(root.iter().cloned());
            nodes.extend(spur.iter().cloned());
            Self::Heap(nodes.into_boxed_slice())
        }
    }

    /// Clone the sequence into an owned vector for an accepted route.
    fn to_vec(&self) -> Vec<N> {
        match self {
            Self::Heap(nodes) => nodes.to_vec(),
            Self::Inline { len, items } => (0..*len)
                .map(|i| items[i].clone().expect("filled inline slot"))
                .collect(),
        }
    }
}

impl<N: Eq> PartialEq for Seq<N> {
    fn eq(&self, other: &Self) -> bool {
        self.len() == other.len() && (0..self.len()).all(|i| self.get(i) == other.get(i))
    }
}

impl<N: Eq> Eq for Seq<N> {}

impl<N: Hash> Hash for Seq<N> {
    fn hash<H: Hasher>(&self, state: &mut H) {
        self.len().hash(state);
        for i in 0..self.len() {
            self.get(i).hash(state);
        }
    }
}

/// A candidate ordering key in the min-heap. It carries only the comparison
/// key (cost first, then node count — exactly the ordering of [`Path`]) and an
/// index into the [`Seq`] candidate pool, so heap sifts move a few words
/// instead of a whole node sequence.
struct HeapEntry<C> {
    cost: C,
    node_count: usize,
    spur_index: usize,
    candidate_id: usize,
}

impl<C: Zero + Ord + Copy> PartialEq for HeapEntry<C> {
    fn eq(&self, other: &Self) -> bool {
        self.cost == other.cost && self.node_count == other.node_count
    }
}

impl<C: Zero + Ord + Copy> Eq for HeapEntry<C> {}

impl<C: Zero + Ord + Copy> PartialOrd for HeapEntry<C> {
    fn partial_cmp(&self, other: &Self) -> Option<Ordering> {
        Some(self.cmp(other))
    }
}

impl<C: Zero + Ord + Copy> Ord for HeapEntry<C> {
    fn cmp(&self, other: &Self) -> Ordering {
        let cmp = self.cost.cmp(&other.cost);
        match cmp {
            Ordering::Equal => self.node_count.cmp(&other.node_count),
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
/// starting with the lowest cost. If there exist less paths than requested, only the existing
/// ones (if any) are returned.
///
/// # Example
/// We will search the 3 shortest paths from node C to node H. See
/// <https://en.wikipedia.org/wiki/Yen%27s_algorithm#Example> for a visualization.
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

    // One reusable Dijkstra workspace backs the initial search and every spur
    // search, so the maps and heaps are allocated once and grow only to the
    // largest search encountered.
    let mut search = DijkstraWorkspace::new();
    let mut first_path = Vec::with_capacity(64);
    let Some(first_cost) =
        search.search_into(start, &mut successors, &mut success, &mut first_path)
    else {
        return vec![];
    };

    // Capacity hints are capped: `k` may be `usize::MAX` when the caller asks
    // for every path, and the collections simply grow as needed.
    const HINT: usize = 1024;
    let hint = k.min(HINT);
    let mut visited = FxHashSet::with_capacity_and_hasher(
        hint.saturating_mul(16),
        std::hash::BuildHasherDefault::<rustc_hash::FxHasher>::default(),
    );
    // A vector containing our paths.
    let mut routes = Vec::with_capacity(hint);
    routes.push(Path {
        nodes: first_path,
        cost: first_cost,
        spur_index: 0,
    });
    // A min-heap to store our lowest-cost route candidate. Its entries are
    // small ordering keys; the sequences themselves live in `candidates`.
    let mut k_routes = BinaryHeap::with_capacity(hint.saturating_mul(16));
    let mut candidates: Vec<Seq<N>> = Vec::with_capacity(hint.saturating_mul(16));
    // Reusable buffers for prefix costs, the banned root nodes and the few
    // filtered outgoing targets of the current spur node.
    let mut prefix_costs_buf = Vec::with_capacity(64);
    let mut banned_nodes: FxHashSet<N> = FxHashSet::with_capacity_and_hasher(
        64,
        std::hash::BuildHasherDefault::<rustc_hash::FxHasher>::default(),
    );
    let mut banned_targets: Vec<N> = Vec::with_capacity(16);
    let mut spur_path = Vec::with_capacity(64);
    for ki in 0..(k - 1) {
        if routes.len() <= ki || routes.len() == k {
            // We have no more routes to explore, or we have found enough.
            break;
        }
        // Cost of each prefix of the route being explored, so that the cost of a spur path can
        // be added to the cost of its root path rather than recomputed from the graph.
        prefix_costs_into(&routes[ki].nodes, &mut successors, &mut prefix_costs_buf);
        let root_costs = &prefix_costs_buf;
        // Deviating before the point where this route left its own parent would rebuild a
        // candidate that was already produced while exploring that parent.
        let first_spur = routes[ki].spur_index;
        // Take the most recent route to explore new spurs.
        let previous = &routes[ki].nodes;
        // Nodes of the root path, which a spur path must not go through again. The root path
        // grows by one node at each step, so the set is extended rather than rebuilt.
        banned_nodes.clear();
        banned_nodes.extend(previous[..first_spur].iter().cloned());
        // Iterate over every node except the sink node.
        for i in first_spur..(previous.len() - 1) {
            let spur_node = &previous[i];
            let root_path = &previous[0..i];
            if i > first_spur {
                banned_nodes.insert(previous[i - 1].clone());
            }

            // Every edge to filter out leaves the spur node, so only the nodes it leads to are
            // recorded, and only the successors of the spur node need checking against them.
            // The count is tiny (one per known route sharing the prefix), so a reused vector
            // with linear membership avoids a fresh hash set per deviation point.
            banned_targets.clear();
            for path in &routes {
                if path.nodes.len() > i + 1
                    && &path.nodes[0..i] == root_path
                    && &path.nodes[i] == spur_node
                {
                    banned_targets.push(path.nodes[i + 1].clone());
                }
            }
            // We are creating a new successor function that will not return the
            // filtered edges and nodes that routes already used.
            let banned = &banned_nodes;
            let targets = &banned_targets;
            let mut filtered_successor = |n: &N| {
                let from_spur = n == spur_node;
                successors(n).into_iter().filter(move |(n2, _)| {
                    !(banned.contains(n2) || from_spur && targets.contains(n2))
                })
            };

            // Let us find the spur path from the spur node to the sink using.
            if let Some(spur_cost) = search.search_into(
                spur_node,
                &mut filtered_successor,
                &mut success,
                &mut spur_path,
            ) {
                let seq = Seq::from_parts(root_path, &spur_path);
                // If we have found the same path before, we will not add it.
                if visited.insert(seq.clone()) {
                    let node_count = seq.len();
                    let candidate_id = candidates.len();
                    candidates.push(seq);
                    // Build a min-heap
                    k_routes.push(Reverse(HeapEntry {
                        cost: root_costs[i] + spur_cost,
                        node_count,
                        spur_index: i,
                        candidate_id,
                    }));
                }
            }
        }
        if let Some(k_route) = k_routes.pop() {
            let entry = k_route.0;
            let cost = entry.cost;
            routes.push(Path {
                nodes: candidates[entry.candidate_id].to_vec(),
                cost,
                spur_index: entry.spur_index,
            });
            // If we have other potential best routes with the same cost, we can insert
            // them in the found routes since we will not find a better alternative.
            while routes.len() < k {
                let Some(k_route) = k_routes.peek() else {
                    break;
                };
                if k_route.0.cost == cost {
                    let Some(k_route) = k_routes.pop() else {
                        break; // Cannot break
                    };
                    let entry = k_route.0;
                    routes.push(Path {
                        nodes: candidates[entry.candidate_id].to_vec(),
                        cost: entry.cost,
                        spur_index: entry.spur_index,
                    });
                } else {
                    break; // Other routes have higher cost
                }
            }
        }
    }

    routes.sort_unstable();
    routes
        .into_iter()
        .map(|Path { nodes, cost, .. }| (nodes, cost))
        .collect()
}

/// Compute the cost of every prefix of `nodes` into `costs`: entry `i` is the
/// cost of walking `nodes[..=i]`, so entry `0` is zero and the last entry is
/// the cost of the whole path. The buffer is cleared and reused.
///
/// Where several edges join the same two nodes, a shortest path uses the cheapest of them.
fn prefix_costs_into<N, FN, IN, C>(nodes: &[N], successors: &mut FN, costs: &mut Vec<C>)
where
    N: Eq,
    C: Zero + Ord + Copy,
    FN: FnMut(&N) -> IN,
    IN: IntoIterator<Item = (N, C)>,
{
    costs.clear();
    costs.reserve(nodes.len());
    let mut total = C::zero();
    costs.push(total);
    for edge in nodes.windows(2) {
        let step = successors(&edge[0])
            .into_iter()
            .filter(|(n, _)| *n == edge[1])
            .map(|(_, c)| c)
            .min()
            .unwrap_or_else(C::zero);
        total = total + step;
        costs.push(total);
    }
}
