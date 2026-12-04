import com.jme3.collision.CollisionResults;
import com.jme3.material.Material;
import com.jme3.material.MaterialDef;
import com.jme3.math.Vector3f;
import com.jme3.math.Ray;
import com.jme3.scene.Geometry;
import com.jme3.scene.Mesh;
import com.jme3.scene.Node;
import com.jme3.scene.VertexBuffer;
import com.jme3.scene.mesh.IndexBuffer;
import com.jme3.scene.section.KineticCap;
import com.jme3.scene.section.SweptSectionNode;
import java.nio.FloatBuffer;
import java.nio.IntBuffer;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.Paths;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.HashMap;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import java.util.TreeSet;

/**
 * Regression suite for {@link SweptSectionNode}.
 *
 * <p>The three entry points are invoked by {@code TargetMain} through
 * {@link TaskChecks#group}.  Every content assertion goes through
 * {@link TaskChecks#check(boolean, String)}.  Geometry is verified with an
 * independent, deliberately small reference implementation (own frame,
 * orientation and incircle predicates, own contour walk and nesting-area
 * accounting) and with real jME3 scene updates and native ray collision.
 */
public final class SweptSectionTests {

    private SweptSectionTests() {
    }

    // ==================================================================
    // Tiny JSON reader (only what the fixture and the example artifact need)
    // ==================================================================

    static final class Json {
        private final String s;
        private int p;

        private Json(String text) {
            this.s = text;
        }

        static Object parse(String text) {
            Json j = new Json(text);
            j.ws();
            Object v = j.value();
            j.ws();
            return v;
        }

        private void ws() {
            while (p < s.length() && Character.isWhitespace(s.charAt(p))) {
                p++;
            }
        }

        private Object value() {
            ws();
            if (p >= s.length()) {
                return null;
            }
            char c = s.charAt(p);
            if (c == '{') {
                return object();
            }
            if (c == '[') {
                return array();
            }
            if (c == '"') {
                return string();
            }
            if (c == 't' || c == 'f') {
                return bool();
            }
            if (c == 'n') {
                p += 4;
                return null;
            }
            return number();
        }

        private Map<String, Object> object() {
            Map<String, Object> m = new LinkedHashMap<>();
            p++; // {
            ws();
            if (s.charAt(p) == '}') {
                p++;
                return m;
            }
            while (true) {
                ws();
                String key = string();
                ws();
                if (s.charAt(p) == ':') {
                    p++;
                }
                Object val = value();
                m.put(key, val);
                ws();
                if (s.charAt(p) == ',') {
                    p++;
                    continue;
                }
                if (s.charAt(p) == '}') {
                    p++;
                    break;
                }
            }
            return m;
        }

        private List<Object> array() {
            List<Object> a = new ArrayList<>();
            p++; // [
            ws();
            if (s.charAt(p) == ']') {
                p++;
                return a;
            }
            while (true) {
                a.add(value());
                ws();
                if (s.charAt(p) == ',') {
                    p++;
                    continue;
                }
                if (s.charAt(p) == ']') {
                    p++;
                    break;
                }
            }
            return a;
        }

        private String string() {
            StringBuilder sb = new StringBuilder();
            p++; // opening quote
            while (p < s.length()) {
                char c = s.charAt(p++);
                if (c == '"') {
                    return sb.toString();
                }
                if (c == '\\') {
                    char e = s.charAt(p++);
                    switch (e) {
                        case 'n':
                            sb.append('\n');
                            break;
                        case 't':
                            sb.append('\t');
                            break;
                        case 'r':
                            sb.append('\r');
                            break;
                        case '"':
                            sb.append('"');
                            break;
                        case '\\':
                            sb.append('\\');
                            break;
                        default:
                            sb.append(e);
                    }
                } else {
                    sb.append(c);
                }
            }
            throw new IllegalArgumentException("unterminated JSON string");
        }

        private Boolean bool() {
            if (s.startsWith("true", p)) {
                p += 4;
                return Boolean.TRUE;
            }
            p += 5;
            return Boolean.FALSE;
        }

        private Double number() {
            int start = p;
            while (p < s.length() && "+-0123456789.eE".indexOf(s.charAt(p)) >= 0) {
                p++;
            }
            return Double.valueOf(s.substring(start, p));
        }
    }

    @SuppressWarnings("unchecked")
    static Map<String, Object> jsonMap(String text) {
        return (Map<String, Object>) Json.parse(text);
    }

    @SuppressWarnings("unchecked")
    static List<Object> jsonList(Object o) {
        return (List<Object>) o;
    }

    static double[] asDoubleArray(List<Object> list) {
        double[] out = new double[list.size()];
        for (int i = 0; i < list.size(); i++) {
            out[i] = ((Number) list.get(i)).doubleValue();
        }
        return out;
    }

    static int[][] asIntTriangles(List<Object> list) {
        int[][] out = new int[list.size()][3];
        for (int i = 0; i < list.size(); i++) {
            double[] tri = asDoubleArray(jsonList(list.get(i)));
            for (int k = 0; k < 3; k++) {
                out[i][k] = (int) tri[k];
            }
        }
        return out;
    }

    // ==================================================================
    // Source model + mesh construction
    // ==================================================================

    static final class Src {
        final float[][] fpos;   // float32-exact positions as uploaded
        final double[][] dpos;  // same values widened to double (reference)
        final int[][] tris;
        final double[] normal;  // raw normal components (as doubles from the test data)
        final Vector3f nvec;    // the vector actually passed to the node (float components)
        final double[] nw;      // widened float normal used by the reference

        final HashMap<Long, Integer> edgeId = new HashMap<>();
        final ArrayList<int[]> edges = new ArrayList<>();

        Src(double[][] positions, int[][] triangles, double[] normalRaw) {
            this.tris = triangles;
            this.normal = normalRaw.clone();
            this.nvec = new Vector3f((float) normalRaw[0], (float) normalRaw[1], (float) normalRaw[2]);
            this.nw = new double[]{nvec.x, nvec.y, nvec.z};
            this.fpos = new float[positions.length][3];
            this.dpos = new double[positions.length][3];
            for (int i = 0; i < positions.length; i++) {
                for (int k = 0; k < 3; k++) {
                    fpos[i][k] = (float) positions[i][k];
                    dpos[i][k] = fpos[i][k];
                }
            }
            for (int t = 0; t < tris.length; t++) {
                for (int i = 0; i < 3; i++) {
                    int a = tris[t][i];
                    int b = tris[t][(i + 1) % 3];
                    long key = edgeKey(a, b);
                    if (!edgeId.containsKey(key)) {
                        edgeId.put(key, edges.size());
                        edges.add(new int[]{Math.min(a, b), Math.max(a, b)});
                    }
                }
            }
        }

        double height(int v, double offsetNormal[]) {
            double h = 0;
            for (int k = 0; k < 3; k++) {
                h += offsetNormal[k] * dpos[v][k];
            }
            return h;
        }
    }

    static long edgeKey(int a, int b) {
        int lo = Math.min(a, b);
        int hi = Math.max(a, b);
        return ((long) lo << 32) | (hi & 0xffffffffL);
    }

    static Material testMaterial(String name) {
        return new Material(new MaterialDef(null, name));
    }

    static Mesh buildMesh(Src src) {
        float[] positions = new float[src.fpos.length * 3];
        for (int i = 0; i < src.fpos.length; i++) {
            System.arraycopy(src.fpos[i], 0, positions, i * 3, 3);
        }
        int[] indices = new int[src.tris.length * 3];
        for (int t = 0; t < src.tris.length; t++) {
            System.arraycopy(src.tris[t], 0, indices, t * 3, 3);
        }
        Mesh mesh = new Mesh();
        mesh.setBuffer(VertexBuffer.Type.Position, 3, positions);
        mesh.setBuffer(VertexBuffer.Type.Index, 3, indices);
        mesh.updateBound();
        return mesh;
    }

    static Geometry buildSourceGeometry(String name, Src src) {
        Geometry g = new Geometry(name, buildMesh(src));
        g.setMaterial(testMaterial(name + "-mat"));
        g.updateGeometricState();
        return g;
    }

    static Src loadFixture() throws Exception {
        Path path = Paths.get("task_support/kinetic-fixture.json");
        if (!Files.exists(path)) {
            path = Paths.get("..", "task_support", "kinetic-fixture.json");
        }
        Map<String, Object> root = jsonMap(Files.readString(path));
        List<Object> vertexList = jsonList(root.get("vertices"));
        double[][] positions = new double[vertexList.size()][3];
        for (int i = 0; i < vertexList.size(); i++) {
            positions[i] = asDoubleArray(jsonList(vertexList.get(i)));
        }
        int[][] triangles = asIntTriangles(jsonList(root.get("triangles")));
        double[] normal = asDoubleArray(jsonList(root.get("normal")));
        return new Src(positions, triangles, normal);
    }

    // Standard outward-oriented tetrahedron from task_support/Baseline.java.
    static Src tetraSrc() {
        double[][] p = {
                {0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}
        };
        int[][] t = {
                {0, 2, 1}, {0, 1, 3}, {0, 3, 2}, {1, 2, 3}
        };
        return new Src(p, t, new double[]{1, 2, 3});
    }

    // Perturbed tetra with pairwise distinct Z heights (still outward oriented
    // for the same combinatorial winding).
    static Src zTetraSrc() {
        double[][] p = {
                {0, 0, 0}, {1, 0, 0.2}, {0, 1, 0.4}, {0, 0, 1}
        };
        int[][] t = {
                {0, 2, 1}, {0, 1, 3}, {0, 3, 2}, {1, 2, 3}
        };
        return new Src(p, t, new double[]{0, 0, 1});
    }

    static Src torusSrc(double tiltX, double tiltY, int nu, int nv, double r) {
        double R = 2.0;
        double[][] p = new double[nu * nv][3];
        for (int i = 0; i < nu; i++) {
            double u = 2 * Math.PI * i / nu;
            for (int j = 0; j < nv; j++) {
                double v = 2 * Math.PI * j / nv;
                p[i * nv + j] = new double[]{
                        (R + r * Math.cos(v)) * Math.cos(u),
                        (R + r * Math.cos(v)) * Math.sin(u),
                        r * Math.sin(v)
                };
            }
        }
        int[][] t = new int[nu * nv * 2][3];
        int ti = 0;
        for (int i = 0; i < nu; i++) {
            for (int j = 0; j < nv; j++) {
                int a = (i % nu) * nv + (j % nv);
                int b = ((i + 1) % nu) * nv + (j % nv);
                int c = ((i + 1) % nu) * nv + ((j + 1) % nv);
                int d = (i % nu) * nv + ((j + 1) % nv);
                t[ti++] = new int[]{a, b, c};
                t[ti++] = new int[]{a, c, d};
            }
        }
        return new Src(p, t, new double[]{tiltX, tiltY, 1.0});
    }

    // ==================================================================
    // Independent planar reference
    // ==================================================================

    static double[] normalize(double[] v) {
        double l = Math.sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
        return new double[]{v[0] / l, v[1] / l, v[2] / l};
    }

    /** Returns {unit normal u, e1, e2} with e1 x e2 = u. */
    static double[][] frame(double[] n) {
        double[] u = normalize(n);
        double[] ref = Math.abs(u[1]) > 0.9 ? new double[]{1, 0, 0} : new double[]{0, 1, 0};
        double[] e1 = normalize(cross(ref, u));
        double[] e2 = cross(u, e1);
        return new double[][]{u, e1, e2};
    }

    static double[] cross(double[] a, double[] b) {
        return new double[]{
                a[1] * b[2] - a[2] * b[1],
                a[2] * b[0] - a[0] * b[2],
                a[0] * b[1] - a[1] * b[0]
        };
    }

    static double dot(double[] a, double[] b) {
        return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
    }

    static double[] project(double[] p, double[][] fr) {
        return new double[]{dot(p, fr[1]), dot(p, fr[2])};
    }

    static double orient2(double[] a, double[] b, double[] c) {
        return (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]);
    }

    /** Independent incircle determinant; positive iff d is inside abc's circle for CCW abc. */
    static double incircle2(double[] a, double[] b, double[] c, double[] d) {
        double[][] m = {
                {a[0], a[1], a[0] * a[0] + a[1] * a[1], 1},
                {b[0], b[1], b[0] * b[0] + b[1] * b[1], 1},
                {c[0], c[1], c[0] * c[0] + c[1] * c[1], 1},
                {d[0], d[1], d[0] * d[0] + d[1] * d[1], 1}
        };
        double det = 1;
        for (int col = 0; col < 4; col++) {
            int piv = col;
            for (int row = col + 1; row < 4; row++) {
                if (Math.abs(m[row][col]) > Math.abs(m[piv][col])) {
                    piv = row;
                }
            }
            if (Math.abs(m[piv][col]) < 1e-300) {
                return 0;
            }
            if (piv != col) {
                double[] tmp = m[col];
                m[col] = m[piv];
                m[piv] = tmp;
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

    /** Reference contour cycles as packed source-edge keys at raw offset O. */
    static List<long[]> referenceLoops(Src src, double O) {
        HashMap<Long, double[]> cutPoint = new HashMap<>();
        HashMap<Long, List<Long>> adj = new HashMap<>();
        double[] h = new double[src.dpos.length];
        for (int v = 0; v < h.length; v++) {
            h[v] = src.height(v, src.nw);
        }
        for (int e = 0; e < src.edges.size(); e++) {
            int u = src.edges.get(e)[0];
            int v = src.edges.get(e)[1];
            long key = edgeKey(u, v);
            double hu = h[u];
            double hv = h[v];
            if (Math.min(hu, hv) < O && O < Math.max(hu, hv)) {
                double t = (O - hu) / (hv - hu);
                double[] p = new double[3];
                for (int k = 0; k < 3; k++) {
                    p[k] = src.dpos[u][k] + t * (src.dpos[v][k] - src.dpos[u][k]);
                }
                cutPoint.put(key, p);
            }
        }
        for (int t = 0; t < src.tris.length; t++) {
            int[] tr = src.tris[t];
            List<Long> active = new ArrayList<>();
            for (int i = 0; i < 3; i++) {
                long key = edgeKey(tr[i], tr[(i + 1) % 3]);
                if (cutPoint.containsKey(key)) {
                    active.add(key);
                }
            }
            if (active.isEmpty()) {
                continue;
            }
            if (active.size() != 2) {
                throw new IllegalStateException("reference: triangle " + t + " has " + active.size() + " cuts");
            }
            adj.computeIfAbsent(active.get(0), k -> new ArrayList<>()).add(active.get(1));
            adj.computeIfAbsent(active.get(1), k -> new ArrayList<>()).add(active.get(0));
        }
        List<long[]> loops = new ArrayList<>();
        java.util.Set<Long> seen = new java.util.HashSet<>();
        for (Long start : new TreeSet<>(cutPoint.keySet())) {
            if (seen.contains(start)) {
                continue;
            }
            List<Long> cycle = new ArrayList<>();
            long cur = start;
            long prev = -1;
            while (true) {
                cycle.add(cur);
                seen.add(cur);
                long next = -1;
                for (long nb : adj.get(cur)) {
                    if (nb != prev) {
                        next = nb;
                        break;
                    }
                }
                if (next < 0) {
                    break;
                }
                prev = cur;
                cur = next;
                if (cur == start) {
                    break;
                }
                if (cycle.size() > cutPoint.size() + 2) {
                    throw new IllegalStateException("reference walk did not close");
                }
            }
            long[] arr = new long[cycle.size()];
            for (int i = 0; i < cycle.size(); i++) {
                arr[i] = cycle.get(i);
            }
            loops.add(arr);
        }
        return loops;
    }

    static double loopSignedArea2(long[] loop, Map<Long, double[]> cuts, double[][] fr) {
        double a2 = 0;
        for (int i = 0; i < loop.length; i++) {
            double[] p = project(cuts.get(loop[i]), fr);
            double[] q = project(cuts.get(loop[(i + 1) % loop.length]), fr);
            a2 += p[0] * q[1] - q[0] * p[1];
        }
        return a2;
    }

    static boolean pointInLoop2(double[] p, long[] loop, Map<Long, double[]> cuts, double[][] fr) {
        boolean inside = false;
        double x = p[0];
        double y = p[1];
        for (int i = 0; i < loop.length; i++) {
            double[] a = project(cuts.get(loop[i]), fr);
            double[] b = project(cuts.get(loop[(i + 1) % loop.length]), fr);
            if ((a[1] > y) != (b[1] > y)) {
                double xint = a[0] + (y - a[1]) * (b[0] - a[0]) / (b[1] - a[1]);
                if (x < xint) {
                    inside = !inside;
                }
            }
        }
        return inside;
    }

    /** Independent cap area: even nesting depth adds, odd (holes) subtracts. */
    static double referenceCapArea(Src src, double O) {
        double[][] fr = frame(src.nw);
        List<long[]> loops = referenceLoops(src, O);
        Map<Long, double[]> cuts = new HashMap<>();
        // Recompute cut map by re-running the helper's data through a second walk
        // is wasteful; instead derive cuts from loops via the source edges.
        for (long[] loop : loops) {
            for (long key : loop) {
                if (cuts.containsKey(key)) {
                    continue;
                }
                int u = (int) (key >>> 32);
                int v = (int) (key & 0xffffffffL);
                double hu = src.height(u, src.nw);
                double hv = src.height(v, src.nw);
                double t = (O - hu) / (hv - hu);
                double[] p = new double[3];
                for (int k = 0; k < 3; k++) {
                    p[k] = src.dpos[u][k] + t * (src.dpos[v][k] - src.dpos[u][k]);
                }
                cuts.put(key, p);
            }
        }
        int[] depth = new int[loops.size()];
        for (int i = 0; i < loops.size(); i++) {
            double[] first = project(cuts.get(loops.get(i)[0]), fr);
            for (int j = 0; j < loops.size(); j++) {
                if (i == j) {
                    continue;
                }
                if (pointInLoop2(first, loops.get(j), cuts, fr)) {
                    depth[i]++;
                }
            }
        }
        double area = 0;
        for (int i = 0; i < loops.size(); i++) {
            double a = Math.abs(loopSignedArea2(loops.get(i), cuts, fr)) * 0.5;
            if (depth[i] % 2 == 0) {
                area += a;
            } else {
                area -= a;
            }
        }
        return area;
    }

    // ==================================================================
    // Published mesh reading + full closed-cap invariants
    // ==================================================================

    static float[][] readPositions(Mesh mesh) {
        FloatBuffer fb = mesh.getFloatBuffer(VertexBuffer.Type.Position);
        int n = mesh.getVertexCount();
        float[][] out = new float[n][3];
        for (int i = 0; i < n; i++) {
            out[i][0] = fb.get(3 * i);
            out[i][1] = fb.get(3 * i + 1);
            out[i][2] = fb.get(3 * i + 2);
        }
        return out;
    }

    static int[][] readTriangles(Mesh mesh) {
        IndexBuffer ib = mesh.getIndicesAsList();
        int n = mesh.getTriangleCount();
        int[][] out = new int[n][3];
        for (int t = 0; t < n; t++) {
            out[t][0] = ib.get(3 * t);
            out[t][1] = ib.get(3 * t + 1);
            out[t][2] = ib.get(3 * t + 2);
        }
        return out;
    }

    static double meshArea(Mesh mesh) {
        float[][] p = readPositions(mesh);
        int[][] t = readTriangles(mesh);
        double area = 0;
        Vector3f a = new Vector3f();
        Vector3f b = new Vector3f();
        Vector3f c = new Vector3f();
        for (int[] tri : t) {
            a.set(p[tri[0]][0], p[tri[0]][1], p[tri[0]][2]);
            b.set(p[tri[1]][0], p[tri[1]][1], p[tri[1]][2]);
            c.set(p[tri[2]][0], p[tri[2]][1], p[tri[2]][2]);
            area += b.subtract(a).cross(c.subtract(a)).length() * 0.5;
        }
        return area;
    }

    static String pointKey(float x, float y, float z) {
        return Float.floatToIntBits(x) + "#" + Float.floatToIntBits(y) + "#" + Float.floatToIntBits(z);
    }

    static String edgeKeyOfPoints(String k1, String k2) {
        return k1.compareTo(k2) <= 0 ? k1 + "|" + k2 : k2 + "|" + k1;
    }

    /**
     * Verify every contract of the published closed cap at offset O:
     * cap normal toward +normal, constraints are real edges, no non-constraint
     * edge violates the local empty-circle condition, area matches the
     * independent hole-aware reference, and cap boundary segments pair exactly
     * with the surface cut boundary segments.
     */
    static void checkCapClosed(TaskChecks c, SweptSectionNode node, Src src, double O, String tag) {
        Mesh capMesh = node.getCapGeometry().getMesh();
        Mesh surfMesh = node.getSurfaceGeometry().getMesh();
        float[][] cp = readPositions(capMesh);
        int[][] ct = readTriangles(capMesh);
        float[][] sp = readPositions(surfMesh);
        int[][] st = readTriangles(surfMesh);
        double[][] fr = frame(src.nw);
        double[] u = fr[0];

        List<long[]> loops = referenceLoops(src, O);

        // Reference cut coordinates keyed by source edge key.
        Map<Long, double[]> cuts = new HashMap<>();
        for (long[] loop : loops) {
            for (long key : loop) {
                if (cuts.containsKey(key)) {
                    continue;
                }
                int eu = (int) (key >>> 32);
                int ev = (int) (key & 0xffffffffL);
                double hu = src.height(eu, src.nw);
                double hv = src.height(ev, src.nw);
                double tt = (O - hu) / (hv - hu);
                double[] p = new double[3];
                for (int k = 0; k < 3; k++) {
                    p[k] = src.dpos[eu][k] + tt * (src.dpos[ev][k] - src.dpos[eu][k]);
                }
                cuts.put(key, p);
            }
        }

        // Label every cap slot by its source edge identity via geometric match.
        long[] slotLabel = new long[cp.length];
        Arrays.fill(slotLabel, -1L);
        for (int slot = 0; slot < cp.length; slot++) {
            double best = Double.POSITIVE_INFINITY;
            long bestKey = -1;
            for (Map.Entry<Long, double[]> e : cuts.entrySet()) {
                double dx = cp[slot][0] - e.getValue()[0];
                double dy = cp[slot][1] - e.getValue()[1];
                double dz = cp[slot][2] - e.getValue()[2];
                double d = dx * dx + dy * dy + dz * dz;
                if (d < best) {
                    best = d;
                    bestKey = e.getKey();
                }
            }
            if (bestKey >= 0) {
                c.check(Math.sqrt(best) < 2e-3, tag + ": cap vertex matches a source cut edge (slot " + slot + ")");
                slotLabel[slot] = bestKey;
            }
        }

        // Cap orientation: every triangle normal points along the sweep normal.
        for (int ti = 0; ti < ct.length; ti++) {
            int[] tri = ct[ti];
            double[] a = {cp[tri[0]][0], cp[tri[0]][1], cp[tri[0]][2]};
            double[] b = {cp[tri[1]][0], cp[tri[1]][1], cp[tri[1]][2]};
            double[] cc = {cp[tri[2]][0], cp[tri[2]][1], cp[tri[2]][2]};
            double[] n = cross(sub(b, a), sub(cc, a));
            double len = Math.sqrt(dot(n, n));
            c.check(len > 1e-12, tag + ": cap triangle " + ti + " non-degenerate");
            if (len > 1e-12) {
                c.check(dot(n, u) / len > 0.999, tag + ": cap triangle " + ti + " normal faces culled side");
            }
        }

        // Cap slot-edge incidence.
        Map<Long, List<int[]>> slotEdgeTris = new HashMap<>();
        Map<Long, String> slotPointKey = new HashMap<>();
        for (int slot = 0; slot < cp.length; slot++) {
            slotPointKey.put((long) slot, pointKey(cp[slot][0], cp[slot][1], cp[slot][2]));
        }
        Map<String, Integer> capPointEdgeCount = new HashMap<>();
        for (int[] tri : ct) {
            for (int i = 0; i < 3; i++) {
                int a = tri[i];
                int b = tri[(i + 1) % 3];
                long key = slotEdgeKey(a, b);
                slotEdgeTris.computeIfAbsent(key, k -> new ArrayList<>()).add(tri);
                String pk = edgeKeyOfPoints(slotPointKey.get((long) a), slotPointKey.get((long) b));
                capPointEdgeCount.merge(pk, 1, Integer::sum);
            }
        }

        // Every contour constraint is a real cap edge (by source-edge labels).
        java.util.Set<String> capLabelEdges = new java.util.HashSet<>();
        for (int[] tri : ct) {
            for (int i = 0; i < 3; i++) {
                long la = slotLabel[tri[i]];
                long lb = slotLabel[tri[(i + 1) % 3]];
                if (la >= 0 && lb >= 0) {
                    capLabelEdges.add(canonicalPair(la, lb));
                }
            }
        }
        for (long[] loop : loops) {
            for (int i = 0; i < loop.length; i++) {
                long k1 = loop[i];
                long k2 = loop[(i + 1) % loop.length];
                c.check(capLabelEdges.contains(canonicalPair(k1, k2)),
                        tag + ": constraint edge " + Long.toHexString(k1) + "-" + Long.toHexString(k2) + " is a cap edge");
            }
        }

        // Local empty-circle condition for every non-constraint interior edge.
        for (Map.Entry<Long, List<int[]>> e : slotEdgeTris.entrySet()) {
            List<int[]> incident = e.getValue();
            if (incident.size() != 2) {
                continue; // boundary (constraint) edge
            }
            long sk = e.getKey();
            int sa = (int) (sk >>> 32);
            int sb = (int) (sk & 0xffffffffL);
            int[] t1 = incident.get(0);
            int[] t2 = incident.get(1);
            int[] dir = directedOrderTest(t1, sa, sb);
            if (dir[0] < 0) {
                continue;
            }
            int iu = dir[0];
            int iv = dir[1];
            int iw = dir[2];
            int z = thirdOf(t2, sa, sb);
            if (z < 0) {
                continue;
            }
            double[] pu = project(new double[]{cp[iu][0], cp[iu][1], cp[iu][2]}, fr);
            double[] pv = project(new double[]{cp[iv][0], cp[iv][1], cp[iv][2]}, fr);
            double[] pw = project(new double[]{cp[iw][0], cp[iw][1], cp[iw][2]}, fr);
            if (orient2(pu, pv, pw) < 0) {
                double[] tmp = pu;
                pu = pv;
                pv = tmp;
            }
            double[] pz = project(new double[]{cp[z][0], cp[z][1], cp[z][2]}, fr);
            double circ = incircle2(pu, pv, pw, pz);
            double scale = 1;
            double[][] four = {pu, pv, pw, pz};
            for (double[] p : four) {
                scale = Math.max(scale, Math.abs(p[0]));
                scale = Math.max(scale, Math.abs(p[1]));
            }
            double tol = 1e-6 * scale * scale * scale * scale + 1e-8;
            c.check(circ <= tol, tag + ": interior edge satisfies local empty-circle (C=" + circ + " tol=" + tol + ")");
        }

        // Area relation with the independent hole-aware reference.
        double actualArea = meshArea(capMesh);
        double expectedArea = referenceCapArea(src, O);
        c.check(Math.abs(actualArea - expectedArea) <= 2e-3 * Math.max(1.0, expectedArea) + 1e-5,
                tag + ": cap area " + actualArea + " matches independent hole-aware area " + expectedArea);

        // Closure: cap boundary segments and surface cut boundary segments are
        // the same geometric segments (same float identities after publish).
        java.util.Set<String> capBoundary = new TreeSet<>();
        for (Map.Entry<String, Integer> e : capPointEdgeCount.entrySet()) {
            if (e.getValue() == 1) {
                capBoundary.add(e.getKey());
            }
        }
        Map<String, Integer> surfPointEdgeCount = new HashMap<>();
        Map<Long, String> surfPointKey = new HashMap<>();
        for (int slot = 0; slot < sp.length; slot++) {
            surfPointKey.put((long) slot, pointKey(sp[slot][0], sp[slot][1], sp[slot][2]));
        }
        for (int[] tri : st) {
            for (int i = 0; i < 3; i++) {
                int a = tri[i];
                int b = tri[(i + 1) % 3];
                String pk = edgeKeyOfPoints(surfPointKey.get((long) a), surfPointKey.get((long) b));
                surfPointEdgeCount.merge(pk, 1, Integer::sum);
            }
        }
        java.util.Set<String> surfBoundary = new TreeSet<>();
        for (Map.Entry<String, Integer> e : surfPointEdgeCount.entrySet()) {
            if (e.getValue() == 1) {
                surfBoundary.add(e.getKey());
            }
        }
        c.check(capBoundary.equals(surfBoundary),
                tag + ": cap/surface closed edge pairing (capB=" + capBoundary.size()
                        + " surfB=" + surfBoundary.size() + ")");
        c.check(capBoundary.size() == totalLoopEdges(loops), tag + ": boundary segment count equals contour arcs");
    }

    static int totalLoopEdges(List<long[]> loops) {
        int n = 0;
        for (long[] l : loops) {
            n += l.length;
        }
        return n;
    }

    static long slotEdgeKey(int a, int b) {
        return ((long) Math.min(a, b) << 32) | (Math.max(a, b) & 0xffffffffL);
    }

    /** Canonical string key for a pair of source-edge identity keys. */
    static String canonicalPair(long k1, long k2) {
        return k1 <= k2 ? k1 + "_" + k2 : k2 + "_" + k1;
    }

    static long[] parseCanonicalPair(String key) {
        int sep = key.indexOf('_');
        return new long[]{Long.parseLong(key.substring(0, sep)), Long.parseLong(key.substring(sep + 1))};
    }

    static int thirdOf(int[] tri, int a, int b) {
        for (int v : tri) {
            if (v != a && v != b) {
                return v;
            }
        }
        return -1;
    }

    /** Directed order (x,y,w) of triangle {@code tri} where edge {a,b} is x->y. */
    static int[] directedOrderTest(int[] tri, int a, int b) {
        for (int i = 0; i < 3; i++) {
            int x = tri[i];
            int y = tri[(i + 1) % 3];
            if ((x == a && y == b) || (x == b && y == a)) {
                return new int[]{x, y, tri[(i + 2) % 3]};
            }
        }
        return new int[]{-1, -1, -1};
    }

    static double[] sub(double[] a, double[] b) {
        return new double[]{a[0] - b[0], a[1] - b[1], a[2] - b[2]};
    }

    /** Labeled cap triangle set (source-edge keys) for big-vs-step comparison. */
    static java.util.Set<String> labeledTriangleSet(SweptSectionNode node, Src src, double O) {
        Mesh capMesh = node.getCapGeometry().getMesh();
        float[][] cp = readPositions(capMesh);
        int[][] ct = readTriangles(capMesh);
        List<long[]> loops = referenceLoops(src, O);
        Map<Long, double[]> cuts = new HashMap<>();
        for (long[] loop : loops) {
            for (long key : loop) {
                if (cuts.containsKey(key)) {
                    continue;
                }
                int eu = (int) (key >>> 32);
                int ev = (int) (key & 0xffffffffL);
                double hu = src.height(eu, src.nw);
                double hv = src.height(ev, src.nw);
                double t = (O - hu) / (hv - hu);
                double[] p = new double[3];
                for (int k = 0; k < 3; k++) {
                    p[k] = src.dpos[eu][k] + t * (src.dpos[ev][k] - src.dpos[eu][k]);
                }
                cuts.put(key, p);
            }
        }
        long[] slotLabel = new long[cp.length];
        Arrays.fill(slotLabel, -1);
        for (int slot = 0; slot < cp.length; slot++) {
            double best = Double.POSITIVE_INFINITY;
            long bestKey = -1;
            for (Map.Entry<Long, double[]> e : cuts.entrySet()) {
                double dx = cp[slot][0] - e.getValue()[0];
                double dy = cp[slot][1] - e.getValue()[1];
                double dz = cp[slot][2] - e.getValue()[2];
                double d = dx * dx + dy * dy + dz * dz;
                if (d < best) {
                    best = d;
                    bestKey = e.getKey();
                }
            }
            slotLabel[slot] = bestKey;
        }
        java.util.Set<String> out = new TreeSet<>();
        for (int[] tri : ct) {
            long[] labels = {slotLabel[tri[0]], slotLabel[tri[1]], slotLabel[tri[2]]};
            Arrays.sort(labels);
            out.add(labels[0] + "," + labels[1] + "," + labels[2]);
        }
        return out;
    }

    /** Number of boundary cycles (contour loops) in the published cap. */
    static int boundaryCycleCount(SweptSectionNode node, Src src, double O) {
        Mesh capMesh = node.getCapGeometry().getMesh();
        float[][] cp = readPositions(capMesh);
        int[][] ct = readTriangles(capMesh);
        List<long[]> loops = referenceLoops(src, O);
        Map<Long, double[]> cuts = new HashMap<>();
        for (long[] loop : loops) {
            for (long key : loop) {
                if (cuts.containsKey(key)) {
                    continue;
                }
                int eu = (int) (key >>> 32);
                int ev = (int) (key & 0xffffffffL);
                double hu = src.height(eu, src.nw);
                double hv = src.height(ev, src.nw);
                double t = (O - hu) / (hv - hu);
                double[] p = new double[3];
                for (int k = 0; k < 3; k++) {
                    p[k] = src.dpos[eu][k] + t * (src.dpos[ev][k] - src.dpos[eu][k]);
                }
                cuts.put(key, p);
            }
        }
        long[] slotLabel = new long[cp.length];
        for (int slot = 0; slot < cp.length; slot++) {
            double best = Double.POSITIVE_INFINITY;
            long bestKey = -1;
            for (Map.Entry<Long, double[]> e : cuts.entrySet()) {
                double dx = cp[slot][0] - e.getValue()[0];
                double dy = cp[slot][1] - e.getValue()[1];
                double dz = cp[slot][2] - e.getValue()[2];
                double d = dx * dx + dy * dy + dz * dz;
                if (d < best) {
                    best = d;
                    bestKey = e.getKey();
                }
            }
            slotLabel[slot] = bestKey;
        }
        Map<String, Integer> edgeCount = new HashMap<>();
        for (int[] tri : ct) {
            for (int i = 0; i < 3; i++) {
                long a = slotLabel[tri[i]];
                long b = slotLabel[tri[(i + 1) % 3]];
                if (a < 0 || b < 0) {
                    continue;
                }
                String k = canonicalPair(a, b);
                edgeCount.merge(k, 1, Integer::sum);
            }
        }
        Map<Long, List<Long>> graph = new HashMap<>();
        for (Map.Entry<String, Integer> e : edgeCount.entrySet()) {
            if (e.getValue() != 1) {
                continue;
            }
            long[] pair = parseCanonicalPair(e.getKey());
            graph.computeIfAbsent(pair[0], x -> new ArrayList<>()).add(pair[1]);
            graph.computeIfAbsent(pair[1], x -> new ArrayList<>()).add(pair[0]);
        }
        int cycles = 0;
        java.util.Set<Long> seen = new java.util.HashSet<>();
        for (Long start : graph.keySet()) {
            if (seen.contains(start)) {
                continue;
            }
            long cur = start;
            long prev = -1;
            while (true) {
                seen.add(cur);
                List<Long> nbs = graph.get(cur);
                long next = -1;
                for (long nb : nbs) {
                    if (nb != prev) {
                        next = nb;
                        break;
                    }
                }
                if (next < 0 || next == start) {
                    break;
                }
                prev = cur;
                cur = next;
                if (seen.contains(cur)) {
                    break;
                }
            }
            cycles++;
        }
        return cycles;
    }

    // ==================================================================
    // Group: topology
    // ==================================================================

    public static void topology(TaskChecks c) throws Exception {
        // --- Exact tetrahedron contract (mirrors the fixed API consumer). ---
        Src tetra = tetraSrc();
        Geometry tetraSrcGeo = buildSourceGeometry("topo-tetra-source", tetra);
        SweptSectionNode node = new SweptSectionNode("topo-tetra", tetraSrcGeo,
                tetra.nvec, 0.1, testMaterial("topo-cap"));
        c.check(node.getSurfaceGeometry() != null && node.getCapGeometry() != null, "output geometries exist");
        c.check(node.getKineticCap() != null, "kinetic cap exists");
        c.check(node.getCapGeometry().getMesh().getTriangleCount() == 1, "tetra initial cap is one triangle");
        double expectedArea = 0.01 * Math.sqrt(14.0) / 12.0;
        double capArea = meshArea(node.getCapGeometry().getMesh());
        c.check(Math.abs(capArea - expectedArea) < 1e-6, "tetra initial cap area exact: " + capArea);
        checkCapClosed(c, node, tetra, 0.1, "tetra-init");
        SweptSectionNode.UpdateStats st0 = node.getLastUpdateStats();
        c.check(st0.fullBuilds == 1 && st0.sourceTriangleTests == 4, "constructor full build counts");
        c.check(node.getKineticCap().getTriangleCount() == node.getCapGeometry().getMesh().getTriangleCount(),
                "kinetic triangle count matches cap mesh");

        Geometry capGeo = node.getCapGeometry();
        Geometry surfGeo = node.getSurfaceGeometry();
        Mesh capMesh = capGeo.getMesh();
        Mesh surfMesh = surfGeo.getMesh();
        KineticCap kinetic = node.getKineticCap();

        node.advanceTo(0.2);
        c.check(node.getCapGeometry() == capGeo && capGeo.getMesh() == capMesh, "cap Geometry/Mesh identity retained");
        c.check(node.getSurfaceGeometry() == surfGeo && surfGeo.getMesh() == surfMesh, "surface Geometry/Mesh identity retained");
        c.check(node.getKineticCap() == kinetic, "KineticCap identity retained");
        c.check(Math.abs(meshArea(capMesh) - 4 * expectedArea) < 1e-6, "tetra advanced cap area quadruples");
        c.check(Math.abs(kinetic.getCurrentOffset() - 0.2 / Math.sqrt(14.0)) < 1e-7, "normalized current offset");
        SweptSectionNode.UpdateStats st1 = node.getLastUpdateStats();
        c.check(st1.fullBuilds == 0 && st1.sourceTriangleTests == 0, "event-free advance uses retained topology");
        c.check(st1.certificateEvents == 0 && st1.edgeFlips == 0, "single-triangle cap has no certificate events");
        checkCapClosed(c, node, tetra, 0.2, "tetra-adv");
        c.check(tetraSrcGeo.getMesh().getTriangleCount() == 4, "source mesh triangle count untouched");
        c.check(tetraSrcGeo.getMesh() == tetraSrcGeo.getMesh(), "source mesh instance unchanged");

        // --- Two mutually non-touching shells cut together. ---
        Src two = twoShellsSrc();
        Geometry twoGeo = buildSourceGeometry("topo-two-shells", two);
        SweptSectionNode twoNode = new SweptSectionNode("topo-two", twoGeo, two.nvec, 0.5, testMaterial("two-cap"));
        c.check(twoNode.getCapGeometry().getMesh().getTriangleCount() == 2, "two shells yield two cap triangles");
        checkCapClosed(c, twoNode, two, 0.5, "two-shells");
        c.check(boundaryCycleCount(twoNode, two, 0.5) == 2, "two disjoint contour loops");

        // --- Outer shell + oppositely wound cavity shell => holed cap. ---
        Src holed = holedShellSrc();
        Geometry holedGeo = buildSourceGeometry("topo-holed", holed);
        SweptSectionNode holedNode = new SweptSectionNode("topo-holed", holedGeo, holed.nvec, 0.0,
                testMaterial("holed-cap"));
        checkCapClosed(c, holedNode, holed, 0.0, "holed");
        int cycles = boundaryCycleCount(holedNode, holed, 0.0);
        c.check(cycles == 2, "outer loop plus cavity hole give two boundary cycles (got " + cycles + ")");
        double outerOnly = referenceCapArea(outerOnlySrc(), 0.0);
        double holedArea = meshArea(holedNode.getCapGeometry().getMesh());
        c.check(holedArea < outerOnly - 0.05, "cavity removes area: holed=" + holedArea + " outer=" + outerOnly);
        c.check(Math.abs(holedArea - referenceCapArea(holed, 0.0)) < 2e-3 * outerOnly + 1e-5,
                "holed cap area matches outer-minus-inner reference");

        // --- Collinear boundary points: a triangular prism whose side faces
        //     are coplanar triangle pairs split by diagonals.  A tilted sweep
        //     plane cuts each side plane in a line that passes through the
        //     diagonal cut point, so three contour points are exactly
        //     collinear; every segment must remain a paired constraint (no
        //     T-junction, no dropped boundary vertex). ---
        Src prism = collinearPrismSrc();
        Geometry prismGeo = buildSourceGeometry("topo-prism", prism);
        SweptSectionNode prismNode = new SweptSectionNode("topo-prism-node", prismGeo,
                prism.nvec, 1.0, testMaterial("prism-cap"));
        checkCapClosed(c, prismNode, prism, 1.0, "collinear-prism");
        c.check(boundaryCycleCount(prismNode, prism, 1.0) == 1, "prism section is one hexagon loop");
        c.check(prismNode.getCapGeometry().getMesh().getTriangleCount() >= 4,
                "collinear hexagon triangulated without Steiner points");
        c.check(prismNode.getLastUpdateStats().fullBuilds == 1, "prism constructor full build");

        // --- Source world transform is baked: translate the source Geometry;
        //     the node works in world coordinates and the cap shape is
        //     translation-invariant while the reference uses world positions.
        Geometry movedSource = buildSourceGeometry("topo-moved-source", tetra);
        movedSource.setLocalTranslation(10f, -5f, 3f);
        movedSource.updateGeometricState();
        double[][] movedWorld = new double[4][3];
        for (int v = 0; v < 4; v++) {
            for (int k = 0; k < 3; k++) {
                movedWorld[v][k] = tetra.dpos[v][k] + new double[]{10.0, -5.0, 3.0}[k];
            }
        }
        Src worldTetra = new Src(movedWorld, tetra.tris, tetra.normal);
        SweptSectionNode movedNode = new SweptSectionNode("topo-moved", movedSource,
                tetra.nvec, 9.1, testMaterial("moved-cap"));
        c.check(Math.abs(meshArea(movedNode.getCapGeometry().getMesh()) - expectedArea) < 1e-6,
                "translated source keeps the same cap area");
        checkCapClosed(c, movedNode, worldTetra, 9.1, "translated-source");
        float[][] movedCap = readPositions(movedNode.getCapGeometry().getMesh());
        Vector3f movedCentroid = new Vector3f();
        int movedCorners = 0;
        for (int[] tri : readTriangles(movedNode.getCapGeometry().getMesh())) {
            for (int idx : tri) {
                movedCentroid.addLocal(movedCap[idx][0], movedCap[idx][1], movedCap[idx][2]);
                movedCorners++;
            }
        }
        movedCentroid.divideLocal(movedCorners);
        c.check(Math.abs(movedCentroid.x - 10.0333333) < 1e-3f
                        && Math.abs(movedCentroid.y + 4.9833333) < 1e-3f
                        && Math.abs(movedCentroid.z - 3.0111111) < 1e-3f,
                "cap centroid follows the baked world translation: " + movedCentroid);

        // --- Validation: invalid input rejected before publication. ---
        expectRejected(c, () -> new SweptSectionNode("bad-normal", buildSourceGeometry("bn", tetra),
                new Vector3f(0, 0, 0), 0.1, testMaterial("x")), "zero normal rejected");
        expectRejected(c, () -> new SweptSectionNode("nan-offset", buildSourceGeometry("no", tetra),
                tetra.nvec, Double.NaN, testMaterial("x")), "non-finite offset rejected");
        expectRejected(c, () -> new SweptSectionNode("inf-normal", buildSourceGeometry("inf", tetra),
                new Vector3f(Float.POSITIVE_INFINITY, 1, 1), 0.1, testMaterial("x")), "infinite normal rejected");
        Src nonManifold = nonManifoldSrc();
        expectRejected(c, () -> new SweptSectionNode("nonmanifold", buildSourceGeometry("nm", nonManifold),
                nonManifold.nvec, 0.5, testMaterial("x")), "non-manifold source rejected");

        // --- Backward advance rejected and node stays usable. ---
        SweptSectionNode retry = new SweptSectionNode("retry", buildSourceGeometry("retry-src", tetra),
                tetra.nvec, 0.1, testMaterial("retry-cap"));
        retry.advanceTo(0.2);
        double areaAt02 = meshArea(retry.getCapGeometry().getMesh());
        expectRejected(c, () -> retry.advanceTo(0.15), "backward advance rejected");
        c.check(Math.abs(meshArea(retry.getCapGeometry().getMesh()) - areaAt02) < 1e-9, "rejected advance leaves mesh intact");
        c.check(Math.abs(retry.getKineticCap().getCurrentOffset() - 0.2 / Math.sqrt(14.0)) < 1e-9, "offset unchanged after rejection");
        retry.advanceTo(0.3);
        checkCapClosed(c, retry, tetra, 0.3, "after-failure-continue");
        c.check(retry.getLastUpdateStats().fullBuilds == 0, "legal advance after rejection has no full build");

        // --- Node is a Node with two named children geometries. ---
        c.check(node.getChild(0) == surfGeo || node.getChild(1) == surfGeo, "surface attached under node");
        c.check(node.getChild(0) == capGeo || node.getChild(1) == capGeo, "cap attached under node");
    }

    interface ThrowingRunnable {
        void run() throws Exception;
    }

    static void expectRejected(TaskChecks c, ThrowingRunnable action, String message) {
        try {
            action.run();
            c.check(false, message + " (no exception)");
        } catch (IllegalArgumentException | IllegalStateException e) {
            c.check(true, message + " -> " + e.getClass().getSimpleName());
        } catch (Exception e) {
            c.check(false, message + " but threw " + e);
        }
    }

    // Two distinct Z-tetra shells side by side (same height range, no contact).
    static Src twoShellsSrc() {
        double[][] base = {
                {0, 0, 0}, {1, 0, 0.2}, {0, 1, 0.4}, {0, 0, 1}
        };
        double[][] p = new double[8][3];
        int[][] t = new int[8][3];
        for (int i = 0; i < 4; i++) {
            p[i] = base[i].clone();
            p[i + 4] = new double[]{base[i][0] + 6.0, base[i][1], base[i][2]};
        }
        int[][] baseT = {{0, 2, 1}, {0, 1, 3}, {0, 3, 2}, {1, 2, 3}};
        for (int k = 0; k < 4; k++) {
            t[k] = baseT[k].clone();
            t[k + 4] = new int[]{baseT[k][0] + 4, baseT[k][1] + 4, baseT[k][2] + 4};
        }
        return new Src(p, t, new double[]{0, 0, 1});
    }

    // The kinetic fixture outer shell plus a 0.4-scaled, reversed-winding inner
    // shell centered at the origin (fixture heights are symmetric about 0).
    static Src holedShellSrc() throws Exception {
        Src outer = loadFixture();
        int n = outer.fpos.length;
        double[][] p = new double[2 * n][3];
        int[][] t = new int[2 * outer.tris.length][3];
        for (int i = 0; i < n; i++) {
            p[i] = outer.dpos[i].clone();
            p[i + n] = new double[]{outer.dpos[i][0] * 0.4, outer.dpos[i][1] * 0.4, outer.dpos[i][2] * 0.4};
        }
        for (int k = 0; k < outer.tris.length; k++) {
            t[k] = outer.tris[k].clone();
            int[] tr = outer.tris[k];
            // reversed winding for the cavity shell
            t[outer.tris.length + k] = new int[]{tr[0] + n, tr[2] + n, tr[1] + n};
        }
        return new Src(p, t, outer.normal);
    }

    static Src outerOnlySrc() throws Exception {
        return loadFixture();
    }

    // A closed tetra plus an extra triangle sharing one of its edges => edge
    // with three incident faces (non-manifold).
    static Src nonManifoldSrc() {
        double[][] p = {
                {0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1},
                {1, 1, 1}
        };
        int[][] t = {
                {0, 2, 1}, {0, 1, 3}, {0, 3, 2}, {1, 2, 3},
                {1, 2, 4} // shares edge (1,2) with tetra face (1,2,3)
        };
        return new Src(p, t, new double[]{0, 0, 1});
    }

    // Triangular prism extruded along X with each rectangular side split by a
    // diagonal.  The slightly tilted normal keeps all vertex heights distinct
    // while the section at offset 1 still produces exact collinear triples on
    // every side plane.
    static Src collinearPrismSrc() {
        double[][] p = {
                {0, 0, 0},   // 0 A0
                {0, 1, 0},   // 1 B0
                {0, 0, 1},   // 2 C0
                {2, 0, 0},   // 3 A1
                {2, 1, 0},   // 4 B1
                {2, 0, 1}    // 5 C1
        };
        int[][] t = {
                {0, 2, 1},       // x=0 end cap (outward -X)
                {3, 4, 5},       // x=2 end cap (outward +X)
                {0, 1, 4},       // side z=0, half 1
                {0, 4, 3},       // side z=0, half 2 (diagonal 0-4)
                {0, 5, 2},       // side y=0, half 1
                {0, 3, 5},       // side y=0, half 2 (diagonal 0-5)
                {1, 2, 5},       // side BC, half 1
                {1, 5, 4}        // side BC, half 2 (diagonal 1-5)
        };
        return new Src(p, t, new double[]{1.0, 0.13, 0.07});
    }

    // ==================================================================
    // Group: kinetic
    // ==================================================================

    public static void kinetic(TaskChecks c) throws Exception {
        Src fixture = loadFixture();
        c.check(fixture.fpos.length == 6 && fixture.tris.length == 8, "kinetic fixture loaded (6 verts, 8 tris)");
        c.check(Math.abs(fixture.nw[2] - 1.0) < 1e-12, "fixture normal is +Z");

        // --- The mandated no-source-vertex advance that MUST flip. ----------
        Geometry fixtureGeo = buildSourceGeometry("kinetic-fixture", fixture);
        SweptSectionNode kineticNode = new SweptSectionNode("kinetic", fixtureGeo,
                fixture.nvec, -0.7, testMaterial("kinetic-cap"));
        checkCapClosed(c, kineticNode, fixture, -0.7, "fixture-init");
        java.util.Set<String> edgesAtStart = labeledTriangleSet(kineticNode, fixture, -0.7);
        int capTriAtStart = kineticNode.getCapGeometry().getMesh().getTriangleCount();
        c.check(capTriAtStart == 4, "fixture initial hexagon cap has 4 triangles");

        kineticNode.advanceTo(0.7);
        SweptSectionNode.UpdateStats ks = kineticNode.getLastUpdateStats();
        c.check(ks.sourceVertexEvents == 0, "fixture -0.7..0.7 crosses no source vertex");
        c.check(ks.sourceTriangleTests == 0, "event-free kinetic advance tests no source triangles");
        c.check(ks.fullBuilds == 0, "kinetic advance performs no full build");
        c.check(ks.certificateEvents >= 1, "moving certificates fire (certificateEvents=" + ks.certificateEvents + ")");
        c.check(ks.edgeFlips >= 1, "kinetic flip performed (edgeFlips=" + ks.edgeFlips + ")");
        checkCapClosed(c, kineticNode, fixture, 0.7, "fixture-final");

        java.util.Set<String> edgesAtEnd = labeledTriangleSet(kineticNode, fixture, 0.7);
        c.check(!edgesAtStart.equals(edgesAtEnd), "kinetic flip changes cap connectivity");
        // Exactly one diagonal swap in this event-free interval: one flip
        // replaces the two triangles around the old diagonal, so the labeled
        // triangle-set symmetric difference is four records (two removed,
        // two added).
        int symmetric = 0;
        for (String s : edgesAtStart) {
            if (!edgesAtEnd.contains(s)) {
                symmetric++;
            }
        }
        for (String s : edgesAtEnd) {
            if (!edgesAtStart.contains(s)) {
                symmetric++;
            }
        }
        c.check(symmetric == 4, "single local diagonal swap (changed triangle records=" + symmetric + ")");
        c.check(kineticNode.getKineticCap().getTriangleCount() == 4, "hexagon cap keeps four triangles through the flip");

        // --- Big multi-event advance vs stepped advance on ONE shared source.
        Geometry sharedGeo = buildSourceGeometry("shared-fixture", fixture);
        SweptSectionNode big = new SweptSectionNode("big", sharedGeo, fixture.nvec, -3.4, testMaterial("big-cap"));
        big.advanceTo(3.4);
        SweptSectionNode.UpdateStats bs = big.getLastUpdateStats();
        c.check(bs.sourceVertexEvents == 4, "big sweep crosses four fixture vertex events (got " + bs.sourceVertexEvents + ")");
        c.check(bs.sourceTriangleTests == 16, "star-only source tests: 4 events * 4 star faces (got " + bs.sourceTriangleTests + ")");
        c.check(bs.fullBuilds == 0, "big advance has no full build");
        checkCapClosed(c, big, fixture, 3.4, "big-final");

        SweptSectionNode step = new SweptSectionNode("step", sharedGeo, fixture.nvec, -3.4, testMaterial("step-cap"));
        double[] stepOffsets = {-2.6, -1.6, -0.6, 0.4, 1.6, 2.6, 3.4};
        long summedVertexEvents = 0;
        long summedSourceTests = 0;
        for (double o : stepOffsets) {
            step.advanceTo(o);
            SweptSectionNode.UpdateStats ss = step.getLastUpdateStats();
            summedVertexEvents += ss.sourceVertexEvents;
            summedSourceTests += ss.sourceTriangleTests;
            checkCapClosed(c, step, fixture, o, "fixture-step-" + o);
            c.check(step.getKineticCap().getTriangleCount() == step.getCapGeometry().getMesh().getTriangleCount(),
                    "kinetic count live at step " + o);
        }
        c.check(summedVertexEvents == 4, "stepped sweep crosses the same four events");
        c.check(summedSourceTests == 16, "stepped star tests total 16");
        java.util.Set<String> bigLabels = labeledTriangleSet(big, fixture, 3.4);
        java.util.Set<String> stepLabels = labeledTriangleSet(step, fixture, 3.4);
        c.check(bigLabels.equals(stepLabels), "big-step and stepped sweeps converge to identical labeled topology");
        c.check(Math.abs(meshArea(big.getCapGeometry().getMesh()) - meshArea(step.getCapGeometry().getMesh())) < 1e-8,
                "big and stepped final cap areas equal");
        // The two nodes share the one source instance and leave it intact.
        c.check(big.getSurfaceGeometry().getMesh() != step.getSurfaceGeometry().getMesh(), "nodes own distinct output meshes");
        c.check(sharedGeo.getMesh().getTriangleCount() == 8, "shared source mesh unchanged by two nodes");

        // --- Handle (genus) ring split / merge on a coarse torus. ----------
        Src torus = torusSrc(0.13, 0.07, 10, 6, 0.7);
        Geometry torusGeo = buildSourceGeometry("torus-handle", torus);
        SweptSectionNode torusStep = new SweptSectionNode("torus-step", torusGeo,
                torus.nvec, -0.9, testMaterial("torus-cap"));
        checkCapClosed(c, torusStep, torus, -0.9, "torus-init");
        int maxCycles = boundaryCycleCount(torusStep, torus, -0.9);
        int minCycles = maxCycles;
        double[] torusOffsets = {-0.6, -0.3, 0.0, 0.3, 0.6, 0.9};
        for (double o : torusOffsets) {
            torusStep.advanceTo(o);
            checkCapClosed(c, torusStep, torus, o, "torus-step-" + o);
            int cycles = boundaryCycleCount(torusStep, torus, o);
            maxCycles = Math.max(maxCycles, cycles);
            minCycles = Math.min(minCycles, cycles);
        }
        c.check(maxCycles >= 2, "handle sweep exhibits ring split (max boundary cycles=" + maxCycles + ")");
        c.check(boundaryCycleCount(torusStep, torus, 0.9) <= 1, "handle rings merge/close by the top offset");
        c.check(torusStep.getLastUpdateStats().sourceVertexEvents > 0, "torus sweep crosses source vertex events");

        // Big torus advance on a second node sharing the torus source.
        SweptSectionNode torusBig = new SweptSectionNode("torus-big", torusGeo,
                torus.nvec, -0.9, testMaterial("torus-big-cap"));
        torusBig.advanceTo(0.9);
        checkCapClosed(c, torusBig, torus, 0.9, "torus-big-final");
        c.check(labeledTriangleSet(torusBig, torus, 0.9).equals(labeledTriangleSet(torusStep, torus, 0.9)),
                "torus big and stepped converge to identical labeled topology");

        // --- reset rebuilds the start point with stable identities. --------
        SweptSectionNode resetNode = step; // the fixture stepped node is at 3.4
        Geometry capG = resetNode.getCapGeometry();
        Mesh capM = capG.getMesh();
        KineticCap kc = resetNode.getKineticCap();
        resetNode.reset(-0.7);
        SweptSectionNode.UpdateStats rs = resetNode.getLastUpdateStats();
        c.check(rs.fullBuilds == 1 && rs.sourceTriangleTests == 8, "reset performs a full build over all source faces");
        c.check(resetNode.getCapGeometry() == capG && resetNode.getCapGeometry().getMesh() == capM,
                "reset retains cap Geometry/Mesh identity");
        c.check(resetNode.getKineticCap() == kc, "reset retains KineticCap identity");
        checkCapClosed(c, resetNode, fixture, -0.7, "after-reset");
        c.check(labeledTriangleSet(resetNode, fixture, -0.7).equals(edgesAtStart),
                "reset reproduces the fresh -0.7 cap topology");
        resetNode.advanceTo(0.7);
        checkCapClosed(c, resetNode, fixture, 0.7, "after-reset-advance");
        c.check(resetNode.getLastUpdateStats().fullBuilds == 0, "advance after reset is incremental");

        // --- Failure then continue (non-finite target + backward). ---------
        Src tetra = tetraSrc();
        SweptSectionNode failNode = new SweptSectionNode("fail", buildSourceGeometry("fail-src", tetra),
                tetra.nvec, 0.1, testMaterial("fail-cap"));
        failNode.advanceTo(0.2);
        double areaBeforeFail = meshArea(failNode.getCapGeometry().getMesh());
        expectRejected(c, () -> failNode.advanceTo(Double.NaN), "NaN advance rejected");
        expectRejected(c, () -> failNode.advanceTo(0.19), "backward advance rejected");
        c.check(Math.abs(meshArea(failNode.getCapGeometry().getMesh()) - areaBeforeFail) < 1e-9,
                "failed advances do not publish a partial mesh");
        c.check(Math.abs(failNode.getKineticCap().getCurrentOffset() - 0.2 / Math.sqrt(14.0)) < 1e-9,
                "kinetic offset stays at last good position");
        failNode.advanceTo(0.25);
        checkCapClosed(c, failNode, tetra, 0.25, "fail-then-continue");
        c.check(failNode.getLastUpdateStats().fullBuilds == 0, "continue after failure uses incremental path");

        // --- Component birth (empty -> loop at the lowest vertex event) and
        //     death (loop -> empty after the highest vertex event). --------
        Src birthFixture = loadFixture();
        SweptSectionNode birthNode = new SweptSectionNode("birth",
                buildSourceGeometry("birth-src", birthFixture), birthFixture.nvec, -5.5,
                testMaterial("birth-cap"));
        c.check(birthNode.getCapGeometry().getMesh().getTriangleCount() == 0, "below the shell the cap is empty");
        c.check(birthNode.getSurfaceGeometry().getMesh().getTriangleCount() == 0, "below the shell the surface is empty");
        checkCapClosed(c, birthNode, birthFixture, -5.5, "birth-empty");
        birthNode.advanceTo(-3.4); // crosses the lowest vertex height -4
        c.check(birthNode.getLastUpdateStats().sourceVertexEvents == 1, "birth crosses exactly one vertex");
        c.check(birthNode.getCapGeometry().getMesh().getTriangleCount() == 2, "the first loop is a quad cap");
        checkCapClosed(c, birthNode, birthFixture, -3.4, "birth-after-event");
        birthNode.advanceTo(5.5); // crosses the remaining five events, ending above the shell
        SweptSectionNode.UpdateStats deathStats = birthNode.getLastUpdateStats();
        c.check(deathStats.sourceVertexEvents == 5, "death sweep crosses the remaining five heights (got "
                + deathStats.sourceVertexEvents + ")");
        c.check(birthNode.getCapGeometry().getMesh().getTriangleCount() == 0, "above the shell the cap is empty again");
        // The kept trailing half-space now contains the whole closed source
        // front, so the surface republishes all eight source triangles.
        c.check(birthNode.getSurfaceGeometry().getMesh().getTriangleCount() == fixture.tris.length,
                "above the shell the surface is the complete source front ("
                        + birthNode.getSurfaceGeometry().getMesh().getTriangleCount() + ")");
        checkCapClosed(c, birthNode, birthFixture, 5.5, "death-empty");
        c.check(birthNode.getLastUpdateStats().fullBuilds == 0, "birth/death advances never full-build the cap");
    }

    // ==================================================================
    // Group: scene (real scene update + native collision + example artifact)
    // ==================================================================

    public static void scene(TaskChecks c) throws Exception {
        Src tetra = tetraSrc();
        Geometry source = buildSourceGeometry("scene-source", tetra);
        Node root = new Node("scene-root");
        root.attachChild(source); // original source stays in its own scene branch

        Material capMaterial = testMaterial("scene-cap");
        SweptSectionNode node = new SweptSectionNode("scene-section",
                buildSourceGeometry("scene-section-source", tetra), tetra.nvec, 0.1, capMaterial);
        root.attachChild(node);
        root.updateGeometricState();

        // --- Native ray pickup of the cap through the Node collideWith. -----
        Mesh capMesh = node.getCapGeometry().getMesh();
        float[][] cp = readPositions(capMesh);
        int[][] ct = readTriangles(capMesh);
        Vector3f centroid = new Vector3f();
        for (int[] tri : ct) {
            for (int idx : tri) {
                centroid.addLocal(cp[idx][0], cp[idx][1], cp[idx][2]);
            }
        }
        centroid.divideLocal(ct.length * 3f);
        Vector3f uvec = new Vector3f((float) tetra.nw[0], (float) tetra.nw[1], (float) tetra.nw[2]).normalizeLocal();
        Vector3f capRayOrigin = centroid.add(uvec.mult(2.0f));
        Ray capRay = new Ray(capRayOrigin, uvec.negate());
        capRay.getDirection().normalizeLocal();

        CollisionResults rootHits = new CollisionResults();
        root.collideWith(capRay, rootHits);
        c.check(rootHits.size() > 0, "root Node ray hits the closed section");
        CollisionResults capHits = new CollisionResults();
        node.getCapGeometry().collideWith(capRay, capHits);
        c.check(capHits.size() > 0, "cap Geometry native ray hits");
        boolean capPicked = false;
        for (int i = 0; i < rootHits.size(); i++) {
            if (rootHits.getCollision(i).getGeometry() == node.getCapGeometry()) {
                capPicked = true;
                Vector3f contact = rootHits.getCollision(i).getContactPoint();
                c.check(contact.distance(centroid) < 2e-3f, "cap contact lies at the current cap plane/centroid");
            }
        }
        c.check(capPicked, "Node collision resolves to the cap Geometry");

        // --- Native ray pickup of the side (surface) Geometry. ------------
        Mesh surfMesh = node.getSurfaceGeometry().getMesh();
        Vector3f a = new Vector3f();
        Vector3f b = new Vector3f();
        Vector3f d = new Vector3f();
        surfMesh.getTriangle(0, a, b, d);
        Vector3f faceCenter = a.add(b).add(d).multLocal(1f / 3f);
        Vector3f faceNormal = b.subtract(a).cross(d.subtract(a)).normalizeLocal();
        Ray surfaceRay = new Ray(faceCenter.add(faceNormal.mult(1.5f)), faceNormal.negate());
        surfaceRay.getDirection().normalizeLocal();
        CollisionResults surfHits = new CollisionResults();
        node.collideWith(surfaceRay, surfHits);
        boolean surfacePicked = false;
        for (int i = 0; i < surfHits.size(); i++) {
            if (surfHits.getCollision(i).getGeometry() == node.getSurfaceGeometry()) {
                surfacePicked = true;
                Vector3f contact = surfHits.getCollision(i).getContactPoint();
                c.check(contact.distance(faceCenter) < 2e-3f, "surface contact lies on the clipped source face");
            }
        }
        c.check(surfacePicked, "Node collision resolves to the surface Geometry");

        // --- Advance forces bounds + BIH refresh; ray reads new mesh. -----
        Vector3f oldCentroid = centroid.clone();
        node.advanceTo(0.2);
        root.updateGeometricState();
        float[][] cp2 = readPositions(node.getCapGeometry().getMesh());
        int[][] ct2 = readTriangles(node.getCapGeometry().getMesh());
        Vector3f newCentroid = new Vector3f();
        for (int[] tri : ct2) {
            for (int idx : tri) {
                newCentroid.addLocal(cp2[idx][0], cp2[idx][1], cp2[idx][2]);
            }
        }
        newCentroid.divideLocal(ct2.length * 3f);
        c.check(newCentroid.distance(oldCentroid) > 0.02f, "cap moved after advance (centroid changed by "
                + newCentroid.distance(oldCentroid) + ")");
        Vector3f newCapOrigin = newCentroid.add(uvec.mult(2.0f));
        Ray newCapRay = new Ray(newCapOrigin, uvec.negate());
        newCapRay.getDirection().normalizeLocal();
        CollisionResults newHits = new CollisionResults();
        node.collideWith(newCapRay, newHits);
        c.check(newHits.size() > 0, "ray after advance hits refreshed cap");
        boolean newCapContact = false;
        for (int i = 0; i < newHits.size(); i++) {
            if (newHits.getCollision(i).getGeometry() == node.getCapGeometry()) {
                Vector3f contact = newHits.getCollision(i).getContactPoint();
                c.check(contact.distance(newCentroid) < 2e-3f, "post-advance cap contact matches new mesh (no stale BIH)");
                newCapContact = true;
            }
        }
        c.check(newCapContact, "post-advance cap ray picks cap");
        c.check(node.getCapGeometry().getWorldBound() != null, "cap world bound available after scene update");
        if (node.getCapGeometry().getWorldBound() instanceof com.jme3.bounding.BoundingBox bb) {
            Vector3f center = new Vector3f();
            Vector3f extent = new Vector3f();
            bb.getCenter(center);
            bb.getExtent(extent);
            for (float[] p : cp2) {
                c.check(Math.abs(p[0] - center.x) <= extent.x + 1e-3f
                                && Math.abs(p[1] - center.y) <= extent.y + 1e-3f
                                && Math.abs(p[2] - center.z) <= extent.z + 1e-3f,
                        "cap bounding box contains current vertex");
            }
        }

        // --- Original source stays unchanged and still collides natively. --
        c.check(source.getMesh().getTriangleCount() == 4, "original source still has four triangles");
        Ray sourceRay = new Ray(new Vector3f(2, 0.1f, 0.1f), new Vector3f(-1, 0, 0));
        CollisionResults sourceHits = new CollisionResults();
        source.collideWith(sourceRay, sourceHits);
        c.check(sourceHits.size() > 0, "original source ray still hits");
        float sourceX = sourceHits.getClosestCollision().getContactPoint().x;
        c.check(Math.abs(sourceX - 0.8f) < 1e-5f, "original uncut source surface at x=0.8 (got " + sourceX + ")");

        // --- Validate the artifact written by SweptSectionExample. --------
        String demoPath = System.getenv("TASK_DEMO_OUTPUT");
        if (demoPath == null || demoPath.isBlank()) {
            demoPath = System.getProperty("task.demo.output", "");
        }
        if (!demoPath.isBlank() && Files.exists(Path.of(demoPath))) {
            Map<String, Object> demo = jsonMap(Files.readString(Path.of(demoPath)));
            List<Object> frames = jsonList(demo.get("frames"));
            c.check(frames.size() >= 3, "example JSON has three frames");
            double[] expectedOffsets = {-0.7, 0.0, 0.7};
            for (int i = 0; i < Math.min(3, frames.size()); i++) {
                @SuppressWarnings("unchecked")
                Map<String, Object> frame = (Map<String, Object>) frames.get(i);
                double off = ((Number) frame.get("offset")).doubleValue();
                c.check(Math.abs(off - expectedOffsets[i]) < 1e-9, "example frame " + i + " offset " + off);
                c.check(((Number) frame.get("capTriangleCount")).intValue() > 0, "example frame has real cap mesh");
                c.check(((Number) frame.get("surfaceTriangleCount")).intValue() > 0, "example frame has real surface mesh");
                Map<String, Object> collision = (Map<String, Object>) frame.get("collision");
                c.check(((Number) collision.get("hits")).intValue() > 0, "example frame records real collision hits");
                Map<String, Object> stats = (Map<String, Object>) frame.get("stats");
                c.check(stats.containsKey("fullBuilds") && stats.containsKey("certificateEvents")
                                && stats.containsKey("edgeFlips") && stats.containsKey("sourceVertexEvents")
                                && stats.containsKey("sourceTriangleTests"),
                        "example frame records all five stats");
                if (i == 2) {
                    c.check(((Number) stats.get("certificateEvents")).intValue() >= 1,
                            "example final frame captures the kinetic flip event");
                    c.check(((Number) stats.get("edgeFlips")).intValue() >= 1,
                            "example final frame records a real flip");
                }
            }
        }
    }
}
