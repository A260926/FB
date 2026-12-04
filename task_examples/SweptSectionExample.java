import com.jme3.collision.CollisionResults;
import com.jme3.material.Material;
import com.jme3.material.MaterialDef;
import com.jme3.math.Ray;
import com.jme3.math.Vector3f;
import com.jme3.scene.Geometry;
import com.jme3.scene.Mesh;
import com.jme3.scene.VertexBuffer;
import com.jme3.scene.section.SweptSectionNode;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

/**
 * Windowless example for {@link SweptSectionNode}.
 *
 * <p>Builds the supplied kinetic-fixture closed shell (the same
 * {@code task_support/kinetic-fixture.json} input used by the regression
 * suite), creates one {@code SweptSectionNode} and records the real published
 * mesh, a native ray collision and the per-operation event statistics at three
 * successive offsets (-0.7, 0.0, 0.7).  The last step crosses the moving
 * incircle flip without crossing a source vertex.
 *
 * <p>Usage: {@code java ... SweptSectionExample <output-json-path>}
 * (the {@code TASK_DEMO_OUTPUT} environment variable is used when no argument
 * is given).  No window, GPU or extra dependency is required.
 */
public final class SweptSectionExample {

    // task_support/kinetic-fixture.json (closed convex triangulated shell,
    // Float32-exact positions, distinct Z heights).
    private static final double[][] VERTICES = {
            {1.3513442277908325, 2.4411797523498535, 1.0},
            {-1.2574893236160278, -2.3956308364868164, -1.0},
            {0.9250598549842834, 1.4494094848632812, 2.0},
            {-0.9454875588417053, -1.226650595664978, -2.0},
            {-0.528259813785553, -0.5117799639701843, 4.0},
            {0.48227041959762573, 0.5633481740951538, -4.0}
    };

    private static final int[][] TRIANGLES = {
            {0, 4, 2}, {0, 2, 5}, {0, 3, 4}, {0, 5, 3},
            {1, 2, 4}, {1, 5, 2}, {1, 4, 3}, {1, 3, 5}
    };

    private static final double[] OFFSETS = {-0.7, 0.0, 0.7};

    private SweptSectionExample() {
    }

    public static void main(String[] args) throws Exception {
        String outputPath = args.length > 0 ? args[0] : System.getenv("TASK_DEMO_OUTPUT");
        if (outputPath == null || outputPath.isBlank()) {
            outputPath = "swept-section-example.json";
        }

        Mesh sourceMesh = buildSourceMesh();
        Geometry source = new Geometry("example-fixture-source", sourceMesh);
        source.setMaterial(material("example-source-material"));
        source.updateGeometricState();

        Vector3f normal = new Vector3f(0f, 0f, 1f);
        Material capMaterial = material("example-cap-material");
        SweptSectionNode node = new SweptSectionNode("example-swept-section", source, normal,
                OFFSETS[0], capMaterial);

        List<String> frames = new ArrayList<>();
        for (int i = 0; i < OFFSETS.length; i++) {
            if (i > 0) {
                node.advanceTo(OFFSETS[i]);
            }
            node.updateGeometricState();
            frames.add(frameJson(node, OFFSETS[i], i));
        }

        String json = "{\n"
                + "  \"example\": \"SweptSectionExample\",\n"
                + "  \"source\": \"task_support/kinetic-fixture.json\",\n"
                + "  \"normal\": [0.0, 0.0, 1.0],\n"
                + "  \"frames\": [\n"
                + String.join(",\n", frames)
                + "\n  ]\n"
                + "}\n";
        Path out = Path.of(outputPath);
        if (out.getParent() != null) {
            Files.createDirectories(out.getParent());
        }
        Files.writeString(out, json);
        System.out.println("SWEPT_SECTION_EXAMPLE_OK frames=" + OFFSETS.length + " output=" + out.toAbsolutePath()
                + " finalCapTriangles=" + node.getCapGeometry().getMesh().getTriangleCount()
                + " finalStats(cert=" + node.getLastUpdateStats().certificateEvents
                + ",flips=" + node.getLastUpdateStats().edgeFlips + ")");
    }

    private static String frameJson(SweptSectionNode node, double offset, int frameIndex) {
        Mesh capMesh = node.getCapGeometry().getMesh();
        Mesh surfMesh = node.getSurfaceGeometry().getMesh();
        double normalizedOffset = offset / normalLength(new Vector3f(0f, 0f, 1f));

        double capArea = meshArea(capMesh);
        Vector3f centroid = capVertexCentroid(capMesh);
        Vector3f u = new Vector3f(0f, 0f, 1f);
        Ray capRay = new Ray(centroid.add(u.mult(2.0f)), u.negate());
        capRay.getDirection().normalizeLocal();
        CollisionResults results = new CollisionResults();
        node.collideWith(capRay, results);
        int hits = results.size();
        String closestGeometry = "none";
        double[] contact = null;
        if (hits > 0) {
            var closest = results.getClosestCollision();
            if (closest.getGeometry() != null) {
                closestGeometry = closest.getGeometry().getName();
            }
            Vector3f cp = closest.getContactPoint();
            contact = new double[]{cp.x, cp.y, cp.z};
        }

        SweptSectionNode.UpdateStats stats = node.getLastUpdateStats();

        StringBuilder sb = new StringBuilder();
        sb.append("    {\n");
        sb.append("      \"frame\": ").append(frameIndex).append(",\n");
        sb.append("      \"offset\": ").append(num(offset)).append(",\n");
        sb.append("      \"normalizedOffset\": ").append(num(normalizedOffset)).append(",\n");
        sb.append("      \"capTriangleCount\": ").append(capMesh.getTriangleCount()).append(",\n");
        sb.append("      \"capVertexCount\": ").append(capMesh.getVertexCount()).append(",\n");
        sb.append("      \"surfaceTriangleCount\": ").append(surfMesh.getTriangleCount()).append(",\n");
        sb.append("      \"capArea\": ").append(num(capArea)).append(",\n");
        sb.append("      \"capTriangles\": [");
        Vector3f a = new Vector3f();
        Vector3f b = new Vector3f();
        Vector3f c = new Vector3f();
        for (int t = 0; t < capMesh.getTriangleCount(); t++) {
            capMesh.getTriangle(t, a, b, c);
            if (t > 0) {
                sb.append(',');
            }
            sb.append('[')
              .append(num(a.x)).append(',').append(num(a.y)).append(',').append(num(a.z)).append(',')
              .append(num(b.x)).append(',').append(num(b.y)).append(',').append(num(b.z)).append(',')
              .append(num(c.x)).append(',').append(num(c.y)).append(',').append(num(c.z))
              .append(']');
        }
        sb.append("],\n");
        sb.append("      \"collision\": {\n");
        sb.append("        \"rayOrigin\": [").append(num(centroid.x + 2.0f)).append(',')
          .append(num(centroid.y)).append(',').append(num(centroid.z + 0.0f)).append("],\n");
        sb.append("        \"rayDirection\": [0.0, 0.0, -1.0],\n");
        sb.append("        \"hits\": ").append(hits).append(",\n");
        sb.append("        \"closestGeometry\": \"").append(closestGeometry).append("\",\n");
        sb.append("        \"contactPoint\": ");
        if (contact == null) {
            sb.append("null");
        } else {
            sb.append('[').append(num(contact[0])).append(',').append(num(contact[1])).append(',')
              .append(num(contact[2])).append(']');
        }
        sb.append('\n');
        sb.append("      },\n");
        sb.append("      \"stats\": {\n");
        sb.append("        \"fullBuilds\": ").append(stats.fullBuilds).append(",\n");
        sb.append("        \"sourceTriangleTests\": ").append(stats.sourceTriangleTests).append(",\n");
        sb.append("        \"certificateEvents\": ").append(stats.certificateEvents).append(",\n");
        sb.append("        \"edgeFlips\": ").append(stats.edgeFlips).append(",\n");
        sb.append("        \"sourceVertexEvents\": ").append(stats.sourceVertexEvents).append("\n");
        sb.append("      }\n");
        sb.append("    }");
        return sb.toString();
    }

    private static Mesh buildSourceMesh() {
        float[] positions = new float[VERTICES.length * 3];
        for (int i = 0; i < VERTICES.length; i++) {
            for (int k = 0; k < 3; k++) {
                positions[i * 3 + k] = (float) VERTICES[i][k];
            }
        }
        int[] indices = new int[TRIANGLES.length * 3];
        for (int t = 0; t < TRIANGLES.length; t++) {
            for (int k = 0; k < 3; k++) {
                indices[t * 3 + k] = TRIANGLES[t][k];
            }
        }
        Mesh mesh = new Mesh();
        mesh.setBuffer(VertexBuffer.Type.Position, 3, positions);
        mesh.setBuffer(VertexBuffer.Type.Index, 3, indices);
        mesh.updateBound();
        return mesh;
    }

    private static Material material(String name) {
        return new Material(new MaterialDef(null, name));
    }

    private static double normalLength(Vector3f n) {
        return Math.sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
    }

    private static double meshArea(Mesh mesh) {
        Vector3f a = new Vector3f();
        Vector3f b = new Vector3f();
        Vector3f c = new Vector3f();
        double area = 0;
        for (int t = 0; t < mesh.getTriangleCount(); t++) {
            mesh.getTriangle(t, a, b, c);
            area += b.subtract(a).cross(c.subtract(a)).length() * 0.5;
        }
        return area;
    }

    /** Average of the unique Position-buffer vertices (the welded cap slots). */
    private static Vector3f capVertexCentroid(Mesh mesh) {
        var pb = mesh.getFloatBuffer(VertexBuffer.Type.Position);
        int vertices = mesh.getVertexCount();
        Vector3f sum = new Vector3f();
        for (int i = 0; i < vertices; i++) {
            sum.addLocal(pb.get(3 * i), pb.get(3 * i + 1), pb.get(3 * i + 2));
        }
        return sum.divideLocal(Math.max(1, vertices));
    }

    private static String num(double value) {
        if (Double.isNaN(value)) {
            return "0.0";
        }
        if (value == Math.rint(value) && Math.abs(value) < 1e15) {
            return Long.toString((long) value);
        }
        return String.format(Locale.ROOT, "%.9f", value).replaceAll("0+$", "").replaceAll("\\.$", ".0");
    }
}
