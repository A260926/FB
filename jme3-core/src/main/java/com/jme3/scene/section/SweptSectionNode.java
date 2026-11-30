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

import com.jme3.material.Material;
import com.jme3.math.Matrix4f;
import com.jme3.math.Vector3f;
import com.jme3.scene.Geometry;
import com.jme3.scene.Mesh;
import com.jme3.scene.Node;
import com.jme3.scene.VertexBuffer;
import com.jme3.scene.mesh.IndexBuffer;
import com.jme3.util.BufferUtils;

import java.nio.FloatBuffer;
import java.nio.IntBuffer;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;

/**
 * A scene node that keeps the closed half of a source solid while a
 * fixed-normal section plane sweeps through it.
 * <p>
 * The retained half satisfies {@code normal · worldPosition <= offset}.
 * The output is a genuinely closed half-edge mesh made of two child
 * geometries with stable identities:
 * <ul>
 *   <li>{@link #getSurfaceGeometry()} carries the trimmed source surface and
 *   reuses the source {@link Material};</li>
 *   <li>{@link #getCapGeometry()} carries the planar cap triangulation
 *   maintained by {@link KineticCap} and uses the supplied cap material; its
 *   normals point toward the culled side, i.e. along the plane normal.</li>
 * </ul>
 * The two geometries and their {@link Mesh} objects keep their identity for
 * the whole life of the node; only their buffers are replaced in place.
 *
 * <h2>Sweep direction and offsets</h2>
 * The constructor normal and offset are normalized together: internally the
 * plane normal is a unit vector and the stored offset is the constructor
 * offset divided by the original normal length.  All later offsets passed to
 * {@link #advanceTo(double)} and {@link #reset(double)} remain in the
 * constructor normal's units and are converted the same way.  The sweep
 * always moves toward increasing offset, so the retained region grows.
 * {@link #advanceTo(double)} refuses to move backwards; use
 * {@link #reset(double)} to establish a new starting point (a full rebuild is
 * allowed there).  Requested end offsets never pass through a source vertex.
 *
 * <h2>Input limits</h2>
 * The source mesh must be a welded, outward-oriented, non-self-intersecting
 * closed triangle 2-manifold (handles, holes and several disjoint shells are
 * allowed; cavity shells wind oppositely to outer shells; overlapping solids
 * are not supported).  Skeletal animation, morphs, LOD levels and vertex
 * attributes beyond Position/Normal/Index are rejected.  The source world
 * transform must be finite, invertible and have a positive determinant, and
 * stays fixed for the whole sweep.  Source vertex heights on the normal are
 * pairwise distinct.  A second instance of the same source mesh gets its own
 * node.
 *
 * <h2>Incremental updates</h2>
 * Construction and {@link #reset(double)} may model the whole section from
 * scratch.  {@link #advanceTo(double)} only consumes the precomputed vertex
 * height events: between source vertex events it processes kinetic
 * empty-circle certificates with local edge flips; at a source vertex event
 * it touches only that vertex's triangle star.  It never rescans all source
 * triangles to re-find the cut and never rebuilds the cap from zero.
 *
 * @author jMonkeyEngine
 */
public final class SweptSectionNode extends Node {

    /** Per-operation counters; every value comes from a real operation. */
    public static final class UpdateStats {
        /** Full cap builds from zero (construction and reset only). */
        public long fullBuilds;
        /** Source triangles participating in cut classification/intersection. */
        public long sourceTriangleTests;
        /** Empty-circle certificate failures that flipped an interior edge. */
        public long certificateEvents;
        /** Interior edge flips from any cause. */
        public long edgeFlips;
        /** Processed source-vertex crossing events. */
        public long sourceVertexEvents;
    }

    /** Source triangle in snapshot order. */
    private static final class SourceTri {
        final int i;
        final int j;
        final int k;
        final double minH;
        final double maxH;

        SourceTri(int i, int j, int k, double minH, double maxH) {
            this.i = i;
            this.j = j;
            this.k = k;
            this.minH = minH;
            this.maxH = maxH;
        }
    }

    private final Geometry source;
    private final Material surfaceMaterial;
    private final Material capMaterial;

    private final double normalLength;
    private final double[] nrm = new double[3];
    /** Orthonormal cap frame: basisU x basisV == normalized normal. */
    private final double[] basisU = new double[3];
    private final double[] basisV = new double[3];

    // World-space snapshot of the source.
    private final double[][] positions;
    private final double[] heights;
    private final SourceTri[] sourceTris;
    private final int[][] edgeVerts;
    private final int[][] edgeTriIds;
    private final Map<Long, Integer> edgeLookup = new HashMap<>();
    private final int[][] vertexEdges;
    private final int[][] vertexTris;
    /** Vertex indices sorted by ascending height. */
    private final int[] verticesByHeight;

    private final KineticCap cap;
    private final Geometry surfaceGeometry;
    private final Geometry capGeometry;
    private final Mesh surfaceMesh;
    private final Mesh capMesh;

    /** Source edge ids currently cut by the plane. */
    private final Set<Integer> cutEdges = new HashSet<>();
    private double currentOffset;

    private final UpdateStats stats = new UpdateStats();
    private long opSourceTests;
    private long opVertexEvents;
    private long lastCapFullBuilds;
    private long lastCapCertificateEvents;
    private long lastCapEdgeFlips;

    /** Synthetic cap-frame points used only by full builds. */
    private final Map<Integer, double[]> synthetic = new HashMap<>();

    /**
     * Create a swept section node.
     *
     * @param name node name
     * @param source geometry providing the closed source triangle mesh
     * @param normal section plane normal (need not be unit length)
     * @param offset initial plane offset in constructor-normal units
     * @param capMaterial material for the cap geometry
     */
    public SweptSectionNode(String name, Geometry source, Vector3f normal,
            double offset, Material capMaterial) {
        super(name);
        if (source == null) {
            throw new IllegalArgumentException("source geometry is required");
        }
        if (normal == null) {
            throw new IllegalArgumentException("section normal is required");
        }
        if (capMaterial == null) {
            throw new IllegalArgumentException("cap material is required");
        }
        if (!Float.isFinite(normal.x) || !Float.isFinite(normal.y)
                || !Float.isFinite(normal.z)) {
            throw new IllegalArgumentException("section normal must be finite");
        }
        if (!Double.isFinite(offset)) {
            throw new IllegalArgumentException("offset must be finite");
        }
        this.normalLength = Math.sqrt((double) normal.x * normal.x
                + (double) normal.y * normal.y
                + (double) normal.z * normal.z);
        if (!(normalLength > 0.0)) {
            throw new IllegalArgumentException("section normal must have "
                    + "non-zero length");
        }
        this.source = source;
        this.surfaceMaterial = source.getMaterial();
        this.capMaterial = capMaterial;
        nrm[0] = normal.x / normalLength;
        nrm[1] = normal.y / normalLength;
        nrm[2] = normal.z / normalLength;
        buildFrame();

        Mesh mesh = source.getMesh();
        validateMeshAttributes(mesh);
        Matrix4f world = source.getWorldMatrix();
        validateWorldTransform(world);

        this.positions = snapshotWorldPositions(mesh, world);
        int vertexCount = positions.length;
        this.heights = new double[vertexCount];
        for (int v = 0; v < vertexCount; ++v) {
            heights[v] = dot(nrm, positions[v]);
        }
        this.sourceTris = readSourceTriangles(mesh);
        this.edgeVerts = buildEdgeTopology();
        this.edgeTriIds = buildEdgeTriIds();
        this.vertexEdges = buildVertexEdges();
        this.vertexTris = buildVertexTris();
        this.verticesByHeight = sortVerticesByHeight();
        validateManifoldAndOrientation();

        this.cap = new KineticCap(this);
        this.surfaceMesh = new Mesh();
        this.capMesh = new Mesh();
        this.surfaceGeometry = new Geometry(name + "-surface", surfaceMesh);
        this.capGeometry = new Geometry(name + "-cap", capMesh);
        if (surfaceMaterial != null) {
            surfaceGeometry.setMaterial(surfaceMaterial);
        }
        capGeometry.setMaterial(capMaterial);
        attachChild(surfaceGeometry);
        attachChild(capGeometry);

        double normalized = offset / normalLength;
        beginOperation();
        fullModel(normalized);
        publish();
        snapshotStats();
    }

    /**
     * @return the geometry publishing the trimmed source surface
     */
    public Geometry getSurfaceGeometry() {
        return surfaceGeometry;
    }

    /**
     * @return the geometry publishing the planar cap
     */
    public Geometry getCapGeometry() {
        return capGeometry;
    }

    /**
     * @return the kinetic cap state backing this node; the instance never
     *     changes during the node's life
     */
    public KineticCap getKineticCap() {
        return cap;
    }

    /**
     * @return counters recorded by the most recent construction, reset or
     *     advance operation
     */
    public UpdateStats getLastUpdateStats() {
        return stats;
    }

    /**
     * Advance the section plane forward.  Moving backwards is rejected
     * without changing any state; use {@link #reset(double)} for that.
     *
     * @param offset requested plane offset in constructor-normal units
     */
    public void advanceTo(double offset) {
        if (!Double.isFinite(offset)) {
            throw new IllegalArgumentException("offset must be finite");
        }
        double target = offset / normalLength;
        if (target < currentOffset) {
            throw new IllegalArgumentException("advanceTo cannot move "
                    + "backwards: " + offset + " is before the current plane");
        }
        if (target == currentOffset) {
            beginOperation();
            publish();
            snapshotStats();
            return;
        }
        beginOperation();
        int idx = firstVertexAbove(currentOffset);
        while (idx < verticesByHeight.length
                && heights[verticesByHeight[idx]] <= target) {
            int v = verticesByHeight[idx];
            double h = heights[v];
            cap.advanceToOffset(h);
            processVertexEvent(v, h);
            ++idx;
        }
        cap.advanceToOffset(target);
        currentOffset = target;
        publish();
        snapshotStats();
    }

    /**
     * Re-establish the section at an arbitrary offset, rebuilding the whole
     * frontier and cap.  Legal in both directions; afterwards normal
     * {@link #advanceTo(double)} calls must move forward from here.
     *
     * @param offset new plane offset in constructor-normal units
     */
    public void reset(double offset) {
        if (!Double.isFinite(offset)) {
            throw new IllegalArgumentException("offset must be finite");
        }
        double normalized = offset / normalLength;
        beginOperation();
        cutEdges.clear();
        fullModel(normalized);
        publish();
        snapshotStats();
    }

    // ------------------------------------------------------------------
    // KineticCap support
    // ------------------------------------------------------------------

    /**
     * Cap-frame coordinates of the section point of a source edge at an
     * offset.  The point moves linearly along the edge while it is cut.
     *
     * @param edgeId source edge identifier
     * @param t normalized plane offset
     * @return two-element array with the cap-frame x/y coordinates
     */
    double[] sectionPointAt(int edgeId, double t) {
        double[] synth = synthetic.get(edgeId);
        if (synth != null) {
            return synth;
        }
        double[] p = sectionPoint3D(edgeId, t);
        return new double[]{dot(p, basisU), dot(p, basisV)};
    }

    void setSyntheticPoint(int id, double x, double y) {
        synthetic.put(id, new double[]{x, y});
    }

    void clearSyntheticPoints() {
        synthetic.clear();
    }

    private double[] sectionPoint3D(int edgeId, double t) {
        int a = edgeVerts[edgeId][0];
        int b = edgeVerts[edgeId][1];
        double s = (t - heights[a]) / (heights[b] - heights[a]);
        double[] pa = positions[a];
        double[] pb = positions[b];
        return new double[]{
            pa[0] + s * (pb[0] - pa[0]),
            pa[1] + s * (pb[1] - pa[1]),
            pa[2] + s * (pb[2] - pa[2])
        };
    }

    // ------------------------------------------------------------------
    // Full modelling (construction and reset only)
    // ------------------------------------------------------------------

    private void fullModel(double normalized) {
        currentOffset = normalized;
        cutEdges.clear();
        Map<Integer, List<Integer>> adjacency = new HashMap<>();
        List<int[]> loops = new ArrayList<>();
        for (int t = 0; t < sourceTris.length; ++t) {
            ++opSourceTests;
            SourceTri tri = sourceTris[t];
            if (tri.minH >= normalized || tri.maxH <= normalized) {
                continue;
            }
            int e1 = -1;
            int e2 = -1;
            int[] verts = {tri.i, tri.j, tri.k};
            for (int a = 0; a < 3; ++a) {
                for (int b = a + 1; b < 3; ++b) {
                    double ha = heights[verts[a]];
                    double hb = heights[verts[b]];
                    if ((ha < normalized && hb > normalized)
                            || (ha > normalized && hb < normalized)) {
                        int e = edgeId(verts[a], verts[b]);
                        if (e1 < 0) {
                            e1 = e;
                        } else {
                            e2 = e;
                        }
                    }
                }
            }
            cutEdges.add(e1);
            cutEdges.add(e2);
            link(adjacency, e1, e2);
        }
        Set<Integer> visited = new HashSet<>();
        for (int start : adjacency.keySet()) {
            if (!visited.add(start)) {
                continue;
            }
            List<Integer> loop = new ArrayList<>();
            int prev = -1;
            int cur = start;
            do {
                loop.add(cur);
                List<Integer> nexts = adjacency.get(cur);
                int nxt = nexts.get(0) == prev ? nexts.get(1) : nexts.get(0);
                prev = cur;
                cur = nxt;
            } while (cur != start && visited.add(cur));
            int[] arr = new int[loop.size()];
            for (int i = 0; i < arr.length; ++i) {
                arr[i] = loop.get(i);
            }
            loops.add(arr);
        }
        cap.fullBuild(loops, normalized);
    }

    private static void link(Map<Integer, List<Integer>> adjacency, int e1,
            int e2) {
        adjacency.computeIfAbsent(e1, k -> new ArrayList<>(2)).add(e2);
        adjacency.computeIfAbsent(e2, k -> new ArrayList<>(2)).add(e1);
    }

    // ------------------------------------------------------------------
    // Incremental source vertex events (star neighbourhood only)
    // ------------------------------------------------------------------

    private int firstVertexAbove(double t) {
        int lo = 0;
        int hi = verticesByHeight.length;
        while (lo < hi) {
            int mid = (lo + hi) >>> 1;
            if (heights[verticesByHeight[mid]] <= t) {
                lo = mid + 1;
            } else {
                hi = mid;
            }
        }
        return lo;
    }

    /**
     * Walk the triangle fan of {@code v} to order its neighbours cyclically.
     */
    private int[] cyclicNeighbors(int v) {
        int degree = vertexEdges[v].length;
        int[] order = new int[degree];
        int firstTri = vertexTris[v][0];
        int w0 = otherVertex(sourceTris[firstTri], v, -1);
        order[0] = w0;
        int curTri = firstTri;
        int curW = w0;
        for (int step = 1; step < degree; ++step) {
            int nextW = otherVertex(sourceTris[curTri], v, curW);
            order[step] = nextW;
            if (step + 1 == degree) {
                break;
            }
            int e = edgeId(v, nextW);
            int[] inc = edgeTriIds[e];
            int nextTri = inc[0] == curTri ? inc[1] : inc[0];
            curTri = nextTri;
            curW = nextW;
        }
        return order;
    }

    private static int otherVertex(SourceTri t, int p, int exclude) {
        int[] verts = {t.i, t.j, t.k};
        for (int z : verts) {
            if (z != p && z != exclude) {
                return z;
            }
        }
        return -1;
    }

    private void processVertexEvent(int v, double h) {
        ++opVertexEvents;
        for (int ti : vertexTris[v]) {
            ++opSourceTests;
        }
        int[] neighbors = cyclicNeighbors(v);
        int degree = neighbors.length;
        boolean[] below = new boolean[degree];
        int belowCount = 0;
        double minSpan = Double.POSITIVE_INFINITY;
        for (int i = 0; i < degree; ++i) {
            below[i] = heights[neighbors[i]] < h;
            if (below[i]) {
                ++belowCount;
            }
            minSpan = Math.min(minSpan, Math.abs(heights[neighbors[i]] - h));
        }
        double eps = Math.max(1e-12, 1e-7 * minSpan);

        if (belowCount == 0) {
            // Local minimum: a component loop is born just above the vertex.
            int[] loop = new int[degree];
            for (int i = 0; i < degree; ++i) {
                loop[i] = edgeId(v, neighbors[i]);
                cutEdges.add(loop[i]);
            }
            cap.setOffset(h + eps);
            cap.addLoop(loop);
            cap.setOffset(h);
            return;
        }
        if (belowCount == degree) {
            // Local maximum: the surrounding loop dies.  The removal is
            // combinatorial, so the exact event offset is safe.
            cap.removeLoopContaining(edgeId(v, neighbors[0]));
            for (int w : neighbors) {
                cutEdges.remove(edgeId(v, w));
            }
            return;
        }
        saddleVertexEvent(v, h, neighbors, below, eps);
    }

    /**
     * General saddle event.  The cyclic link alternates between below arcs
     * (edges that leave the cut) and above arcs (edges that enter it).  One
     * arc pair is the ordinary crossing; two or more pairs split or merge
     * boundary loops, as happens on a handle.
     */
    private void saddleVertexEvent(int v, double h, int[] neighbors,
            boolean[] below, double eps) {
        int degree = neighbors.length;
        List<int[]> transitions = new ArrayList<>();
        for (int i = 0; i < degree; ++i) {
            if (below[i] != below[(i + 1) % degree]) {
                transitions.add(new int[]{i, (i + 1) % degree});
            }
        }
        List<List<Integer>> belowArcs = new ArrayList<>();
        List<List<Integer>> aboveArcs = new ArrayList<>();
        List<Integer> arcStartAnchor = new ArrayList<>();
        List<Integer> arcEndAnchor = new ArrayList<>();
        List<Boolean> arcBelow = new ArrayList<>();
        for (int q = 0; q < transitions.size(); ++q) {
            int from = transitions.get(q)[1];
            int to = transitions.get((q + 1) % transitions.size())[0];
            int startAnchor = edgeId(neighbors[transitions.get(q)[0]],
                    neighbors[transitions.get(q)[1]]);
            int endAnchor = edgeId(neighbors[to],
                    neighbors[(to + 1) % degree]);
            List<Integer> arc = new ArrayList<>();
            for (int i = from; i != to; i = (i + 1) % degree) {
                arc.add(edgeId(v, neighbors[i]));
            }
            arc.add(edgeId(v, neighbors[to]));
            boolean isBelow = below[from];
            arcStartAnchor.add(startAnchor);
            arcEndAnchor.add(endAnchor);
            arcBelow.add(isBelow);
            if (isBelow) {
                belowArcs.add(arc);
            } else {
                aboveArcs.add(arc);
            }
        }

        // Retract every below arc just below the event, reconnecting the
        // arc's start anchor to the next surviving point at each deletion.
        cap.setOffset(h - eps);
        int belowIdx = 0;
        int aboveIdx = 0;
        for (int q = 0; q < arcBelow.size(); ++q) {
            if (!arcBelow.get(q)) {
                continue;
            }
            List<Integer> arc = belowArcs.get(belowIdx++);
            int startAnchor = arcStartAnchor.get(q);
            int endAnchor = arcEndAnchor.get(q);
            for (int i = 0; i < arc.size(); ++i) {
                int next = i + 1 < arc.size() ? arc.get(i + 1) : endAnchor;
                cap.deleteBoundaryPoint(arc.get(i), startAnchor, next);
            }
        }
        // Grow every above arc just above the event.
        cap.setOffset(h + eps);
        for (int q = 0; q < arcBelow.size(); ++q) {
            if (arcBelow.get(q)) {
                continue;
            }
            List<Integer> arc = aboveArcs.get(aboveIdx++);
            int startAnchor = arcStartAnchor.get(q);
            int endAnchor = arcEndAnchor.get(q);
            int prev = startAnchor;
            for (int e : arc) {
                cap.insertBoundaryPoint(e, prev, endAnchor);
                prev = e;
            }
        }
        cap.setOffset(h);

        for (int i = 0; i < degree; ++i) {
            int e = edgeId(v, neighbors[i]);
            if (below[i]) {
                cutEdges.remove(e);
            } else {
                cutEdges.add(e);
            }
        }
    }

    // ------------------------------------------------------------------
    // Scene mesh publishing
    // ------------------------------------------------------------------

    private void publish() {
        double t = currentOffset;
        int n = positions.length;

        int[] cutLocal = new int[edgeVerts.length];
        java.util.Arrays.fill(cutLocal, -1);
        int cutCount = cutEdges.size();
        double[][] cutPoints = new double[cutCount][];
        int local = 0;
        for (int e : cutEdges) {
            cutLocal[e] = local;
            cutPoints[local] = sectionPoint3D(e, t);
            ++local;
        }

        boolean[] kept = new boolean[n];
        int keptCount = 0;
        for (int v = 0; v < n; ++v) {
            kept[v] = heights[v] <= t;
            if (kept[v]) {
                ++keptCount;
            }
        }
        // Compact source vertex ids so the published bound encloses only
        // vertices actually referenced by the retained surface.
        int[] sourceRemap = new int[n];
        int surfaceVertexCount = keptCount + cutCount;
        float[] surfacePos = new float[surfaceVertexCount * 3];
        int compact = 0;
        for (int v = 0; v < n; ++v) {
            if (kept[v]) {
                sourceRemap[v] = compact;
                surfacePos[compact * 3] = (float) positions[v][0];
                surfacePos[compact * 3 + 1] = (float) positions[v][1];
                surfacePos[compact * 3 + 2] = (float) positions[v][2];
                ++compact;
            }
        }
        for (int i = 0; i < cutCount; ++i) {
            int base = (keptCount + i) * 3;
            surfacePos[base] = (float) cutPoints[i][0];
            surfacePos[base + 1] = (float) cutPoints[i][1];
            surfacePos[base + 2] = (float) cutPoints[i][2];
        }

        List<double[]> normalSums = new ArrayList<>(surfaceVertexCount);
        for (int i = 0; i < surfaceVertexCount; ++i) {
            normalSums.add(new double[3]);
        }
        List<Integer> surfaceIndices = new ArrayList<>();
        for (int ti = 0; ti < sourceTris.length; ++ti) {
            SourceTri tri = sourceTris[ti];
            int below = (kept[tri.i] ? 1 : 0) + (kept[tri.j] ? 1 : 0)
                    + (kept[tri.k] ? 1 : 0);
            if (below == 0) {
                continue;
            }
            double[] faceNormal = faceNormal(tri);
            int[] polygon = clippedPolygon(tri, kept, cutLocal, keptCount,
                    sourceRemap);
            for (int k = 1; k + 1 < polygon.length; ++k) {
                emitOriented(polygon[0], polygon[k], polygon[k + 1],
                        faceNormal, surfaceIndices, normalSums, surfacePos);
            }
        }
        float[] surfaceNorm = new float[surfaceVertexCount * 3];
        for (int i = 0; i < surfaceVertexCount; ++i) {
            double[] acc = normalSums.get(i);
            double len = Math.sqrt(dot(acc, acc));
            if (len > 0.0) {
                surfaceNorm[i * 3] = (float) (acc[0] / len);
                surfaceNorm[i * 3 + 1] = (float) (acc[1] / len);
                surfaceNorm[i * 3 + 2] = (float) (acc[2] / len);
            }
        }
        int[] si = new int[surfaceIndices.size()];
        for (int i = 0; i < si.length; ++i) {
            si[i] = surfaceIndices.get(i);
        }
        publishMesh(surfaceMesh, surfacePos, surfaceNorm, si);
        surfaceGeometry.updateModelBound();

        float[] capPos = new float[cutCount * 3];
        float[] capNorm = new float[cutCount * 3];
        for (int i = 0; i < cutCount; ++i) {
            capPos[i * 3] = (float) cutPoints[i][0];
            capPos[i * 3 + 1] = (float) cutPoints[i][1];
            capPos[i * 3 + 2] = (float) cutPoints[i][2];
            capNorm[i * 3] = (float) nrm[0];
            capNorm[i * 3 + 1] = (float) nrm[1];
            capNorm[i * 3 + 2] = (float) nrm[2];
        }
        int[][] capTris = cap.snapshotTriangles();
        List<Integer> capIndices = new ArrayList<>(capTris.length * 3);
        for (int[] tri : capTris) {
            int a = cutLocal[tri[0]];
            int b = cutLocal[tri[1]];
            int c = cutLocal[tri[2]];
            if (a < 0 || b < 0 || c < 0) {
                throw new IllegalStateException("cap triangle references a "
                        + "source edge that is not cut");
            }
            double[] face = cross(sub(cutPoints[b], cutPoints[a]),
                    sub(cutPoints[c], cutPoints[a]));
            if (dot(face, nrm) < 0.0) {
                int tmp = b;
                b = c;
                c = tmp;
            }
            capIndices.add(a);
            capIndices.add(b);
            capIndices.add(c);
        }
        int[] ci = new int[capIndices.size()];
        for (int i = 0; i < ci.length; ++i) {
            ci[i] = capIndices.get(i);
        }
        publishMesh(capMesh, capPos, capNorm, ci);
        capGeometry.updateModelBound();
    }

    /**
     * Ordered polygon of the retained piece of one source triangle, walking
     * the triangle edges so source winding is preserved.  Straddling edges
     * contribute their cut vertex; the result has three or four corners.
     * Source vertex ids are passed through the compaction remap.
     */
    private int[] clippedPolygon(SourceTri tri, boolean[] kept, int[] cutLocal,
            int keptCount, int[] sourceRemap) {
        int[] verts = {tri.i, tri.j, tri.k};
        List<Integer> polygon = new ArrayList<>(4);
        for (int a = 0; a < 3; ++a) {
            int va = verts[a];
            if (kept[va]) {
                polygon.add(sourceRemap[va]);
            }
            int vb = verts[(a + 1) % 3];
            if (kept[va] != kept[vb]) {
                int e = edgeId(va, vb);
                polygon.add(keptCount + cutLocal[e]);
            }
        }
        int[] out = new int[polygon.size()];
        for (int i = 0; i < out.length; ++i) {
            out[i] = polygon.get(i);
        }
        return out;
    }

    private void emitOriented(int a, int b, int c, double[] faceNormal,
            List<Integer> outIndices, List<double[]> normalSums,
            float[] surfacePos) {
        double[] pa = {surfacePos[a * 3], surfacePos[a * 3 + 1],
            surfacePos[a * 3 + 2]};
        double[] pb = {surfacePos[b * 3], surfacePos[b * 3 + 1],
            surfacePos[b * 3 + 2]};
        double[] pc = {surfacePos[c * 3], surfacePos[c * 3 + 1],
            surfacePos[c * 3 + 2]};
        double[] face = cross(sub(pb, pa), sub(pc, pa));
        if (dot(face, faceNormal) < 0.0) {
            int tmp = b;
            b = c;
            c = tmp;
        }
        outIndices.add(a);
        outIndices.add(b);
        outIndices.add(c);
        addNormal(normalSums.get(a), faceNormal);
        addNormal(normalSums.get(b), faceNormal);
        addNormal(normalSums.get(c), faceNormal);
    }

    private static void addNormal(double[] acc, double[] n) {
        acc[0] += n[0];
        acc[1] += n[1];
        acc[2] += n[2];
    }

    private double[] faceNormal(SourceTri tri) {
        double[] a = positions[tri.i];
        double[] b = positions[tri.j];
        double[] c = positions[tri.k];
        double[] normal = cross(sub(b, a), sub(c, a));
        double len = Math.sqrt(dot(normal, normal));
        if (len > 0.0) {
            normal[0] /= len;
            normal[1] /= len;
            normal[2] /= len;
        }
        return normal;
    }

    private void publishMesh(Mesh mesh, float[] pos, float[] norm, int[] idx) {
        VertexBuffer pb = mesh.getBuffer(VertexBuffer.Type.Position);
        if (pb == null) {
            mesh.setBuffer(VertexBuffer.Type.Position, 3, pos);
            mesh.setBuffer(VertexBuffer.Type.Normal, 3, norm);
            mesh.setBuffer(VertexBuffer.Type.Index, 3, idx);
        } else {
            VertexBuffer nb = mesh.getBuffer(VertexBuffer.Type.Normal);
            VertexBuffer ib = mesh.getBuffer(VertexBuffer.Type.Index);
            pb.updateData(BufferUtils.createFloatBuffer(pos));
            nb.updateData(BufferUtils.createFloatBuffer(norm));
            ib.updateData(BufferUtils.createIntBuffer(idx));
            mesh.updateCounts();
        }
        mesh.updateBound();
        // Any previously generated BIH is stale once vertices move.
        mesh.clearCollisionData();
    }

    // ------------------------------------------------------------------
    // Source snapshot and validation
    // ------------------------------------------------------------------

    private void validateMeshAttributes(Mesh mesh) {
        if (mesh == null) {
            throw new IllegalArgumentException("source has no mesh");
        }
        if (mesh.getMode() != Mesh.Mode.Triangles) {
            throw new IllegalArgumentException("source mesh must use triangle "
                    + "mode");
        }
        if (mesh.getBuffer(VertexBuffer.Type.Position) == null
                || mesh.getIndexBuffer() == null) {
            throw new IllegalArgumentException("source mesh requires Position "
                    + "and Index buffers");
        }
        if (mesh.getNumLodLevels() > 0) {
            throw new IllegalArgumentException("LOD meshes are not supported");
        }
        if (mesh.getMorphTargets() != null
                && mesh.getMorphTargets().length > 0) {
            throw new IllegalArgumentException("morph meshes are not "
                    + "supported");
        }
        for (VertexBuffer vb : mesh.getBufferList()) {
            VertexBuffer.Type type = vb.getBufferType();
            if (type == VertexBuffer.Type.BoneIndex
                    || type == VertexBuffer.Type.BoneWeight
                    || type == VertexBuffer.Type.HWBoneIndex
                    || type == VertexBuffer.Type.HWBoneWeight) {
                throw new IllegalArgumentException("skinned meshes are not "
                        + "supported");
            }
            if (type != VertexBuffer.Type.Position
                    && type != VertexBuffer.Type.Normal
                    && type != VertexBuffer.Type.Index) {
                throw new IllegalArgumentException("unsupported source vertex "
                        + "attribute: " + type);
            }
        }
    }

    private void validateWorldTransform(Matrix4f world) {
        float[] values = new float[16];
        world.get(values);
        for (float v : values) {
            if (!Float.isFinite(v)) {
                throw new IllegalArgumentException("source world transform "
                        + "must be finite");
            }
        }
        float det = world.determinant();
        if (!Float.isFinite(det) || det == 0.0f) {
            throw new IllegalArgumentException("source world transform must "
                    + "be invertible");
        }
        if (det <= 0.0f) {
            throw new IllegalArgumentException("source world transform must "
                    + "have a positive determinant");
        }
    }

    private double[][] snapshotWorldPositions(Mesh mesh, Matrix4f world) {
        int count = mesh.getVertexCount();
        VertexBuffer pb = mesh.getBuffer(VertexBuffer.Type.Position);
        FloatBuffer fb = (FloatBuffer) pb.getData();
        double[][] out = new double[count][3];
        Vector3f tmp = new Vector3f();
        for (int v = 0; v < count; ++v) {
            BufferUtils.populateFromBuffer(tmp, fb, v);
            Vector3f w = world.mult(tmp, new Vector3f());
            if (!Float.isFinite(w.x) || !Float.isFinite(w.y)
                    || !Float.isFinite(w.z)) {
                throw new IllegalArgumentException("source world positions "
                        + "must be finite");
            }
            out[v] = new double[]{w.x, w.y, w.z};
        }
        return out;
    }

    private SourceTri[] readSourceTriangles(Mesh mesh) {
        IndexBuffer ib = mesh.getIndexBuffer();
        int triCount = ib.size() / 3;
        SourceTri[] out = new SourceTri[triCount];
        for (int t = 0; t < triCount; ++t) {
            int i = ib.get(t * 3);
            int j = ib.get(t * 3 + 1);
            int k = ib.get(t * 3 + 2);
            out[t] = new SourceTri(i, j, k,
                    Math.min(heights[i], Math.min(heights[j], heights[k])),
                    Math.max(heights[i], Math.max(heights[j], heights[k])));
        }
        return out;
    }

    private int[][] buildEdgeTopology() {
        List<int[]> edges = new ArrayList<>();
        for (SourceTri tri : sourceTris) {
            registerEdge(tri.i, tri.j, edges);
            registerEdge(tri.j, tri.k, edges);
            registerEdge(tri.k, tri.i, edges);
        }
        int[][] out = new int[edges.size()][];
        for (Map.Entry<Long, Integer> en : edgeLookup.entrySet()) {
            long key = en.getKey();
            out[en.getValue()] = new int[]{(int) (key >> 32), (int) key};
        }
        return out;
    }

    private void registerEdge(int a, int b, List<int[]> edges) {
        long key = pairKey(a, b);
        if (!edgeLookup.containsKey(key)) {
            edgeLookup.put(key, edges.size());
            edges.add(new int[]{Math.min(a, b), Math.max(a, b)});
        }
    }

    private int[][] buildEdgeTriIds() {
        List<List<Integer>> perEdge = new ArrayList<>(edgeVerts.length);
        for (int e = 0; e < edgeVerts.length; ++e) {
            perEdge.add(new ArrayList<>(2));
        }
        for (int t = 0; t < sourceTris.length; ++t) {
            SourceTri tri = sourceTris[t];
            perEdge.get(edgeId(tri.i, tri.j)).add(t);
            perEdge.get(edgeId(tri.j, tri.k)).add(t);
            perEdge.get(edgeId(tri.k, tri.i)).add(t);
        }
        int[][] out = new int[edgeVerts.length][];
        for (int e = 0; e < out.length; ++e) {
            out[e] = perEdge.get(e).stream().mapToInt(Integer::intValue)
                    .toArray();
        }
        return out;
    }

    private int[][] buildVertexEdges() {
        List<List<Integer>> perVertex = new ArrayList<>(positions.length);
        for (int v = 0; v < positions.length; ++v) {
            perVertex.add(new ArrayList<>());
        }
        for (int e = 0; e < edgeVerts.length; ++e) {
            perVertex.get(edgeVerts[e][0]).add(e);
            perVertex.get(edgeVerts[e][1]).add(e);
        }
        int[][] out = new int[positions.length][];
        for (int v = 0; v < out.length; ++v) {
            out[v] = perVertex.get(v).stream().mapToInt(Integer::intValue)
                    .toArray();
        }
        return out;
    }

    private int[][] buildVertexTris() {
        List<List<Integer>> perVertex = new ArrayList<>(positions.length);
        for (int v = 0; v < positions.length; ++v) {
            perVertex.add(new ArrayList<>());
        }
        for (int t = 0; t < sourceTris.length; ++t) {
            perVertex.get(sourceTris[t].i).add(t);
            perVertex.get(sourceTris[t].j).add(t);
            perVertex.get(sourceTris[t].k).add(t);
        }
        int[][] out = new int[positions.length][];
        for (int v = 0; v < out.length; ++v) {
            out[v] = perVertex.get(v).stream().mapToInt(Integer::intValue)
                    .toArray();
        }
        return out;
    }

    private int[] sortVerticesByHeight() {
        int[] order = new int[positions.length];
        for (int v = 0; v < order.length; ++v) {
            order[v] = v;
        }
        sort(order, 0, order.length);
        return order;
    }

    private void sort(int[] order, int lo, int hi) {
        if (hi - lo < 2) {
            return;
        }
        int pivot = order[(lo + hi) >>> 1];
        int i = lo;
        int j = hi - 1;
        while (i <= j) {
            while (heights[order[i]] < heights[pivot]) {
                ++i;
            }
            while (heights[order[j]] > heights[pivot]) {
                --j;
            }
            if (i <= j) {
                int tmp = order[i];
                order[i] = order[j];
                order[j] = tmp;
                ++i;
                --j;
            }
        }
        sort(order, lo, j + 1);
        sort(order, i, hi);
    }

    private void validateManifoldAndOrientation() {
        Map<Long, List<int[]>> directed = new HashMap<>();
        for (SourceTri tri : sourceTris) {
            observeDirected(directed, tri.i, tri.j);
            observeDirected(directed, tri.j, tri.k);
            observeDirected(directed, tri.k, tri.i);
        }
        for (Map.Entry<Long, List<int[]>> en : directed.entrySet()) {
            List<int[]> uses = en.getValue();
            if (uses.size() != 2) {
                throw new IllegalArgumentException("source mesh is not a "
                        + "closed 2-manifold: edge used " + uses.size()
                        + " times");
            }
            int[] d1 = uses.get(0);
            int[] d2 = uses.get(1);
            if (d1[0] == d2[0] && d1[1] == d2[1]) {
                throw new IllegalArgumentException("source mesh has "
                        + "inconsistently oriented shared edges");
            }
        }
        for (int v = 0; v < positions.length; ++v) {
            if (vertexEdges[v].length < 3
                    || vertexTris[v].length != vertexEdges[v].length) {
                throw new IllegalArgumentException("source mesh has a "
                        + "non-manifold vertex: " + v);
            }
        }
        for (int v = 1; v < heights.length; ++v) {
            if (heights[verticesByHeight[v]]
                    == heights[verticesByHeight[v - 1]]) {
                throw new IllegalArgumentException("source vertex heights on "
                        + "the section normal must be distinct");
            }
        }
    }

    private void observeDirected(Map<Long, List<int[]>> directed, int a,
            int b) {
        directed.computeIfAbsent(pairKey(a, b), k -> new ArrayList<>(2))
                .add(new int[]{a, b});
    }

    private int edgeId(int a, int b) {
        Integer id = edgeLookup.get(pairKey(a, b));
        if (id == null) {
            throw new IllegalArgumentException("unknown source edge (" + a
                    + ", " + b + ")");
            }
        return id;
    }

    private static long pairKey(int a, int b) {
        int lo = Math.min(a, b);
        int hi = Math.max(a, b);
        return ((long) lo << 32) ^ (hi & 0xffffffffL);
    }

    private void buildFrame() {
        int axis = 0;
        if (Math.abs(nrm[1]) < Math.abs(nrm[axis])) {
            axis = 1;
        }
        if (Math.abs(nrm[2]) < Math.abs(nrm[axis])) {
            axis = 2;
        }
        double[] ref = {0.0, 0.0, 0.0};
        ref[(axis + 1) % 3] = 1.0;
        double[] u = cross(nrm, ref);
        double len = Math.sqrt(dot(u, u));
        u[0] /= len;
        u[1] /= len;
        u[2] /= len;
        double[] v = cross(nrm, u);
        System.arraycopy(u, 0, basisU, 0, 3);
        System.arraycopy(v, 0, basisV, 0, 3);
    }

    // ------------------------------------------------------------------
    // Stats bookkeeping
    // ------------------------------------------------------------------

    private void beginOperation() {
        opSourceTests = 0;
        opVertexEvents = 0;
        lastCapFullBuilds = cap.fullBuilds;
        lastCapCertificateEvents = cap.certificateEvents;
        lastCapEdgeFlips = cap.edgeFlips;
    }

    private void snapshotStats() {
        stats.fullBuilds = cap.fullBuilds - lastCapFullBuilds;
        stats.sourceTriangleTests = opSourceTests;
        stats.certificateEvents =
                cap.certificateEvents - lastCapCertificateEvents;
        stats.edgeFlips = cap.edgeFlips - lastCapEdgeFlips;
        stats.sourceVertexEvents = opVertexEvents;
    }

    // ------------------------------------------------------------------
    // Small vector helpers (double precision, independent of jME math)
    // ------------------------------------------------------------------

    private static double dot(double[] a, double[] b) {
        return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
    }

    private static double[] cross(double[] a, double[] b) {
        return new double[]{
            a[1] * b[2] - a[2] * b[1],
            a[2] * b[0] - a[0] * b[2],
            a[0] * b[1] - a[1] * b[0]
        };
    }

    private static double[] sub(double[] a, double[] b) {
        return new double[]{a[0] - b[0], a[1] - b[1], a[2] - b[2]};
    }
}
