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
import com.jme3.scene.section.SweptSectionNode;

import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.Locale;

/**
 * Windowless demonstration of {@link SweptSectionNode}.  One node sweeps a
 * tetrahedral solid through three plane offsets; for every frame the example
 * records the real published mesh sizes, native ray-collision results and the
 * update statistics, then writes them as JSON to the path given as argv[0]
 * (also exposed through the TASK_DEMO_OUTPUT environment variable).
 */
public final class SweptSectionExample {

    public static void main(String[] args) throws Exception {
        String outputPath = args.length > 0 ? args[0]
                : System.getenv("TASK_DEMO_OUTPUT");
        if (outputPath == null || outputPath.isBlank()) {
            throw new IllegalArgumentException(
                    "usage: SweptSectionExample <output-json-path>");
        }

        Mesh source = tetraMesh();
        Geometry geometry = new Geometry("example-source", source);
        Material surfaceMaterial =
                new Material(new MaterialDef(null, "example-surface"));
        geometry.setMaterial(surfaceMaterial);
        geometry.updateGeometricState();

        Material capMaterial =
                new Material(new MaterialDef(null, "example-cap"));
        SweptSectionNode node = new SweptSectionNode("example-section",
                geometry, new Vector3f(1, 0, 0), 0.25, capMaterial);
        Node root = new Node("example-root");
        root.attachChild(node);

        // Asymmetric tetra x heights are 0, 0.2, 0.3, 1.0: none of the
        // requested offsets equals a source vertex height.
        double[] offsets = {0.25, 0.5, 0.8};
        StringBuilder json = new StringBuilder();
        json.append("{\n  \"name\": \"swept-section-example\",\n");
        json.append("  \"normal\": [1.0, 0.0, 0.0],\n");
        json.append("  \"frames\": [\n");
        for (int frame = 0; frame < offsets.length; ++frame) {
            if (frame > 0) {
                node.advanceTo(offsets[frame]);
            }
            root.updateGeometricState();

            Mesh surface = node.getSurfaceGeometry().getMesh();
            Mesh cap = node.getCapGeometry().getMesh();
            SweptSectionNode.UpdateStats stats = node.getLastUpdateStats();

            // Native collision: a ray aimed at the cap plane inside the
            // section polygon, and one aimed at the retained surface.
            Ray capRay = new Ray(
                    new Vector3f((float) offsets[frame] + 0.1f, 0.06f, 0.06f),
                    new Vector3f(-1, 0, 0));
            CollisionResults capHits = new CollisionResults();
            root.collideWith(capRay, capHits);
            boolean capPicked = false;
            String capContact = "";
            for (CollisionResult r : capHits) {
                if (r.getGeometry() == node.getCapGeometry()) {
                    capPicked = true;
                    capContact = String.format(Locale.ROOT,
                            "[%.6f, %.6f, %.6f]",
                            r.getContactPoint().x,
                            r.getContactPoint().y,
                            r.getContactPoint().z);
                    break;
                }
            }
            Ray surfaceRay = new Ray(new Vector3f(-2, 0.06f, 0.06f),
                    new Vector3f(1, 0, 0));
            CollisionResults surfaceHits = new CollisionResults();
            root.collideWith(surfaceRay, surfaceHits);
            boolean surfacePicked = false;
            for (CollisionResult r : surfaceHits) {
                if (r.getGeometry() == node.getSurfaceGeometry()) {
                    surfacePicked = true;
                    break;
                }
            }

            double capArea = polygonArea(cap);
            if (frame > 0) {
                json.append(",\n");
            }
            json.append("    {\n");
            json.append(String.format(Locale.ROOT,
                    "      \"offset\": %.6f,%n", offsets[frame]));
            json.append(String.format(Locale.ROOT,
                    "      \"normalizedOffset\": %.6f,%n",
                    node.getKineticCap().getCurrentOffset()));
            json.append(String.format(Locale.ROOT,
                    "      \"surfaceVertices\": %d,%n",
                    surface.getVertexCount()));
            json.append(String.format(Locale.ROOT,
                    "      \"surfaceTriangles\": %d,%n",
                    surface.getTriangleCount()));
            json.append(String.format(Locale.ROOT,
                    "      \"capVertices\": %d,%n", cap.getVertexCount()));
            json.append(String.format(Locale.ROOT,
                    "      \"capTriangles\": %d,%n",
                    cap.getTriangleCount()));
            json.append(String.format(Locale.ROOT,
                    "      \"capTriangleCountState\": %d,%n",
                    node.getKineticCap().getTriangleCount()));
            json.append(String.format(Locale.ROOT,
                    "      \"capArea\": %.8f,%n", capArea));
            json.append(String.format(Locale.ROOT,
                    "      \"capRayPicked\": %b,%n", capPicked));
            json.append(String.format(Locale.ROOT,
                    "      \"capContact\": %s,%n", capContact));
            json.append(String.format(Locale.ROOT,
                    "      \"surfaceRayPicked\": %b,%n", surfacePicked));
            json.append("      \"stats\": {\n");
            json.append(String.format(Locale.ROOT,
                    "        \"fullBuilds\": %d,%n", stats.fullBuilds));
            json.append(String.format(Locale.ROOT,
                    "        \"sourceTriangleTests\": %d,%n",
                    stats.sourceTriangleTests));
            json.append(String.format(Locale.ROOT,
                    "        \"certificateEvents\": %d,%n",
                    stats.certificateEvents));
            json.append(String.format(Locale.ROOT,
                    "        \"edgeFlips\": %d,%n", stats.edgeFlips));
            json.append(String.format(Locale.ROOT,
                    "        \"sourceVertexEvents\": %d%n",
                    stats.sourceVertexEvents));
            json.append("      }\n");
            json.append("    }");
        }
        json.append("\n  ],\n");
        json.append("  \"sourceTriangles\": ").append(source.getTriangleCount())
                .append(",\n");
        json.append("  \"sourceUnchanged\": ")
                .append(source.getTriangleCount() == 4).append("\n");
        json.append("}\n");

        Files.writeString(Path.of(outputPath), json.toString(),
                StandardCharsets.UTF_8);
        System.out.println("WROTE " + outputPath);
    }

    private static Mesh tetraMesh() {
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

    private static double polygonArea(Mesh mesh) {
        com.jme3.math.Vector3f a = new com.jme3.math.Vector3f();
        com.jme3.math.Vector3f b = new com.jme3.math.Vector3f();
        com.jme3.math.Vector3f c = new com.jme3.math.Vector3f();
        double area = 0.0;
        for (int i = 0; i < mesh.getTriangleCount(); ++i) {
            mesh.getTriangle(i, a, b, c);
            com.jme3.math.Vector3f ab = b.subtract(a);
            com.jme3.math.Vector3f ac = c.subtract(a);
            area += ab.cross(ac).length() * 0.5;
        }
        return area;
    }
}
