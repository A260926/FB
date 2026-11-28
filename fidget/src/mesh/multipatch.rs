//! Optional multi-patch coarsening
//!
//! A leaf cell may already contain several disconnected surface patches, but
//! the ordinary collapse path only accepts a single patch per cell.  When
//! [`Settings::multi_patch_error`](crate::mesh::Settings) is `Some(eps)`, this
//! module provides an alternative collapse that keeps genuinely disconnected
//! patches separate:
//!
//! 1. Fine patches are extracted from the eight children and joined into
//!    connected components using *actual* shared-face intersections (not
//!    corner sign comparisons).
//! 2. Every fine component must be a topological disk with exactly one
//!    boundary ring lying on the parent cell boundary; internal closed shells
//!    and extra in-face loops are rejected.
//! 3. The fine components are matched one-to-one against the coarse patches
//!    predicted by the parent corner mask table, with identical edge
//!    crossing sets and per-face connection pairings.
//! 4. Each coarse patch keeps every fine crossing constraint it represents
//!    (shared fine edges counted once, including constraints conserved by
//!    earlier multi-patch collapses), solves its own QEF with the existing
//!    solver and is accepted only when its independently-computed mean
//!    squared residual is at most `(eps * L)^2`.
//!
//! Anything that cannot be proven to satisfy these rules conservatively
//! keeps the eight children.
//!
//! Geometric reasoning uses a `4 x 4 x 4` lattice over the parent cell, so
//! that crossing edges of a child leaf produced by an earlier multi-patch
//! collapse (whose edges span a whole half-cell) and ordinary grandchild
//! edges (which span a quarter-cell) both map to their true global segment.

use super::{
    cell::{Cell, CellBounds, CellVertex, Leaf, LeafPatch, LeafPatches},
    codegen::CELL_TO_VERT_TO_EDGES,
    octree::{LeafHermiteData, LeafIntersection, MultiPatchRecord, PatchConstraints},
    qef::QuadraticErrorSolver,
    types::{CellMask, DirectedEdge, Edge, X},
};
use std::collections::{BTreeMap, BTreeSet};

/// Maximum number of surface patches in any single cube configuration
pub(crate) const MAX_PATCHES: usize = LeafPatches::MAX_PATCHES;

/// A single fine surface crossing edge, gathered from one child leaf
#[derive(Clone)]
struct FineEdge {
    /// Child slot (0..8) that conserves this constraint
    owner: u8,
    /// Undirected edge index within that child leaf (0..12)
    local_edge: u8,
    /// True when the owning child is itself a multi-patch leaf; in that
    /// case this (coarser) table edge is used only for topology, while the
    /// QEF uses the finer constraints conserved in its side-table record
    from_multi_leaf: bool,
    /// Geometric segment key (pair of 4-scale lattice point ids), unique
    /// across the whole parent cell
    seg: u32,
    /// Parent edge line that contains this segment, if any (0..12)
    parent_edge: Option<u8>,
    /// Sampled intersection (position and gradient)
    inter: LeafIntersection,
}

/// A surface patch within one child leaf
struct FinePatch {
    /// Owning child slot (0..8)
    child: u8,
    /// Patch index within the child's MDC table entry
    local_patch: u8,
    /// Connected component id, assigned by union-find
    component: u8,
    /// Crossing edges owned by this patch
    edges: Vec<FineEdge>,
}

/// A crossing conserved by an earlier multi-patch collapse whose edge is not
/// part of the child leaf's own table (an internal edge at finer scales).
///
/// These never participate in topology, which is derived entirely from the
/// leaf tables; they only enrich the per-patch QEF so that re-coarsening
/// retains every original fine constraint.
#[derive(Clone)]
struct ExtraConstraint {
    /// Component that owns the constraint (filled in after union-find)
    component: u8,
    /// Child slot (0..8) of the multi-patch leaf conserving this constraint
    leaf_slot: u8,
    /// Patch index within that leaf's record
    leaf_patch: u8,
    /// Original sampling leaf slot within the collapsed subtree
    owner: u8,
    /// Local undirected edge index at the original sampling leaf
    local_edge: u8,
    /// Geometric segment key on the 4-scale lattice
    seg: u32,
    /// Sampled intersection
    inter: LeafIntersection,
}

/// Result of a successful multi-patch collapse
pub(crate) struct MultiPatchOutcome {
    /// Corner occupancy mask of the collapsed leaf
    pub mask: CellMask<3>,
    /// One surface vertex per coarse patch (table order)
    pub surface_verts: Vec<CellVertex<3>>,
    /// Edge intersection vertices, in MDC table edge order; each entry also
    /// records the parent undirected edge index
    pub edge_verts: Vec<(u8, CellVertex<3>)>,
    /// Connection records installed on the new leaf
    pub patches: LeafPatches,
    /// Per-patch conserved constraints, installed in the octree side table
    pub records: [PatchConstraints; MAX_PATCHES],
    /// Nesting depth of the new side-table record
    pub nesting: u8,
    /// Conventional merged hermite data, for further collapse upwards
    pub merged_hermite: LeafHermiteData,
}

/// Attempts a multi-patch collapse of the eight cells at `cells`.
///
/// `records` is the octree's side table of per-patch constraints for child
/// leaves that were themselves produced by a multi-patch collapse.
///
/// Returns `None` (keeping the children) whenever the topology cannot be
/// proven equivalent or any patch fails its independent error bound.
pub(crate) fn try_multi_collapse(
    cells: &[Cell<3>; 8],
    hermites: &[LeafHermiteData; 8],
    records: &[MultiPatchRecord],
    parent_bounds: &CellBounds<3>,
    eps: f32,
) -> Option<MultiPatchOutcome> {
    build_outcome(cells, hermites, records, parent_bounds, eps)
}

fn build_outcome(
    cells: &[Cell<3>; 8],
    hermites: &[LeafHermiteData; 8],
    records: &[MultiPatchRecord],
    parent_bounds: &CellBounds<3>,
    eps: f32,
) -> Option<MultiPatchOutcome> {
    // ------------------------------------------------------------------
    // 1. Gather fine patches and their crossing edges from every child
    // ------------------------------------------------------------------
    let mut patches: Vec<FinePatch> = Vec::new();
    let mut extras: Vec<ExtraConstraint> = Vec::new();
    let mut parent_mask: u8 = 0;
    let mut any_multi_child = false;
    for (c, cell) in cells.iter().enumerate() {
        let leaf = match cell {
            Cell::Empty => continue,
            Cell::Full => {
                parent_mask |= 1 << c;
                continue;
            }
            Cell::Leaf(leaf) => {
                parent_mask |= if leaf.mask.index() & (1 << c) != 0 {
                    1 << c
                } else {
                    0
                };
                leaf
            }
            Cell::Branch { .. } | Cell::Invalid => return None,
        };

        let table = CELL_TO_VERT_TO_EDGES[leaf.mask.index()];
        if table.is_empty() || table.len() > MAX_PATCHES {
            return None;
        }

        if leaf.patches.is_some() {
            any_multi_child = true;
            let record =
                records.iter().find(|r| r.leaf_index == leaf.index)?;
            // Only one level of re-coarsening is supported; deeper nesting
            // would require another lattice scale and is conservatively
            // rejected.
            if record.nesting >= 1 {
                return None;
            }
            for (p, constraints) in record.patches.iter().enumerate() {
                for k in 0..constraints.edges.len() {
                    let local_edge = constraints.edges[k];
                    // Every original fine crossing conserved by this leaf is
                    // carried forward for the parent QEF.  The leaf's own
                    // coarser table edges still drive topology, but its
                    // table-edge samples are superseded by these finer
                    // constraints.
                    let (p0, p1) = child_record_segment(
                        c as u8,
                        constraints.owners[k],
                        local_edge,
                    );
                    extras.push(ExtraConstraint {
                        component: u8::MAX,
                        leaf_slot: c as u8,
                        leaf_patch: p as u8,
                        owner: constraints.owners[k],
                        local_edge,
                        seg: segment_key4(p0, p1),
                        inter: constraints.intersections[k].clone(),
                    });
                }
            }
        }

        for (p, directed_edges) in table.iter().enumerate() {
            if directed_edges.is_empty() {
                return None;
            }
            let mut edges = Vec::with_capacity(directed_edges.len());
            for de in directed_edges.iter() {
                let local_edge = de.to_undirected().index() as u8;

                // Multi-patch children must agree with their stored records
                // about which patch owns this edge.
                if let Some(stored) = leaf.patches {
                    if stored.edge_to_patch(local_edge) != Some(p as u8) {
                        return None;
                    }
                }

                let inter = child_intersection(
                    leaf,
                    c as u8,
                    local_edge,
                    p as u8,
                    hermites,
                    records,
                )?;
                let p0 = lattice4_from_child_corner(c as u8, de.start().get());
                let p1 = lattice4_from_child_corner(c as u8, de.end().get());
                let seg = segment_key4(p0, p1);
                let parent_edge = parent_edge_line4(p0, p1);
                edges.push(FineEdge {
                    owner: c as u8,
                    local_edge,
                    from_multi_leaf: leaf.patches.is_some(),
                    seg,
                    parent_edge,
                    inter,
                });
            }
            patches.push(FinePatch {
                child: c as u8,
                local_patch: p as u8,
                component: u8::MAX,
                edges,
            });
        }
    }

    // A parent with no surface at all is handled by the Empty/Full path.
    if parent_mask == 0 || parent_mask == 255 || patches.is_empty() {
        return None;
    }

    // ------------------------------------------------------------------
    // 2. Connect patches that share an actual intersection on a fine edge
    // ------------------------------------------------------------------
    let mut union = UnionFind::new(patches.len());
    let mut seg_groups: BTreeMap<u32, Vec<usize>> = BTreeMap::new();
    for (i, patch) in patches.iter().enumerate() {
        for e in &patch.edges {
            seg_groups.entry(e.seg).or_default().push(i);
        }
    }
    for group in seg_groups.values() {
        // Every member carries an actual sampled intersection; joining them
        // therefore reflects real surface connectivity across shared faces.
        for w in group.windows(2) {
            union.union(w[0], w[1]);
        }
    }

    // Assign component ids
    let mut component_count = 0u8;
    let mut root_to_component = BTreeMap::new();
    for i in 0..patches.len() {
        let root = union.find(i);
        let id = *root_to_component.entry(root).or_insert_with(|| {
            let id = component_count;
            component_count += 1;
            id
        });
        patches[i].component = id;
    }
    let component_count = component_count as usize;
    if component_count > MAX_PATCHES {
        return None;
    }

    // Attach conserved internal constraints to the component of the leaf
    // patch that conserves them.
    for extra in extras.iter_mut() {
        extra.component = *patches
            .iter()
            .find(|p| {
                p.child == extra.leaf_slot
                    && p.local_patch == extra.leaf_patch
            })
            .map(|p| &p.component)?;
    }

    // ------------------------------------------------------------------
    // 3. Build the fine surface complex and verify disk topology
    // ------------------------------------------------------------------
    let complex = build_complex(&patches)?;
    for comp in 0..component_count {
        check_component_is_disk(comp, &patches, &complex)?;
    }

    // ------------------------------------------------------------------
    // 4. Coarse candidate patches from the parent corner-mask table
    // ------------------------------------------------------------------
    let mask = CellMask::new(parent_mask);
    let coarse = CELL_TO_VERT_TO_EDGES[mask.index()];
    if coarse.is_empty() || coarse.len() != component_count {
        // Component count changed relative to the coarse prediction, or the
        // coarse table cannot represent this configuration: keep children.
        return None;
    }

    // ------------------------------------------------------------------
    // 5. Match fine components to coarse patches, one to one
    // ------------------------------------------------------------------
    let mut component_to_coarse = vec![u8::MAX; component_count];
    let mut coarse_used = vec![false; coarse.len()];
    for (comp, slot) in component_to_coarse.iter_mut().enumerate() {
        let fine_edges: BTreeSet<u8> = patches
            .iter()
            .filter(|p| p.component as usize == comp)
            .flat_map(|p| p.edges.iter())
            .filter_map(|e| e.parent_edge)
            .collect();
        if fine_edges.is_empty() {
            // Component with no parent-boundary crossing: internal closed
            // shell, which must be rejected.
            return None;
        }
        for (cp, directed_edges) in coarse.iter().enumerate() {
            if coarse_used[cp] {
                continue;
            }
            let coarse_edges: BTreeSet<u8> = directed_edges
                .iter()
                .map(|de| de.to_undirected().index() as u8)
                .collect();
            if coarse_edges == fine_edges {
                *slot = cp as u8;
                coarse_used[cp] = true;
                break;
            }
        }
        if *slot == u8::MAX {
            return None;
        }
    }

    // Each parent edge line may carry at most one crossing; otherwise the
    // edge crossing sets cannot be in one-to-one correspondence.
    let mut seen_parent_edges = [false; 12];
    for patch in &patches {
        for e in &patch.edges {
            if let Some(pe) = e.parent_edge {
                if seen_parent_edges[pe as usize] {
                    return None;
                }
                seen_parent_edges[pe as usize] = true;
            }
        }
    }

    // Per-face connection pairings must agree between fine components and
    // their matched coarse patch.
    for (comp, &cp) in component_to_coarse.iter().enumerate() {
        check_face_pairings(
            comp,
            cp as usize,
            &patches,
            &complex,
            coarse[cp as usize],
        )?;
    }

    // ------------------------------------------------------------------
    // 6. Per-patch constraint conservation, independent QEF solve and error
    // ------------------------------------------------------------------
    let parent_length = parent_bounds[X].upper() - parent_bounds[X].lower();
    if !(parent_length.is_finite() && parent_length > 0.0) {
        return None;
    }
    let limit = (eps * parent_length).powi(2);

    // One representative crossing per geometric fine segment, per component:
    // shared fine edges are counted exactly once.  `component_constraints`
    // keeps every table edge (it is also used to place parent-edge
    // intersection vertices), while `qef_constraints` drops table edges of
    // multi-patch children because their finer conserved constraints
    // supersede them.
    let mut component_constraints: Vec<Vec<&FineEdge>> =
        vec![Vec::new(); component_count];
    let mut qef_seen: Vec<BTreeSet<u32>> =
        (0..component_count).map(|_| BTreeSet::new()).collect();
    let mut qef_constraints: Vec<Vec<&FineEdge>> =
        vec![Vec::new(); component_count];
    for comp in 0..component_count {
        for patch in patches.iter().filter(|p| p.component as usize == comp) {
            for e in &patch.edges {
                if component_constraints[comp]
                    .iter()
                    .all(|q| q.seg != e.seg)
                {
                    component_constraints[comp].push(e);
                }
                if !e.from_multi_leaf && qef_seen[comp].insert(e.seg) {
                    qef_constraints[comp].push(e);
                }
            }
        }
    }

    // All geometric segments represented by table-derived crossings; extras
    // must never duplicate these.
    let all_table_segs: BTreeSet<u32> = patches
        .iter()
        .flat_map(|p| p.edges.iter().map(|e| e.seg))
        .collect();

    // Internal conserved constraints, deduplicated against the table-derived
    // segments (the two sets are disjoint by construction, but the segment
    // key guard makes the conservation robust).
    let mut component_extras: Vec<Vec<&ExtraConstraint>> =
        vec![Vec::new(); component_count];
    for extra in extras.iter() {
        if all_table_segs.contains(&extra.seg) {
            continue;
        }
        component_extras[extra.component as usize].push(extra);
    }

    let mut surface_verts: Vec<CellVertex<3>> = Vec::with_capacity(component_count);
    let mut records: [PatchConstraints; MAX_PATCHES] =
        std::array::from_fn(|_| PatchConstraints::default());
    for comp in 0..component_count {
        // A patch must retain at least one QEF constraint.
        if qef_constraints[comp].is_empty()
            && component_extras[comp].is_empty()
        {
            return None;
        }

        // All Hermite constraints of this patch: finest table crossings plus
        // conserved internal crossings from earlier collapses.
        let all_constraints: Vec<&LeafIntersection> = qef_constraints[comp]
            .iter()
            .map(|e| &e.inter)
            .chain(component_extras[comp].iter().map(|e| &e.inter))
            .collect();

        let mut qef = QuadraticErrorSolver::new();
        for inter in all_constraints.iter() {
            if !valid_gradient(&inter.grad)
                || !inter.pos.xyz().iter().all(|f| f.is_finite())
            {
                return None;
            }
            qef.add_intersection(inter.pos.xyz(), inter.grad);
        }
        let (vertex, _solver_err) = qef.solve();
        if !vertex.pos.iter().all(|f| f.is_finite())
            || !parent_bounds.contains(vertex)
        {
            return None;
        }

        // Independently recompute the mean squared residual over *this*
        // patch's own constraints, including conserved internal crossings;
        // another patch's low error can never mask a bad fit here.
        let total = all_constraints.len();
        let mut residual_sum = 0.0f32;
        for inter in all_constraints.iter() {
            let n = inter.grad.xyz().normalize();
            let d = n.dot(&(vertex.pos - inter.pos.xyz()));
            residual_sum += d * d;
        }
        let mean_residual = residual_sum / total as f32;
        if !(mean_residual <= limit) {
            return None;
        }
        surface_verts.push(vertex);

        let record = &mut records[comp];
        for e in qef_constraints[comp].iter() {
            record.edges.push(e.local_edge);
            record.owners.push(e.owner);
            record.intersections.push(e.inter.clone());
        }
        for e in component_extras[comp].iter() {
            record.edges.push(e.local_edge);
            record.owners.push(e.owner);
            record.intersections.push(e.inter.clone());
        }
    }

    // ------------------------------------------------------------------
    // 7. Assemble the leaf vertex block and explicit connection records
    // ------------------------------------------------------------------
    let mut edge_verts: Vec<(u8, CellVertex<3>)> = Vec::new();
    let mut entries = [LeafPatch {
        vertex_offset: 0,
        edge_indices: [u8::MAX; LeafPatch::MAX_EDGES],
        edge_offsets: [u8::MAX; LeafPatch::MAX_EDGES],
        edge_count: 0,
    }; MAX_PATCHES];

    for (cp, directed_edges) in coarse.iter().enumerate() {
        let comp = component_to_coarse
            .iter()
            .position(|&m| m as usize == cp)?;
        entries[cp].vertex_offset = cp as u8;
        for de in directed_edges.iter() {
            let pe = de.to_undirected().index() as u8;

            // Find the fine crossing on this parent edge line; the crossing
            // set equality check above guarantees there is exactly one.
            let fine = component_constraints[comp]
                .iter()
                .find(|e| e.parent_edge == Some(pe))?;
            let edge_offset = (surface_verts.len() + edge_verts.len()) as u8;
            if entries[cp].edge_count as usize >= LeafPatch::MAX_EDGES {
                return None;
            }
            let slot = entries[cp].edge_count as usize;
            entries[cp].edge_indices[slot] = pe;
            entries[cp].edge_offsets[slot] = edge_offset;
            entries[cp].edge_count += 1;
            edge_verts.push((pe, CellVertex { pos: fine.inter.pos.xyz() }));
        }
    }

    let patches_record = LeafPatches {
        entries,
        count: component_count as u8,
    };

    // The conventional hermite structure is still needed when this leaf is
    // merged upwards later.
    let merged_hermite = LeafHermiteData::merge(*hermites)?;

    Some(MultiPatchOutcome {
        mask,
        surface_verts,
        edge_verts,
        patches: patches_record,
        records,
        nesting: any_multi_child as u8,
        merged_hermite,
    })
}

/// Looks up the sampled intersection for one edge of a child leaf.
///
/// For ordinary leaves this comes from the per-leaf hermite data; for leaves
/// that were themselves produced by this module, it comes from the octree's
/// per-patch constraint side table (which is the only place that retains
/// their internal crossings).
fn child_intersection(
    leaf: &Leaf<3>,
    child: u8,
    local_edge: u8,
    local_patch: u8,
    hermites: &[LeafHermiteData; 8],
    records: &[MultiPatchRecord],
) -> Option<LeafIntersection> {
    let inter = if leaf.patches.is_some() {
        let record =
            records.iter().find(|r| r.leaf_index == leaf.index)?;
        let constraints = &record.patches[local_patch as usize];
        let pos = constraints
            .edges
            .iter()
            .position(|&e| e == local_edge)?;
        constraints.intersections[pos].clone()
    } else {
        hermites[child as usize].intersections[local_edge as usize]
    };
    if inter.pos.w == 0.0 {
        return None;
    }
    Some(inter)
}

/// Returns true for finite, non-zero gradients (zero normals would produce
/// NaN normals in the QEF solver).
fn valid_gradient(grad: &nalgebra::Vector4<f32>) -> bool {
    grad.xyz().iter().all(|f| f.is_finite()) && grad.xyz().norm() > 0.0
}

/// Union-find over fine patch ids
struct UnionFind {
    parent: Vec<usize>,
}

impl UnionFind {
    fn new(len: usize) -> Self {
        Self {
            parent: (0..len).collect(),
        }
    }
    fn find(&mut self, mut i: usize) -> usize {
        while self.parent[i] != i {
            self.parent[i] = self.parent[self.parent[i]];
            i = self.parent[i];
        }
        i
    }
    fn union(&mut self, a: usize, b: usize) {
        let ra = self.find(a);
        let rb = self.find(b);
        if ra != rb {
            self.parent[rb] = ra;
        }
    }
}

/// Lattice id (4-scale, each axis 0..=4) of a child's local corner.
///
/// Lattice coordinates are *sums* of the child origin coordinate (0 or 2 on
/// each axis) and twice the local corner coordinate (0 or 2); a bitwise OR
/// would conflate points such as a child's high corner with a parent corner.
fn lattice4_from_child_corner(child: u8, local_corner: u8) -> u16 {
    let mut out = 0u16;
    for axis in 0..3u8 {
        let bit = 1 << axis;
        let coord = 2 * ((child & bit) != 0) as u16
            + 2 * ((local_corner & bit) != 0) as u16;
        out |= coord << (8 - 4 * axis);
    }
    out
}

/// Canonical key for a fine segment between two 4-scale lattice points
fn segment_key4(p0: u16, p1: u16) -> u32 {
    let (lo, hi) = (p0.min(p1), p0.max(p1));
    ((lo as u32) << 16) | hi as u32
}

/// Decodes a 4-scale lattice point id into `[ix, iy, iz]`, each in 0..=4
fn lattice4_coords(p: u16) -> [u8; 3] {
    [
        ((p >> 8) & 0xf) as u8,
        ((p >> 4) & 0xf) as u8,
        (p & 0xf) as u8,
    ]
}

/// 4-scale lattice id of a corner of a leaf nested one level inside child
/// slot `child`: the nested leaf occupies child-of-child slot `owner` and
/// the corner is its local corner `local_corner`.
fn lattice4_nested_corner(
    child: u8,
    owner: u8,
    local_corner: u8,
) -> u16 {
    let mut out = 0u16;
    for axis in 0..3u8 {
        let bit = 1 << axis;
        let coord = 2 * ((child & bit) != 0) as u16
            + ((owner & bit) != 0) as u16
            + ((local_corner & bit) != 0) as u16;
        out |= coord << (8 - 4 * axis);
    }
    out
}

/// Segment endpoints of a constraint conserved by a nested multi-patch leaf
fn child_record_segment(
    child: u8,
    owner: u8,
    local_edge: u8,
) -> (u16, u16) {
    let (s0, s1) = Edge::new(local_edge).corners();
    (
        lattice4_nested_corner(child, owner, s0.get()),
        lattice4_nested_corner(child, owner, s1.get()),
    )
}

/// True if a 4-scale lattice point lies on the parent cell boundary
fn lattice4_on_parent_boundary(p: u16) -> bool {
    lattice4_coords(p).iter().any(|&c| c == 0 || c == 4)
}

/// If both fixed coordinates of a fine segment are on parent corner planes
/// (coordinate 0 or 4), returns the parent undirected edge index of the line
/// containing it.
fn parent_edge_line4(p0: u16, p1: u16) -> Option<u8> {
    let c0 = lattice4_coords(p0);
    let c1 = lattice4_coords(p1);
    let mut varying = None;
    for axis in 0..3 {
        if c0[axis] != c1[axis] {
            if varying.is_some() {
                return None;
            }
            varying = Some(axis);
        } else if c0[axis] != 0 && c0[axis] != 4 {
            // Fixed coordinate on an interior lattice plane: not a parent
            // edge line.
            return None;
        }
    }
    let t = varying?;
    let u = (t + 1) % 3;
    let v = (t + 2) % 3;
    let edge = (t as u8) * 4 + (c0[u] / 4) + (c0[v] / 4) * 2;
    Some(edge)
}

/// The fine surface restricted to the parent cell
struct Complex {
    /// Lattice segment key -> intersection node id
    node_for_seg: BTreeMap<u32, usize>,
    /// Arcs between intersection nodes, with multiplicity (1 = one leaf
    /// patch uses it, 2 = glued across an internal shared face)
    arc_count: BTreeMap<(usize, usize), u8>,
    /// Plane tag for each distinct arc: `(normal axis, 4-scale coordinate)`
    arc_plane: BTreeMap<(usize, usize), (usize, u8)>,
    /// Intersection node -> component that owns it
    node_component: Vec<u8>,
}

impl Complex {
    fn node(&mut self, seg: u32, component: u8) -> usize {
        if let Some(&id) = self.node_for_seg.get(&seg) {
            id
        } else {
            let id = self.node_for_seg.len();
            self.node_for_seg.insert(seg, id);
            self.node_component.push(component);
            id
        }
    }
}

/// Builds the fine surface complex from the connected fine patches.
///
/// Arcs internal to a single leaf's own triangulation (at 4-scale planes 1
/// or 3) are retained for gluing validation but excluded from boundary
/// reasoning; only arcs on inter-leaf mid planes (coordinate 2) may be
/// glued, and only arcs on the parent boundary (coordinate 0 or 4) count as
/// surface boundary.
fn build_complex(patches: &[FinePatch]) -> Option<Complex> {
    let mut complex = Complex {
        node_for_seg: BTreeMap::new(),
        arc_count: BTreeMap::new(),
        arc_plane: BTreeMap::new(),
        node_component: Vec::new(),
    };

    for patch in patches {
        let comp = patch.component;

        for e in &patch.edges {
            complex.node(e.seg, comp);
        }

        // Order the patch's edges into their boundary cycle: two edges are
        // consecutive when they share a leaf corner.
        let order = edge_cycle_order(patch)?;

        for w in order.windows(2) {
            let e0 = &patch.edges[w[0]];
            let e1 = &patch.edges[w[1]];
            let n0 = complex.node(e0.seg, comp);
            let n1 = complex.node(e1.seg, comp);
            let key = (n0.min(n1), n0.max(n1));
            let plane = shared_face_plane(patch.child, e0, e1);
            let count = complex.arc_count.entry(key).or_insert(0);
            *count += 1;
            if *count > 2 {
                // Non-manifold: three or more surface sheets meet here
                return None;
            }
            complex.arc_plane.entry(key).or_insert(plane);
        }
    }

    // Validate gluing: an arc is either a single-leaf fan arc (on any face
    // except an inter-leaf mid plane) or a pair glued exactly across a mid
    // plane.
    for (&(a, b), &count) in &complex.arc_count {
        let (_, coord) = complex.arc_plane[&(a, b)];
        let on_mid_plane = coord == 2;
        match count {
            1 if !on_mid_plane => {}
            2 if on_mid_plane => {}
            _ => return None,
        }
    }

    Some(complex)
}

/// Orders a fine patch's edges into their single boundary cycle by shared
/// leaf corners
fn edge_cycle_order(patch: &FinePatch) -> Option<Vec<usize>> {
    let n = patch.edges.len();
    if n < 3 {
        return None;
    }
    let mut adjacency = vec![Vec::new(); n];
    for i in 0..n {
        for j in (i + 1)..n {
            if edges_share_leaf_corner(patch.child, &patch.edges[i], &patch.edges[j])
            {
                adjacency[i].push(j);
                adjacency[j].push(i);
            }
        }
        if adjacency[i].len() != 2 {
            return None;
        }
    }
    let mut order = Vec::with_capacity(n + 1);
    let mut prev = None;
    let mut cur = 0;
    for _ in 0..n {
        order.push(cur);
        let next = adjacency[cur]
            .iter()
            .copied()
            .find(|&x| Some(x) != prev)
            .expect("adjacency was verified above");
        prev = Some(cur);
        cur = next;
    }
    if cur != 0 {
        return None;
    }
    order.push(0);
    Some(order)
}

/// Checks whether two fine edges of a leaf share a corner of that leaf
fn edges_share_leaf_corner(child: u8, e0: &FineEdge, e1: &FineEdge) -> bool {
    let (a0, a1) = Edge::new(e0.local_edge).corners();
    let (b0, b1) = Edge::new(e1.local_edge).corners();
    for x in [a0.get(), a1.get()] {
        for y in [b0.get(), b1.get()] {
            if lattice4_from_child_corner(child, x)
                == lattice4_from_child_corner(child, y)
            {
                return true;
            }
        }
    }
    false
}

/// Returns the face `(normal axis, 4-scale plane coordinate)` shared by two
/// consecutive edges of a leaf patch
fn shared_face_plane(
    child: u8,
    e0: &FineEdge,
    e1: &FineEdge,
) -> (usize, u8) {
    let (a0, a1) = Edge::new(e0.local_edge).corners();
    let (b0, b1) = Edge::new(e1.local_edge).corners();
    let mut shared = None;
    for x in [a0.get(), a1.get()] {
        for y in [b0.get(), b1.get()] {
            let gx = lattice4_from_child_corner(child, x);
            let gy = lattice4_from_child_corner(child, y);
            if gx == gy {
                shared = Some(gx);
            }
        }
    }
    let corner = shared.expect("consecutive patch edges share a corner");
    let t0 = a0.get() ^ a1.get();
    let t1 = b0.get() ^ b1.get();
    let normal = (t0 | t1) ^ 0b111;
    let axis = normal.trailing_zeros() as usize;
    (axis, lattice4_coords(corner)[axis])
}

/// Verifies that one connected component is a topological disk with exactly
/// one boundary ring, and that ring lies on the parent cell boundary.
fn check_component_is_disk(
    comp: usize,
    patches: &[FinePatch],
    complex: &Complex,
) -> Option<()> {
    let comp = comp as u8;

    // Intersection nodes owned by this component
    let nodes: BTreeSet<usize> = complex
        .node_component
        .iter()
        .enumerate()
        .filter(|(_, c)| **c == comp)
        .map(|(i, _)| i)
        .collect();
    if nodes.is_empty() {
        return None;
    }

    // Boundary arcs: single-use arcs lying on a parent boundary plane
    // (4-scale coordinate 0 or 4), restricted to this component.
    let mut boundary_neighbors: BTreeMap<usize, Vec<usize>> = BTreeMap::new();
    let mut boundary_arcs = 0usize;
    for (&(a, b), &count) in &complex.arc_count {
        if count != 1 || !nodes.contains(&a) || !nodes.contains(&b) {
            continue;
        }
        let (axis, coord) = complex.arc_plane[&(a, b)];
        if coord != 0 && coord != 4 {
            continue;
        }
        let _ = axis;
        boundary_neighbors.entry(a).or_default().push(b);
        boundary_neighbors.entry(b).or_default().push(a);
        boundary_arcs += 1;
    }
    if boundary_arcs == 0 {
        // Closed shell entirely inside the parent
        return None;
    }
    for neighbors in boundary_neighbors.values() {
        if neighbors.len() != 2 {
            return None;
        }
    }

    // The boundary arcs must form a single cycle, and every boundary node
    // must sit on the parent boundary.
    let start = *boundary_neighbors.keys().next()?;
    let mut prev = None;
    let mut cur = start;
    let mut walked = 0;
    loop {
        let seg = *complex
            .node_for_seg
            .iter()
            .find(|(_, id)| **id == cur)?
            .0;
        let hi = (seg >> 16) as u16;
        let lo = (seg & 0xffff) as u16;
        if !lattice4_on_parent_boundary(hi)
            || !lattice4_on_parent_boundary(lo)
        {
            return None;
        }
        let next = *boundary_neighbors[&cur]
            .iter()
            .find(|&&n| Some(n) != prev)?;
        prev = Some(cur);
        cur = next;
        walked += 1;
        if cur == start {
            break;
        }
        if walked > boundary_arcs {
            return None;
        }
    }
    if walked != boundary_arcs {
        // More than one boundary ring
        return None;
    }

    // The component is connected by construction (union-find); the single
    // boundary ring on the parent boundary and the in-face chain checks
    // below rule out extra loops and swallowed sheets.
    let _ = patches;
    Some(())
}

/// Checks that, on each of the six parent faces, fine connection pairings
/// between parent-edge crossings match the coarse patch's pairings exactly.
fn check_face_pairings(
    comp: usize,
    _coarse_patch: usize,
    patches: &[FinePatch],
    complex: &Complex,
    coarse_edges: &[DirectedEdge],
) -> Option<()> {
    let comp = comp as u8;

    // Coarse pairings per parent face, keyed by parent edge indices
    let mut coarse_pairs: BTreeMap<(usize, u8), Vec<(u8, u8)>> = BTreeMap::new();
    let coarse_cycle = parent_edge_cycle(coarse_edges)?;
    for w in coarse_cycle.windows(2) {
        let e0 = coarse_edges[w[0]];
        let e1 = coarse_edges[w[1]];
        let (axis, side) = parent_arc_face(e0, e1)?;
        let pair = (
            e0.to_undirected().index() as u8,
            e1.to_undirected().index() as u8,
        );
        let pair = (pair.0.min(pair.1), pair.0.max(pair.1));
        coarse_pairs.entry((axis, side)).or_default().push(pair);
    }

    // Fine pairings per parent face: on each face, build the adjacency graph
    // of boundary nodes restricted to that face and walk maximal chains;
    // every chain must start and end at a parent-edge crossing, and its
    // endpoint pair must match one of the coarse pairings.  A closed
    // in-face loop is rejected because it never reaches a parent edge.
    let mut fine_pairs: BTreeMap<(usize, u8), Vec<(u8, u8)>> = BTreeMap::new();
    for face_axis in 0..3usize {
        for side in 0..2u8 {
            let plane_coord = side * 4;
            let face_nodes =
                face_boundary_nodes(complex, comp, face_axis, plane_coord);
            if face_nodes.is_empty() {
                continue;
            }
            let mut adjacency: BTreeMap<usize, Vec<usize>> = BTreeMap::new();
            for (&(a, b), &count) in &complex.arc_count {
                if count != 1
                    || !face_nodes.contains(&a)
                    || !face_nodes.contains(&b)
                {
                    continue;
                }
                let (axis, coord) = complex.arc_plane[&(a, b)];
                if axis != face_axis || coord != plane_coord {
                    continue;
                }
                adjacency.entry(a).or_default().push(b);
                adjacency.entry(b).or_default().push(a);
            }
            // Interior chain points must have degree 2 within the face;
            // parent-edge crossings are chain endpoints and have exactly one
            // incident arc per adjacent face (degree 1 here).
            let mut endpoints: BTreeSet<usize> = BTreeSet::new();
            for (&node, neighbors) in &adjacency {
                if node_parent_edge(complex, node).is_some() {
                    if neighbors.is_empty() {
                        return None;
                    }
                    endpoints.insert(node);
                } else if neighbors.len() != 2 {
                    return None;
                }
            }
            if endpoints.is_empty() {
                // Closed loop entirely within the face
                return None;
            }
            // Walk one chain per endpoint; each chain connects two endpoints.
            let mut visited_arcs: BTreeSet<(usize, usize)> = BTreeSet::new();
            let mut visited_nodes: BTreeSet<usize> = BTreeSet::new();
            let mut endpoint_seen: BTreeSet<usize> = BTreeSet::new();
            for start in endpoints.iter().copied() {
                if endpoint_seen.contains(&start) {
                    continue;
                }
                let mut prev = None;
                let mut cur = start;
                visited_nodes.insert(cur);
                loop {
                    let next = adjacency
                        .get(&cur)?
                        .iter()
                        .copied()
                        .find(|&n| Some(n) != prev)?;
                    let arc = (cur.min(next), cur.max(next));
                    if !visited_arcs.insert(arc) {
                        return None;
                    }
                    prev = Some(cur);
                    cur = next;
                    visited_nodes.insert(cur);
                    if endpoints.contains(&cur) {
                        break;
                    }
                }
                let e0 = node_parent_edge(complex, start)?;
                let e1 = node_parent_edge(complex, cur)?;
                let pair = (e0.min(e1), e0.max(e1));
                fine_pairs.entry((face_axis, side)).or_default().push(pair);
                endpoint_seen.insert(start);
                endpoint_seen.insert(cur);
            }
            // Every node in the face graph must belong to a chain that ends
            // at parent-edge crossings; an unvisited component would be an
            // extra closed in-face loop.
            if visited_nodes.len() != adjacency.len() {
                return None;
            }
        }
    }

    for (key, mut pairs) in coarse_pairs {
        pairs.sort();
        let mut got = fine_pairs.remove(&key).unwrap_or_default();
        got.sort();
        if pairs != got {
            return None;
        }
    }
    if !fine_pairs.is_empty() {
        return None;
    }
    let _ = patches;
    Some(())
}

/// Returns the boundary intersection nodes lying in one parent face
fn face_boundary_nodes(
    complex: &Complex,
    comp: u8,
    face_axis: usize,
    plane_coord: u8,
) -> BTreeSet<usize> {
    complex
        .node_for_seg
        .iter()
        .filter(|(_, id)| complex.node_component[**id] == comp)
        .filter(|(seg, _)| {
            let s = **seg;
            let p0 = (s >> 16) as u16;
            let p1 = (s & 0xffff) as u16;
            [p0, p1].iter().all(|&p| {
                let coords = lattice4_coords(p);
                coords[face_axis] == plane_coord
            })
        })
        .map(|(_, id)| *id)
        .collect()
}

/// Returns the parent edge line that an intersection node lies on
fn node_parent_edge(complex: &Complex, node: usize) -> Option<u8> {
    let seg = *complex
        .node_for_seg
        .iter()
        .find(|(_, id)| **id == node)?
        .0;
    let p0 = (seg >> 16) as u16;
    let p1 = (seg & 0xffff) as u16;
    parent_edge_line4(p0, p1)
}

/// Orders a coarse patch's parent edges into their boundary cycle
fn parent_edge_cycle(edges: &[DirectedEdge]) -> Option<Vec<usize>> {
    let n = edges.len();
    if n < 3 {
        return None;
    }
    let mut adjacency = vec![Vec::new(); n];
    for i in 0..n {
        for j in (i + 1)..n {
            let (a0, a1) = (edges[i].start(), edges[i].end());
            let (b0, b1) = (edges[j].start(), edges[j].end());
            let shares = [a0.get(), a1.get()]
                .iter()
                .any(|x| [b0.get(), b1.get()].contains(x));
            if shares {
                adjacency[i].push(j);
                adjacency[j].push(i);
            }
        }
        if adjacency[i].len() != 2 {
            return None;
        }
    }
    let mut order = Vec::with_capacity(n + 1);
    let mut prev = None;
    let mut cur = 0;
    for _ in 0..n {
        order.push(cur);
        let next = adjacency[cur]
            .iter()
            .copied()
            .find(|&x| Some(x) != prev)?;
        prev = Some(cur);
        cur = next;
    }
    if cur != 0 {
        return None;
    }
    order.push(0);
    Some(order)
}

/// Returns the parent face `(normal axis, side 0/1)` containing an arc
/// between two coarse parent edges
fn parent_arc_face(e0: DirectedEdge, e1: DirectedEdge) -> Option<(usize, u8)> {
    let (a0, a1) = (e0.start(), e0.end());
    let (b0, b1) = (e1.start(), e1.end());
    let mut shared_corner = None;
    for x in [a0.get(), a1.get()] {
        for y in [b0.get(), b1.get()] {
            if x == y {
                shared_corner = Some(x);
            }
        }
    }
    let corner = shared_corner?;
    let t0 = a0.get() ^ a1.get();
    let t1 = b0.get() ^ b1.get();
    let normal = (t0 | t1) ^ 0b111;
    let axis = normal.trailing_zeros() as usize;
    Some((axis, (corner >> axis) & 1))
}
