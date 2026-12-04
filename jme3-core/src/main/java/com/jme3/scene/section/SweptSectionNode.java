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

import com.jme3.material.Material;
import com.jme3.math.Matrix4f;
import com.jme3.math.Vector3f;
import com.jme3.scene.Geometry;
import com.jme3.scene.Mesh;
import com.jme3.scene.Node;
import com.jme3.scene.VertexBuffer;
import com.jme3.util.BufferUtils;
import java.nio.FloatBuffer;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Set;

/**
 * A {@code SweptSectionNode} sweeps a fixed-orientation cutting plane forward
 * through a closed triangle manifold and publishes the genuinely closed,
 * capped half-mesh.
 *
 * <h2>Sweep direction and plane convention</h2>
 * The constructor takes a {@code normal} and an {@code offset} in the
 * <em>same</em> units: the kept half-space is
 * <pre>normal &middot; worldPosition &lt;= offset</pre>
 * evaluated in the source's current world space (the constructor copies the
 * source world-space positions and topology once).  The normal and offset are
 * then normalized together: internally the plane uses the unit normal
 * {@code u = normal / |normal|} and the normalized offset
 * {@code d = offset / |normal|}.  Every later {@link #advanceTo(double)}
 * offset is still expressed in the constructor normal's original units (the
 * raw dot-product units), while {@link KineticCap#getCurrentOffset()} reports
 * the normalized {@code d}.  Advancing therefore moves the plane along
 * {@code +normal}; the cap normals point toward that culled side.
 *
 * <p>The node is meant to be attached under a parent whose world transform is
 * the identity; all copied coordinates are already world coordinates and the
 * node itself keeps the identity transform.
 *
 * <h2>Input restrictions</h2>
 * The source must be a welded-index, outward-oriented, self-intersection-free
 * closed triangle 2-manifold.  It may contain handles/genus, holes (cavity
 * shells wound oppositely to the outer shell) and several mutually
 * non-touching shells; overlapping solids are not accepted.  It must not use
 * bones, morph targets, LOD or extra vertex attributes; only Position, Normal
 * and Index are read and produced.  The source world transform must be
 * finite, invertible and have positive determinant, and must stay fixed for
 * the lifetime of this node.  Vertex heights along the construction normal are
 * assumed pairwise distinct and every requested offset (constructor,
 * {@link #advanceTo}, {@link #reset}) avoids source vertices; intermediate
 * crossings of source vertices are handled incrementally.  The same source
 * {@link Mesh} may back a second, independently constructed node.
 *
 * <h2>Incremental advance and reset</h2>
 * Construction and {@link #reset(double)} perform a full modeling pass
 * ({@code fullBuilds} is nonzero).  {@link #advanceTo(double)} only moves
 * forward, never rescans all source triangles: between source-vertex events
 * cut points simply move along their source edges and the {@link KineticCap}
 * processes moving incircle certificates; when a source vertex is crossed only
 * its star neighborhood is reclassified ({@code sourceTriangleTests} counts
 * exactly those star faces).  The {@link Geometry} and {@link Mesh} instances
 * returned by {@link #getSurfaceGeometry()} and {@link #getCapGeometry()} keep
 * their identity for the whole life of the node, as does
 * {@link #getKineticCap()}.
 *
 * <p>Invalid arguments (null/zero/non-finite normal, non-finite offset,
 * backward {@code advanceTo}, non-manifold source) are rejected before any
 * published state is changed; a rejected advance leaves the node fully usable
 * for a later legal advance.
 */
public class SweptSectionNode extends Node {

    /**
     * Per-operation counters returned by {@link #getLastUpdateStats()}.
     * Each {@code advanceTo} / {@code reset} / construction produces a fresh
     * snapshot counting only the work done by that operation.
     */
    public static final class UpdateStats {
        /** Number of whole-cap-from-scratch builds in this operation. */
        public long fullBuilds;
        /** Source faces that participated in cut classification/intersection. */
        public long sourceTriangleTests;
        /** Kinetic incircle certificate events processed. */
        public long certificateEvents;
        /** Actual cap edge flips performed. */
        public long edgeFlips;
        /** Source-vertex height events crossed. */
        public long sourceVertexEvents;

        /** Creates a zeroed stats snapshot (fields are public and mutable). */
        public UpdateStats() {
        }

        UpdateStats(long fullBuilds, long sourceTriangleTests,
                    long certificateEvents, long edgeFlips,
                    long sourceVertexEvents) {
            this.fullBuilds = fullBuilds;
            this.sourceTriangleTests = sourceTriangleTests;
            this.certificateEvents = certificateEvents;
            this.edgeFlips = edgeFlips;
            this.sourceVertexEvents = sourceVertexEvents;
        }
    }

    /** A reference to an output corner: either a fixed source vertex or a moving cut point on a source edge. */
    private static final class Ref {
        final boolean cut;
        final int id; // source vertex id when !cut, source edge id when cut

        Ref(boolean cut, int id) {
            this.cut = cut;
            this.id = id;
        }

        static Ref source(int vertexId) {
            return new Ref(false, vertexId);
        }

        static Ref cut(int edgeId) {
            return new Ref(true, edgeId);
        }
    }

    /** One triangulated piece of the clipped source surface. */
    private static final class SurfaceTri {
        final Ref[] corner = new Ref[3];

        SurfaceTri(Ref a, Ref b, Ref c) {
            corner[0] = a;
            corner[1] = b;
            corner[2] = c;
        }
    }

    private static final double HEIGHT_EPS = 1e-12;

    private final Geometry source;
    private final Material capMaterial;

    private final int vertexCount;
    private final int triangleCount;
    private final int edgeCount;

    // Copied source world-space data (immutable for this node's lifetime).
    private final double[][] positions;
    private final int[][] sourceTriangles;
    private final double[][] sourceFaceNormal;

    // Edge table.  edgeU[e] < edgeV[e] are source vertex ids.
    private final int[] edgeU;
    private final int[] edgeV;
    private final int[][] edgeTriangles; // [e][2] source triangle ids
    private final int[][] triangleEdges; // [t][3] edge ids in triangle order
    private final ArrayList<ArrayList<Integer>> vertexEdges;
    private final HashMap<Long, Integer> edgeIdByPair = new HashMap<>();

    // Raw-normal heights of source vertices and the sorted event order.
    private final double[] height;
    private final int[] vertexEventOrder;

    // Plane frame in the constructor normal's units.
    private final double normalX;
    private final double normalY;
    private final double normalZ;
    private final double normalLength;
    private final double unitX;
    private final double unitY;
    private final double unitZ;
    private final double e1x;
    private final double e1y;
    private final double e1z;
    private final double e2x;
    private final double e2y;
    private final double e2z;

    // Kinetic cap (identity retained).
    private final KineticCap kineticCap;

    // Published scene objects (identity retained).
    private final Geometry surfaceGeometry;
    private final Geometry capGeometry;
    private final Mesh surfaceMesh;
    private final Mesh capMesh;

    // Cut state at the current published offset.
    private double currentOffset;
    private boolean[] edgeActive;
    private final double[][] cutPosition; // [e][3]

    // Per-source-triangle clipped surface pieces.
    private final List<List<SurfaceTri>> surfaceForTriangle;

    // Contour arcs: arcA[t]/arcB[t] are the two active edge ids of a crossed
    // source triangle, or -1 when the triangle does not cross the plane.
    private int[] arcA;
    private int[] arcB;

    private UpdateStats lastStats;

    /**
     * Creates a swept section node for {@code source}.
     *
     * @param name          scene name for this node
     * @param source        the closed oriented source Geometry (mesh/material
     *                      are borrowed and never modified)
     * @param normal        sweep normal in the source world frame; its length
     *                      scales {@code offset} together with the offset
     * @param offset        initial plane offset in {@code normal}'s units,
     *                      keeping {@code normal.worldPosition <= offset}
     * @param capMaterial   material used by the cap Geometry
     * @throws IllegalArgumentException if any argument or the source input is invalid
     */
    public SweptSectionNode(String name, Geometry source, Vector3f normal,
                            double offset, Material capMaterial) {
        super(name);
        if (source == null) {
            throw new IllegalArgumentException("source Geometry must not be null");
        }
        this.source = source;
        if (normal == null) {
            throw new IllegalArgumentException("normal must not be null");
        }
        double nx = normal.x;
        double ny = normal.y;
        double nz = normal.z;
        if (!Double.isFinite(nx) || !Double.isFinite(ny) || !Double.isFinite(nz)) {
            throw new IllegalArgumentException("normal components must be finite");
        }
        double nl = Math.sqrt(nx * nx + ny * ny + nz * nz);
        if (!(nl > 0.0) || !Double.isFinite(nl)) {
            throw new IllegalArgumentException("normal must be non-zero");
        }
        if (!Double.isFinite(offset)) {
            throw new IllegalArgumentException("offset must be finite");
        }
        Mesh sourceMesh = source.getMesh();
        if (sourceMesh == null) {
            throw new IllegalArgumentException("source Geometry has no Mesh");
        }
        if (sourceMesh.getMode() != Mesh.Mode.Triangles) {
            throw new IllegalArgumentException("source mesh must use triangle mode");
        }
        VertexBuffer positionBuffer = sourceMesh.getBuffer(VertexBuffer.Type.Position);
        if (positionBuffer == null
                || positionBuffer.getFormat() != VertexBuffer.Format.Float
                || positionBuffer.getNumComponents() != 3) {
            throw new IllegalArgumentException("source mesh must have a float3 Position buffer");
        }
        int sourceTriangleCount = sourceMesh.getTriangleCount();
        if (sourceTriangleCount <= 0) {
            throw new IllegalArgumentException("source mesh has no triangles");
        }

        // --- Bake the source world transform into copied positions. ----------
        source.computeWorldMatrix();
        Matrix4f world = source.getWorldMatrix();
        for (float f : new float[]{world.m00, world.m01, world.m02, world.m03,
                world.m10, world.m11, world.m12, world.m13,
                world.m20, world.m21, world.m22, world.m23}) {
            if (!Float.isFinite(f)) {
                throw new IllegalArgumentException("source world transform is not finite");
            }
        }
        double determinant = world.m00 * (world.m11 * world.m22 - world.m12 * world.m21)
                - world.m01 * (world.m10 * world.m22 - world.m12 * world.m20)
                + world.m02 * (world.m10 * world.m21 - world.m11 * world.m20);
        if (!(determinant > 0.0)) {
            throw new IllegalArgumentException(
                    "source world transform must be invertible with positive determinant, got "
                            + determinant);
        }

        FloatBuffer positionData = (FloatBuffer) positionBuffer.getData();
        int sourceVertexCount = positionData.limit() / 3;
        if (sourceVertexCount <= 0) {
            throw new IllegalArgumentException("source Position buffer is empty");
        }
        this.vertexCount = sourceVertexCount;
        this.triangleCount = sourceTriangleCount;
        this.positions = new double[sourceVertexCount][3];
        for (int v = 0; v < sourceVertexCount; v++) {
            float x = positionData.get(3 * v);
            float y = positionData.get(3 * v + 1);
            float z = positionData.get(3 * v + 2);
            this.positions[v][0] = world.m00 * x + world.m01 * y + world.m02 * z + world.m03;
            this.positions[v][1] = world.m10 * x + world.m11 * y + world.m12 * z + world.m13;
            this.positions[v][2] = world.m20 * x + world.m21 * y + world.m22 * z + world.m23;
            if (!Double.isFinite(this.positions[v][0]) || !Double.isFinite(this.positions[v][1])
                    || !Double.isFinite(this.positions[v][2])) {
                throw new IllegalArgumentException("source world positions must be finite");
            }
        }

        // --- Copy topology and validate the closed oriented manifold. ------
        this.sourceTriangles = new int[sourceTriangleCount][3];
        int[] triIndices = new int[3];
        ArrayList<ArrayList<int[]>> edgeIncidences = new ArrayList<>();
        for (int t = 0; t < sourceTriangleCount; t++) {
            sourceMesh.getTriangle(t, triIndices);
            for (int k = 0; k < 3; k++) {
                int v = triIndices[k];
                if (v < 0 || v >= sourceVertexCount) {
                    throw new IllegalArgumentException("source triangle " + t + " references invalid vertex " + v);
                }
            }
            if (triIndices[0] == triIndices[1] || triIndices[1] == triIndices[2]
                    || triIndices[2] == triIndices[0]) {
                throw new IllegalArgumentException("source triangle " + t + " is degenerate");
            }
            this.sourceTriangles[t] = new int[]{triIndices[0], triIndices[1], triIndices[2]};
            for (int i = 0; i < 3; i++) {
                int a = triIndices[i];
                int b = triIndices[(i + 1) % 3];
                long key = packEdge(a, b);
                Integer existing = edgeIdByPair.get(key);
                int eid;
                if (existing == null) {
                    eid = edgeIdByPair.size();
                    edgeIdByPair.put(key, eid);
                    edgeIncidences.add(new ArrayList<>());
                } else {
                    eid = existing;
                }
                edgeIncidences.get(eid).add(new int[]{t, a});
            }
        }
        this.edgeCount = edgeIdByPair.size();
        this.edgeU = new int[edgeCount];
        this.edgeV = new int[edgeCount];
        this.edgeTriangles = new int[edgeCount][2];
        this.vertexEdges = new ArrayList<>(sourceVertexCount);
        for (int v = 0; v < sourceVertexCount; v++) {
            vertexEdges.add(new ArrayList<>());
        }
        for (long key : edgeIdByPair.keySet()) {
            int eid = edgeIdByPair.get(key);
            int u = (int) (key >>> 32);
            int v = (int) (key & 0xffffffffL);
            edgeU[eid] = u;
            edgeV[eid] = v;
            vertexEdges.get(u).add(eid);
            vertexEdges.get(v).add(eid);
            List<int[]> inc = edgeIncidences.get(eid);
            if (inc.size() != 2) {
                throw new IllegalArgumentException(
                        "non-manifold source: edge (" + u + "," + v + ") has " + inc.size()
                                + " incident triangles (expected exactly 2)");
            }
            edgeTriangles[eid][0] = inc.get(0)[0];
            edgeTriangles[eid][1] = inc.get(1)[0];
            if (inc.get(0)[1] == inc.get(1)[1]) {
                throw new IllegalArgumentException(
                        "inconsistent edge orientation at edge (" + u + "," + v
                                + "): adjacent triangles must traverse it oppositely");
            }
        }
        this.triangleEdges = new int[sourceTriangleCount][3];
        for (int t = 0; t < sourceTriangleCount; t++) {
            int[] tr = sourceTriangles[t];
            for (int i = 0; i < 3; i++) {
                this.triangleEdges[t][i] = edgeIdByPair.get(packEdge(tr[i], tr[(i + 1) % 3]));
            }
        }

        // --- Source face world normals (orientation preserved by det>0). ----
        this.sourceFaceNormal = new double[sourceTriangleCount][3];
        for (int t = 0; t < sourceTriangleCount; t++) {
            int[] tr = sourceTriangles[t];
            double[] a = positions[tr[0]];
            double[] b = positions[tr[1]];
            double[] c = positions[tr[2]];
            double ex = b[0] - a[0], ey = b[1] - a[1], ez = b[2] - a[2];
            double fx = c[0] - a[0], fy = c[1] - a[1], fz = c[2] - a[2];
            double nx3 = ey * fz - ez * fy;
            double ny3 = ez * fx - ex * fz;
            double nz3 = ex * fy - ey * fx;
            double len = Math.sqrt(nx3 * nx3 + ny3 * ny3 + nz3 * nz3);
            if (!(len > 1e-12) || !Double.isFinite(len)) {
                throw new IllegalArgumentException("source triangle " + t + " has zero area");
            }
            sourceFaceNormal[t][0] = nx3 / len;
            sourceFaceNormal[t][1] = ny3 / len;
            sourceFaceNormal[t][2] = nz3 / len;
        }

        // --- Plane frame: unit normal and orthonormal basis e1 x e2 = u. ----
        this.normalX = nx;
        this.normalY = ny;
        this.normalZ = nz;
        this.normalLength = nl;
        this.unitX = nx / nl;
        this.unitY = ny / nl;
        this.unitZ = nz / nl;
        double refX = 0.0, refY = 1.0, refZ = 0.0;
        if (Math.abs(unitY) > 0.9) {
            refX = 1.0;
            refY = 0.0;
            refZ = 0.0;
        }
        // e1 = normalize(ref x u)
        double e1x0 = refY * unitZ - refZ * unitY;
        double e1y0 = refZ * unitX - refX * unitZ;
        double e1z0 = refX * unitY - refY * unitX;
        double e1len = Math.sqrt(e1x0 * e1x0 + e1y0 * e1y0 + e1z0 * e1z0);
        this.e1x = e1x0 / e1len;
        this.e1y = e1y0 / e1len;
        this.e1z = e1z0 / e1len;
        // e2 = u x e1, so e1 x e2 = u.
        this.e2x = unitY * this.e1z - unitZ * this.e1y;
        this.e2y = unitZ * this.e1x - unitX * this.e1z;
        this.e2z = unitX * this.e1y - unitY * this.e1x;

        // --- Vertex heights and sorted source-vertex event order. -----------
        this.height = new double[sourceVertexCount];
        for (int v = 0; v < sourceVertexCount; v++) {
            height[v] = nx * positions[v][0] + ny * positions[v][1] + nz * positions[v][2];
        }
        this.vertexEventOrder = new int[sourceVertexCount];
        for (int v = 0; v < sourceVertexCount; v++) {
            vertexEventOrder[v] = v;
        }
        // Simple insertion sort (inputs are small; keeps event identity clear).
        for (int i = 1; i < sourceVertexCount; i++) {
            int key = vertexEventOrder[i];
            int j = i - 1;
            while (j >= 0 && height[vertexEventOrder[j]] > height[key]) {
                vertexEventOrder[j + 1] = vertexEventOrder[j];
                j--;
            }
            vertexEventOrder[j + 1] = key;
        }

        // --- Per-edge affine 2D motion for the kinetic cap. -----------------
        double[] capQx0 = new double[edgeCount];
        double[] capQy0 = new double[edgeCount];
        double[] capMx = new double[edgeCount];
        double[] capMy = new double[edgeCount];
        for (int e = 0; e < edgeCount; e++) {
            int u = edgeU[e];
            int v = edgeV[e];
            double hu = height[u];
            double hv = height[v];
            double denom = hv - hu;
            if (Math.abs(denom) < HEIGHT_EPS) {
                // Distinct heights are guaranteed for vertices; an edge joins
                // two distinct vertices so this cannot happen for valid input.
                throw new IllegalArgumentException("source edge " + e + " joins equal-height vertices");
            }
            double dx = positions[v][0] - positions[u][0];
            double dy = positions[v][1] - positions[u][1];
            double dz = positions[v][2] - positions[u][2];
            capMx[e] = (dx * e1x + dy * e1y + dz * e1z) / denom;
            capMy[e] = (dx * e2x + dy * e2y + dz * e2z) / denom;
            double pu1 = positions[u][0] * e1x + positions[u][1] * e1y + positions[u][2] * e1z;
            double pu2 = positions[u][0] * e2x + positions[u][1] * e2y + positions[u][2] * e2z;
            capQx0[e] = pu1 - hu * capMx[e];
            capQy0[e] = pu2 - hu * capMy[e];
        }
        this.kineticCap = new KineticCap(edgeCount, capQx0, capQy0, capMx, capMy);

        // --- Output scene graph (Mesh/Geometry identities are permanent). ---
        this.capMaterial = capMaterial;
        this.surfaceMesh = new Mesh();
        this.surfaceGeometry = new Geometry(name + "-surface", surfaceMesh);
        this.surfaceGeometry.setMaterial(source.getMaterial());
        this.capMesh = new Mesh();
        this.capGeometry = new Geometry(name + "-cap", capMesh);
        this.capGeometry.setMaterial(capMaterial);
        attachChild(surfaceGeometry);
        attachChild(capGeometry);

        this.cutPosition = new double[edgeCount][3];
        this.edgeActive = new boolean[edgeCount];
        this.arcA = new int[triangleCount];
        this.arcB = new int[triangleCount];
        this.surfaceForTriangle = new ArrayList<>(triangleCount);
        for (int t = 0; t < triangleCount; t++) {
            this.surfaceForTriangle.add(new ArrayList<>());
            arcA[t] = -1;
            arcB[t] = -1;
        }

        // --- Full initial modeling at the constructor offset. --------------
        UpdateStats initial = new UpdateStats();
        initial.fullBuilds = 1;
        this.lastStats = initial;
        rebuildFull(offset, initial);
        updateGeometricState();
    }

    // ------------------------------------------------------------------
    // Public API.
    // ------------------------------------------------------------------

    /** @return the surface Geometry (clipped source front; source material) */
    public Geometry getSurfaceGeometry() {
        return surfaceGeometry;
    }

    /** @return the cap Geometry (constrained Delaunay cap; cap material) */
    public Geometry getCapGeometry() {
        return capGeometry;
    }

    /** @return the live KineticCap maintained by this node (identity stable) */
    public KineticCap getKineticCap() {
        return kineticCap;
    }

    /** @return counters for the most recent constructor/reset/advance operation */
    public UpdateStats getLastUpdateStats() {
        return lastStats;
    }

    /**
     * Advance the plane forward to {@code offset} expressed in the constructor
     * normal's original units.  Only forward movement is accepted; the node
     * keeps its previous valid state if the argument is invalid.
     *
     * @param offset target raw offset, strictly greater than the current one
     *               (equal offsets are a no-op)
     * @throws IllegalArgumentException if offset is non-finite or goes backward
     */
    public void advanceTo(double offset) {
        if (!Double.isFinite(offset)) {
            throw new IllegalArgumentException("advanceTo offset must be finite: " + offset);
        }
        if (offset < currentOffset) {
            throw new IllegalArgumentException(
                    "advanceTo only moves forward: target " + offset + " < current " + currentOffset);
        }
        UpdateStats stats = new UpdateStats();
        lastStats = stats;
        if (offset == currentOffset) {
            return;
        }

        double clock = currentOffset;
        int eventCursor = firstEventAtOrAbove(clock);
        double tolerance = 1e-10 * Math.max(1.0, Math.abs(offset));
        int dispatchGuard = 0;

        while (clock < offset) {
            // Safety net for pathological near-degenerate event clusters; the
            // final CDT repair at the requested offset always settles output.
            if (++dispatchGuard > 2_000_000) {
                clock = offset;
                break;
            }
            double nextVertex = eventCursor < vertexCount
                    ? height[vertexEventOrder[eventCursor]] : Double.POSITIVE_INFINITY;
            KineticCap.CertEvent cert = kineticCap.nextCertificate(clock, offset);
            double certOffset = cert != null ? cert.offset : Double.POSITIVE_INFINITY;

            // Vertex events take priority at near-ties; the local domain patch
            // settles certificates lying inside its safe build interval.
            if (nextVertex <= certOffset + tolerance && nextVertex <= offset + tolerance) {
                if (nextVertex >= offset - tolerance) {
                    clock = offset;
                    break;
                }
                clock = nextVertex;
                updateCutPositions(clock);
                kineticCap.moveTo(clock);

                int v = vertexEventOrder[eventCursor++];
                stats.sourceVertexEvents++;
                double nextHeight = eventCursor < vertexCount
                        ? height[vertexEventOrder[eventCursor]] : offset;
                double stop = Math.min(nextHeight, offset);
                double buildOffset = height[v] + (stop - height[v]) * 0.5;
                if (!(buildOffset > height[v]) || buildOffset >= offset) {
                    buildOffset = Math.min(offset,
                            height[v] + 1e-6 * Math.max(1.0, Math.abs(height[v])));
                }
                processVertexEvent(v, buildOffset, stats);
                clock = buildOffset;
            } else if (cert != null && certOffset < offset - tolerance) {
                clock = certOffset;
                updateCutPositions(clock);
                kineticCap.moveTo(clock);
                stats.certificateEvents++;
                stats.edgeFlips += kineticCap.processCertEvent(cert);
            } else {
                clock = offset;
                break;
            }
        }

        // Settle at the requested offset and publish the closed mesh.
        currentOffset = offset;
        updateCutPositions(offset);
        kineticCap.moveTo(offset);
        stats.edgeFlips += kineticCap.repairDelaunay();
        kineticCap.setCurrentOffset(offset / normalLength);
        publishMeshes();
        updateGeometricState();
    }

    /**
     * Rebuild the complete cut at {@code offset}, allowing movement in either
     * direction.  This is the only supported way to re-establish the start
     * point after a sweep.  Mesh, Geometry and KineticCap identities are
     * retained; counters for this operation report one full cap build and a
     * full source classification.
     *
     * @param offset new starting raw offset (must be finite and avoid source vertices)
     * @throws IllegalArgumentException if offset is non-finite
     */
    public void reset(double offset) {
        if (!Double.isFinite(offset)) {
            throw new IllegalArgumentException("reset offset must be finite: " + offset);
        }
        UpdateStats stats = new UpdateStats();
        stats.fullBuilds = 1;
        lastStats = stats;
        rebuildFull(offset, stats);
        updateGeometricState();
    }

    // ------------------------------------------------------------------
    // Full modeling (constructor / reset).
    // ------------------------------------------------------------------

    private void rebuildFull(double offset, UpdateStats stats) {
        this.currentOffset = offset;
        for (int e = 0; e < edgeCount; e++) {
            edgeActive[e] = isEdgeActive(e, offset);
        }
        updateCutPositions(offset);

        for (int t = 0; t < triangleCount; t++) {
            stats.sourceTriangleTests++;
            classifyTriangleArcs(t);
            List<SurfaceTri> clipped = clipSourceTriangle(t, offset);
            surfaceForTriangle.set(t, clipped);
        }
        List<int[]> loops = walkContourLoops();
        KineticCap.BuildResult build = kineticCap.fullBuild(loops, offset);
        stats.edgeFlips += build.delaunayFlips;
        kineticCap.setCurrentOffset(offset / normalLength);
        publishMeshes();
    }

    private int firstEventAtOrAbove(double clock) {
        int cursor = 0;
        while (cursor < vertexCount && height[vertexEventOrder[cursor]] <= clock + HEIGHT_EPS) {
            cursor++;
        }
        return cursor;
    }

    private boolean isEdgeActive(int e, double offset) {
        double hu = height[edgeU[e]];
        double hv = height[edgeV[e]];
        double lo = Math.min(hu, hv);
        double hi = Math.max(hu, hv);
        return lo < offset && offset < hi;
    }

    /** Recompute the two contour arc edge ids of one source triangle from current flags. */
    private void classifyTriangleArcs(int t) {
        arcA[t] = -1;
        arcB[t] = -1;
        int found = 0;
        for (int i = 0; i < 3; i++) {
            int e = triangleEdges[t][i];
            if (edgeActive[e]) {
                if (found == 0) {
                    arcA[t] = e;
                } else {
                    arcB[t] = e;
                }
                found++;
            }
        }
        if (found != 0 && found != 2) {
            throw new IllegalStateException(
                    "source triangle " + t + " has " + found + " crossing edges at offset " + currentOffset);
        }
    }

    /** Move every active cut point to the given raw offset along its source edge. */
    private void updateCutPositions(double offset) {
        for (int e = 0; e < edgeCount; e++) {
            if (!edgeActive[e]) {
                continue;
            }
            int u = edgeU[e];
            int v = edgeV[e];
            double hu = height[u];
            double hv = height[v];
            double denom = hv - hu;
            double t = (offset - hu) / denom;
            double[] pu = positions[u];
            double[] pv = positions[v];
            double[] p = cutPosition[e];
            p[0] = pu[0] + t * (pv[0] - pu[0]);
            p[1] = pu[1] + t * (pv[1] - pu[1]);
            p[2] = pu[2] + t * (pv[2] - pu[2]);
        }
    }

    // ------------------------------------------------------------------
    // Local source-vertex event handling (star neighborhood only).
    // ------------------------------------------------------------------

    private void processVertexEvent(int v, double buildOffset, UpdateStats stats) {
        Set<Integer> starTriangles = new HashSet<>();
        for (int e : vertexEdges.get(v)) {
            starTriangles.add(edgeTriangles[e][0]);
            starTriangles.add(edgeTriangles[e][1]);
        }

        Set<Long> oldStarPairs = new HashSet<>();
        for (int t : starTriangles) {
            if (arcA[t] >= 0) {
                oldStarPairs.add(KineticCap.pack(arcA[t], arcB[t]));
            }
        }

        // Transition the incident edges to the post-event (offset > Hv) state.
        for (int e : vertexEdges.get(v)) {
            int w = edgeU[e] == v ? edgeV[e] : edgeU[e];
            edgeActive[e] = height[w] > height[v];
        }

        Set<Long> newStarPairs = new HashSet<>();
        for (int t : starTriangles) {
            stats.sourceTriangleTests++;
            classifyTriangleArcs(t);
            if (arcA[t] >= 0) {
                newStarPairs.add(KineticCap.pack(arcA[t], arcB[t]));
            }
            // Rebuild only this star triangle's clipped surface pieces.
            surfaceForTriangle.set(t, clipSourceTriangle(t, buildOffset));
        }

        updateCutPositions(buildOffset);
        List<int[]> newLoops = walkContourLoops();

        Set<Long> changedPairs = new HashSet<>(oldStarPairs);
        changedPairs.addAll(newStarPairs);

        int capFlips = kineticCap.applyVertexChange(newLoops, changedPairs, newStarPairs, buildOffset);
        stats.edgeFlips += capFlips;
    }

    /** Walk the maintained contour arc adjacency into ordered edge-id cycles. */
    private List<int[]> walkContourLoops() {
        HashMap<Integer, ArrayList<Integer>> adjacency = new HashMap<>();
        for (int t = 0; t < triangleCount; t++) {
            if (arcA[t] < 0) {
                continue;
            }
            int a = arcA[t];
            int b = arcB[t];
            adjacency.computeIfAbsent(a, k -> new ArrayList<>()).add(b);
            adjacency.computeIfAbsent(b, k -> new ArrayList<>()).add(a);
        }
        List<int[]> loops = new ArrayList<>();
        boolean[] seenEdge = new boolean[edgeCount];
        for (int start = 0; start < edgeCount; start++) {
            if (!edgeActive[start] || seenEdge[start]) {
                continue;
            }
            ArrayList<Integer> cycle = new ArrayList<>();
            int current = start;
            int previous = -1;
            while (true) {
                cycle.add(current);
                seenEdge[current] = true;
                ArrayList<Integer> neighbors = adjacency.get(current);
                int next = -1;
                if (neighbors != null) {
                    for (int nb : neighbors) {
                        if (nb != previous) {
                            next = nb;
                            break;
                        }
                    }
                }
                if (next < 0) {
                    break;
                }
                previous = current;
                current = next;
                if (current == start) {
                    break;
                }
                if (cycle.size() > edgeCount + 2) {
                    throw new IllegalStateException("contour cycle walk did not close");
                }
            }
            int[] cycleArray = new int[cycle.size()];
            for (int i = 0; i < cycle.size(); i++) {
                cycleArray[i] = cycle.get(i);
            }
            loops.add(cycleArray);
        }
        return loops;
    }

    // ------------------------------------------------------------------
    // Surface clipping (Sutherland-Hodgman over one source triangle).
    // ------------------------------------------------------------------

    /**
     * Clip source triangle {@code t} against {@code height(v) <= offset} and
     * fan-triangulate the resulting convex polygon while preserving winding.
     */
    private List<SurfaceTri> clipSourceTriangle(int t, double offset) {
        int[] tr = sourceTriangles[t];
        Ref[] boundary = {Ref.source(tr[0]), Ref.source(tr[1]), Ref.source(tr[2])};
        List<Ref> polygon = new ArrayList<>(4);
        for (int i = 0; i < 3; i++) {
            Ref a = boundary[i];
            Ref b = boundary[(i + 1) % 3];
            boolean aInside = height[a.id] <= offset;
            boolean bInside = height[b.id] <= offset;
            if (bInside) {
                if (!aInside) {
                    polygon.add(intersectionRef(a, b, offset));
                }
                polygon.add(b);
            } else if (aInside) {
                polygon.add(intersectionRef(a, b, offset));
            }
        }
        List<SurfaceTri> pieces = new ArrayList<>(2);
        if (polygon.size() >= 3) {
            for (int i = 1; i + 1 < polygon.size(); i++) {
                pieces.add(new SurfaceTri(polygon.get(0), polygon.get(i), polygon.get(i + 1)));
            }
        }
        return pieces;
    }

    private Ref intersectionRef(Ref a, Ref b, double offset) {
        // Both refs are source vertices here (clipping starts from the triangle).
        int va = a.id;
        int vb = b.id;
        long key = packEdge(va, vb);
        Integer eid = edgeIdByPair.get(key);
        if (eid == null) {
            throw new IllegalStateException("clipping edge is not a source edge");
        }
        return Ref.cut(eid);
    }

    // ------------------------------------------------------------------
    // Scene mesh publication (Mesh/Geometry identities never change).
    // ------------------------------------------------------------------

    private void publishMeshes() {
        publishSurfaceMesh();
        publishCapMesh();
        // Invalidate stale collision trees and refresh world bounds.
        surfaceMesh.clearCollisionData();
        capMesh.clearCollisionData();
        surfaceGeometry.updateModelBound();
        capGeometry.updateModelBound();
        updateGeometricState();
    }

    private void publishSurfaceMesh() {
        int cornerCount = 0;
        for (List<SurfaceTri> pieces : surfaceForTriangle) {
            cornerCount += pieces.size() * 3;
        }
        float[] posArray = new float[Math.max(3, cornerCount * 3)];
        float[] normalArray = new float[Math.max(3, cornerCount * 3)];
        int[] indexArray = new int[cornerCount];
        int corner = 0;
        for (int t = 0; t < triangleCount; t++) {
            double[] n = sourceFaceNormal[t];
            for (SurfaceTri tri : surfaceForTriangle.get(t)) {
                for (int k = 0; k < 3; k++) {
                    Ref ref = tri.corner[k];
                    double[] p = ref.cut ? cutPosition[ref.id] : positions[ref.id];
                    int base = corner * 3;
                    posArray[base] = (float) p[0];
                    posArray[base + 1] = (float) p[1];
                    posArray[base + 2] = (float) p[2];
                    normalArray[base] = (float) n[0];
                    normalArray[base + 1] = (float) n[1];
                    normalArray[base + 2] = (float) n[2];
                    indexArray[corner] = corner;
                    corner++;
                }
            }
        }
        if (cornerCount == 0) {
            // Keep a valid (empty-index) mesh with a harmless origin vertex so
            // bound/collision paths stay well defined.
            posArray[0] = 0f;
            posArray[1] = 0f;
            posArray[2] = 0f;
            normalArray[0] = (float) unitX;
            normalArray[1] = (float) unitY;
            normalArray[2] = (float) unitZ;
        }
        surfaceMesh.setBuffer(VertexBuffer.Type.Position, 3, posArray);
        surfaceMesh.setBuffer(VertexBuffer.Type.Normal, 3, normalArray);
        surfaceMesh.setBuffer(VertexBuffer.Type.Index, 3, indexArray);
    }

    private void publishCapMesh() {
        ArrayList<int[]> capTriangles = kineticCap.triangles();
        HashMap<Integer, Integer> slotOfEdge = new HashMap<>();
        int[] indexArray = new int[capTriangles.size() * 3];
        int slotCount = 0;
        for (int ti = 0; ti < capTriangles.size(); ti++) {
            int[] tri = capTriangles.get(ti);
            for (int k = 0; k < 3; k++) {
                int edgeId = tri[k];
                Integer slot = slotOfEdge.get(edgeId);
                if (slot == null) {
                    slot = slotCount++;
                    slotOfEdge.put(edgeId, slot);
                }
                indexArray[ti * 3 + k] = slot;
            }
        }
        float[] posArray = new float[Math.max(3, slotCount * 3)];
        float[] normalArray = new float[Math.max(3, slotCount * 3)];
        for (HashMap.Entry<Integer, Integer> entry : slotOfEdge.entrySet()) {
            int edgeId = entry.getKey();
            int slot = entry.getValue();
            double[] p = cutPosition[edgeId];
            int base = slot * 3;
            if (p != null) {
                posArray[base] = (float) p[0];
                posArray[base + 1] = (float) p[1];
                posArray[base + 2] = (float) p[2];
            }
            normalArray[base] = (float) unitX;
            normalArray[base + 1] = (float) unitY;
            normalArray[base + 2] = (float) unitZ;
        }
        if (slotCount == 0) {
            posArray[0] = 0f;
            posArray[1] = 0f;
            posArray[2] = 0f;
            normalArray[0] = (float) unitX;
            normalArray[1] = (float) unitY;
            normalArray[2] = (float) unitZ;
        }
        capMesh.setBuffer(VertexBuffer.Type.Position, 3, posArray);
        capMesh.setBuffer(VertexBuffer.Type.Normal, 3, normalArray);
        capMesh.setBuffer(VertexBuffer.Type.Index, 3, indexArray);
    }

    // ------------------------------------------------------------------
    // Small helpers.
    // ------------------------------------------------------------------

    static long packEdge(int a, int b) {
        return KineticCap.pack(a, b);
    }
}
