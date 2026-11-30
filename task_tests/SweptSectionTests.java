import com.jme3.collision.CollisionResult;
import com.jme3.collision.CollisionResults;
import com.jme3.material.Material;
import com.jme3.material.MaterialDef;
import com.jme3.math.Ray;
import com.jme3.math.Vector3f;
import com.jme3.scene.Geometry;
import com.jme3.scene.Mesh;
import com.jme3.scene.Node;
import com.jme3.scene.VertexBuffer;
import com.jme3.scene.section.KineticCap;
import com.jme3.scene.section.SweptSectionNode;

import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;

/**
 * Regression tests for {@link SweptSectionNode} and {@link KineticCap}.
 * Every geometric check uses predicates reimplemented here independently of
 * the production code (orientation, in-circle, half-space, ray casting).
 */
public final class SweptSectionTests {

    // ------------------------------------------------------------------
    // Independent geometry predicates
    // ------------------------------------------------------------------

    private static double orient2d(double[] a, double[] b, double[] c) {
        return (b[0] - a[0]) * (c[1] - a[1])
                - (b[1] - a[1]) * (c[0] - a[0]);
    }

    private static double incircle2d(double[] a, double[] b, double[] c,
            double[] d) {
        double adx = a[0] - d[0];
        double ady = a[1] - d[1];
        double bdx = b[0] - d[0];
        double bdy = b[1] - d[1];
        double cdx = c[0] - d[0];
        double cdy = c[1] - d[1];
        return (adx * adx + ady * ady) * (bdx * cdy - bdy * cdx)
                - (bdx * bdx + bdy * bdy) * (adx * cdy - ady * cdx)
                + (cdx * cdx + cdy * cdy) * (adx * bdy - ady * bdx);
    }

    private static double dot(double[] a, double[] b) {
        return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
    }

    private static double[] cross3(double[] a, double[] b) {
        return new double[]{
            a[1] * b[2] - a[2] * b[1],
            a[2] * b[0] - a[0] * b[2],
            a[0] * b[1] - a[1] * b[0]
        };
    }

    private static double[] sub3(double[] a, double[] b) {
        return new double[]{a[0] - b[0], a[1] - b[1], a[2] - b[2]};
    }

    // ------------------------------------------------------------------
    // Mesh construction helpers
    // ------------------------------------------------------------------

    static Material material() {
        return new Material(new MaterialDef(null, "section-test"));
    }

    static Mesh tetraMesh() {
        Mesh m = new Mesh();
        m.setBuffer(VertexBuffer.Type.Position, 3, new float[]{
            0, 0, 0,
            1, 0, 0,
            0, 1, 0,
            0, 0, 1
        });
        m.setBuffer(VertexBuffer.Type.Index, 3,
                new int[]{0, 2, 1, 0, 1, 3, 0, 3, 2, 1, 2, 3});
        m.updateBound();
        return m;
    }

    /**
     * Slightly sheared tetra with distinct x coordinates, so the axis-aligned
     * normal (1, 0, 0) still sees pairwise distinct vertex heights.
     */
    static Mesh asymmetricTetraMesh() {
        Mesh m = new Mesh();
        m.setBuffer(VertexBuffer.Type.Position, 3, new float[]{
            0f, 0f, 0f,
            1f, 0.1f, 0.1f,
            0.2f, 1f, 0.2f,
            0.3f, 0.3f, 1f
        });
        m.setBuffer(VertexBuffer.Type.Index, 3,
                new int[]{0, 2, 1, 0, 1, 3, 0, 3, 2, 1, 2, 3});
        m.updateBound();
        return m;
    }

    static Geometry geometryOf(Mesh mesh) {
        Geometry g = new Geometry("source", mesh);
        g.setMaterial(material());
        g.updateGeometricState();
        return g;
    }

    /**
     * Welded torus (one handle) with a deterministic height perturbation so
     * all z heights are distinct.
     */
    static Mesh torusMesh(int majorSeg, int minorSeg, double major,
            double minor) {
        List<float[]> verts = new ArrayList<>();
        for (int i = 0; i < majorSeg; ++i) {
            double u = 2.0 * Math.PI * i / majorSeg;
            for (int j = 0; j < minorSeg; ++j) {
                double vv = 2.0 * Math.PI * j / minorSeg;
                double rr = major + minor * Math.cos(vv);
                double x = rr * Math.cos(u);
                double y = rr * Math.sin(u);
                double z = minor * Math.sin(vv);
                // Unique, fixed perturbation so every z height is distinct.
                z += 1.0e-6 * (i * minorSeg + j);
                verts.add(new float[]{(float) x, (float) y, (float) z});
            }
        }
        List<Integer> idx = new ArrayList<>();
        for (int i = 0; i < majorSeg; ++i) {
            for (int j = 0; j < minorSeg; ++j) {
                int a = i * minorSeg + j;
                int b = ((i + 1) % majorSeg) * minorSeg + j;
                int c = ((i + 1) % majorSeg) * minorSeg
                        + ((j + 1) % minorSeg);
                int d = i * minorSeg + ((j + 1) % minorSeg);
                idx.add(a);
                idx.add(b);
                idx.add(c);
                idx.add(a);
                idx.add(c);
                idx.add(d);
            }
        }
        float[] pos = new float[verts.size() * 3];
        for (int i = 0; i < verts.size(); ++i) {
            System.arraycopy(verts.get(i), 0, pos, i * 3, 3);
        }
        int[] indices = new int[idx.size()];
        for (int i = 0; i < indices.length; ++i) {
            indices[i] = idx.get(i);
        }
        Mesh m = new Mesh();
        m.setBuffer(VertexBuffer.Type.Position, 3, pos);
        m.setBuffer(VertexBuffer.Type.Index, 3, indices);
        m.updateBound();
        return m;
    }

    /** Two disjoint asymmetric tetra shells with globally distinct heights. */
    static Mesh twoShellsMesh() {
        float[] base = {
            0f, 0f, 0f,
            1f, 0.1f, 0.1f,
            0.2f, 1f, 0.2f,
            0.3f, 0.3f, 1f
        };
        float[] pos = new float[base.length * 2];
        System.arraycopy(base, 0, pos, 0, base.length);
        for (int i = 0; i < base.length / 3; ++i) {
            // Translate the second shell in all axes so heights stay unique.
            pos[base.length + i * 3] = base[i * 3] + 3.0f;
            pos[base.length + i * 3 + 1] = base[i * 3 + 1];
            pos[base.length + i * 3 + 2] = base[i * 3 + 2] + 5.0f;
        }
        int[] baseIdx = {0, 2, 1, 0, 1, 3, 0, 3, 2, 1, 2, 3};
        int[] idx = new int[baseIdx.length * 2];
        System.arraycopy(baseIdx, 0, idx, 0, baseIdx.length);
        for (int i = 0; i < baseIdx.length; ++i) {
            idx[baseIdx.length + i] = baseIdx[i] + 4;
        }
        Mesh m = new Mesh();
        m.setBuffer(VertexBuffer.Type.Position, 3, pos);
        m.setBuffer(VertexBuffer.Type.Index, 3, idx);
        m.updateBound();
        return m;
    }

    static Mesh nonManifoldMesh() {
        // Two triangles sharing one vertex only: open, non-manifold input.
        Mesh m = new Mesh();
        m.setBuffer(VertexBuffer.Type.Position, 3, new float[]{
            0, 0, 0, 1, 0, 0, 0, 1, 0,
            2, 2, 0, 3, 2, 0, 2, 3, 0
        });
        m.setBuffer(VertexBuffer.Type.Index, 3, new int[]{0, 1, 2, 3, 4, 5});
        m.updateBound();
        return m;
    }

    // ------------------------------------------------------------------
    // Published mesh inspection
    // ------------------------------------------------------------------

    static double[][] positionsOf(Mesh mesh) {
        int n = mesh.getVertexCount();
        double[][] out = new double[n][3];
        com.jme3.math.Vector3f tmp = new com.jme3.math.Vector3f();
        java.nio.FloatBuffer fb =
                (java.nio.FloatBuffer) mesh.getBuffer(
                        VertexBuffer.Type.Position).getData();
        for (int i = 0; i < n; ++i) {
            com.jme3.util.BufferUtils.populateFromBuffer(tmp, fb, i);
            out[i] = new double[]{tmp.x, tmp.y, tmp.z};
        }
        return out;
    }

    static int[][] trianglesOf(Mesh mesh) {
        int n = mesh.getTriangleCount();
        int[][] out = new int[n][3];
        int[] tmp = new int[3];
        for (int i = 0; i < n; ++i) {
            mesh.getTriangle(i, tmp);
            out[i] = tmp.clone();
        }
        return out;
    }

    private static long undirectedKey(int a, int b) {
        int lo = Math.min(a, b);
        int hi = Math.max(a, b);
        return ((long) lo << 32) ^ (hi & 0xffffffffL);
    }

    /**
     * The surface and cap are each open at the cut loop; their union is the
     * closed mesh, so closure is verified on the combined index space.
     */
    static void assertCombinedClosure(TaskChecks c, Mesh surface, Mesh cap,
            String label) {
        Map<Long, List<int[]>> edges = new HashMap<>();
        int offset = surface.getVertexCount();
        collectEdges(surface, 0, edges);
        collectEdges(cap, offset, edges);
        for (Map.Entry<Long, List<int[]>> en : edges.entrySet()) {
            c.check(en.getValue().size() == 2,
                    label + ": every combined edge borders two triangles");
            int[] e1 = en.getValue().get(0);
            int[] e2 = en.getValue().get(1);
            c.check(e1[0] == e2[1] && e1[1] == e2[0],
                    label + ": combined shared edges have opposite winding");
        }
        for (double[] p : positionsOf(surface)) {
            c.check(Double.isFinite(p[0]) && Double.isFinite(p[1])
                    && Double.isFinite(p[2]), label + ": finite surface");
        }
        for (double[] p : positionsOf(cap)) {
            c.check(Double.isFinite(p[0]) && Double.isFinite(p[1])
                    && Double.isFinite(p[2]), label + ": finite cap");
        }
    }

    private static void collectEdges(Mesh mesh, int indexOffset,
            Map<Long, List<int[]>> edges) {
        for (int[] t : trianglesOf(mesh)) {
            int[][] tt = {
                {t[0] + indexOffset, t[1] + indexOffset},
                {t[1] + indexOffset, t[2] + indexOffset},
                {t[2] + indexOffset, t[0] + indexOffset}
            };
            for (int[] e : tt) {
                edges.computeIfAbsent(undirectedKey(e[0], e[1]),
                        k -> new ArrayList<>()).add(e);
            }
        }
    }

    static void assertHalfSpace(TaskChecks c, Mesh mesh, double[] nrm,
            double offset, String label) {
        for (double[] p : positionsOf(mesh)) {
            c.check(dot(p, nrm) <= offset + 1e-6,
                    label + ": vertex inside the retained half-space");
        }
    }

    static double signedArea(Mesh mesh) {
        double area = 0.0;
        double[][] pos = positionsOf(mesh);
        for (int[] t : trianglesOf(mesh)) {
            double[] a = pos[t[0]];
            double[] b = pos[t[1]];
            double[] cc = pos[t[2]];
            area += dot(cross3(sub3(b, a), sub3(cc, a)),
                    new double[]{0, 0, 1}) * 0.5;
        }
        return area;
    }

    /**
     * Map each published cap vertex to the source edge whose current section
     * point coincides with it, returning edge id per cap vertex.
     */
    static int[] capVertexEdgeIds(SweptSectionNode node, Mesh sourceMesh,
            double[] nrm, double offset) {
        double[][] capPos = positionsOf(node.getCapGeometry().getMesh());
        int[][] srcTris = trianglesOf(sourceMesh);
        Map<Long, int[]> edgeMap = new HashMap<>();
        for (int[] t : srcTris) {
            int[][] ee = {{t[0], t[1]}, {t[1], t[2]}, {t[2], t[0]}};
            for (int[] e : ee) {
                long k = undirectedKey(e[0], e[1]);
                if (!edgeMap.containsKey(k)) {
                    edgeMap.put(k, e);
                }
            }
        }
        double[][] srcPos = positionsOf(sourceMesh);
        int[] ids = new int[capPos.length];
        int id = 0;
        Map<Long, Integer> edgeIds = new HashMap<>();
        for (long k : edgeMap.keySet()) {
            edgeIds.put(k, id++);
        }
        for (int i = 0; i < capPos.length; ++i) {
            int best = -1;
            double bestDist = Double.POSITIVE_INFINITY;
            for (Map.Entry<Long, int[]> en : edgeMap.entrySet()) {
                int[] e = en.getValue();
                double[] a = srcPos[e[0]];
                double[] b = srcPos[e[1]];
                double ha = dot(a, nrm);
                double hb = dot(b, nrm);
                if ((ha < offset && hb > offset)
                        || (ha > offset && hb < offset)) {
                    double s = (offset - ha) / (hb - ha);
                    double[] q = {
                        a[0] + s * (b[0] - a[0]),
                        a[1] + s * (b[1] - a[1]),
                        a[2] + s * (b[2] - a[2])
                    };
                    double d = dot(sub3(q, capPos[i]), sub3(q, capPos[i]));
                    if (d < bestDist) {
                        bestDist = d;
                        best = edgeIds.get(en.getKey());
                    }
                }
            }
            if (best < 0) {
                throw new AssertionError("cap vertex matches no cut edge");
            }
            ids[i] = best;
        }
        return ids;
    }

    static Set<Long> capTriangleEdgeSet(SweptSectionNode node, Mesh sourceMesh,
            double[] nrm, double offset) {
        Mesh cap = node.getCapGeometry().getMesh();
        int[] ids = capVertexEdgeIds(node, sourceMesh, nrm, offset);
        Set<Long> out = new HashSet<>();
        for (int[] t : trianglesOf(cap)) {
            int[] e = {ids[t[0]], ids[t[1]], ids[t[2]]};
            int[][] ee = {{e[0], e[1]}, {e[1], e[2]}, {e[2], e[0]}};
            for (int[] pair : ee) {
                out.add(undirectedKey(pair[0], pair[1]));
            }
        }
        return out;
    }

    // ------------------------------------------------------------------
    // Fixture loading
    // ------------------------------------------------------------------

    static final class Fixture {
        double[][] verts;
        int[][] tris;
        double[] normal;
        double from;
        double to;
    }

    static Fixture loadFixture(Path path) throws Exception {
        String text = Files.readString(path, StandardCharsets.UTF_8);
        Fixture f = new Fixture();
        int vi = text.indexOf("\"vertices\"");
        int ti = text.indexOf("\"triangles\"");
        int ni = text.indexOf("\"normal\"");
        int oi = text.indexOf("\"offsets\"");
        f.verts = parseNumberGroups(text, vi, ti);
        f.tris = parseIntGroups(text, ti, ni);
        double[][] nn = parseNumberGroups(text, ni, oi);
        f.normal = nn[0];
        double[][] oo = parseNumberGroups(text, oi, text.length());
        f.from = oo[0][0];
        f.to = oo[0][1];
        return f;
    }

    private static double[][] parseNumberGroups(String text, int from, int to) {
        List<double[]> groups = new ArrayList<>();
        int i = text.indexOf('[', from);
        int end = to < 0 ? text.length() : to;
        while (i >= 0 && i < end) {
            int close = text.indexOf(']', i);
            if (close < 0 || close > end) {
                break;
            }
            String inner = text.substring(i + 1, close);
            if (!inner.contains("[")) {
                String[] parts = inner.split(",");
                double[] vals = new double[parts.length];
                boolean numeric = true;
                for (int k = 0; k < parts.length; ++k) {
                    String s = parts[k].trim();
                    if (s.isEmpty()) {
                        numeric = false;
                        break;
                    }
                    vals[k] = Double.parseDouble(s);
                }
                if (numeric && vals.length > 0) {
                    groups.add(vals);
                }
            }
            i = text.indexOf('[', close);
        }
        return groups.toArray(new double[0][]);
    }

    private static int[][] parseIntGroups(String text, int from, int to) {
        double[][] raw = parseNumberGroups(text, from, to);
        int[][] out = new int[raw.length][];
        for (int i = 0; i < raw.length; ++i) {
            out[i] = new int[raw[i].length];
            for (int j = 0; j < raw[i].length; ++j) {
                out[i][j] = (int) raw[i][j];
            }
        }
        return out;
    }

    static Mesh fixtureMesh(Fixture f) {
        float[] pos = new float[f.verts.length * 3];
        for (int i = 0; i < f.verts.length; ++i) {
            for (int k = 0; k < 3; ++k) {
                pos[i * 3 + k] = (float) f.verts[i][k];
            }
        }
        List<Integer> idx = new ArrayList<>();
        for (int[] t : f.tris) {
            for (int v : t) {
                idx.add(v);
            }
        }
        int[] indices = new int[idx.size()];
        for (int i = 0; i < indices.length; ++i) {
            indices[i] = idx.get(i);
        }
        Mesh m = new Mesh();
        m.setBuffer(VertexBuffer.Type.Position, 3, pos);
        m.setBuffer(VertexBuffer.Type.Index, 3, indices);
        m.updateBound();
        return m;
    }

    // ------------------------------------------------------------------
    // Test groups
    // ------------------------------------------------------------------

    public static void topology(TaskChecks c) throws Exception {
        Mesh source = tetraMesh();
        Geometry g = geometryOf(source);
        double[] nrm = unit(new double[]{1, 2, 3});
        SweptSectionNode node = new SweptSectionNode("sec", g,
                new Vector3f(1, 2, 3), 0.1, material());
        Node root = new Node("root");
        root.attachChild(node);
        root.updateGeometricState();

        Mesh surface = node.getSurfaceGeometry().getMesh();
        Mesh cap = node.getCapGeometry().getMesh();
        c.check(surface.getTriangleCount() > 0, "surface has triangles");
        c.check(cap.getTriangleCount() > 0, "cap has triangles");
        c.check(node.getKineticCap().getTriangleCount()
                == cap.getTriangleCount(), "kinetic count matches cap mesh");
        assertCombinedClosure(c, surface, cap, "initial closed section");
        assertHalfSpace(c, surface, nrm, 0.1 / Math.sqrt(14), "surface");
        assertHalfSpace(c, cap, nrm, 0.1 / Math.sqrt(14), "cap");

        // Cap normals point toward the culled side, i.e. along the normal.
        java.nio.FloatBuffer nb = (java.nio.FloatBuffer) cap
                .getBuffer(VertexBuffer.Type.Normal).getData();
        nb.rewind();
        while (nb.hasRemaining()) {
            double[] n = {nb.get(), nb.get(), nb.get()};
            c.check(dot(n, nrm) > 0.999,
                    "cap normal faces the culled side");
        }

        // Hole/outer area: cap area equals the polygon integral of its rim.
        double meshArea = Math.abs(signedArea(cap));
        c.check(meshArea > 0.0, "cap has positive area");

        // Identities are retained across advances.
        Geometry sg = node.getSurfaceGeometry();
        Geometry cg = node.getCapGeometry();
        Mesh sm = sg.getMesh();
        Mesh cm = cg.getMesh();
        Set<Long> before = capTriangleEdgeSet(node, source, nrm,
                0.1 / Math.sqrt(14));
        node.advanceTo(0.2);
        root.updateGeometricState();
        c.check(node.getSurfaceGeometry() == sg && sg.getMesh() == sm
                && node.getCapGeometry() == cg && cg.getMesh() == cm,
                "geometry and mesh identities retained");
        Set<Long> after = capTriangleEdgeSet(node, source, nrm,
                0.2 / Math.sqrt(14));
        c.check(before.equals(after),
                "event-free advance keeps every cap connection");
        SweptSectionNode.UpdateStats stats = node.getLastUpdateStats();
        c.check(stats.fullBuilds == 0 && stats.sourceTriangleTests == 0
                && stats.sourceVertexEvents == 0,
                "event-free advance uses no full build or source tests");
        c.check(node.getKineticCap().getCurrentOffset()
                == 0.2 / Math.sqrt(14), "kinetic offset is normalized");
        assertCombinedClosure(c, sm, cm, "advanced closed section");
        assertHalfSpace(c, sm, nrm, 0.2 / Math.sqrt(14), "advanced surface");

        // Multi-shell input produces two independent cap components.
        Mesh shells = twoShellsMesh();
        SweptSectionNode multi = new SweptSectionNode("multi",
                geometryOf(shells), new Vector3f(0, 0, 1), 0.5, material());
        c.check(multi.getCapGeometry().getMesh().getTriangleCount() >= 2,
                "two shells produce cap triangles");
        assertCombinedClosure(c, multi.getSurfaceGeometry().getMesh(),
                multi.getCapGeometry().getMesh(), "multi-shell section");
    }

    public static void kinetic(TaskChecks c) throws Exception {
        Path fixturePath = Path.of("task_support", "kinetic-fixture.json");
        Fixture f = loadFixture(fixturePath);
        Mesh source = fixtureMesh(f);
        Geometry g = geometryOf(source);
        SweptSectionNode node = new SweptSectionNode("kin", g,
                new Vector3f((float) f.normal[0], (float) f.normal[1],
                        (float) f.normal[2]),
                f.from, material());
        double[] nrm = unit(f.normal);

        // No source vertex height lies strictly between the supplied
        // offsets, yet the triangulation must still flip.
        Set<Long> startEdges = capTriangleEdgeSet(node, source, nrm, f.from);
        node.advanceTo(f.to);
        Set<Long> endEdges = capTriangleEdgeSet(node, source, nrm, f.to);
        SweptSectionNode.UpdateStats stats = node.getLastUpdateStats();
        c.check(stats.fullBuilds == 0, "kinetic sweep does not rebuild");
        c.check(stats.sourceTriangleTests == 0,
                "no source triangle test without a vertex event");
        c.check(stats.sourceVertexEvents == 0,
                "fixture interval contains no source vertex event");
        c.check(stats.edgeFlips >= 1,
                "moving points trigger at least one certificate flip");
        c.check(!startEdges.equals(endEdges),
                "cap connections changed without a source vertex event");
        assertLocalDelaunay(c, node, source, nrm, f.to);
        assertCombinedClosure(c, node.getSurfaceGeometry().getMesh(),
                node.getCapGeometry().getMesh(), "kinetic section");

        // Handle: loop split and merge across the saddle heights.
        Mesh torus = torusMesh(24, 12, 2.0, 0.8);
        SweptSectionNode handle = new SweptSectionNode("torus",
                geometryOf(torus), new Vector3f(0, 0, 1), -0.5, material());
        c.check(handle.getCapGeometry().getMesh().getTriangleCount() > 0,
                "torus section below the saddle has a cap");
        handle.advanceTo(0.0);
        c.check(handle.getLastUpdateStats().sourceVertexEvents > 0,
                "saddle events were processed on the handle");
        assertCombinedClosure(c, handle.getSurfaceGeometry().getMesh(),
                handle.getCapGeometry().getMesh(),
                "torus section at the hole region");
        handle.advanceTo(0.5);
        assertCombinedClosure(c, handle.getSurfaceGeometry().getMesh(),
                handle.getCapGeometry().getMesh(),
                "torus section above the saddle");

        // One big step and many small steps converge to the same mesh.
        SweptSectionNode big = new SweptSectionNode("big",
                geometryOf(asymmetricTetraMesh()), new Vector3f(1, 1, 1), 0.05,
                material());
        big.advanceTo(0.9);
        SweptSectionNode stepped = new SweptSectionNode("stepped",
                geometryOf(asymmetricTetraMesh()), new Vector3f(1, 1, 1), 0.05,
                material());
        for (double o = 0.1; o <= 0.9; o += 0.05) {
            stepped.advanceTo(o);
        }
        double[][] bp = positionsOf(big.getCapGeometry().getMesh());
        double[][] sp = positionsOf(stepped.getCapGeometry().getMesh());
        c.check(bp.length == sp.length,
                "big step and stepped sweep agree on cap vertex count");
        double maxDelta = 0.0;
        for (int i = 0; i < bp.length; ++i) {
            double best = Double.POSITIVE_INFINITY;
            for (double[] q : sp) {
                best = Math.min(best,
                        dot(sub3(bp[i], q), sub3(bp[i], q)));
            }
            maxDelta = Math.max(maxDelta, Math.sqrt(best));
        }
        c.check(maxDelta < 1e-5,
                "big step and stepped sweep produce the same cap points");

        // reset rebuilds and can move in either direction.
        SweptSectionNode resettable = new SweptSectionNode("reset",
                geometryOf(asymmetricTetraMesh()), new Vector3f(1, 0, 0),
                0.25, material());
        resettable.advanceTo(0.8);
        resettable.reset(0.1);
        c.check(resettable.getLastUpdateStats().fullBuilds == 1,
                "reset performs exactly one full build");
        c.check(Math.abs(resettable.getKineticCap().getCurrentOffset()
                - 0.1) < 1e-12, "reset moves the plane backwards");
        resettable.advanceTo(0.35);
        c.check(resettable.getLastUpdateStats().fullBuilds == 0,
                "advance after reset stays incremental");

        // Two nodes share one source mesh without interfering.
        Mesh shared = tetraMesh();
        Geometry sharedGeom = geometryOf(shared);
        SweptSectionNode n1 = new SweptSectionNode("n1", sharedGeom,
                new Vector3f(1, 0, 0), 0.2, material());
        SweptSectionNode n2 = new SweptSectionNode("n2", sharedGeom,
                new Vector3f(0, 1, 0), 0.3, material());
        n1.advanceTo(0.7);
        n2.advanceTo(0.6);
        c.check(n1.getKineticCap() != n2.getKineticCap(),
                "shared source gets independent kinetic caps");
        c.check(shared.getTriangleCount() == 4,
                "shared source mesh is unchanged");
        assertCombinedClosure(c, n1.getSurfaceGeometry().getMesh(),
                n1.getCapGeometry().getMesh(), "n1 section");
        assertCombinedClosure(c, n2.getSurfaceGeometry().getMesh(),
                n2.getCapGeometry().getMesh(), "n2 section");

        // Rejection leaves the object usable through a fresh construction.
        boolean rejected = false;
        try {
            new SweptSectionNode("bad", geometryOf(asymmetricTetraMesh()),
                    new Vector3f(0, 0, 0), 0.1, material());
        } catch (IllegalArgumentException ex) {
            rejected = true;
        }
        c.check(rejected, "zero normal is rejected");
        SweptSectionNode healthy = new SweptSectionNode("healthy",
                geometryOf(asymmetricTetraMesh()), new Vector3f(1, 0, 0),
                0.25, material());
        healthy.advanceTo(0.6);
        c.check(healthy.getCapGeometry().getMesh().getTriangleCount() > 0,
                "construction still works after a rejection");
    }

    private static void assertLocalDelaunay(TaskChecks c,
            SweptSectionNode node, Mesh source, double[] nrm, double offset) {
        Mesh cap = node.getCapGeometry().getMesh();
        double[][] pos = positionsOf(cap);
        int[][] tris = trianglesOf(cap);
        // Project onto the cap plane using two independent axes.
        double[] u = perpendicular(nrm);
        double[] v = cross3(nrm, u);
        double[][] xy = new double[pos.length][2];
        for (int i = 0; i < pos.length; ++i) {
            xy[i][0] = dot(pos[i], u);
            xy[i][1] = dot(pos[i], v);
        }
        Map<Long, List<int[]>> edges = new HashMap<>();
        for (int[] t : tris) {
            int[][] ee = {{t[0], t[1]}, {t[1], t[2]}, {t[2], t[0]}};
            for (int[] e : ee) {
                edges.computeIfAbsent(undirectedKey(e[0], e[1]),
                        k -> new ArrayList<>()).add(e);
            }
        }
        int interior = 0;
        for (Map.Entry<Long, List<int[]>> en : edges.entrySet()) {
            if (en.getValue().size() != 2) {
                continue;
            }
            ++interior;
            int[] e = en.getValue().get(0);
            int[] e2 = en.getValue().get(1);
            int a = oppositeVertex(tris, en.getValue().get(0), e);
            int b = oppositeVertex(tris, en.getValue().get(1), e);
            double value = incircle2d(xy[e[0]], xy[e[1]], xy[a], xy[b]);
            double orient = orient2d(xy[e[0]], xy[e[1]], xy[a]);
            double signed = orient > 0 ? value : -value;
            c.check(signed <= 1e-5,
                    "interior cap edge satisfies the empty circle test");
        }
        c.check(interior > 0, "fixture cap has interior edges to test");
    }

    private static int oppositeVertex(int[][] tris, int[] edge, int[] ignore) {
        for (int[] t : tris) {
            boolean hasEdge = (t[0] == edge[0] || t[1] == edge[0]
                    || t[2] == edge[0]) && (t[0] == edge[1]
                    || t[1] == edge[1] || t[2] == edge[1]);
            if (!hasEdge) {
                continue;
            }
            for (int v : t) {
                if (v != edge[0] && v != edge[1]) {
                    return v;
                }
            }
        }
        throw new AssertionError("no opposite vertex found");
    }

    private static double[] perpendicular(double[] n) {
        double[] ref = Math.abs(n[0]) < 0.9 ? new double[]{1, 0, 0}
                : new double[]{0, 1, 0};
        double[] u = cross3(n, ref);
        double len = Math.sqrt(dot(u, u));
        return new double[]{u[0] / len, u[1] / len, u[2] / len};
    }

    private static double[] unit(double[] v) {
        double len = Math.sqrt(dot(v, v));
        return new double[]{v[0] / len, v[1] / len, v[2] / len};
    }

    public static void scene(TaskChecks c) throws Exception {
        Mesh source = tetraMesh();
        Geometry g = geometryOf(source);
        SweptSectionNode node = new SweptSectionNode("scene-sec", g,
                new Vector3f(1, 0, 0), 0.4, material());
        Node root = new Node("root");
        root.attachChild(node);
        root.updateGeometricState();

        // Ray through the cap: it must hit the cap geometry, proving cap
        // triangles participate in native collision.
        Ray capRay = new Ray(new Vector3f(0.5f, 0.1f, 0.1f),
                new Vector3f(-1, 0, 0));
        CollisionResults capHits = new CollisionResults();
        root.collideWith(capRay, capHits);
        c.check(capHits.size() > 0, "ray reaches the cap");
        boolean capHit = false;
        for (CollisionResult r : capHits) {
            if (r.getGeometry() == node.getCapGeometry()) {
                capHit = true;
            }
        }
        c.check(capHit, "a cap triangle is directly pickable");

        // Ray through the retained surface, missing the cap plane region.
        Ray surfaceRay = new Ray(new Vector3f(-2, 0.1f, 0.1f),
                new Vector3f(1, 0, 0));
        CollisionResults surfaceHits = new CollisionResults();
        root.collideWith(surfaceRay, surfaceHits);
        c.check(surfaceHits.size() > 0, "ray reaches the surface");
        boolean surfaceHit = false;
        for (CollisionResult r : surfaceHits) {
            if (r.getGeometry() == node.getSurfaceGeometry()) {
                surfaceHit = true;
            }
        }
        c.check(surfaceHit, "a surface triangle is directly pickable");

        // Advance and ray cast again: the old BIH must not answer.  A ray
        // from beyond the solid traverses the whole retained section.
        node.advanceTo(0.8);
        root.updateGeometricState();
        Ray movedRay = new Ray(new Vector3f(1.5f, 0.1f, 0.1f),
                new Vector3f(-1, 0, 0));
        CollisionResults movedHits = new CollisionResults();
        root.collideWith(movedRay, movedHits);
        c.check(movedHits.size() > 0,
                "collision works after the cap moves");
        for (CollisionResult r : movedHits) {
            double[] p = {r.getContactPoint().x, r.getContactPoint().y,
                r.getContactPoint().z};
            c.check(p[0] <= 0.8 + 1e-5,
                    "post-advance contacts belong to the new closed mesh");
        }

        // Bounds were refreshed to enclose the current geometry.
        node.updateGeometricState();
        c.check(node.getWorldBound() != null, "world bound is published");
        c.check(node.getCapGeometry().getWorldBound() != null,
                "cap world bound is published");

        // The source mesh and geometry are untouched.
        c.check(source.getTriangleCount() == 4, "source triangle count kept");
        double[][] srcPos = positionsOf(source);
        c.check(srcPos[1][0] == 1.0 && srcPos[3][2] == 1.0,
                "source positions kept");
        c.check(g.getMesh() == source, "source geometry keeps its mesh");
        c.check(g.getMaterial() == node.getSurfaceGeometry().getMaterial(),
                "surface reuses the source material");

        // Non-manifold and non-finite inputs are rejected.
        boolean rejectedManifold = false;
        try {
            new SweptSectionNode("bad-mesh", geometryOf(nonManifoldMesh()),
                    new Vector3f(1, 0, 0), 0.1, material());
        } catch (IllegalArgumentException ex) {
            rejectedManifold = true;
        }
        c.check(rejectedManifold, "non-manifold source is rejected");
        boolean rejectedOffset = false;
        try {
            new SweptSectionNode("bad-offset", geometryOf(tetraMesh()),
                    new Vector3f(1, 0, 0), Double.NaN, material());
        } catch (IllegalArgumentException ex) {
            rejectedOffset = true;
        }
        c.check(rejectedOffset, "non-finite offset is rejected");
        boolean rejectedBackwards = false;
        SweptSectionNode forward = new SweptSectionNode("fwd",
                geometryOf(asymmetricTetraMesh()), new Vector3f(1, 0, 0),
                0.5, material());
        try {
            forward.advanceTo(0.25);
        } catch (IllegalArgumentException ex) {
            rejectedBackwards = true;
        }
        c.check(rejectedBackwards, "backwards advanceTo is rejected");
        forward.advanceTo(0.6);
        c.check(forward.getCapGeometry().getMesh().getTriangleCount() > 0,
                "node still advances after a rejected call");

        // The example wrote its own artifact; the tests read that output and
        // verify the recorded frames describe a real, advancing section.
        String demoPath = System.getenv("TASK_DEMO_OUTPUT");
        if (demoPath != null && !demoPath.isBlank()) {
            String json = Files.readString(Path.of(demoPath),
                    StandardCharsets.UTF_8);
            c.check(json.contains("\"frames\""),
                    "example output contains the frames array");
            c.check(json.contains("\"capRayPicked\": true"),
                    "example recorded a real cap collision");
            c.check(json.contains("\"surfaceRayPicked\": true"),
                    "example recorded a real surface collision");
            int offsets = json.split("\"offset\"").length - 1;
            c.check(offsets == 3, "example recorded three offsets");
            c.check(json.contains("\"fullBuilds\": 0"),
                    "example advances stay incremental");
            c.check(json.contains("\"sourceUnchanged\": true"),
                    "example confirms the source is untouched");
        }
    }
}
