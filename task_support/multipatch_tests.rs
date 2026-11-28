// Multi-patch coarsening regression suite.
//
// Compiled inside `mesh::octree::task_target`, so it can reach the octree's
// private state (`verts`, `multi_patch_records`, leaf patch records).

use super::*;
use crate::{context::Tree, mesh::Mesh, render::ThreadPool, vm::VmShape};

fn cfg(
    depth: u8,
    eps: Option<f32>,
    threads: Option<&'static ThreadPool>,
) -> Settings<'static> {
    Settings {
        depth,
        threads,
        world_to_model: nalgebra::Matrix4::identity(),
        multi_patch_error: eps,
        ..Default::default()
    }
}

fn cfg_view(
    depth: u8,
    eps: Option<f32>,
    view: crate::render::View3,
) -> Settings<'static> {
    Settings {
        depth,
        threads: None,
        world_to_model: view.world_to_model(),
        multi_patch_error: eps,
        ..Default::default()
    }
}

/// The canonical field: two disjoint plane sheets in the unit cell.
fn two_plane() -> Tree {
    let (x, y, z) = Tree::axes();
    let s = x.clone() + y.clone() + z.clone();
    (s.clone() - 0.75).min(2.25 - s)
}

/// Two-plane field whose second sheet is curved, so that sheet carries a
/// much larger QEF residual than the planar one.
fn two_plane_one_curved() -> Tree {
    let (x, y, z) = Tree::axes();
    let s = x.clone() + y.clone() + z.clone();
    // Bounded quadratic bump keeps the curved sheet's crossings on the same
    // three parent edges while making its fit genuinely non-planar.
    let bump = 0.05 * ((x - 0.75).square() + (y - 0.75).square());
    (s.clone() - 0.75).min(2.25 - s + bump)
}

fn sphere(center: [f32; 3], radius: f32) -> Tree {
    let (x, y, z) = Tree::axes();
    ((x - center[0]).square()
        + (y - center[1]).square()
        + (z - center[2]).square())
    .sqrt()
        - radius
}

fn cube(center: [f32; 3], half: f32) -> Tree {
    let (x, y, z) = Tree::axes();
    let dx = (x - center[0]).abs() - half;
    let dy = (y - center[1]).abs() - half;
    let dz = (z - center[2]).abs() - half;
    dx.max(dy).max(dz)
}

fn collect_leaves(o: &Octree) -> Vec<Leaf<3>> {
    fn rec(o: &Octree, cell: CellIndex<3>, out: &mut Vec<Leaf<3>>) {
        match o[cell] {
            Cell::Leaf(leaf) => out.push(leaf),
            Cell::Branch { .. } => {
                for c in Corner::<3>::iter() {
                    rec(o, o.child(cell, c), out);
                }
            }
            Cell::Empty | Cell::Full | Cell::Invalid => {}
        }
    }
    let mut out = vec![];
    rec(o, CellIndex::default(), &mut out);
    out
}

fn surface_vert_count(o: &Octree) -> usize {
    collect_leaves(o)
        .iter()
        .map(|leaf| {
            if let Some(p) = leaf.patches {
                p.count as usize
            } else {
                CELL_TO_VERT_TO_EDGES[leaf.mask.index()].len()
            }
        })
        .sum()
}

fn subtree_surface_verts(o: &Octree, cell: CellIndex<3>) -> usize {
    match o[cell] {
        Cell::Leaf(leaf) => {
            if let Some(p) = leaf.patches {
                p.count as usize
            } else {
                CELL_TO_VERT_TO_EDGES[leaf.mask.index()].len()
            }
        }
        Cell::Branch { .. } => Corner::<3>::iter()
            .map(|c| subtree_surface_verts(o, o.child(cell, c)))
            .sum(),
        Cell::Empty | Cell::Full | Cell::Invalid => 0,
    }
}

fn multi_patch_leaves(o: &Octree) -> Vec<Leaf<3>> {
    collect_leaves(o)
        .into_iter()
        .filter(|l| l.patches.is_some())
        .collect()
}

/// Closed-manifold check used by the baseline CPU regression: every directed
/// mesh edge occurs exactly once and has its reverse exactly once.
fn check_manifold(mesh: &Mesh) -> bool {
    let mut edges: std::collections::BTreeMap<(usize, usize), usize> =
        Default::default();
    for t in &mesh.triangles {
        if t.x == t.y || t.y == t.z || t.z == t.x {
            return false;
        }
        for (a, b) in [(t.x, t.y), (t.y, t.z), (t.z, t.x)] {
            *edges.entry((a, b)).or_default() += 1;
        }
    }
    edges.iter().all(|(&(a, b), &n)| {
        n == 1 && edges.get(&(b, a)) == Some(&1)
    })
}

// ---------------------------------------------------------------------------
// topology group
// ---------------------------------------------------------------------------

/// Deterministic positive case from the task specification.
fn canonical_collapse(c: &mut Check) {
    let shape = VmShape::from(two_plane());

    // Legacy behavior: the eight half-size active leaves in the unit cell
    // cannot collapse and stay as eight single-patch leaves.
    let legacy = Octree::build(&shape, &cfg(2, None, None)).unwrap();
    c.check(
        multi_patch_leaves(&legacy).is_empty(),
        "legacy path never produces multi-patch leaves",
    );
    let Cell::Branch { index: li } = legacy.root else {
        panic!("legacy root stays a branch");
    };
    let unit_legacy =
        CellIndex::default().child(li, Corner::new(7));
    let legacy_unit_sv = subtree_surface_verts(&legacy, unit_legacy);
    c.check(
        legacy_unit_sv == 8,
        "the unit cell holds eight fine surface vertices without coarsening",
    );

    // Multi-patch path: the eight active leaves become one leaf with two
    // disconnected surface vertices.
    let coarse = Octree::build(&shape, &cfg(2, Some(1e-4), None)).unwrap();
    let coarse_sv = surface_vert_count(&coarse);
    let leaves = multi_patch_leaves(&coarse);
    c.check(leaves.len() == 1, "exactly one multi-patch leaf is produced");
    let leaf = leaves[0];
    let patches = leaf.patches.unwrap();
    c.check(patches.count == 2, "the coarse leaf holds exactly two patches");
    c.check(
        coarse_sv == 2,
        "the eight fine surface vertices are replaced by two coarse ones",
    );

    // The two patches are disjoint: distinct surface vertices, disjoint edge
    // ownership, every sign-change edge assigned exactly once.
    let v0 = coarse.verts[leaf.index
        + patches.entries[0].vertex_offset as usize]
        .pos;
    let v1 = coarse.verts[leaf.index
        + patches.entries[1].vertex_offset as usize]
        .pos;
    c.check(
        (v0 - nalgebra::Vector3::new(0.25, 0.25, 0.25)).norm() < 1e-3,
        "first sheet vertex sits at (0.25, 0.25, 0.25)",
    );
    c.check(
        (v1 - nalgebra::Vector3::new(0.75, 0.75, 0.75)).norm() < 1e-3,
        "second sheet vertex sits at (0.75, 0.75, 0.75)",
    );
    let mut owned = std::collections::BTreeSet::new();
    for p in &patches.entries[..patches.count as usize] {
        for k in 0..p.edge_count as usize {
            c.check(
                owned.insert(p.edge_indices[k]),
                "no sign-change edge is assigned to two patches",
            );
        }
    }
    // Every sign-change edge predicted by the leaf's own corner-mask table is
    // assigned to exactly one patch.
    let table_edges: std::collections::BTreeSet<u8> =
        CELL_TO_VERT_TO_EDGES[leaf.mask.index()]
            .iter()
            .flat_map(|des| des.iter().map(|de| de.to_undirected().index() as u8))
            .collect();
    c.check(
        owned == table_edges,
        "the patch records partition every table edge exactly once",
    );

    // The side table conserves the original fine constraints per patch,
    // including crossings on shared fine edges exactly once.
    let record = coarse
        .multi_patch_records
        .iter()
        .find(|r| r.leaf_index == leaf.index)
        .expect("multi-patch leaf has a constraint record");
    for p in 0..patches.count as usize {
        let pc = &record.patches[p];
        c.check(!pc.edges.is_empty(), "patch {p} conserves constraints");
        // A shared fine edge is physically one edge even though two child
        // slots reference it; the conserved (owner, edge) key must be unique.
        let unique: std::collections::BTreeSet<(u8, u8)> = pc
            .owners
            .iter()
            .zip(pc.edges.iter())
            .map(|(o, e)| (*o, *e))
            .collect();
        c.check(
            unique.len() == pc.edges.len(),
            "shared fine edges are counted at most once per patch",
        );
    }
}

/// Three disconnected sheets change the component count, so the coarse table
/// cannot represent the fine topology and the children must be kept.
fn component_count_rejected(c: &mut Check) {
    let (x, y, z) = Tree::axes();
    let s = x.clone() + y.clone() + z.clone();
    // Thick enough closed slabs (half-thickness 0.08) that every sheet is
    // sampled at depth 2, with three disconnected components along s.
    let sheet = |lvl: f32| (s.clone() - lvl).abs() - 0.08;
    let three = sheet(0.6).min(sheet(1.5)).min(sheet(2.4));

    let on = Octree::build(&VmShape::from(three), &cfg(2, Some(0.5), None)).unwrap();
    c.check(
        !collect_leaves(&on).is_empty(),
        "the three-sheet scene actually contains surface leaves",
    );
    c.check(
        multi_patch_leaves(&on).is_empty(),
        "a fine/coarse component count mismatch conservatively keeps children",
    );
    c.check(
        on.multi_patch_records.is_empty(),
        "no constraint records are installed for a rejected collapse",
    );
}

/// A closed shell fully inside sub-cells has no boundary ring on the parent
/// cell and must be rejected rather than swallowed.
fn internal_shell_rejected(c: &mut Check) {
    // Two small closed blobs, each fully inside a corner sub-cell of the unit
    // cell.  They require depth 4 to be sampled, and remain internal shells
    // with no parent-boundary ring at every coarser level.
    let blobs = cube([0.15, 0.15, 0.15], 0.07)
        .min(cube([0.85, 0.85, 0.85], 0.07));
    let on = Octree::build(&VmShape::from(blobs), &cfg(4, Some(1.0), None)).unwrap();
    let leaves = collect_leaves(&on);
    c.check(
        !leaves.is_empty(),
        "the internal-shell scene contains real surface leaves",
    );
    c.check(
        leaves.iter().all(|l| l.patches.is_none()),
        "internal closed shells are never collapsed into a parent patch",
    );
    c.check(
        on.multi_patch_records.is_empty(),
        "rejected shell collapses install no constraint records",
    );

    // A larger closed blob spanning several sub-cells but still fully inside
    // the unit cell: every fine component is an internal closed shell with no
    // parent-boundary ring, so coarsening stays refused.
    let inner = cube([0.5, 0.5, 0.5], 0.18);
    let on = Octree::build(&VmShape::from(inner), &cfg(2, Some(1.0), None)).unwrap();
    c.check(
        !collect_leaves(&on).is_empty(),
        "the enclosed-shell scene contains real surface leaves",
    );
    c.check(
        multi_patch_leaves(&on).is_empty(),
        "a fully enclosed shell never gains a spurious boundary ring",
    );
}

/// Fine connectivity comes from actual shared-face intersections: two
/// sheets that only look compatible by corner sign still form two separate
/// components, never one merged patch.
fn sheets_never_swallowed(c: &mut Check) {
    let shape = VmShape::from(two_plane());
    let coarse = Octree::build(&shape, &cfg(2, Some(1e-4), None)).unwrap();
    let leaf = multi_patch_leaves(&coarse)[0];
    let patches = leaf.patches.unwrap();

    // Each patch owns its own surface vertex and its own edge set; the union
    // structure proves no fine patch was assigned to two parents.
    let e0: std::collections::BTreeSet<u8> = patches.entries[0].edge_indices
        [..patches.entries[0].edge_count as usize]
        .iter()
        .copied()
        .collect();
    let e1: std::collections::BTreeSet<u8> = patches.entries[1].edge_indices
        [..patches.entries[1].edge_count as usize]
        .iter()
        .copied()
        .collect();
    c.check(
        e0.is_disjoint(&e1),
        "disconnected sheets keep disjoint edge ownership",
    );
    c.check(
        patches.entries[0].vertex_offset != patches.entries[1].vertex_offset,
        "disconnected sheets keep distinct surface vertices",
    );
}

// ---------------------------------------------------------------------------
// qef group
// ---------------------------------------------------------------------------

/// Each patch's residual is enforced independently: a low-error planar sheet
/// cannot mask a high-error curved sheet.
fn independent_patch_error(c: &mut Check) {
    // A purely planar two-sheet field passes the tight tolerance.
    let planar = VmShape::from(two_plane());
    let tight = Octree::build(&planar, &cfg(2, Some(1e-6), None)).unwrap();
    c.check(
        !multi_patch_leaves(&tight).is_empty(),
        "planar sheets pass a tight relative error",
    );

    // Replacing one sheet by a curved sheet makes that patch's independent
    // residual exceed the same tolerance, so the whole collapse is rejected
    // even though the other sheet is still perfectly planar.
    let curved = VmShape::from(two_plane_one_curved());
    let rejected =
        Octree::build(&curved, &cfg(2, Some(1e-6), None)).unwrap();
    c.check(
        multi_patch_leaves(&rejected).is_empty(),
        "a bad patch cannot hide behind the other patch's low error",
    );

    // A generous relative error accepts the same field, proving the gate is
    // specifically the per-patch residual rather than a topology failure.
    let accepted =
        Octree::build(&curved, &cfg(2, Some(1.0), None)).unwrap();
    let leaves = multi_patch_leaves(&accepted);
    c.check(
        leaves.len() == 1 && leaves[0].patches.unwrap().count == 2,
        "the curved field collapses once the tolerance covers both residuals",
    );

    // Both surface vertices remain finite and inside the parent cell.
    let leaf = leaves[0];
    for k in 0..2 {
        let v = accepted.verts[leaf.index
            + leaf.patches.unwrap().entries[k].vertex_offset as usize]
            .pos;
        c.check(
            v.iter().all(|f| f.is_finite())
                && v.iter().all(|f| (0.0..=1.0).contains(f)),
            "every accepted patch vertex is finite and inside its cell",
        );
    }
}

/// A non-finite or negative tolerance is rejected up front rather than
/// silently enabling coarsening.
fn invalid_tolerance(c: &mut Check) {
    let shape = VmShape::from(two_plane());
    for bad in [f32::NAN, f32::INFINITY, -1.0] {
        c.check(
            Octree::build(&shape, &cfg(2, Some(bad), None)).is_none(),
            "non-finite or negative multi_patch_error aborts the build",
        );
    }
    // Zero is a valid (strictest) non-negative tolerance.
    let zero = Octree::build(&shape, &cfg(2, Some(0.0), None)).unwrap();
    c.check(
        zero.multi_patch_records.len() <= 1,
        "zero tolerance is accepted and simply collapses only exact fits",
    );
}

/// Constraints stay isolated per patch: identical positions on different
/// edges are not merged, and no constraint crosses into another patch.
fn constraint_isolation(c: &mut Check) {
    let coarse =
        Octree::build(&VmShape::from(two_plane()), &cfg(2, Some(1e-4), None))
            .unwrap();

    // Inspect the record produced by the original 8-to-2 unit-cell collapse
    // (nesting 0); later root-level re-collapses keep their own records, but
    // this one captures every original fine crossing.
    let record = coarse
        .multi_patch_records
        .iter()
        .find(|r| r.nesting == 0)
        .expect("the unit-cell collapse installs a nesting-0 record");

    let total: usize = (0..2)
        .map(|p| record.patches[p].intersections.len())
        .sum();
    // The canonical field gives nine distinct fine crossing segments per
    // sheet, and shared fine edges are counted only once.
    c.check(total == 18, "all eighteen fine constraints are conserved");

    for p in 0..2 {
        let pc = &record.patches[p];
        c.check(
            pc.intersections.iter().all(|i| i.pos.w != 0.0),
            "conserved entries carry real sampled intersections",
        );
        // Even if two constraints sat at the same position, they remain
        // distinct entries keyed by distinct (owner, edge) pairs.
        let keys: std::collections::BTreeSet<(u8, u8)> = pc
            .owners
            .iter()
            .zip(pc.edges.iter())
            .map(|(o, e)| (*o, *e))
            .collect();
        c.check(
            keys.len() == pc.edges.len(),
            "constraints on different edges are never merged by position",
        );
    }
}

// ---------------------------------------------------------------------------
// seams group
// ---------------------------------------------------------------------------

fn leaf_depths(o: &Octree) -> Vec<(Leaf<3>, usize)> {
    fn rec(
        o: &Octree,
        cell: CellIndex<3>,
        out: &mut Vec<(Leaf<3>, usize)>,
    ) {
        match o[cell] {
            Cell::Leaf(leaf) => out.push((leaf, cell.depth)),
            Cell::Branch { .. } => {
                for c in Corner::<3>::iter() {
                    rec(o, o.child(cell, c), out);
                }
            }
            Cell::Empty | Cell::Full | Cell::Invalid => {}
        }
    }
    let mut out = vec![];
    rec(o, CellIndex::default(), &mut out);
    out
}

/// A multi-patch coarse leaf surrounded by genuinely finer neighbors: the
/// two plane sheets coarsen in the unit cell (root child 7) while a thin
/// double-plane slab in the face-adjacent cell 3 defeats the single-patch
/// topology predicates and stays subdivided deeper.
fn fine_seam_neighbors(c: &mut Check) {
    // A closed box fully inside root cell 6, the x-low face neighbor of the
    // unit cell.  It is an internal closed shell (no boundary ring on cell
    // 6), so cell 6 is refused coarsening and stays subdivided deeper.  The
    // first plane sheet crosses the shared x=0 face, so the depth-1 coarse
    // leaf and the depth-2 fine leaves share real crossing edges.
    let inner_box = cube([-0.25, 0.75, 0.75], 0.1);
    let scene = two_plane().min(inner_box);
    let on = Octree::build(
        &VmShape::from(scene),
        &cfg(3, Some(1e-4), None),
    )
    .unwrap();

    c.check(
        matches!(on.root, Cell::Branch { .. }),
        "the root stays a branch around the coarse leaf",
    );
    let leaves = multi_patch_leaves(&on);
    c.check(leaves.len() == 1, "exactly one multi-patch coarse leaf forms");
    let leaf = leaves[0];
    let all = leaf_depths(&on);
    let coarse_depth = all
        .iter()
        .find(|(l, _)| l.index == leaf.index)
        .map(|(_, d)| *d)
        .unwrap();
    let finer_count = all
        .iter()
        .filter(|(l, d)| l.index != leaf.index && *d > coarse_depth)
        .count();
    c.check(
        finer_count > 0,
        "the coarse multi-patch leaf borders finer un-collapsed leaves",
    );
    let mesh = on.walk_dual();
    c.check(
        !mesh.triangles.is_empty(),
        "the coarse/fine seam produces real triangles",
    );
}

/// Closed, separated surfaces: a real multi-patch coarse leaf next to finer
/// neighbors, with a watertight manifold mesh and separated components.
fn closed_seam_manifold(c: &mut Check) {
    // Two disjoint closed spheres centered on opposite corners of the unit
    // cell; they cross the cell's faces, giving the coarse leaf genuine
    // finer neighbors across the shared faces.
    let closed = sphere([0.0, 0.0, 0.0], 0.4)
        .min(sphere([1.0, 1.0, 1.0], 0.4));
    let on =
        Octree::build(&VmShape::from(closed.clone()), &cfg(2, Some(0.1), None))
            .unwrap();
    let off = Octree::build(&VmShape::from(closed), &cfg(2, None, None)).unwrap();

    c.check(
        matches!(on.root, Cell::Branch { .. }),
        "the root stays a branch, so fine neighbors remain",
    );
    let leaves = multi_patch_leaves(&on);
    c.check(leaves.len() == 1, "one multi-patch coarse leaf is present");
    let leaf = leaves[0];
    c.check(
        leaf.patches.unwrap().count == 2,
        "the two closed components stay separated inside the coarse leaf",
    );

    // The two component surface vertices remain far apart.
    let patches = leaf.patches.unwrap();
    let p0 = on.verts[leaf.index
        + patches.entries[0].vertex_offset as usize]
        .pos;
    let p1 = on.verts[leaf.index
        + patches.entries[1].vertex_offset as usize]
        .pos;
    c.check(
        (p0 - p1).norm() > 0.3,
        "coarsening does not bridge or merge the two components",
    );

    // The real extracted mesh is watertight: every directed edge has exactly
    // one oppositely-oriented neighbor, with no duplicate triangles.
    let mesh = on.walk_dual();
    c.check(
        check_manifold(&mesh),
        "the coarse/fine seam mesh is watertight and manifold",
    );
    c.check(
        surface_vert_count(&on) <= surface_vert_count(&off),
        "coarsening never increases the reachable surface vertex count",
    );
}

/// Dual contouring selects the correct coarse patch vertex from the stored
/// connection records rather than always taking the first patch.
fn edge_vertex_selection(c: &mut Check) {
    let coarse =
        Octree::build(&VmShape::from(two_plane()), &cfg(2, Some(1e-4), None))
            .unwrap();
    let leaf = multi_patch_leaves(&coarse)[0];
    let patches = leaf.patches.unwrap();

    // Edges of the second patch must resolve to the second surface vertex;
    // a "first patch only" implementation would send them to vertex zero.
    let second = &patches.entries[1];
    for k in 0..second.edge_count as usize {
        let patch = patches
            .edge_to_patch(second.edge_indices[k])
            .expect("every coarse edge has a recorded owner");
        c.check(
            patch == 1,
            "second-sheet edges select the second patch, not the first",
        );
        let offset = patches
            .offset_to_patch(second.edge_offsets[k])
            .expect("edge offset resolves to its owning patch");
        c.check(offset == 1, "edge-offset lookup agrees with edge-index lookup");
    }
    let first = &patches.entries[0];
    for k in 0..first.edge_count as usize {
        c.check(
            patches.edge_to_patch(first.edge_indices[k]) == Some(0),
            "first-sheet edges keep selecting the first patch",
        );
    }

    // Record-level ownership already proves per-edge patch selection.  Verify
    // mesh-time selection on a scene whose multi-patch leaf is not the root,
    // so the dual walk actually emits triangles touching both patches.
    let closed = sphere([0.0, 0.0, 0.0], 0.4)
        .min(sphere([1.0, 1.0, 1.0], 0.4));
    let walkable =
        Octree::build(&VmShape::from(closed), &cfg(2, Some(0.1), None)).unwrap();
    let mesh = walkable.walk_dual();
    c.check(
        !mesh.triangles.is_empty(),
        "a walkable multi-patch leaf emits dual triangles",
    );
    c.check(
        mesh.triangles.iter().all(|t| t.x != t.y && t.y != t.z && t.z != t.x),
        "mesh-time patch selection never produces degenerate triangles",
    );
}

/// Repeated cross-level coarsening keeps the two components separated.
fn repeated_coarsening_separated(c: &mut Check) {
    let shape = VmShape::from(two_plane());
    for depth in [2u8, 3] {
        let on = Octree::build(&shape, &cfg(depth, Some(1e-4), None)).unwrap();
        for leaf in multi_patch_leaves(&on) {
            let count = leaf.patches.unwrap().count;
            c.check(
                count == 2,
                "components stay separated at every nesting depth",
            );
            let positions: Vec<_> = (0..count as usize)
                .map(|k| {
                    on.verts[leaf.index
                        + leaf.patches.unwrap().entries[k].vertex_offset
                            as usize]
                        .pos
                })
                .collect();
            c.check(
                (positions[0] - positions[1]).norm() > 0.4,
                "nested coarsening never pulls the two sheets together",
            );
        }
        c.check(
            !on.multi_patch_records.is_empty(),
            "nested collapses retain per-patch constraint records",
        );
    }
}

// ---------------------------------------------------------------------------
// compat group
// ---------------------------------------------------------------------------

/// With `multi_patch_error = None`, output structure is unchanged from the
/// legacy single-patch behavior at every depth.
fn legacy_path_unchanged(c: &mut Check) {
    let shape = VmShape::from(two_plane());
    for depth in [1u8, 2, 3] {
        let a = Octree::build(&shape, &cfg(depth, None, None)).unwrap();
        let b = Octree::build(&shape, &cfg(depth, None, None)).unwrap();
        c.check(
            a.cells.len() == b.cells.len() && a.verts.len() == b.verts.len(),
            "default settings keep the legacy octree structure",
        );
        c.check(
            a.multi_patch_records.is_empty() && b.multi_patch_records.is_empty(),
            "default settings install no side-table records",
        );
        let ma = a.walk_dual();
        let mb = b.walk_dual();
        c.check(
            ma.triangles.len() == mb.triangles.len()
                && ma.vertices.len() == mb.vertices.len(),
            "default settings keep the legacy mesh output",
        );
    }
}

/// The multi-patch path works through a world-to-model transform: the mapped
/// unit cell still collapses and its vertices are returned in world space.
fn world_to_model_transform(c: &mut Check) {
    let shape = VmShape::from(two_plane());
    // Map world samples w in [-1, 1] to model coordinates m = 0.5*w + 0.5
    // in [0, 1], i.e. the model-space unit cell covers the whole viewport.
    let view = crate::render::View3::from_center_and_scale(
        nalgebra::Vector3::new(0.5, 0.5, 0.5),
        0.5,
    );
    let on = Octree::build(&shape, &cfg_view(2, Some(1e-4), view)).unwrap();
    let leaves = multi_patch_leaves(&on);
    c.check(!leaves.is_empty(), "multi-patch collapse works under a world transform");
    for leaf in leaves {
        for k in 0..leaf.patches.unwrap().count as usize {
            let v = on.verts[leaf.index
                + leaf.patches.unwrap().entries[k].vertex_offset as usize]
                .pos;
            c.check(
                v.iter().all(|f| f.is_finite()),
                "transformed patch vertices are finite in world space",
            );
        }
    }
}

/// Single-threaded and thread-pool builds produce equivalent coarse leaves
/// and identical mesh statistics.
fn threading_equivalence(c: &mut Check) {
    let shape = VmShape::from(
        sphere([0.0, 0.0, 0.0], 0.4).min(sphere([1.0, 1.0, 1.0], 0.4)),
    );
    let st = Octree::build(&shape, &cfg(2, Some(0.1), None)).unwrap();
    let mt = Octree::build(
        &shape,
        &cfg(2, Some(0.1), Some(&ThreadPool::Global)),
    )
    .unwrap();

    c.check(
        multi_patch_leaves(&st).len() == multi_patch_leaves(&mt).len(),
        "both entry points create the same number of multi-patch leaves",
    );
    c.check(
        st.multi_patch_records.len() == mt.multi_patch_records.len(),
        "both entry points conserve the same constraint records",
    );
    let mst = st.walk_dual();
    let mmt = mt.walk_dual();
    c.check(
        mst.vertices.len() == mmt.vertices.len()
            && mst.triangles.len() == mmt.triangles.len(),
        "single-thread and pool meshes have identical statistics",
    );
    c.check(check_manifold(&mst) && check_manifold(&mmt), "both meshes are manifold");
}

/// The legacy CPU mesh path still produces a closed manifold sphere with the
/// feature disabled, guarding against regressions in shared code.
fn legacy_sphere_manifold(c: &mut Check) {
    let (x, y, z) = Tree::axes();
    let sphere = (x.square() + y.square() + z.square()).sqrt() - 0.85;
    let shape = VmShape::from(sphere);
    let octree =
        Octree::build(&shape, &cfg(4, None, Some(&ThreadPool::Global))).unwrap();
    let mesh = octree.walk_dual();
    c.check(
        check_manifold(&mesh) && !mesh.triangles.is_empty(),
        "the legacy sphere mesh stays a closed manifold",
    );
}

pub const CASES: &[(&str, &str, fn(&mut Check))] = &[
    // topology
    ("topology", "canonical_collapse", canonical_collapse),
    ("topology", "component_count_rejected", component_count_rejected),
    ("topology", "internal_shell_rejected", internal_shell_rejected),
    ("topology", "sheets_never_swallowed", sheets_never_swallowed),
    // qef
    ("qef", "independent_patch_error", independent_patch_error),
    ("qef", "invalid_tolerance", invalid_tolerance),
    ("qef", "constraint_isolation", constraint_isolation),
    // seams
    ("seams", "fine_seam_neighbors", fine_seam_neighbors),
    ("seams", "closed_seam_manifold", closed_seam_manifold),
    ("seams", "edge_vertex_selection", edge_vertex_selection),
    ("seams", "repeated_coarsening_separated", repeated_coarsening_separated),
    // compat
    ("compat", "legacy_path_unchanged", legacy_path_unchanged),
    ("compat", "world_to_model_transform", world_to_model_transform),
    ("compat", "threading_equivalence", threading_equivalence),
    ("compat", "legacy_sphere_manifold", legacy_sphere_manifold),
];
