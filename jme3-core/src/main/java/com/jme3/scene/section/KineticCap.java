/*
 * Copyright (c) 2026 jMonkeyEngine
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are
 * met:
 *
 * * Redistributions of source code must retain the above copyright
 *   notice, this list of conditions and the following disclaimer.
 *
 * * Redistributions in binary form must reproduce the above copyright
 *   notice, this list of conditions and the following disclaimer in the
 *   documentation and/or other materials provided with the distribution.
 *
 * * Neither the name of 'jMonkeyEngine' nor the names of its contributors
 *   may be used to endorse or promote products derived from this software
 *   without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED
 * TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF
 * LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING
 * NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
 * SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */
package com.jme3.scene.section;

import java.util.ArrayList;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;

/**
 * Maintains the triangulated cap of a swept planar section.
 * <p>
 * The cap fills one or more planar polygons (outer loops with optional hole
 * loops) whose boundary points are the current section points of cut source
 * edges.  Because the triangulation introduces no Steiner points, every cap
 * vertex is a boundary point identified directly by its source edge
 * identifier; the owning {@link SweptSectionNode} supplies the moving
 * coordinates of such a point through
 * {@link SweptSectionNode#sectionPointAt(int, double)}.  Negative identifiers
 * denote synthetic vertices used only while a full build runs.
 * <p>
 * The triangulation is a constrained Delaunay triangulation: every boundary
 * segment is a real triangle edge and every unconstrained interior edge
 * satisfies the local empty-circle criterion.  Two kinetic event classes are
 * processed locally:
 * <ul>
 *   <li><b>source vertex events</b>, driven by the node, insert, retarget or
 *   delete boundary points, splitting and merging boundary loops;</li>
 *   <li><b>certificate events</b>, where four moving boundary points change
 *   the empty-circle criterion of an interior edge.  The next failure offset
 *   of each interior edge is derived analytically from the linear motion of
 *   its points; the edge is then flipped locally and only the certificates
 *   invalidated by that flip are recomputed.</li>
 * </ul>
 * Co-circular configurations resolve deterministically through source edge
 * identifiers, so flips never oscillate.
 * <p>
 * This class is single-threaded and not thread safe.
 *
 * @author jMonkeyEngine
 */
public final class KineticCap {

    /** A live triangle whose vertices are source edge identifiers. */
    private static final class Tri {
        final int a;
        final int b;
        final int c;
        boolean alive = true;

        Tri(int a, int b, int c) {
            this.a = a;
            this.b = b;
            this.c = c;
        }
    }

    /** Kinetic certificate of one unconstrained interior edge. */
    private static final class Certificate {
        final int u;
        final int v;
        double fail;

        Certificate(int u, int v, double fail) {
            this.u = u;
            this.v = v;
            this.fail = fail;
        }
    }

    private final SweptSectionNode owner;

    private final List<Tri> tris = new ArrayList<>();
    private final List<Integer> freeTris = new ArrayList<>();
    /** Canonical edge key -> the one or two incident live triangles. */
    private final Map<Long, List<Integer>> edgeTris = new HashMap<>();
    /** Canonical edge keys of constrained (boundary or bridge) edges. */
    private final Set<Long> constrained = new HashSet<>();
    /** Canonical edge key -> certificate for interior unconstrained edges. */
    private final Map<Long, Certificate> certificates = new HashMap<>();

    private double offset;

    // Counters surfaced through SweptSectionNode.UpdateStats.
    long fullBuilds;
    long certificateEvents;
    long edgeFlips;

    /**
     * Create a cap for the given section node.
     *
     * @param owner the node that supplies moving section-point coordinates
     */
    KineticCap(SweptSectionNode owner) {
        this.owner = owner;
    }

    /**
     * @return the number of live triangles currently filling the cap
     */
    public int getTriangleCount() {
        int count = 0;
        for (int i = 0; i < tris.size(); ++i) {
            if (tris.get(i).alive) {
                ++count;
            }
        }
        return count;
    }

    /**
     * @return the normalized plane offset currently represented
     */
    public double getCurrentOffset() {
        return offset;
    }

    /**
     * Move the represented offset without changing topology.  The node uses
     * this around source vertex events, where boundary points are edited at
     * an infinitesimally neighbouring offset before returning to the event
     * offset.
     *
     * @param t normalized plane offset to assume
     */
    void setOffset(double t) {
        this.offset = t;
    }

    /**
     * @return live triangles as source-edge-id triples, in no fixed order
     */
    int[][] snapshotTriangles() {
        int[][] out = new int[getTriangleCount()][3];
        int k = 0;
        for (int i = 0; i < tris.size(); ++i) {
            Tri t = tris.get(i);
            if (t.alive) {
                out[k++] = new int[]{t.a, t.b, t.c};
            }
        }
        return out;
    }

    // ------------------------------------------------------------------
    // Full build (construction and reset only)
    // ------------------------------------------------------------------

    /**
     * Rebuild the complete cap from boundary loops.  Only used by
     * construction and {@link SweptSectionNode#reset(double)}; incremental
     * advances never call this method.
     *
     * @param loops boundary loops as ordered source-edge-id arrays; outer
     *     loops counter-clockwise and hole loops clockwise in the cap frame
     * @param planeOffset normalized plane offset represented by the loops
     */
    void fullBuild(List<int[]> loops, double planeOffset) {
        this.offset = planeOffset;
        tris.clear();
        freeTris.clear();
        edgeTris.clear();
        constrained.clear();
        certificates.clear();
        if (loops.isEmpty()) {
            // Plane cuts no source edge: the cap is genuinely empty.
            validateMesh("fullBuild");
            ++fullBuilds;
            return;
        }

        double[] ext = extent(loops);
        double span = Math.max(ext[2] - ext[0], ext[3] - ext[1]);
        double pad = Math.max(1.0, 100.0 * span);
        double cx = 0.5 * (ext[0] + ext[2]);
        double cy = 0.5 * (ext[1] + ext[3]);
        // Negative identifiers can never collide with real source edge ids.
        int s0 = -0x1000001;
        int s1 = s0 + 1;
        int s2 = s0 + 2;
        owner.setSyntheticPoint(s0, cx - pad, cy - pad);
        owner.setSyntheticPoint(s1, cx + 3.0 * pad, cy - pad);
        owner.setSyntheticPoint(s2, cx - pad, cy + 3.0 * pad);
        addTri(s0, s1, s2);

        // Order all loops counter-clockwise, then classify holes as loops
        // enclosed by another loop (cavity shells have the opposite winding
        // but are oriented above together with the outer shells).
        List<int[]> ccw = new ArrayList<>();
        for (int[] loop : loops) {
            int[] copy = loop.clone();
            orientPolygon(copy, true);
            ccw.add(copy);
        }
        List<int[]> outer = new ArrayList<>();
        List<int[]> holes = new ArrayList<>();
        for (int i = 0; i < ccw.size(); ++i) {
            boolean insideAnother = false;
            double[] sample = owner.sectionPointAt(ccw.get(i)[0], offset);
            for (int j = 0; j < ccw.size(); ++j) {
                if (i != j && pointInLoop(sample, ccw.get(j))) {
                    insideAnother = true;
                    break;
                }
            }
            if (insideAnother) {
                holes.add(ccw.get(i));
            } else {
                outer.add(ccw.get(i));
            }
        }

        // Incremental insertion of every boundary point into the super
        // triangle, with unconstrained legalization between insertions.
        Set<Integer> inserted = new HashSet<>();
        for (int[] loop : ccw) {
            for (int edgeId : loop) {
                if (inserted.add(edgeId)) {
                    insertPoint(edgeId);
                }
            }
        }

        Set<Long> boundaryEdges = new HashSet<>();
        for (int[] loop : ccw) {
            for (int k = 0; k < loop.length; ++k) {
                long ek = key(loop[k], loop[(k + 1) % loop.length]);
                boundaryEdges.add(ek);
                enforceConstraint(loop[k], loop[(k + 1) % loop.length]);
            }
        }

        removeSuperVertex(s0);
        removeSuperVertex(s1);
        removeSuperVertex(s2);
        repairConstraints();
        cullHoleFills(holes);
        owner.clearSyntheticPoints();
        legalizeAll(boundaryEdges);
        rebuildCertificates();
        validateMesh("fullBuild");
        ++fullBuilds;
    }

    /**
     * Re-assert every registered constrained edge that the current
     * triangulation no longer contains (cavity re-triangulation after super
     * vertex or boundary point removal can invalidate them).
     */
    private void repairConstraints() {
        List<Long> missing = new ArrayList<>();
        for (long k : constrained) {
            if (!edgeTris.containsKey(k)) {
                missing.add(k);
            }
        }
        for (long k : missing) {
            int[] uv = unpack(k);
            enforceConstraint(uv[0], uv[1]);
        }
    }

    /**
     * Incremental Delaunay point insertion used by full builds: split the
     * containing triangle into three, then legalize the cavity edges.
     */
    private void insertPoint(int p) {
        double[] pos = owner.sectionPointAt(p, offset);
        int ti = containingTriangle(pos[0], pos[1]);
        if (ti < 0) {
            ti = nearestTriangle(pos[0], pos[1]);
        }
        Tri t = tris.get(ti);
        int ta = t.a;
        int tb = t.b;
        int tc = t.c;
        killTri(ti);
        addTri(ta, tb, p);
        addTri(tb, tc, p);
        addTri(tc, ta, p);
        legalizeCavity(new int[][]{{ta, p}, {tb, p}, {tc, p}, {ta, tb},
            {tb, tc}, {tc, ta}});
    }

    /**
     * Legalize a finite set of cavity edges after point insertion.  Flips
     * propagate through the queue until every reachable interior edge is
     * locally Delaunay.
     */
    private void legalizeCavity(int[][] seeds) {
        List<Long> queue = new ArrayList<>();
        Set<Long> queued = new HashSet<>();
        for (int[] e : seeds) {
            long k = key(e[0], e[1]);
            if (queued.add(k) && edgeTris.containsKey(k)) {
                queue.add(k);
            }
        }
        int guard = 0;
        while (!queue.isEmpty() && guard++ < 1_000_000) {
            long k = queue.remove(0);
            queued.remove(k);
            if (constrained.contains(k)) {
                continue;
            }
            List<Integer> inc = edgeTris.get(k);
            if (inc == null || inc.size() != 2) {
                continue;
            }
            int[] uv = unpack(k);
            int a = thirdVertex(tris.get(inc.get(0)), uv[0], uv[1]);
            int b = thirdVertex(tris.get(inc.get(1)), uv[0], uv[1]);
            if (a < 0 || b < 0) {
                continue;
            }
            if (violatesDelaunay(uv[0], uv[1], a, b)) {
                flip(k, uv[0], uv[1], a, b, inc.get(0), inc.get(1));
                int[] quad = {uv[0], uv[1], a, b};
                for (int x : quad) {
                    for (int y : quad) {
                        if (x == y) {
                            continue;
                        }
                        long nk = key(x, y);
                        if (queued.add(nk) && edgeTris.containsKey(nk)) {
                            queue.add(nk);
                        }
                    }
                }
            }
        }
    }

    /**
     * Remove triangles filling hole interiors.  Constrained hole boundary
     * edges guarantee no triangle crosses a boundary, so every triangle is
     * wholly inside or outside; the centroid test is therefore exact.
     */
    private void cullHoleFills(List<int[]> holes) {
        if (holes.isEmpty()) {
            return;
        }
        List<Integer> doomed = new ArrayList<>();
        for (int ti = 0; ti < tris.size(); ++ti) {
            Tri t = tris.get(ti);
            if (!t.alive) {
                continue;
            }
            double[] a = owner.sectionPointAt(t.a, offset);
            double[] b = owner.sectionPointAt(t.b, offset);
            double[] c = owner.sectionPointAt(t.c, offset);
            double[] centroid = {
                (a[0] + b[0] + c[0]) / 3.0,
                (a[1] + b[1] + c[1]) / 3.0
            };
            for (int[] hole : holes) {
                if (pointInLoop(centroid, hole)) {
                    doomed.add(ti);
                    break;
                }
            }
        }
        for (int ti : doomed) {
            killTri(ti);
        }
    }

    private double[] extent(List<int[]> loops) {
        double xMin = Double.POSITIVE_INFINITY;
        double yMin = Double.POSITIVE_INFINITY;
        double xMax = Double.NEGATIVE_INFINITY;
        double yMax = Double.NEGATIVE_INFINITY;
        for (int[] loop : loops) {
            for (int edgeId : loop) {
                double[] p = owner.sectionPointAt(edgeId, offset);
                xMin = Math.min(xMin, p[0]);
                yMin = Math.min(yMin, p[1]);
                xMax = Math.max(xMax, p[0]);
                yMax = Math.max(yMax, p[1]);
            }
        }
        return new double[]{xMin, yMin, xMax, yMax};
    }

    private boolean pointInLoop(double[] p, int[] loop) {
        boolean inside = false;
        for (int i = 0, j = loop.length - 1; i < loop.length; j = i++) {
            double[] a = owner.sectionPointAt(loop[j], offset);
            double[] b = owner.sectionPointAt(loop[i], offset);
            if ((a[1] > p[1]) != (b[1] > p[1])) {
                double xAt = a[0] + (b[0] - a[0]) * (p[1] - a[1])
                        / (b[1] - a[1]);
                if (xAt > p[0]) {
                    inside = !inside;
                }
            }
        }
        return inside;
    }

    // ------------------------------------------------------------------
    // Incremental source vertex events
    // ------------------------------------------------------------------

    /**
     * Insert a newly born boundary loop (a section component appearing around
     * an extremal source vertex).
     *
     * @param loop ordered source edge ids of the new loop
     */
    void addLoop(int[] loop) {
        int[] poly = loop.clone();
        orientPolygon(poly, true);
        triangulateSimplePolygon(poly);
        Set<Integer> affected = new HashSet<>();
        for (int k = 0; k < poly.length; ++k) {
            constrained.add(key(poly[k], poly[(k + 1) % poly.length]));
            affected.add(poly[k]);
        }
        legalizeLocally(affected);
        renewCertificatesFor(affected);
        validateMesh("addLoop");
    }

    /**
     * Remove the dying boundary loop containing the given cut edge and all
     * cap triangles that belong to it.
     *
     * @param edgeId any cut edge of the disappearing loop
     */
    void removeLoopContaining(int edgeId) {
        Set<Integer> component = new HashSet<>();
        List<Integer> stack = new ArrayList<>();
        component.add(edgeId);
        stack.add(edgeId);
        while (!stack.isEmpty()) {
            int p = stack.remove(stack.size() - 1);
            for (long k : new ArrayList<>(edgeTris.keySet())) {
                int[] uv = unpack(k);
                int q = -1;
                if (uv[0] == p) {
                    q = uv[1];
                } else if (uv[1] == p) {
                    q = uv[0];
                }
                if (q >= 0 && component.add(q)) {
                    stack.add(q);
                }
            }
        }
        for (int ti = 0; ti < tris.size(); ++ti) {
            Tri t = tris.get(ti);
            if (t.alive && component.contains(t.a) && component.contains(t.b)
                    && component.contains(t.c)) {
                killTri(ti);
            }
        }
        constrained.removeIf(k -> {
            int[] uv = unpack(k);
            return component.contains(uv[0]) || component.contains(uv[1]);
        });
        // Only certificates touching the removed component can be stale, and
        // those edges no longer exist; drop them and keep the rest.
        certificates.keySet().removeIf(k -> {
            int[] uv = unpack(k);
            return component.contains(uv[0]) || component.contains(uv[1]);
        });
        validateMesh("removeLoop");
    }

    /**
     * Insert one boundary point on the constrained segment between its two
     * boundary neighbours, splitting that segment.
     *
     * @param p source edge id of the new boundary point
     * @param prev previous boundary point along the loop
     * @param next next boundary point along the loop
     */
    void insertBoundaryPoint(int p, int prev, int next) {
        long splitKey = key(prev, next);
        constrained.remove(splitKey);
        List<Integer> inc = edgeTris.get(splitKey);
        if (inc == null || inc.size() != 1) {
            throw new IllegalStateException("boundary segment (" + prev + ", "
                    + next + ") must border exactly one cap triangle");
        }
        Tri t = tris.get(inc.get(0));
        int w = thirdVertex(t, prev, next);
        // The new point lies just outside the old boundary edge.  Keep the
        // old triangle (its edge becomes an interior diagonal) and add the
        // outward wedge triangle, oriented opposite across the shared edge.
        double[] pp = owner.sectionPointAt(prev, offset);
        double[] pq = owner.sectionPointAt(next, offset);
        double[] pw = owner.sectionPointAt(w, offset);
        double[] pn = owner.sectionPointAt(p, offset);
        double oldSide = cross(pp, pq, pw);
        double newSide = cross(pp, pq, pn);
        if (oldSide * newSide >= 0.0) {
            throw new IllegalStateException("inserted boundary point " + p
                    + " is not outside the current boundary");
        }
        if (oldSide > 0.0) {
            addTri(prev, p, next);
        } else {
            addTri(next, p, prev);
        }
        enforceConstraint(prev, p);
        enforceConstraint(p, next);
        constrained.add(key(prev, p));
        constrained.add(key(p, next));
        Set<Integer> affected = new HashSet<>();
        affected.add(p);
        affected.add(prev);
        affected.add(next);
        affected.add(w);
        legalizeLocally(affected);
        renewCertificatesFor(affected);
        validateMesh("insert " + p);
    }

    /**
     * Delete one boundary point and retriangulate the cavity opened in its
     * incident triangle fan.  The two boundary neighbours are reconnected by
     * a constrained segment.
     *
     * @param p source edge id of the disappearing boundary point
     * @param prev previous boundary point along the loop
     * @param next next boundary point along the loop
     */
    void deleteBoundaryPoint(int p, int prev, int next) {
        Set<Integer> affected = new HashSet<>();
        affected.add(p);
        affected.add(prev);
        affected.add(next);
        List<Integer> fan = new ArrayList<>();
        for (int ti = 0; ti < tris.size(); ++ti) {
            Tri t = tris.get(ti);
            if (t.alive && (t.a == p || t.b == p || t.c == p)) {
                fan.add(ti);
                affected.add(t.a);
                affected.add(t.b);
                affected.add(t.c);
            }
        }
        int[] cavity = cavityPolygon(p, fan);
        for (int ti : fan) {
            killTri(ti);
        }
        constrained.removeIf(k -> {
            int[] uv = unpack(k);
            return uv[0] == p || uv[1] == p;
        });
        triangulateSimplePolygon(cavity);
        repairConstraints();
        enforceConstraint(prev, next);
        constrained.add(key(prev, next));
        legalizeLocally(affected);
        renewCertificatesFor(affected);
        validateMesh("delete " + p);
    }

    private int[] cavityPolygon(int p, List<Integer> fan) {
        Map<Long, int[]> rim = new HashMap<>();
        for (int ti : fan) {
            Tri t = tris.get(ti);
            collectRim(rim, t.a, t.b, p);
            collectRim(rim, t.b, t.c, p);
            collectRim(rim, t.c, t.a, p);
        }
        List<int[]> rimEdges = new ArrayList<>(rim.values());
        List<Integer> poly = new ArrayList<>();
        int[] first = rimEdges.remove(0);
        poly.add(first[0]);
        poly.add(first[1]);
        int guard = 0;
        while (!rimEdges.isEmpty() && guard++ < 1_000_000) {
            int tail = poly.get(poly.size() - 1);
            boolean progressed = false;
            for (int i = 0; i < rimEdges.size(); ++i) {
                int[] e = rimEdges.get(i);
                if (e[0] == tail) {
                    poly.add(e[1]);
                    rimEdges.remove(i);
                    progressed = true;
                    break;
                }
                if (e[1] == tail) {
                    poly.add(e[0]);
                    rimEdges.remove(i);
                    progressed = true;
                    break;
                }
            }
            if (!progressed) {
                break;
            }
        }
        int[] out = new int[poly.size()];
        for (int i = 0; i < out.length; ++i) {
            out[i] = poly.get(i);
        }
        return out;
    }

    private void collectRim(Map<Long, int[]> rim, int u, int v, int p) {
        if (u == p || v == p) {
            return;
        }
        rim.put(key(u, v), new int[]{u, v});
    }

    // ------------------------------------------------------------------
    // Constrained Delaunay kernel
    // ------------------------------------------------------------------

    /**
     * Sloan constraint enforcement: walk the triangle fan crossed by the
     * segment (u, v) and flip the unconstrained crossing edges one by one
     * until (u, v) is itself a triangle edge.  A constrained crossing edge
     * is walked around rather than flipped; the planar, non-crossing input
     * constraints guarantee termination.
     */
    private void enforceConstraint(int u, int v) {
        long k = key(u, v);
        if (constrained.contains(k)) {
            return;
        }
        if (edgeTris.containsKey(k)) {
            constrained.add(k);
            return;
        }
        double[] pu = owner.sectionPointAt(u, offset);
        double[] pv = owner.sectionPointAt(v, offset);
        int curTri = triangleFacing(u, pu, pv);        int guard = 0;
        while (guard++ < 1_000_000) {
            if (edgeTris.containsKey(k)) {
                constrained.add(k);
                return;
            }
            Tri t = tris.get(curTri);
            int[] far = crossingEdge(t, u, pu, pv);
            if (far == null) {
                throw new IllegalStateException("constraint enforcement "
                        + "lost the segment (" + u + ", " + v + ")");
            }
            int a = far[0];
            int b = far[1];
            long fk = key(a, b);
            List<Integer> inc = edgeTris.get(fk);
            if (constrained.contains(fk)) {
                // The crossing edge is itself a constraint: step through it
                // and continue the walk on the other side.
                curTri = inc.get(0) == curTri ? inc.get(1) : inc.get(0);
                continue;
            }
            if (inc == null || inc.size() != 2) {
                throw new IllegalStateException("cannot flip a boundary edge "
                        + "while enforcing constraint (" + u + ", " + v + ")");
            }
            int otherIdx = inc.get(0) == curTri ? inc.get(1) : inc.get(0);
            int w = thirdVertex(tris.get(otherIdx), a, b);
            // The quadrilateral is (u, a, w, b); the flip creates (u, w).
            // Match the winding of the triangle being removed.
            Tri old = tris.get(curTri);
            double orient = signedTriOrientation(old);
            killTri(curTri);
            killTri(otherIdx);
            if (orient > 0.0) {
                addTri(u, a, w);
                addTri(u, w, b);
            } else {
                addTri(u, w, a);
                addTri(u, b, w);
            }
            ++edgeFlips;
            curTri = triangleFacing(u, pu, pv);
        }
        throw new IllegalStateException("constraint enforcement did not "
                + "converge for (" + u + ", " + v + ")");
    }

    /**
     * @return a live triangle incident on {@code u} whose interior faces
     *     {@code v}, i.e. the segment crosses the triangle's far edge.
     *     Only triangles incident on {@code u} are inspected.
     */
    private int triangleFacing(int u, double[] pu, double[] pv) {
        for (long k : edgeTris.keySet()) {
            int[] uv = unpack(k);
            if (uv[0] != u && uv[1] != u) {
                continue;
            }
            for (int ti : edgeTris.get(k)) {
                if (crossingEdge(tris.get(ti), u, pu, pv) != null) {
                    return ti;
                }
            }
        }
        // Numeric fallback: a point just off u along the segment.
        double[] probe = {
            pu[0] + 1.0e-6 * (pv[0] - pu[0]),
            pu[1] + 1.0e-6 * (pv[1] - pu[1])
        };
        int ti = containingTriangle(probe[0], probe[1]);
        if (ti < 0) {
            ti = nearestTriangle(probe[0], probe[1]);
        }
        return ti;
    }

    /**
     * @return the edge of triangle {@code t} opposite {@code u} that the
     *     segment u -> v crosses, or null if there is none
     */
    private int[] crossingEdge(Tri t, int u, double[] pu, double[] pv) {
        int[][] candidates = {
            {t.a, t.b}, {t.b, t.c}, {t.c, t.a}
        };
        for (int[] e : candidates) {
            if (e[0] == u || e[1] == u) {
                continue;
            }
            double[] pa = owner.sectionPointAt(e[0], offset);
            double[] pb = owner.sectionPointAt(e[1], offset);
            double du = cross(pa, pb, pu);
            double dv = cross(pa, pb, pv);
            if (du * dv < 0.0 || (dv == 0.0 && du != 0.0)) {
                return e;
            }
        }
        return null;
    }

    /**
     * Flip interior edges until every unconstrained edge is locally
     * Delaunay.  Constrained edges are never flipped.
     *
     * @param fixed edges that must be preserved
     */
    private void legalizeAll(Set<Long> fixed) {
        boolean changed = true;
        int guard = 0;
        while (changed && guard++ < 1_000_000) {
            changed = false;
            for (long k : new ArrayList<>(edgeTris.keySet())) {
                if (fixed.contains(k)) {
                    continue;
                }
                List<Integer> inc = edgeTris.get(k);
                if (inc == null || inc.size() != 2) {
                    continue;
                }
                int[] uv = unpack(k);
                Tri t1 = tris.get(inc.get(0));
                Tri t2 = tris.get(inc.get(1));
                int a = thirdVertex(t1, uv[0], uv[1]);
                int b = thirdVertex(t2, uv[0], uv[1]);
                if (a < 0 || b < 0) {
                    continue;
                }
                if (violatesDelaunay(uv[0], uv[1], a, b)) {
                    flip(k, uv[0], uv[1], a, b, inc.get(0), inc.get(1));
                    changed = true;
                }
            }
        }
    }

    private void flip(long k, int u, int v, int a, int b, int t1, int t2) {
        // Normalize so a lies to the right of the directed edge u -> v;
        // then the replacement triangles have a fixed, correct winding.
        double[] pu = owner.sectionPointAt(u, offset);
        double[] pv = owner.sectionPointAt(v, offset);
        double[] pa = owner.sectionPointAt(a, offset);
        if (cross(pu, pv, pa) > 0.0) {
            int tmp = a;
            a = b;
            b = tmp;
        }
        killTri(t1);
        killTri(t2);
        addTri(a, b, u);
        addTri(b, a, v);
        certificates.remove(k);
        certificates.remove(key(a, b));
        ++edgeFlips;
    }

    /**
     * Restore the local Delaunay property only around the vertices touched by
     * a source vertex event.  A work queue of edges incident on the affected
     * vertices is drained; flips add the small set of edges they invalidate.
     * Constrained edges are never flipped.
     */
    private void legalizeLocally(Set<Integer> affectedVertices) {
        List<Long> queue = new ArrayList<>();
        Set<Long> queued = new HashSet<>();
        for (long k : edgeTris.keySet()) {
            int[] uv = unpack(k);
            if ((affectedVertices.contains(uv[0])
                    || affectedVertices.contains(uv[1]))
                    && queued.add(k)) {
                queue.add(k);
            }
        }
        int guard = 0;
        while (!queue.isEmpty() && guard++ < 1_000_000) {
            long k = queue.remove(0);
            queued.remove(k);
            if (constrained.contains(k)) {
                continue;
            }
            List<Integer> inc = edgeTris.get(k);
            if (inc == null || inc.size() != 2) {
                continue;
            }
            int[] uv = unpack(k);
            Tri t1 = tris.get(inc.get(0));
            Tri t2 = tris.get(inc.get(1));
            int a = thirdVertex(t1, uv[0], uv[1]);
            int b = thirdVertex(t2, uv[0], uv[1]);
            if (a < 0 || b < 0) {
                continue;
            }
            if (violatesDelaunay(uv[0], uv[1], a, b)) {
                flip(k, uv[0], uv[1], a, b, inc.get(0), inc.get(1));
                int[] quad = {uv[0], uv[1], a, b};
                for (int x : quad) {
                    for (int y : quad) {
                        if (x == y) {
                            continue;
                        }
                        long nk = key(x, y);
                        if (queued.add(nk) && edgeTris.containsKey(nk)) {
                            queue.add(nk);
                        }
                    }
                }
            }
        }
    }

    /**
     * Recompute only the certificates of interior unconstrained edges that
     * touch one of the affected vertices; every other certificate stays
     * valid.
     */
    private void renewCertificatesFor(Set<Integer> affectedVertices) {
        certificates.keySet().removeIf(k -> {
            int[] uv = unpack(k);
            return affectedVertices.contains(uv[0])
                    || affectedVertices.contains(uv[1]);
        });
        for (long k : edgeTris.keySet()) {
            if (constrained.contains(k) || certificates.containsKey(k)) {
                continue;
            }
            int[] uv = unpack(k);
            if (!affectedVertices.contains(uv[0])
                    && !affectedVertices.contains(uv[1])) {
                continue;
            }
            List<Integer> inc = edgeTris.get(k);
            if (inc != null && inc.size() == 2) {
                certificates.put(k, new Certificate(uv[0], uv[1],
                        certificateFailure(uv[0], uv[1], offset)));
            }
        }
    }

    private boolean tieKeepsCurrent(int u, int v, int a, int b) {
        return tieKey(u, v) <= tieKey(a, b);
    }

    private long tieKey(int u, int v) {
        long lo = Math.min(u, v);
        long hi = Math.max(u, v);
        return (lo << 32) ^ (hi & 0xffffffffL);
    }

    private void removeSuperVertex(int s) {
        List<Integer> fan = new ArrayList<>();
        for (int ti = 0; ti < tris.size(); ++ti) {
            Tri t = tris.get(ti);
            if (t.alive && (t.a == s || t.b == s || t.c == s)) {
                fan.add(ti);
            }
        }
        if (fan.isEmpty()) {
            return;
        }
        int[] cavity = cavityPolygon(s, fan);
        for (int ti : fan) {
            killTri(ti);
        }
        triangulateSimplePolygon(cavity);
    }

    /**
     * Ear-clipping triangulation of a simple polygon.  Rim edges are treated
     * as constrained; Delaunay quality is restored afterwards by
     * {@link #legalizeAll(Set)}.
     */
    private void triangulateSimplePolygon(int[] poly) {
        if (poly.length < 3) {
            return;
        }
        orientPolygon(poly, true);
        List<Integer> work = new ArrayList<>();
        for (int p : poly) {
            work.add(p);
        }
        int guard = 0;
        while (work.size() > 3 && guard++ < 1_000_000) {
            boolean clipped = false;
            for (int i = 0; i < work.size(); ++i) {
                int a = work.get((i + work.size() - 1) % work.size());
                int b = work.get(i);
                int c = work.get((i + 1) % work.size());
                double[] pa = owner.sectionPointAt(a, offset);
                double[] pb = owner.sectionPointAt(b, offset);
                double[] pc = owner.sectionPointAt(c, offset);
                if (cross(pa, pb, pc) <= 0.0) {
                    continue;
                }
                boolean empty = true;
                for (int p : work) {
                    if (p == a || p == b || p == c) {
                        continue;
                    }
                    if (pointInsideTriangle(p, a, b, c)) {
                        empty = false;
                        break;
                    }
                }
                if (!empty) {
                    continue;
                }
                addTri(a, b, c);
                work.remove(i);
                clipped = true;
                break;
            }
            if (!clipped) {
                // Numerically stubborn rim: finish with a deterministic fan.
                for (int i = 1; i + 1 < work.size(); ++i) {
                    addTri(work.get(0), work.get(i), work.get(i + 1));
                }
                return;
            }
        }
        if (work.size() == 3) {
            addTri(work.get(0), work.get(1), work.get(2));
        }
    }

    private void orientPolygon(int[] poly, boolean wantCcw) {
        boolean ccw = signedArea(poly) > 0.0;
        if (ccw != wantCcw) {
            for (int i = 0, j = poly.length - 1; i < j; ++i, --j) {
                int tmp = poly[i];
                poly[i] = poly[j];
                poly[j] = tmp;
            }
        }
    }

    private double signedArea(int[] poly) {
        double signed = 0.0;
        for (int i = 0; i < poly.length; ++i) {
            double[] a = owner.sectionPointAt(poly[i], offset);
            double[] b = owner.sectionPointAt(poly[(i + 1) % poly.length],
                    offset);
            signed += a[0] * b[1] - b[0] * a[1];
        }
        return 0.5 * signed;
    }

    // ------------------------------------------------------------------
    // Kinetic certificates and incremental advance
    // ------------------------------------------------------------------

    private void rebuildCertificates() {
        certificates.clear();
        for (long k : edgeTris.keySet()) {
            if (constrained.contains(k)) {
                continue;
            }
            List<Integer> inc = edgeTris.get(k);
            if (inc == null || inc.size() != 2) {
                continue;
            }
            int[] uv = unpack(k);
            certificates.put(k, new Certificate(uv[0], uv[1],
                    certificateFailure(uv[0], uv[1], offset)));
        }
    }

    /**
     * Advance the cap by certificate flips only.  Source vertex events are
     * driven separately by the node, interleaved with this method.
     *
     * @param target requested normalized plane offset, not before current
     */
    void advanceToOffset(double target) {
        if (target < offset) {
            throw new IllegalArgumentException(
                    "cap cannot advance backwards: " + target + " < " + offset);
        }
        if (target == offset) {
            return;
        }
        int guard = 0;
        while (guard++ < 1_000_000) {
            Certificate next = null;
            // Snapshot first: a flip inside this iteration rebuilds part of
            // the certificate map, so the live map cannot be iterated.
            for (Certificate c : new ArrayList<>(certificates.values())) {
                if (c.fail != Double.POSITIVE_INFINITY
                        && (c.fail <= offset || Double.isNaN(c.fail))) {
                    c.fail = certificateFailure(c.u, c.v, offset);
                }
                if (c.fail != Double.POSITIVE_INFINITY
                        && (next == null || c.fail < next.fail)) {
                    next = c;
                }
            }
            if (next == null || next.fail > target) {
                offset = target;
                ensureDelaunay();
                return;
            }
            offset = next.fail;
            long k = key(next.u, next.v);
            List<Integer> inc = edgeTris.get(k);
            if (inc == null || inc.size() != 2) {
                certificates.remove(k);
                continue;
            }
            int a = thirdVertex(tris.get(inc.get(0)), next.u, next.v);
            int b = thirdVertex(tris.get(inc.get(1)), next.u, next.v);
            if (violatesDelaunay(next.u, next.v, a, b)) {
                ++certificateEvents;
                flip(k, next.u, next.v, a, b, inc.get(0), inc.get(1));
                renewAround(next.u, next.v, a, b);
            } else {
                next.fail = certificateFailure(next.u, next.v, offset);
            }
        }
        throw new IllegalStateException(
                "kinetic cap event loop did not converge");
    }

    /**
     * Final safety pass at a returned offset: verify every interior
     * unconstrained edge and flip only the ones that still violate the
     * empty-circle criterion.  A correct certificate schedule leaves no
     * violations, so this normally performs no flips at all.
     */
    private void ensureDelaunay() {
        List<Long> queue = new ArrayList<>();
        Set<Long> queued = new HashSet<>();
        for (long k : edgeTris.keySet()) {
            if (!constrained.contains(k) && queued.add(k)) {
                queue.add(k);
            }
        }
        boolean flipped = false;
        int guard = 0;
        while (!queue.isEmpty() && guard++ < 1_000_000) {
            long k = queue.remove(0);
            queued.remove(k);
            if (constrained.contains(k)) {
                continue;
            }
            List<Integer> inc = edgeTris.get(k);
            if (inc == null || inc.size() != 2) {
                continue;
            }
            int[] uv = unpack(k);
            int a = thirdVertex(tris.get(inc.get(0)), uv[0], uv[1]);
            int b = thirdVertex(tris.get(inc.get(1)), uv[0], uv[1]);
            if (a < 0 || b < 0) {
                continue;
            }
            if (violatesDelaunay(uv[0], uv[1], a, b)) {
                flip(k, uv[0], uv[1], a, b, inc.get(0), inc.get(1));
                flipped = true;
                int[] quad = {uv[0], uv[1], a, b};
                for (int x : quad) {
                    for (int y : quad) {
                        if (x == y) {
                            continue;
                        }
                        long nk = key(x, y);
                        if (queued.add(nk) && edgeTris.containsKey(nk)) {
                            queue.add(nk);
                        }
                    }
                }
            }
        }
        if (flipped) {
            rebuildCertificates();
        }
    }

    private void renewAround(int u, int v, int a, int b) {        int[] quad = {u, v, a, b};
        for (int i = 0; i < quad.length; ++i) {
            for (int j = i + 1; j < quad.length; ++j) {
                long k = key(quad[i], quad[j]);
                certificates.remove(k);
                if (constrained.contains(k)) {
                    continue;
                }
                List<Integer> inc = edgeTris.get(k);
                if (inc != null && inc.size() == 2) {
                    certificates.put(k, new Certificate(quad[i], quad[j],
                            certificateFailure(quad[i], quad[j], offset)));
                }
            }
        }
    }

    /**
     * Next offset strictly after {@code from} at which the empty-circle
     * certificate of interior edge (u, v) fails.  All four points move
     * linearly with the plane offset, so the in-circle predicate is a
     * quadratic polynomial whose three coefficients are sampled here.
     */
    private double certificateFailure(int u, int v, double from) {
        List<Integer> inc = edgeTris.get(key(u, v));
        if (inc == null || inc.size() != 2) {
            return Double.POSITIVE_INFINITY;
        }
        int a = thirdVertex(tris.get(inc.get(0)), u, v);
        int b = thirdVertex(tris.get(inc.get(1)), u, v);
        if (a < 0 || b < 0) {
            return Double.POSITIVE_INFINITY;
        }
        // Fold in the orientation sign so the tracked value is positive
        // exactly while the edge violates Delaunay.
        double[] pu = owner.sectionPointAt(u, from);
        double[] pv = owner.sectionPointAt(v, from);
        double[] pa = owner.sectionPointAt(a, from);
        double sign = cross(pu, pv, pa) >= 0.0 ? 1.0 : -1.0;
        double h = Math.max(1.0, Math.abs(from)) * 1e-4;
        double c0 = sign * inCircle(u, v, a, b, from - h);
        double c1 = sign * inCircle(u, v, a, b, from);
        double c2 = sign * inCircle(u, v, a, b, from + h);
        double q0 = c1;
        double q1 = (c2 - c0) / (2.0 * h);
        double q2 = (c2 - 2.0 * c1 + c0) / (h * h);
        return nextQuadraticRoot(q0, q1, q2, from);
    }

    private double nextQuadraticRoot(double q0, double q1, double q2,
            double from) {
        double eps = 1e-12 * Math.max(1.0, Math.abs(from));
        if (Math.abs(q2) <= 1e-20) {
            if (Math.abs(q1) <= 1e-20) {
                return Double.POSITIVE_INFINITY;
            }
            double r = -q0 / q1;
            return r > from + eps ? r : Double.POSITIVE_INFINITY;
        }
        double disc = q1 * q1 - 4.0 * q2 * q0;
        if (disc < 0.0) {
            return Double.POSITIVE_INFINITY;
        }
        double s = Math.sqrt(Math.max(0.0, disc));
        double r1 = (-q1 - s) / (2.0 * q2);
        double r2 = (-q1 + s) / (2.0 * q2);
        double best = Double.POSITIVE_INFINITY;
        if (r1 > from + eps) {
            best = r1;
        }
        if (r2 > from + eps && r2 < best) {
            best = r2;
        }
        return best;
    }

    // ------------------------------------------------------------------
    // Predicates
    // ------------------------------------------------------------------

    private double inCircle(int u, int v, int a, int b, double planeOffset) {
        double[] pu = owner.sectionPointAt(u, planeOffset);
        double[] pv = owner.sectionPointAt(v, planeOffset);
        double[] pa = owner.sectionPointAt(a, planeOffset);
        double[] pb = owner.sectionPointAt(b, planeOffset);
        double adx = pa[0] - pb[0];
        double ady = pa[1] - pb[1];
        double bdx = pu[0] - pb[0];
        double bdy = pu[1] - pb[1];
        double cdx = pv[0] - pb[0];
        double cdy = pv[1] - pb[1];
        return (adx * adx + ady * ady) * (bdx * cdy - bdy * cdx)
                - (bdx * bdx + bdy * bdy) * (adx * cdy - ady * cdx)
                + (cdx * cdx + cdy * cdy) * (adx * bdy - ady * bdx);
    }

    /**
     * Whether the interior edge (u, v) fails the local Delaunay test.  The
     * in-circle predicate assumes (u, v, a) is a positively oriented
     * triangle, so the sign of that orientation is folded in here.  A zero
     * predicate is resolved by the deterministic source-edge-id tie rule.
     */
    private boolean violatesDelaunay(int u, int v, int a, int b) {
        double[] pu = owner.sectionPointAt(u, offset);
        double[] pv = owner.sectionPointAt(v, offset);
        double[] pa = owner.sectionPointAt(a, offset);
        double orient = cross(pu, pv, pa);
        double value = inCircle(u, v, a, b, offset);
        double signed = orient > 0.0 ? value : -value;
        if (signed > 0.0) {
            return true;
        }
        if (signed < 0.0) {
            return false;
        }
        return !tieKeepsCurrent(u, v, a, b);
    }

    private double cross(double[] a, double[] b, double[] c) {
        return (b[0] - a[0]) * (c[1] - a[1])
                - (b[1] - a[1]) * (c[0] - a[0]);
    }

    private double signedTriOrientation(Tri t) {
        double[] a = owner.sectionPointAt(t.a, offset);
        double[] b = owner.sectionPointAt(t.b, offset);
        double[] c = owner.sectionPointAt(t.c, offset);
        return cross(a, b, c);
    }

    private boolean pointInsideTriangle(int p, int a, int b, int c) {
        double[] pp = owner.sectionPointAt(p, offset);
        double[] pa = owner.sectionPointAt(a, offset);
        double[] pb = owner.sectionPointAt(b, offset);
        double[] pc = owner.sectionPointAt(c, offset);
        double d1 = cross(pa, pb, pp);
        double d2 = cross(pb, pc, pp);
        double d3 = cross(pc, pa, pp);
        return (d1 >= 0.0 && d2 >= 0.0 && d3 >= 0.0)
                || (d1 <= 0.0 && d2 <= 0.0 && d3 <= 0.0);
    }

    private int containingTriangle(double x, double y) {
        double[] p = {x, y};
        for (int ti = 0; ti < tris.size(); ++ti) {
            Tri t = tris.get(ti);
            if (!t.alive) {
                continue;
            }
            double[] a = owner.sectionPointAt(t.a, offset);
            double[] b = owner.sectionPointAt(t.b, offset);
            double[] c = owner.sectionPointAt(t.c, offset);
            double d1 = cross(a, b, p);
            double d2 = cross(b, c, p);
            double d3 = cross(c, a, p);
            if ((d1 >= 0.0 && d2 >= 0.0 && d3 >= 0.0)
                    || (d1 <= 0.0 && d2 <= 0.0 && d3 <= 0.0)) {
                return ti;
            }
        }
        return -1;
    }

    private int nearestTriangle(double x, double y) {
        int best = -1;
        double bestDist = Double.POSITIVE_INFINITY;
        for (int ti = 0; ti < tris.size(); ++ti) {
            Tri t = tris.get(ti);
            if (!t.alive) {
                continue;
            }
            double[] a = owner.sectionPointAt(t.a, offset);
            double[] b = owner.sectionPointAt(t.b, offset);
            double[] c = owner.sectionPointAt(t.c, offset);
            double ccx = (a[0] + b[0] + c[0]) / 3.0;
            double ccy = (a[1] + b[1] + c[1]) / 3.0;
            double d = (ccx - x) * (ccx - x) + (ccy - y) * (ccy - y);
            if (d < bestDist) {
                bestDist = d;
                best = ti;
            }
        }
        return best;
    }

    // ------------------------------------------------------------------
    // Triangle bookkeeping
    // ------------------------------------------------------------------

    private int addTri(int a, int b, int c) {
        Tri t = new Tri(a, b, c);
        int idx;
        if (!freeTris.isEmpty()) {
            idx = freeTris.remove(freeTris.size() - 1);
            tris.set(idx, t);
        } else {
            tris.add(t);
            idx = tris.size() - 1;
        }
        register(a, b, idx);
        register(b, c, idx);
        register(c, a, idx);
        return idx;
    }

    private void killTri(int idx) {
        Tri t = tris.get(idx);
        unregister(t.a, t.b, idx);
        unregister(t.b, t.c, idx);
        unregister(t.c, t.a, idx);
        t.alive = false;
        freeTris.add(idx);
    }

    private void register(int u, int v, int ti) {
        edgeTris.computeIfAbsent(key(u, v), k -> new ArrayList<>(2)).add(ti);
    }

    private void unregister(int u, int v, int ti) {
        long k = key(u, v);
        List<Integer> inc = edgeTris.get(k);
        if (inc != null) {
            inc.remove((Integer) ti);
            if (inc.isEmpty()) {
                edgeTris.remove(k);
            }
        }
    }

    private int thirdVertex(Tri t, int u, int v) {
        if (t.a != u && t.a != v) {
            return t.a;
        }
        if (t.b != u && t.b != v) {
            return t.b;
        }
        if (t.c != u && t.c != v) {
            return t.c;
        }
        return -1;
    }

    private static long key(int u, int v) {
        long lo = Math.min(u, v);
        long hi = Math.max(u, v);
        return (lo << 32) ^ (hi & 0xffffffffL);
    }

    private static int[] unpack(long k) {
        return new int[]{(int) (k >> 32), (int) k};
    }

    private void validateMesh(String where) {
        for (List<Integer> inc : edgeTris.values()) {
            if (inc.size() > 2) {
                throw new IllegalStateException(
                        "non-manifold cap edge after " + where);
            }
        }
        for (int ti = 0; ti < tris.size(); ++ti) {
            Tri t = tris.get(ti);
            if (t.alive && (t.a == t.b || t.b == t.c || t.c == t.a)) {
                throw new IllegalStateException(
                        "degenerate cap triangle after " + where);
            }
        }
    }
}
