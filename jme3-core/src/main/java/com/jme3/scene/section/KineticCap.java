/*
 * Copyright (c) 2025 jMonkeyEngine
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
import java.util.Arrays;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Set;

/**
 * Maintains the cap triangulation of a swept section.
 *
 * <p>A {@code KineticCap} owns the planar, hole-aware constrained Delaunay
 * triangulation of the section contours.  Every cap vertex is identified by the
 * id of the source edge that carries the moving cut point; the vertex therefore
 * keeps its identity while that source edge stays active and may be inserted or
 * removed locally when a source vertex crosses the plane.
 *
 * <p>Between source-vertex events the contour combinatorics are fixed and the
 * cut points move linearly with the sweep offset.  For every non-constraint
 * interior edge the empty-circle (incircle) certificate is a polynomial in the
 * offset; {@link #nextCertificate} isolates its next failure position with a
 * Sturm sequence, so flips are driven by the moving geometric certificates
 * rather than by fixed sampling.  At a concyclic event the diagonal is chosen
 * deterministically from the source-edge ids of its endpoints, which makes the
 * choice independent of traversal order and prevents flip-flop.
 *
 * <p>At a source-vertex event only the contour domain(s) touched by the star of
 * the crossed vertex are re-triangulated; all triangles outside that local
 * domain keep their connections.
 *
 * <p>The only public queries are {@link #getTriangleCount()} and
 * {@link #getCurrentOffset()}.  The driving methods are package-private and
 * are used by {@link SweptSectionNode}, which owns the source front and the
 * scene-mesh publication.  Instances retain their identity for the whole life of
 * the owning node, including {@code reset}.
 */
public final class KineticCap {

    /** A scheduled kinetic certificate event. */
    static final class CertEvent {
        final double offset;
        final int a;
        final int b;

        CertEvent(double offset, int a, int b) {
            this.offset = offset;
            this.a = a;
            this.b = b;
        }
    }

    /** Result of a full (re)build of the whole cap. */
    static final class BuildResult {
        final int triangleCount;
        final int delaunayFlips;

        BuildResult(int triangleCount, int delaunayFlips) {
            this.triangleCount = triangleCount;
            this.delaunayFlips = delaunayFlips;
        }
    }

    private static final double ORIENT_EPS_REL = 1e-11;
    private static final double INCIRCLE_EPS_REL = 1e-10;
    private static final double TIE_EPS_REL = 1e-9;

    private final int edgeCount;

    // Affine 2D motion of each cut point in the plane basis:
    // q(openOffset) = q0[e] + openOffset * motion[e].  Indexed by source edge id.
    private final double[] qx0;
    private final double[] qy0;
    private final double[] motionX;
    private final double[] motionY;

    // Current projected coordinates (valid for live vertices after moveTo).
    private final double[] qx;
    private final double[] qy;
    private final boolean[] live;

    // Mutable triangulation: each entry is a CCW triangle of source-edge ids.
    private final ArrayList<int[]> triangles = new ArrayList<>();

    // All current contour constraint edges, packed sorted endpoint pairs.
    private final HashSet<Long> constraints = new HashSet<>();

    // Contour loops of the last applied state (edge-id cycles).
    private ArrayList<int[]> lastLoops = new ArrayList<>();

    private double currentNormalizedOffset;

    KineticCap(int edgeCount, double[] qx0, double[] qy0,
                double[] motionX, double[] motionY) {
        this.edgeCount = edgeCount;
        this.qx0 = qx0.clone();
        this.qy0 = qy0.clone();
        this.motionX = motionX.clone();
        this.motionY = motionY.clone();
        this.qx = new double[edgeCount];
        this.qy = new double[edgeCount];
        this.live = new boolean[edgeCount];
    }

    // ------------------------------------------------------------------
    // Public read-only queries (the complete public surface of this class).
    // ------------------------------------------------------------------

    /** @return the number of cap triangles currently published by the owner */
    public int getTriangleCount() {
        return triangles.size();
    }

    /**
     * @return the current sweep offset measured in units of the <em>unit</em>
     *         plane normal, i.e. the raw constructor-normal offset divided by
     *         the length of the normal passed to
     *         {@link SweptSectionNode#SweptSectionNode(String, com.jme3.scene.Geometry, com.jme3.math.Vector3f, double, com.jme3.material.Material)}
     */
    public double getCurrentOffset() {
        return currentNormalizedOffset;
    }

    void setCurrentOffset(double normalizedOffset) {
        this.currentNormalizedOffset = normalizedOffset;
    }

    // ------------------------------------------------------------------
    // Accessors used by SweptSectionNode for mesh publication.
    // ------------------------------------------------------------------

    ArrayList<int[]> triangles() {
        return triangles;
    }

    double x(int edgeId) {
        return qx[edgeId];
    }

    double y(int edgeId) {
        return qy[edgeId];
    }

    // ------------------------------------------------------------------
    // Coordinate motion.
    // ------------------------------------------------------------------

    /** Recompute projected coordinates of every live cut vertex at raw offset. */
    void moveTo(double rawOffset) {
        for (int e = 0; e < edgeCount; e++) {
            if (live[e]) {
                qx[e] = qx0[e] + rawOffset * motionX[e];
                qy[e] = qy0[e] + rawOffset * motionY[e];
            }
        }
    }

    private void setLiveFromLoops(List<int[]> loops) {
        Arrays.fill(live, false);
        for (int[] loop : loops) {
            for (int e : loop) {
                if (e >= 0 && e < edgeCount) {
                    live[e] = true;
                }
            }
        }
    }

    private double qAtX(int edge, double rawOffset) {
        return qx0[edge] + rawOffset * motionX[edge];
    }

    private double qAtY(int edge, double rawOffset) {
        return qy0[edge] + rawOffset * motionY[edge];
    }

    // ------------------------------------------------------------------
    // Full build / reset: whole cap from the current contour loops.
    // ------------------------------------------------------------------

    BuildResult fullBuild(List<int[]> loops, double buildOffset) {
        triangles.clear();
        constraints.clear();
        lastLoops = copyLoops(loops);
        setLiveFromLoops(loops);
        moveTo(buildOffset);
        triangulateAllDomains(loops, triangles, constraints);
        int flips = repairDelaunay();
        return new BuildResult(triangles.size(), flips);
    }

    /**
     * Apply a source-vertex event: replace only the contour domain(s) touched by
     * the changed star arcs, preserving every triangle outside them.
     *
     * @param newLoops          complete contour loops after the local source update
     * @param changedPairs      packed constraint pairs from the old and new star arcs
     * @param newChangedPairs   packed constraint pairs of the new star arcs only
     * @param buildOffset       non-degenerate offset at which post-event geometry is built
     * @return number of Delaunay flips performed while repairing the patched cap
     */
    int applyVertexChange(List<int[]> newLoops, Set<Long> changedPairs,
                          Set<Long> newChangedPairs, double buildOffset) {
        // 1) Which old loops/domains are touched by the event?
        Set<Integer> oldAffectedVids = new HashSet<>();
        for (int[] loop : lastLoops) {
            boolean touched = false;
            for (int i = 0; i < loop.length; i++) {
                long key = pack(loop[i], loop[(i + 1) % loop.length]);
                if (changedPairs.contains(key)) {
                    touched = true;
                    break;
                }
            }
            if (touched) {
                for (int e : loop) {
                    oldAffectedVids.add(e);
                }
            }
        }
        // Removed cut vertices (edges that deactivated) are endpoints of old
        // changed pairs; make sure their triangles are removed even if the loop
        // walk key differs in the caller's packing.
        for (long key : changedPairs) {
            oldAffectedVids.add((int) (key >>> 32));
            oldAffectedVids.add((int) (key & 0xffffffffL));
        }

        // 2) Remove every cap triangle touching an affected old vertex.
        triangles.removeIf(t -> {
            for (int v : t) {
                if (oldAffectedVids.contains(v)) {
                    return true;
                }
            }
            return false;
        });

        // 3) Adopt the new constraint set (all current contour edges).
        constraints.clear();
        for (int[] loop : newLoops) {
            for (int i = 0; i < loop.length; i++) {
                constraints.add(pack(loop[i], loop[(i + 1) % loop.length]));
            }
        }

        // 4) Move coordinates to the safe post-event build offset.
        setLiveFromLoops(newLoops);
        moveTo(buildOffset);

        // 5) Rebuild only the new domain(s) touched by the new star arcs.
        int[][] nesting = classifyNesting(newLoops);
        int[] depth = nesting[0];
        int[] parent = nesting[1];
        Set<Integer> affectedOuter = new HashSet<>();
        for (int i = 0; i < newLoops.size(); i++) {
            int[] loop = newLoops.get(i);
            boolean touched = false;
            for (int j = 0; j < loop.length; j++) {
                long key = pack(loop[j], loop[(j + 1) % loop.length]);
                if (newChangedPairs.contains(key)) {
                    touched = true;
                    break;
                }
            }
            if (touched) {
                // Walk up to the outermost loop of this domain.
                int root = i;
                while (parent[root] != -1 && depth[root] % 2 == 1) {
                    root = parent[root];
                }
                if (depth[root] % 2 == 0) {
                    affectedOuter.add(root);
                } else {
                    affectedOuter.add(i);
                }
            }
        }
        for (int outer : affectedOuter) {
            List<int[]> domainLoops = new ArrayList<>();
            domainLoops.add(newLoops.get(outer));
            for (int j = 0; j < newLoops.size(); j++) {
                if (j == outer) {
                    continue;
                }
                // Direct/indirect descendants belonging to this outer domain.
                int cur = j;
                while (cur != -1 && cur != outer) {
                    cur = parent[cur];
                }
                if (cur == outer) {
                    domainLoops.add(newLoops.get(j));
                }
            }
            triangulateDomain(domainLoops, triangles);
        }

        lastLoops = copyLoops(newLoops);

        // 6) Repair the whole (spliced) triangulation; only local flips are
        //    needed in practice but the pass also settles the moved survivors.
        return repairDelaunay();
    }

    // ------------------------------------------------------------------
    // Kinetic certificate scheduling and event handling.
    // ------------------------------------------------------------------

    /** Earliest certificate failure offset strictly after {@code clock}. */
    CertEvent nextCertificate(double clock, double target) {
        double span = target - clock;
        if (!(span > 0.0) || !Double.isFinite(span)) {
            return null;
        }
        HashMap<Long, EdgeRec> edges = buildEdges();
        CertEvent best = null;
        for (EdgeRec r : edges.values()) {
            if (r.t2 < 0 || constraints.contains(r.key)) {
                continue;
            }
            int[] t1 = triangles.get(r.t1);
            int[] t2 = triangles.get(r.t2);
            // Normalize the shared edge to the directed order of the (CCW)
            // triangle t1 so the incircle sign convention matches repair.
            int[] dir = directedOrder(t1, r.a, r.b);
            if (dir[0] < 0) {
                continue;
            }
            int u = dir[0];
            int v = dir[1];
            int w = dir[2];
            int z = thirdVertex(t2, r.a, r.b);
            if (z < 0 || orient(u, v, w) <= 0.0) {
                continue;
            }
            double cNow = incircleOrdered(u, v, w, z, clock);
            double scale = predicateScale(u, v, w, z);
            double flipEps = INCIRCLE_EPS_REL * scale;
            if (cNow > flipEps) {
                // Already violated at the current clock; report clock so the
                // caller repairs immediately.
                CertEvent ev = new CertEvent(clock, r.a, r.b);
                if (best == null || ev.offset < best.offset) {
                    best = ev;
                }
                continue;
            }
            Double rootU = earliestFailureRoot(u, v, w, z, clock, span, cNow, scale);
            if (rootU != null) {
                double off = clock + rootU * span;
                if (off <= target + 1e-12 * Math.max(1.0, Math.abs(target))) {
                    if (best == null || off < best.offset) {
                        best = new CertEvent(Math.min(off, target), r.a, r.b);
                    }
                }
            }
        }
        return best;
    }

    /**
     * Process one scheduled certificate event at its offset.  The caller has
     * already called {@link #moveTo(double)} at the event offset.  Returns the
     * number of flips performed (including the cascade repair).
     */
    int processCertEvent(CertEvent ev) {
        HashMap<Long, EdgeRec> edges = buildEdges();
        EdgeRec r = edges.get(pack(ev.a, ev.b));
        int flips = 0;
        if (r != null && r.t2 >= 0 && !constraints.contains(r.key)) {
            if (flipEdgeIfNeeded(r)) {
                flips++;
            }
        }
        flips += repairDelaunay();
        return flips;
    }

    /** Run the Delaunay flip loop until every non-constraint edge is legal. */
    int repairDelaunay() {
        int flips = 0;
        int guard = 0;
        int maxIter = Math.max(4096, triangles.size() * triangles.size() * 8 + 256);
        while (guard++ < maxIter) {
            HashMap<Long, EdgeRec> edges = buildEdges();
            EdgeRec victim = null;
            boolean canonicalOnly = false;
            for (EdgeRec r : edges.values()) {
                if (r.t2 < 0 || constraints.contains(r.key)) {
                    continue;
                }
                int[] t1 = triangles.get(r.t1);
                int[] t2 = triangles.get(r.t2);
                int w = thirdVertex(t1, r.a, r.b);
                int z = thirdVertex(t2, r.a, r.b);
                if (w < 0 || z < 0) {
                    continue;
                }
                // Orient the shared edge so triangle (u,v,w) is CCW.
                int[] dir = directedOrder(t1, r.a, r.b);
                int u = dir[0];
                int v = dir[1];
                w = dir[2];
                if (orient(u, v, w) < 0) {
                    int tmp = u;
                    u = v;
                    v = tmp;
                }
                double c = incircle(u, v, w, z);
                double scale = predicateScale(u, v, w, z);
                double flipEps = INCIRCLE_EPS_REL * scale;
                double tieEps = TIE_EPS_REL * scale;
                if (c > flipEps) {
                    victim = r;
                    break;
                }
                if (Math.abs(c) <= tieEps && fourDistinct(u, v, w, z)) {
                    long alt = pack(w, z);
                    long chosen = Long.min(r.key, alt);
                    if (chosen != r.key) {
                        victim = r;
                        canonicalOnly = true;
                        break;
                    }
                }
            }
            if (victim == null) {
                return flips;
            }
            if (flipRecord(victim)) {
                flips++;
            } else if (canonicalOnly) {
                // The canonical decision could not be applied safely; stop to
                // avoid any chance of a loop.
                return flips;
            }
        }
        // A pathological case (should be unreachable for valid inputs): leave
        // the mesh as-is; the caller validates properties in tests.
        return flips;
    }

    private boolean flipEdgeIfNeeded(EdgeRec r) {
        int[] t1 = triangles.get(r.t1);
        int[] t2 = triangles.get(r.t2);
        int[] dir = directedOrder(t1, r.a, r.b);
        int u = dir[0];
        int v = dir[1];
        int w = dir[2];
        if (orient(u, v, w) < 0) {
            int tmp = u;
            u = v;
            v = tmp;
        }
        int z = thirdVertex(t2, r.a, r.b);
        double c = incircle(u, v, w, z);
        double scale = predicateScale(u, v, w, z);
        if (c > INCIRCLE_EPS_REL * scale) {
            return flipRecord(r);
        }
        if (Math.abs(c) <= TIE_EPS_REL * scale && fourDistinct(u, v, w, z)) {
            long alt = pack(w, z);
            if (Long.min(r.key, alt) != r.key) {
                return flipRecord(r);
            }
        }
        return false;
    }

    /** Replace the two triangles of edge r with the flipped pair. */
    private boolean flipRecord(EdgeRec r) {
        if (r.t1 >= triangles.size() || r.t2 >= triangles.size()) {
            return false;
        }
        int[] t1 = triangles.get(r.t1);
        int[] t2 = triangles.get(r.t2);
        int[] dir = directedOrder(t1, r.a, r.b);
        int u = dir[0];
        int v = dir[1];
        int w = dir[2];
        if (orient(u, v, w) < 0) {
            int tmp = u;
            u = v;
            v = tmp;
        }
        int z = thirdVertex(t2, r.a, r.b);
        if (z < 0) {
            return false;
        }
        int[] nt1 = orient(u, z, w) > 0 ? new int[]{u, z, w} : new int[]{u, w, z};
        int[] nt2 = orient(v, w, z) > 0 ? new int[]{v, w, z} : new int[]{v, z, w};
        triangles.set(r.t1, nt1);
        triangles.set(r.t2, nt2);
        return true;
    }

    // ------------------------------------------------------------------
    // Certificate polynomial / root isolation.
    // ------------------------------------------------------------------

    private double incircleOrdered(int a, int b, int c, int d, double clock) {
        // Evaluate with coordinates at raw offset clock through the affine anchors.
        double ax = qAtX(a, clock), ay = qAtY(a, clock);
        double bx = qAtX(b, clock), by = qAtY(b, clock);
        double cx = qAtX(c, clock), cy = qAtY(c, clock);
        double dx = qAtX(d, clock), dy = qAtY(d, clock);
        return incircle(ax, ay, bx, by, cx, cy, dx, dy);
    }

    /**
     * Fit the incircle certificate as a polynomial in normalized u in [0,1]
     * (offset = clock + u*span) by interpolating at u = 0,1/4,...,1, then use
     * a Sturm sequence to isolate the smallest root that can be the next
     * failure.  Returns u in (0,1] or null.
     */
    private Double earliestFailureRoot(int a, int b, int c, int d,
                                       double clock, double span, double cNow, double scale) {
        // Interpolate the certificate at five normalized positions.
        double[] values = new double[5];
        double[] nodes = {0.0, 0.25, 0.5, 0.75, 1.0};
        for (int k = 0; k < 5; k++) {
            double O = clock + nodes[k] * span;
            values[k] = incircleOrdered(a, b, c, d, O);
        }
        double[] poly = trimPolynomial(solveVandermonde(nodes, values));
        int deg = polynomialDegree(poly);
        if (deg < 1) {
            return null;
        }
        // Build the Sturm sequence.
        ArrayList<double[]> sturm = new ArrayList<>();
        sturm.add(poly);
        sturm.add(polynomialDerivative(poly));
        while (polynomialDegree(sturm.get(sturm.size() - 1)) > 0) {
            double[] rem = polynomialRemainder(sturm.get(sturm.size() - 2),
                                               sturm.get(sturm.size() - 1));
            for (int i = 0; i < rem.length; i++) {
                rem[i] = -rem[i];
            }
            rem = trimPolynomial(rem);
            if (polynomialDegree(rem) < 0 || (rem.length == 1 && rem[0] == 0.0)) {
                break; // zero remainder (multiple root / gcd)
            }
            sturm.add(rem);
        }
        // Number of roots in (0,1]: V(0)-V(1).
        int count = signVariations(sturm, 0.0) - signVariations(sturm, 1.0);
        if (count <= 0) {
            return null;
        }
        // Bisect into the leftmost interval carrying a root.
        double lo = 0.0;
        double hi = 1.0;
        for (int it = 0; it < 70; it++) {
            double mid = (lo + hi) * 0.5;
            int leftCount = signVariations(sturm, lo) - signVariations(sturm, mid);
            if (leftCount > 0) {
                hi = mid;
            } else {
                lo = mid;
            }
        }
        double rootU = (lo + hi) * 0.5;
        if (!(rootU > 1e-12) || rootU > 1.0 + 1e-12) {
            return null;
        }
        // Confirm the root is a genuine certificate zero (not Sturm noise).
        double residual = Math.abs(polynomialEval(poly, rootU)) / Math.max(1.0, scale);
        if (residual > 1e-7) {
            // Fall back to a direct bracketed search around the isolated interval
            // using the certificate itself (certificate-driven, not sampling).
            Double r = bisectCertificate(a, b, c, d, clock, span, rootU);
            if (r == null) {
                return null;
            }
            rootU = r;
        }
        return Math.min(1.0, Math.max(0.0, rootU));
    }

    private Double bisectCertificate(int a, int b, int c, int d,
                                     double clock, double span, double guessU) {
        double lo = Math.max(0.0, guessU - 0.05);
        double hi = Math.min(1.0, guessU + 0.05);
        double flo = incircleOrdered(a, b, c, d, clock + lo * span);
        double fhi = incircleOrdered(a, b, c, d, clock + hi * span);
        if (flo * fhi > 0.0) {
            return null;
        }
        for (int i = 0; i < 80; i++) {
            double mid = (lo + hi) * 0.5;
            double fm = incircleOrdered(a, b, c, d, clock + mid * span);
            if (flo * fm <= 0.0) {
                hi = mid;
                fhi = fm;
            } else {
                lo = mid;
                flo = fm;
            }
        }
        return (lo + hi) * 0.5;
    }

    private static int signVariations(List<double[]> sturm, double x) {
        int variations = 0;
        int previousSign = 0;
        for (double[] p : sturm) {
            double v = polynomialEval(p, x);
            int sign = v > 0 ? 1 : (v < 0 ? -1 : 0);
            if (sign != 0) {
                if (previousSign != 0 && sign != previousSign) {
                    variations++;
                }
                previousSign = sign;
            }
        }
        return variations;
    }

    private static double polynomialEval(double[] p, double x) {
        double result = 0.0;
        for (int i = p.length - 1; i >= 0; i--) {
            result = result * x + p[i];
        }
        return result;
    }

    /** Degree of a trimmed low-to-high coefficient array; -1 for null/empty. */
    private static int polynomialDegree(double[] p) {
        return p == null || p.length == 0 ? -1 : p.length - 1;
    }

    /**
     * Return a compact copy with trailing exact-zero coefficients removed.
     * A zero polynomial is represented as {@code new double[]{0.0}}.
     */
    private static double[] trimPolynomial(double[] p) {
        int last = p.length - 1;
        while (last > 0 && p[last] == 0.0) {
            last--;
        }
        if (last == p.length - 1) {
            return p;
        }
        return Arrays.copyOf(p, last + 1);
    }

    private static double[] polynomialDerivative(double[] p) {
        int d = polynomialDegree(p);
        if (d <= 0) {
            return new double[]{0.0};
        }
        double[] out = new double[d];
        for (int i = 1; i <= d; i++) {
            out[i - 1] = i * p[i];
        }
        return out;
    }

    /** Polynomial remainder of a divided by b (both trimmed, low-first). */
    private static double[] polynomialRemainder(double[] a, double[] b) {
        double[] r = a.clone();
        int db = polynomialDegree(b);
        double lb = b[db];
        int dr = polynomialDegree(r);
        while (dr >= db && db > 0) {
            double coef = r[dr] / lb;
            int shift = dr - db;
            for (int i = 0; i <= db; i++) {
                r[i + shift] -= coef * b[i];
            }
            r[dr] = 0.0;
            dr--;
            while (dr >= 0 && r[dr] == 0.0) {
                dr--;
            }
            if (dr < 0) {
                return new double[]{0.0};
            }
        }
        return trimPolynomial(r);
    }

    /** Solve the 5x5 Vandermonde system for polynomial coefficients (low-first). */
    private static double[] solveVandermonde(double[] nodes, double[] values) {
        int n = nodes.length;
        double[][] a = new double[n][n + 1];
        for (int i = 0; i < n; i++) {
            double power = 1.0;
            for (int j = 0; j < n; j++) {
                a[i][j] = power;
                power *= nodes[i];
            }
            a[i][n] = values[i];
        }
        for (int col = 0; col < n; col++) {
            int pivot = col;
            for (int row = col + 1; row < n; row++) {
                if (Math.abs(a[row][col]) > Math.abs(a[pivot][col])) {
                    pivot = row;
                }
            }
            double[] tmp = a[col];
            a[col] = a[pivot];
            a[pivot] = tmp;
            double pv = a[col][col];
            if (Math.abs(pv) < 1e-300) {
                // Degenerate interpolation; fall back to zero polynomial.
                return new double[5];
            }
            for (int row = col + 1; row < n; row++) {
                double f = a[row][col] / pv;
                for (int k = col; k <= n; k++) {
                    a[row][k] -= f * a[col][k];
                }
            }
        }
        double[] coef = new double[n];
        for (int row = n - 1; row >= 0; row--) {
            double sum = a[row][n];
            for (int k = row + 1; k < n; k++) {
                sum -= a[row][k] * coef[k];
            }
            coef[row] = sum / a[row][row];
        }
        return coef;
    }

    // ------------------------------------------------------------------
    // Planar predicates (double precision, frame coordinates).
    // ------------------------------------------------------------------

    private double orient(int a, int b, int c) {
        return orient(qx[a], qy[a], qx[b], qy[b], qx[c], qy[c]);
    }

    private static double orient(double ax, double ay, double bx, double by,
                                 double cx, double cy) {
        return (bx - ax) * (cy - ay) - (by - ay) * (cx - ax);
    }

    private double incircle(int a, int b, int c, int d) {
        return incircle(qx[a], qy[a], qx[b], qy[b], qx[c], qy[c], qx[d], qy[d]);
    }

    private static double incircle(double ax, double ay, double bx, double by,
                                   double cx, double cy, double dx, double dy) {
        // Determinant of rows (x, y, x*x+y*y, 1).  For a CCW triangle abc the
        // result is positive iff d lies inside the circumcircle of abc.
        double[][] m = {
                {ax, ay, ax * ax + ay * ay, 1.0},
                {bx, by, bx * bx + by * by, 1.0},
                {cx, cy, cx * cx + cy * cy, 1.0},
                {dx, dy, dx * dx + dy * dy, 1.0}
        };
        double det = 1.0;
        for (int col = 0; col < 4; col++) {
            int pivot = col;
            for (int row = col + 1; row < 4; row++) {
                if (Math.abs(m[row][col]) > Math.abs(m[pivot][col])) {
                    pivot = row;
                }
            }
            if (Math.abs(m[pivot][col]) < 1e-300) {
                return 0.0;
            }
            if (pivot != col) {
                double[] t = m[col];
                m[col] = m[pivot];
                m[pivot] = t;
                det = -det;
            }
            double pv = m[col][col];
            det *= pv;
            for (int row = col + 1; row < 4; row++) {
                double f = m[row][col] / pv;
                for (int k = col; k < 4; k++) {
                    m[row][k] -= f * m[col][k];
                }
            }
        }
        return det;
    }

    private double predicateScale(int a, int b, int c, int d) {
        double scale = 1.0;
        int[] ids = {a, b, c, d};
        for (int e : ids) {
            scale = Math.max(scale, Math.abs(qx[e]));
            scale = Math.max(scale, Math.abs(qy[e]));
        }
        return scale * scale * scale * scale;
    }

    private static boolean fourDistinct(int... ids) {
        return ids[0] != ids[1] && ids[0] != ids[2] && ids[0] != ids[3]
                && ids[1] != ids[2] && ids[1] != ids[3] && ids[2] != ids[3];
    }

    static long pack(int a, int b) {
        int lo = Math.min(a, b);
        int hi = Math.max(a, b);
        return ((long) lo << 32) | (hi & 0xffffffffL);
    }

    private static int thirdVertex(int[] tri, int a, int b) {
        for (int v : tri) {
            if (v != a && v != b) {
                return v;
            }
        }
        return -1;
    }

    /**
     * Return the directed order (u,v,w) of triangle {@code tri} in which the
     * edge {a,b} appears as u->v; w is the third vertex.
     */
    private static int[] directedOrder(int[] tri, int a, int b) {
        for (int i = 0; i < 3; i++) {
            int x = tri[i];
            int y = tri[(i + 1) % 3];
            if ((x == a && y == b) || (x == b && y == a)) {
                int u = x;
                int v = y;
                int w = tri[(i + 2) % 3];
                return new int[]{u, v, w};
            }
        }
        return new int[]{-1, -1, -1};
    }

    // ------------------------------------------------------------------
    // Edge adjacency.
    // ------------------------------------------------------------------

    private static final class EdgeRec {
        final long key;
        final int a;
        final int b;
        int t1;
        int t2;

        EdgeRec(long key, int a, int b, int t1) {
            this.key = key;
            this.a = a;
            this.b = b;
            this.t1 = t1;
            this.t2 = -1;
        }
    }

    private HashMap<Long, EdgeRec> buildEdges() {
        HashMap<Long, EdgeRec> map = new HashMap<>();
        for (int ti = 0; ti < triangles.size(); ti++) {
            int[] t = triangles.get(ti);
            for (int i = 0; i < 3; i++) {
                int a = t[i];
                int b = t[(i + 1) % 3];
                long key = pack(a, b);
                EdgeRec rec = map.get(key);
                if (rec == null) {
                    map.put(key, new EdgeRec(key, Math.min(a, b), Math.max(a, b), ti));
                } else if (rec.t2 < 0) {
                    rec.t2 = ti;
                }
            }
        }
        return map;
    }

    // ------------------------------------------------------------------
    // Constrained Delaunay construction for one or more loop domains.
    // ------------------------------------------------------------------

    private static ArrayList<int[]> copyLoops(List<int[]> loops) {
        ArrayList<int[]> out = new ArrayList<>(loops.size());
        for (int[] l : loops) {
            out.add(l.clone());
        }
        return out;
    }

    /** Triangulate every domain defined by the given loops (with holes). */
    private void triangulateAllDomains(List<int[]> loops, ArrayList<int[]> out,
                                       Set<Long> constraintOut) {
        int[][] nesting = classifyNesting(loops);
        int[] depth = nesting[0];
        int[] parent = nesting[1];
        for (int i = 0; i < loops.size(); i++) {
            if (depth[i] % 2 == 0) {
                List<int[]> domain = new ArrayList<>();
                domain.add(loops.get(i));
                for (int j = 0; j < loops.size(); j++) {
                    if (j == i) {
                        continue;
                    }
                    int cur = j;
                    while (cur != -1 && cur != i) {
                        cur = parent[cur];
                    }
                    if (cur == i) {
                        domain.add(loops.get(j));
                    }
                }
                triangulateDomain(domain, out);
            }
        }
        if (constraintOut != null) {
            for (int[] loop : loops) {
                for (int i = 0; i < loop.length; i++) {
                    constraintOut.add(pack(loop[i], loop[(i + 1) % loop.length]));
                }
            }
        }
    }

    /**
     * Triangulate one planar domain: one outer CCW loop plus its CW holes.
     * All loop edges become constraints.  No Steiner points are introduced.
     */
    private void triangulateDomain(List<int[]> domainLoops, ArrayList<int[]> out) {
        int[] outer = domainLoops.get(0).clone();
        if (signedArea(outer) < 0) {
            reverse(outer);
        }
        List<int[]> holes = new ArrayList<>();
        for (int i = 1; i < domainLoops.size(); i++) {
            int[] h = domainLoops.get(i).clone();
            if (signedArea(h) > 0) {
                reverse(h); // holes are traversed clockwise
            }
            holes.add(h);
        }
        int[] sequence = bridgeStitch(outer, holes, domainLoops);
        ArrayList<int[]> ear = earClip(sequence);
        out.addAll(ear);
    }

    private double signedArea(int[] loop) {
        double a2 = 0.0;
        for (int i = 0; i < loop.length; i++) {
            int e = loop[i];
            int f = loop[(i + 1) % loop.length];
            a2 += qx[e] * qy[f] - qx[f] * qy[e];
        }
        return a2;
    }

    private static void reverse(int[] a) {
        for (int i = 0, j = a.length - 1; i < j; i++, j--) {
            int t = a[i];
            a[i] = a[j];
            a[j] = t;
        }
    }

    /**
     * Classify loop nesting by point-in-polygon containment of each loop's
     * first vertex.  Returns {depth, parent} where parent is the smallest
     * containing loop (by signed area).
     */
    private int[][] classifyNesting(List<int[]> loops) {
        int n = loops.size();
        int[] depth = new int[n];
        int[] parent = new int[n];
        Arrays.fill(parent, -1);
        for (int i = 0; i < n; i++) {
            int[] li = loops.get(i);
            double areaI = Math.abs(signedArea(li));
            for (int j = 0; j < n; j++) {
                if (i == j) {
                    continue;
                }
                int[] lj = loops.get(j);
                if (Math.abs(signedArea(lj)) <= areaI) {
                    continue;
                }
                if (pointInPolygon(li[0], lj)) {
                    depth[i]++;
                    if (parent[i] == -1
                            || Math.abs(signedArea(lj)) < Math.abs(signedArea(loops.get(parent[i])))) {
                        parent[i] = j;
                    }
                }
            }
        }
        return new int[][]{depth, parent};
    }

    private boolean pointInPolygon(int pointId, int[] poly) {
        double x = qx[pointId];
        double y = qy[pointId];
        boolean inside = false;
        int n = poly.length;
        for (int i = 0; i < n; i++) {
            int a = poly[i];
            int b = poly[(i + 1) % n];
            double ax = qx[a], ay = qy[a];
            double bx = qx[b], by = qy[b];
            if ((ay > y) != (by > y)) {
                double xIntersect = ax + (y - ay) * (bx - ax) / (by - ay);
                if (x < xIntersect) {
                    inside = !inside;
                }
            }
        }
        return inside;
    }

    /**
     * Stitch holes into the outer polygon with visibility bridges, producing a
     * single simple polygon vertex sequence (bridge endpoints appear twice).
     */
    private int[] bridgeStitch(int[] outer, List<int[]> holes, List<int[]> allLoops) {
        ArrayList<Integer> seq = new ArrayList<>();
        for (int e : outer) {
            seq.add(e);
        }
        for (int[] hole : holes) {
            int bestA = -1;
            int bestH = -1;
            double bestDist = Double.POSITIVE_INFINITY;
            for (int ai = 0; ai < seq.size(); ai++) {
                int a = seq.get(ai);
                for (int hb = 0; hb < hole.length; hb++) {
                    int b = hole[hb];
                    if (!bridgeVisible(a, b, allLoops)) {
                        continue;
                    }
                    double dx = qx[a] - qx[b];
                    double dy = qy[a] - qy[b];
                    double d = dx * dx + dy * dy;
                    if (d < bestDist) {
                        bestDist = d;
                        bestA = ai;
                        bestH = hb;
                    }
                }
            }
            if (bestA < 0) {
                // No vertex-to-vertex bridge found (degenerate numerical case):
                // connect to the closest hole vertex regardless; ear clipping
                // of the stitched sequence remains combinatorially valid.
                bestA = 0;
                bestH = 0;
                double bd = Double.POSITIVE_INFINITY;
                for (int hb = 0; hb < hole.length; hb++) {
                    int b = hole[hb];
                    double dx = qx[seq.get(0)] - qx[b];
                    double dy = qy[seq.get(0)] - qy[b];
                    double d = dx * dx + dy * dy;
                    if (d < bd) {
                        bd = d;
                        bestH = hb;
                    }
                }
            }
            int ca = seq.get(bestA);
            int h = hole[bestH];
            ArrayList<Integer> stitched = new ArrayList<>(seq.subList(0, bestA + 1));
            stitched.add(h);
            for (int k = 1; k < hole.length; k++) {
                stitched.add(hole[(bestH + k) % hole.length]);
            }
            stitched.add(h);
            stitched.add(ca);
            for (int i = bestA + 1; i < seq.size(); i++) {
                stitched.add(seq.get(i));
            }
            seq = stitched;
        }
        int[] result = new int[seq.size()];
        for (int i = 0; i < seq.size(); i++) {
            result[i] = seq.get(i);
        }
        return result;
    }

    /** A bridge segment a-b must not properly cross any loop edge. */
    private boolean bridgeVisible(int a, int b, List<int[]> allLoops) {
        for (int[] loop : allLoops) {
            for (int i = 0; i < loop.length; i++) {
                int c = loop[i];
                int d = loop[(i + 1) % loop.length];
                if (properCrossing(a, b, c, d)) {
                    return false;
                }
            }
        }
        return true;
    }

    private boolean properCrossing(int a, int b, int c, int d) {
        double o1 = orient(a, b, c);
        double o2 = orient(a, b, d);
        double o3 = orient(c, d, a);
        double o4 = orient(c, d, b);
        double sa = orientationScale(a, b, c, d);
        double eps = ORIENT_EPS_REL * sa;
        boolean abCross = (o1 > eps && o2 < -eps) || (o1 < -eps && o2 > eps);
        boolean cdCross = (o3 > eps && o4 < -eps) || (o3 < -eps && o4 > eps);
        return abCross && cdCross;
    }

    private double orientationScale(int... ids) {
        double s = 1.0;
        for (int e : ids) {
            s = Math.max(s, Math.abs(qx[e]));
            s = Math.max(s, Math.abs(qy[e]));
        }
        return s * s;
    }

    /**
     * Ear-clip a simple polygon sequence (repeated vertex ids from bridges are
     * treated as distinct sequence nodes with identical coordinates).  Every
     * consecutive sequence edge becomes an edge of an emitted triangle.
     */
    private ArrayList<int[]> earClip(int[] seq) {
        ArrayList<Integer> nodes = new ArrayList<>();
        for (int i = 0; i < seq.length; i++) {
            nodes.add(i);
        }
        ArrayList<int[]> result = new ArrayList<>();
        int guard = 0;
        int maxGuard = seq.length * seq.length + 16;
        while (nodes.size() > 3) {
            if (guard++ > maxGuard) {
                // Should be unreachable for a simple polygon; fall back to a
                // deterministic fan to keep the triangulation complete.
                fanFallback(seq, nodes, result);
                return result;
            }
            int m = nodes.size();
            int earIndex = -1;
            double bestArea = -1.0;
            for (int ii = 0; ii < m; ii++) {
                int pi = nodes.get((ii - 1 + m) % m);
                int ci = nodes.get(ii);
                int ni = nodes.get((ii + 1) % m);
                int pr = seq[pi];
                int cur = seq[ci];
                int nx = seq[ni];
                double area2 = orient(pr, cur, nx);
                double scale = orientationScale(pr, cur, nx);
                double eps = ORIENT_EPS_REL * scale;
                if (area2 <= eps) {
                    continue; // collinear or reflex vertex
                }
                if (earContainsVertex(nodes, seq, pi, ci, ni)) {
                    continue;
                }
                if (area2 > bestArea) {
                    bestArea = area2;
                    earIndex = ii;
                }
            }
            if (earIndex < 0) {
                // Relaxed pass: accept the largest convex ear even if a vertex
                // lies on its boundary (collinear boundary points).
                for (int ii = 0; ii < m; ii++) {
                    int pi = nodes.get((ii - 1 + m) % m);
                    int ci = nodes.get(ii);
                    int ni = nodes.get((ii + 1) % m);
                    int pr = seq[pi];
                    int cur = seq[ci];
                    int nx = seq[ni];
                    double area2 = orient(pr, cur, nx);
                    if (area2 > bestArea) {
                        bestArea = area2;
                        earIndex = ii;
                    }
                }
            }
            if (earIndex < 0) {
                fanFallback(seq, nodes, result);
                return result;
            }
            int pi = nodes.get((earIndex - 1 + m) % m);
            int ci = nodes.get(earIndex);
            int ni = nodes.get((earIndex + 1) % m);
            int[] tri = new int[]{seq[pi], seq[ci], seq[ni]};
            if (orient(tri[0], tri[1], tri[2]) < 0) {
                reverse(tri);
            }
            result.add(tri);
            nodes.remove(earIndex);
        }
        if (nodes.size() == 3) {
            int[] tri = new int[]{seq[nodes.get(0)], seq[nodes.get(1)], seq[nodes.get(2)]};
            if (orient(tri[0], tri[1], tri[2]) < 0) {
                reverse(tri);
            }
            result.add(tri);
        }
        return result;
    }

    private boolean earContainsVertex(ArrayList<Integer> nodes, int[] seq,
                                      int pi, int ci, int ni) {
        int a = seq[pi];
        int b = seq[ci];
        int c = seq[ni];
        double scale = orientationScale(a, b, c);
        double eps = ORIENT_EPS_REL * scale;
        for (int node : nodes) {
            if (node == pi || node == ci || node == ni) {
                continue;
            }
            int p = seq[node];
            double o1 = orient(a, b, p);
            double o2 = orient(b, c, p);
            double o3 = orient(c, a, p);
            if (o1 > eps && o2 > eps && o3 > eps) {
                return true;
            }
        }
        return false;
    }

    private void fanFallback(int[] seq, ArrayList<Integer> nodes, ArrayList<int[]> result) {
        int first = seq[nodes.get(0)];
        for (int i = 1; i < nodes.size() - 1; i++) {
            int[] tri = new int[]{first, seq[nodes.get(i)], seq[nodes.get(i + 1)]};
            if (orient(tri[0], tri[1], tri[2]) < 0) {
                reverse(tri);
            }
            result.add(tri);
        }
    }
}
