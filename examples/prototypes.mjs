import { mkdirSync, writeFileSync } from 'node:fs';
import { dirname, resolve } from 'node:path';
import { Transform, Mesh, Camera, PrototypeInstance, PrototypeScene } from '../src/index.js';
import { device, triangle, material } from '../task_support/fixture.mjs';

/**
 * Shared-prototype rendering demo.
 *
 * A source subtree (two ordinary meshes) is referenced from several
 * PrototypeInstance placements without duplicating the Transform tree. The
 * scene is rendered through the prototype-aware Renderer entry from two
 * cameras, then two source edits are made and re-rendered. Every frame keeps
 * the actual device draw records, serialized to the JSON path given on argv.
 */

const outputPath = resolve(process.argv[2] || 'prototypes.json');
const d = device();
const { renderer, gl } = d;

// Two meshes with distinct shared resources inside the reusable source.
const source = new Transform();
const geometryA = triangle(gl);
const geometryB = triangle(gl);
const program = material(gl);
const meshA = new Mesh(gl, { geometry: geometryA, program });
const meshB = new Mesh(gl, { geometry: geometryB, program });
meshA.position.set(0.4, 0, 0);
meshB.position.set(-0.4, 0, 0);
meshA.setParent(source);
meshB.setParent(source);

// The same source is placed at three locations through lightweight instances.
const root = new Transform();
const placements = [
    { x: -6, z: 0 },
    { x: 0, z: 1 },
    { x: 6, z: -1 },
];
const instances = placements.map((p) => {
    const instance = new PrototypeInstance(source);
    instance.position.set(p.x, 0, p.z);
    instance.setParent(root);
    return instance;
});

const prototypeScene = new PrototypeScene(root);

// Two wide orthographic cameras from different angles; both see every mesh.
const makeCamera = (z) => {
    const camera = new Camera(null, { left: -20, right: 20, bottom: -20, top: 20, near: 0.1, far: 60 });
    camera.position.set(0, 0, z);
    camera.updateMatrixWorld();
    return camera;
};
const cameras = [makeCamera(8), makeCamera(14)];

const snapshotView = (camera) => {
    d.reset();
    // Default update=true syncs pending invalidations before drawing.
    renderer.render({ scene: root, prototypeScene, camera });
    return {
        draws: d.draws.map((draw) => ({
            modelMatrix: draw.modelMatrix.slice(),
            count: draw.count,
        })),
    };
};

const frames = [];

// Frame 1: initial shared-prototype scene from both cameras.
frames.push({ views: cameras.map(snapshotView) });

// Source edit 1: move one placement; only its occurrences change.
instances[1].position.x = 2;
prototypeScene.markDirty(instances[1]);
frames.push({ views: cameras.map(snapshotView) });

// Source edit 2: edit a shared source leaf transform; every placement updates.
meshA.position.x = 1.2;
prototypeScene.markDirty(meshA);
frames.push({ views: cameras.map(snapshotView) });

// Source edit 3: deform shared geometry and refresh CPU bounds immediately.
for (let i = 0; i < geometryA.attributes.position.data.length; i += 3) {
    geometryA.attributes.position.data[i] += 0.05;
}
prototypeScene.markGeometryDirty(geometryA);
frames.push({ views: cameras.map(snapshotView) });

const payload = { frames };
mkdirSync(dirname(outputPath), { recursive: true });
writeFileSync(outputPath, JSON.stringify(payload));

const totalDraws = frames.reduce(
    (sum, frame) => sum + frame.views.reduce((viewSum, view) => viewSum + view.draws.length, 0),
    0
);
console.log(`prototypes demo wrote ${frames.length} frames, ${totalDraws} device draws -> ${outputPath}`);
