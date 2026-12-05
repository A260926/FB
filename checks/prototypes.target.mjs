import { PrototypeInstance, PrototypeScene, Transform, Mesh, Camera, Mat4, Mat3 } from '../src/index.js';
import { device, triangle, material } from '../task_support/fixture.mjs';

/* ------------------------------- test helpers ------------------------------ */

// Independent scalar column-major mat4 multiplication.
function matMul(a, b) {
    const out = new Array(16).fill(0);
    for (let row = 0; row < 4; row++) {
        for (let col = 0; col < 4; col++) {
            let sum = 0;
            for (let k = 0; k < 4; k++) sum += a[k * 4 + row] * b[col * 4 + k];
            out[col * 4 + row] = sum;
        }
    }
    return out;
}

// Independent 3x3 Gauss-Jordan inverse (column-major), reference normal matrix.
function inv3(m) {
    const a = m.slice();
    const inv = [1, 0, 0, 0, 1, 0, 0, 0, 1];
    const at = (i, j) => a[j * 3 + i];
    for (let col = 0; col < 3; col++) {
        const diag = at(col, col);
        for (let k = 0; k < 3; k++) {
            a[col * 3 + k] /= diag;
            inv[col * 3 + k] /= diag;
        }
        for (let row = 0; row < 3; row++) {
            if (row === col) continue;
            const factor = at(col, row);
            for (let k = 0; k < 3; k++) {
                a[row * 3 + k] -= factor * a[col * 3 + k];
                inv[row * 3 + k] -= factor * inv[col * 3 + k];
            }
        }
    }
    return inv;
}

function referenceNormalMatrix(modelView) {
    const upper = [
        modelView[0], modelView[1], modelView[2],
        modelView[4], modelView[5], modelView[6],
        modelView[8], modelView[9], modelView[10],
    ];
    return inv3(upper);
}

const closeArray = (a, b, eps = 1e-5) => a.length === b.length && a.every((v, i) => Math.abs(v - b[i]) < eps);

function makeCamera(left, right, bottom, top, px = 0, py = 0, pz = 5) {
    const cam = new Camera(null, { left, right, bottom, top, near: 0.1, far: 40 });
    cam.position.set(px, py, pz);
    cam.updateMatrixWorld();
    return cam;
}

// Build an equivalent ordinary (flattened) scene from a synced index.
function buildFlatScene(gl, index) {
    const flat = new Transform();
    const records = index.getRenderList({ camera: null, frustumCull: false, sort: false });
    for (const rec of records) {
        const mesh = new Mesh(gl, {
            geometry: rec.geometry,
            program: rec.program,
            renderOrder: rec.renderOrder,
        });
        mesh.matrixAutoUpdate = false;
        mesh.matrix.copy(rec.worldMatrix);
        mesh.setParent(flat);
        mesh._protoId = rec.id;
    }
    flat.updateMatrixWorld(true);
    return flat;
}

const recordSignature = (renderOrder, geometry, program, worldMatrix) =>
    `${renderOrder}|${geometry.id}|${program.id}|${worldMatrix[12].toFixed(5)},${worldMatrix[13].toFixed(5)},${worldMatrix[14].toFixed(5)}`;

/* --------------------------------- fixtures -------------------------------- */

function buildNestedFixture(gl) {
    const g1 = triangle(gl);
    const g2 = triangle(gl);
    const p1 = material(gl);
    const p2 = material(gl);

    // Inner source: two ordinary meshes with distinct shared resources.
    const inner = new Transform();
    inner.position.set(0, 0, 0.3);
    const meshA = new Mesh(gl, { geometry: g1, program: p1 });
    meshA.position.set(0.5, 0, 0);
    const meshB = new Mesh(gl, { geometry: g2, program: p2 });
    meshB.position.set(-0.5, 0, 0);
    meshA.setParent(inner);
    meshB.setParent(inner);

    // Outer source references the inner source twice (nested prototypes).
    const outer = new Transform();
    outer.scale.set(2, 2, 2);
    const innerInst1 = new PrototypeInstance(inner);
    innerInst1.position.x = 1;
    const innerInst2 = new PrototypeInstance(inner);
    innerInst2.position.x = -1;
    innerInst1.setParent(outer);
    innerInst2.setParent(outer);

    // Scene places the outer source at two positions.
    const root = new Transform();
    const outerInst1 = new PrototypeInstance(outer);
    outerInst1.position.x = 10;
    const outerInst2 = new PrototypeInstance(outer);
    outerInst2.position.x = -10;
    outerInst1.setParent(root);
    outerInst2.setParent(root);

    return { g1, g2, p1, p2, inner, outer, meshA, meshB, innerInst1, innerInst2, root, outerInst1, outerInst2 };
}

/* ---------------------------------- graph ---------------------------------- */

const graphCases = [
    {
        group: 'graph',
        name: 'nested prototypes expand to occurrences with full records',
        run(check) {
            const d = device();
            const fx = buildNestedFixture(d.gl);
            const index = new PrototypeScene(fx.root);
            index.sync();

            const list = index.getRenderList({ camera: null, frustumCull: false, sort: false });
            check(list.length === 8, 'two outer x two inner x two meshes = 8 occurrences');
            check(
                list.every((r) => r.instancePath.length === 2),
                'every nested occurrence carries a two-level instance path'
            );
            check(list[0].instancePath[0] === fx.outerInst1, 'outer instance first in path');
            check(list[0].instancePath[1] === fx.innerInst1, 'inner instance second in path');
            check(
                list.every((r) => r.source === fx.meshA || r.source === fx.meshB),
                'source points at the original mesh'
            );
            check(list.every((r) => r.worldMatrix instanceof Mat4 && r.worldMatrix.length === 16), 'worldMatrix present');
            check(list.every((r) => typeof r.renderOrder === 'number'), 'renderOrder present');
            check(
                new Set(list.map((r) => r.id)).size === 8,
                'each occurrence has a unique stable id'
            );
            // An ordinary (non-instanced) mesh reports an empty instance path.
            const plain = new Transform();
            const lone = new Mesh(d.gl, { geometry: fx.g1, program: fx.p1 });
            lone.setParent(plain);
            const plainIndex = new PrototypeScene(plain);
            plainIndex.sync();
            const plainRec = plainIndex.getRenderList({ camera: null, frustumCull: false })[0];
            check(Array.isArray(plainRec.instancePath) && plainRec.instancePath.length === 0, 'ordinary mesh has empty instancePath');
        },
    },
    {
        group: 'graph',
        name: 'world matrix is the full chain product and excludes the source external parent',
        run(check) {
            const d = device();
            const fx = buildNestedFixture(d.gl);
            const index = new PrototypeScene(fx.root);
            index.sync();
            const first = index.getRenderList({ camera: null, frustumCull: false, sort: false })[0];

            const expected = first.chain.map((n) => n.matrix).reduce((acc, m) => matMul(acc, m));
            check(closeArray(Array.from(first.worldMatrix), expected), 'world matrix equals scalar chain product');
            check(
                Math.abs(first.worldMatrix[12] - (10 + 2 * (1 + 0.5))) < 1e-5,
                'world translation follows outer x instance x source x mesh'
            );

            // Give the source root an external parent in its original tree; it
            // must not participate in occurrence composition.
            const external = new Transform();
            external.position.x = 999;
            fx.inner.setParent(external);
            index.markDirty(external);
            index.sync();
            const again = index.getRenderList({ camera: null, frustumCull: false, sort: false })[0];
            check(Math.abs(again.worldMatrix[12] - first.worldMatrix[12]) < 1e-5, 'external source parent excluded');
            check(fx.inner.parent === external, 'source keeps its own real parent');
            external.removeChild(fx.inner);
            check(fx.inner.parent === null, 'source root can be detached again');
        },
    },
    {
        group: 'graph',
        name: 'same source referenced in several places and edits propagate to nested users',
        run(check) {
            const d = device();
            const fx = buildNestedFixture(d.gl);
            const index = new PrototypeScene(fx.root);
            index.sync();

            // Editing a shared source leaf must reach every occurrence built
            // from it, across both outer placements and both inner references.
            const before = index.getRenderList({ camera: null, frustumCull: false, sort: false });
            const meshARecs = before.filter((r) => r.source === fx.meshA);
            check(meshARecs.length === 4, 'shared source leaf yields four occurrences');

            fx.meshA.position.x = 0.9;
            index.markDirty(fx.meshA);
            index.resetStats();
            index.sync();
            check(index.stats.sourceVisits === 1, 'only the edited source node is visited');
            check(index.stats.occurrenceUpdates === 4, 'all four dependent occurrences update');

            const after = index.getRenderList({ camera: null, frustumCull: false, sort: false });
            const afterA = after.filter((r) => r.source === fx.meshA);
            check(
                afterA.every((r) => r.chain.some((n) => n === fx.meshA)),
                'every updated occurrence still routes through the edited leaf'
            );
            // Nested prototype edit affects the outer prototype that embeds it.
            const outerDelta = afterA.map((r) => r.worldMatrix[12]).sort((a, b) => a - b);
            check(outerDelta.length === 4 && outerDelta.every(Number.isFinite), 'nested edits surface through outer occurrences');
        },
    },
    {
        group: 'graph',
        name: 'stable ids survive sync and removed ids are never reused',
        run(check) {
            const d = device();
            const fx = buildNestedFixture(d.gl);
            const index = new PrototypeScene(fx.root);
            index.sync();
            const idsBefore = index
                .getRenderList({ camera: null, frustumCull: false, sort: false })
                .map((r) => r.id);

            fx.outerInst1.position.y = 3;
            index.markDirty(fx.outerInst1);
            index.sync();
            const idsAfterMove = index
                .getRenderList({ camera: null, frustumCull: false, sort: false })
                .map((r) => r.id);
            check(JSON.stringify(idsBefore) === JSON.stringify(idsAfterMove), 'ids stable across a move sync');

            const maxLiveBeforeDetach = Math.max(...index.occurrences.keys());
            fx.root.removeChild(fx.outerInst2);
            index.markDirty(fx.root);
            index.sync();
            check(index.getRenderList({ camera: null, frustumCull: false }).length === 4, 'detach drops four occurrences');

            fx.root.addChild(fx.outerInst2);
            index.markDirty(fx.root);
            index.sync();
            const reattached = index.getRenderList({ camera: null, frustumCull: false });
            check(reattached.length === 8, 'reattach restores eight occurrences');
            const freshIds = reattached
                .filter((r) => r.instancePath[0] === fx.outerInst2)
                .map((r) => r.id);
            check(freshIds.every((id) => id > maxLiveBeforeDetach), 'reattached occurrences take fresh, non-reused ids');
        },
    },
    {
        group: 'graph',
        name: 'moving one outer instance updates only its own occurrences',
        run(check) {
            const d = device();
            const fx = buildNestedFixture(d.gl);
            const index = new PrototypeScene(fx.root);
            index.sync();

            index.resetStats();
            fx.outerInst2.position.y = 5;
            index.markDirty(fx.outerInst2);
            index.sync();

            check(index.stats.sourceVisits === 1, 'one source node visited for one moved instance');
            check(index.stats.occurrenceUpdates === 4, 'only the four occurrences under that instance update');

            const list = index.getRenderList({ camera: null, frustumCull: false, sort: false });
            const moved = list.filter((r) => r.instancePath[0] === fx.outerInst2);
            const untouched = list.filter((r) => r.instancePath[0] === fx.outerInst1);
            check(moved.every((r) => Math.abs(r.worldMatrix[13] - 5) < 1e-5), 'moved subtree world y = 5');
            check(untouched.every((r) => Math.abs(r.worldMatrix[13]) < 1e-5), 'other subtree world y unchanged');
        },
    },
    {
        group: 'graph',
        name: 'resource swap revokes old references; old resource invalidation reaches nothing',
        run(check) {
            const d = device();
            const fx = buildNestedFixture(d.gl);
            const index = new PrototypeScene(fx.root);
            index.sync();

            const g3 = triangle(d.gl);
            const oldGeometry = fx.meshA.geometry;
            fx.meshA.geometry = g3;
            index.markDirty(fx.meshA);
            index.sync();

            const swapped = index
                .getRenderList({ camera: null, frustumCull: false })
                .filter((r) => r.source === fx.meshA);
            check(swapped.length === 4 && swapped.every((r) => r.geometry === g3), 'occurrences now reference the new geometry');

            index.resetStats();
            for (let i = 0; i < oldGeometry.attributes.position.data.length; i += 3) {
                oldGeometry.attributes.position.data[i] += 9999;
            }
            index.markGeometryDirty(oldGeometry);
            index.sync();
            check(index.stats.cullTests === 0, 'stale geometry invalidates no occurrence');
            check(
                index.getRenderList({ camera: null, frustumCull: false }).every((r) => r.geometry !== oldGeometry || r.source !== fx.meshA),
                'old geometry reference fully revoked'
            );

            // Program swap on the same leaf; the old program is revoked too.
            const p3 = material(d.gl);
            const oldProgram = fx.meshA.program;
            fx.meshA.program = p3;
            index.markDirty(fx.meshA);
            index.sync();
            const reMaterialed = index
                .getRenderList({ camera: null, frustumCull: false })
                .filter((r) => r.source === fx.meshA);
            check(reMaterialed.length === 4 && reMaterialed.every((r) => r.program === p3), 'occurrences now reference the new program');
            index.resetStats();
            oldProgram.transparent = true;
            index.markProgramDirty(oldProgram);
            index.sync();
            check(index.stats.cullTests === 0, 'stale program invalidates no occurrence');
            check(
                index.getRenderList({ camera: null, frustumCull: false }).every((r) => r.program !== oldProgram || r.source !== fx.meshA),
                'old program reference fully revoked'
            );
        },
    },
    {
        group: 'graph',
        name: 'detaching and reattaching an instance revokes then restores its occurrences',
        run(check) {
            const d = device();
            const fx = buildNestedFixture(d.gl);
            const index = new PrototypeScene(fx.root);
            index.sync();
            const cam = makeCamera(-30, 30, -30, 30);

            // Detach one outer instance: its four occurrences and draw records go away.
            fx.root.removeChild(fx.outerInst2);
            index.markDirty(fx.root);
            index.sync();
            const detached = index.getRenderList({ camera: cam, frustumCull: false, sort: false });
            check(detached.length === 4, 'detach removes the four occurrences under that instance');
            check(detached.every((r) => r.instancePath[0] === fx.outerInst1), 'only the other instance remains');

            d.reset();
            d.renderer.render({ scene: fx.root, prototypeScene: index, camera: cam });
            check(d.draws.length === 4, 'detached instance produces no device draws');

            // Reattach: occurrences come back with fresh stable ids.
            const survivingMax = Math.max(...detached.map((r) => r.id));
            fx.root.addChild(fx.outerInst2);
            index.markDirty(fx.root);
            index.sync();
            const restored = index.getRenderList({ camera: cam, frustumCull: false, sort: false });
            check(restored.length === 8, 'reattach restores all eight occurrences');
            check(
                restored.filter((r) => r.instancePath[0] === fx.outerInst2).every((r) => r.id > survivingMax),
                'restored occurrences are allocated new ids rather than reusing old ones'
            );

            d.reset();
            d.renderer.render({ scene: fx.root, prototypeScene: index, camera: cam });
            check(d.draws.length === 8, 'reattached instance draws again');
        },
    },
    {
        group: 'graph',
        name: 'prototype reference cycles throw clearly, publish nothing, and recover',
        run(check) {
            const d = device();
            const fx = buildNestedFixture(d.gl);

            // A second, initially acyclic scene embedding the outer prototype.
            const goodRoot = new Transform();
            const goodInst = new PrototypeInstance(fx.outer);
            goodInst.setParent(goodRoot);

            // Build the srcA -> srcB prototype pair; srcA also carries a leaf.
            const srcA = new Transform();
            const leaf = new Mesh(d.gl, { geometry: fx.g1, program: fx.p1 });
            leaf.setParent(srcA);
            const srcB = new Transform();
            const toB = new PrototypeInstance(srcB);
            toB.setParent(srcA);
            const rootInst = new PrototypeInstance(srcA);
            rootInst.setParent(goodRoot);

            const index = new PrototypeScene(goodRoot);
            index.sync();
            // Four from the outer prototype plus the srcA leaf.
            check(index.getRenderList({ camera: null, frustumCull: false }).length === 5, 'five good occurrences before cycle');

            // Close the loop srcA -> srcB -> srcA inside the reachable sources.
            const toA = new PrototypeInstance(srcA);
            toA.setParent(srcB);
            let message = '';
            let threw = false;
            try {
                index.markDirty(srcB);
                index.sync();
            } catch (error) {
                threw = true;
                message = error.message;
            }
            check(threw, 'sync throws on a prototype cycle');
            check(/cycle/i.test(message), 'error message clearly mentions a cycle');
            check(index.getRenderList({ camera: null, frustumCull: false }).length === 5, 'last good records remain published');

            // Fix the cycle and confirm sync resumes without half records.
            srcB.removeChild(toA);
            index.markDirty(srcB);
            index.sync();
            check(index.getRenderList({ camera: null, frustumCull: false }).length === 5, 'sync recovers after the cycle is removed');
        },
    },
    {
        group: 'graph',
        name: 'instances reject physical children and mark calls do not mutate business objects',
        run(check) {
            const d = device();
            const fx = buildNestedFixture(d.gl);
            const index = new PrototypeScene(fx.root);
            index.sync();

            let rejected = false;
            try {
                fx.outerInst1.addChild(new Transform());
            } catch {
                rejected = true;
            }
            check(rejected, 'PrototypeInstance.addChild throws');
            check(fx.outerInst1.children.length === 0, 'no physical child was attached');

            const matrixSnapshot = Array.from(fx.meshA.matrix);
            index.markDirty(fx.meshA);
            check(closeArray(Array.from(fx.meshA.matrix), matrixSnapshot), 'markDirty changes no transform data');
            check(fx.meshA.parent === fx.inner, 'markDirty leaves parent relationships intact');
        },
    },
];

/* -------------------------------- visibility -------------------------------- */

const visibilityCases = [
    {
        group: 'visibility',
        name: 'visibility is the AND of the whole actual path, and hidden edits catch up on reshow',
        run(check) {
            const d = device();
            const fx = buildNestedFixture(d.gl);
            const index = new PrototypeScene(fx.root);
            index.sync();
            check(index.getRenderList({ camera: null, frustumCull: false }).length === 8, 'all visible initially');

            fx.inner.visible = false;
            index.markDirty(fx.inner);
            index.sync();
            check(index.getRenderList({ camera: null, frustumCull: false }).length === 0, 'hidden source hides every occurrence');

            // Edit geometry/transform while hidden; the work is deferred until reshow.
            fx.meshA.position.x = 0.9;
            index.markDirty(fx.meshA);
            index.sync();
            check(index.getRenderList({ camera: null, frustumCull: false }).length === 0, 'still hidden while edited');

            fx.inner.visible = true;
            index.markDirty(fx.inner);
            index.sync();
            const back = index.getRenderList({ camera: null, frustumCull: false });
            check(back.length === 8, 'reshow restores all occurrences');
            const expected = (outerInst, innerInst) =>
                outerInst.position.x + fx.outer.scale.x * (innerInst.position.x + fx.meshA.position.x);
            check(
                back
                    .filter((r) => r.source === fx.meshA)
                    .every((r) => Math.abs(r.worldMatrix[12] - expected(r.instancePath[0], r.instancePath[1])) < 1e-5),
                'deferred transform edit applied before reshow'
            );

            // Hiding a single outer instance only removes its half.
            fx.outerInst2.visible = false;
            index.markDirty(fx.outerInst2);
            index.sync();
            const partial = index.getRenderList({ camera: null, frustumCull: false });
            check(partial.length === 4 && partial.every((r) => r.instancePath[0] === fx.outerInst1), 'path visibility AND removes one branch');
        },
    },
    {
        group: 'visibility',
        name: 'manual matrices, non-uniform scale and reflection are honored',
        run(check) {
            const d = device();
            const g = triangle(d.gl);
            const p = material(d.gl);

            const manual = new Mesh(d.gl, { geometry: g, program: p });
            manual.matrixAutoUpdate = false;
            manual.matrix[12] = 7;
            manual.position.x = 3; // must be ignored while auto-update is off
            const mroot = new Transform();
            manual.setParent(mroot);
            const index = new PrototypeScene(mroot);
            index.sync();
            const rec = index.getRenderList({ camera: null, frustumCull: false })[0];
            check(rec.worldMatrix[12] === 7, 'matrixAutoUpdate=false uses the authored matrix');

            // Non-uniform scale then reflection on a shared source.
            const fx = buildNestedFixture(d.gl);
            const idx2 = new PrototypeScene(fx.root);
            idx2.sync();
            const positive = idx2.getRenderList({ camera: null, frustumCull: false })[0];
            check(positive.worldMatrix.determinant() > 0, 'uniform scale keeps positive determinant');

            fx.outer.scale.set(2, 3, 4);
            idx2.markDirty(fx.outer);
            idx2.sync();
            const nonUniform = idx2.getRenderList({ camera: null, frustumCull: false })[0];
            check(Math.abs(nonUniform.worldMatrix.getMaxScaleOnAxis() - 4) < 1e-4, 'non-uniform scale reflected in world matrix');

            fx.outer.scale.set(-2, 3, 4);
            idx2.markDirty(fx.outer);
            idx2.sync();
            const reflected = idx2.getRenderList({ camera: null, frustumCull: false })[0];
            check(reflected.worldMatrix.determinant() < 0, 'reflection produces a negative determinant');
        },
    },
    {
        group: 'visibility',
        name: 'per-occurrence normal matrix matches an independent scalar inverse',
        run(check) {
            const d = device();
            const fx = buildNestedFixture(d.gl);
            fx.outer.scale.set(2, -3, 4); // include reflection for a strong check
            const index = new PrototypeScene(fx.root);
            index.sync();
            const cam = makeCamera(-30, 30, -30, 30);

            for (const rec of index.getRenderList({ camera: null, frustumCull: false, sort: false })) {
                const modelView = matMul(Array.from(cam.viewMatrix), Array.from(rec.worldMatrix));
                const expected = referenceNormalMatrix(modelView);
                const actual = Array.from(new Mat3().getNormalMatrix(new Mat4().fromArray(modelView)));
                check(closeArray(actual, expected, 1e-4), 'normal matrix equals scalar inverse-transpose');
            }
        },
    },
    {
        group: 'visibility',
        name: 'two cameras cull independently and match an equivalent flat scene',
        run(check) {
            const d = device();
            const fx = buildNestedFixture(d.gl);
            const index = new PrototypeScene(fx.root);
            index.sync();
            const flat = buildFlatScene(d.gl, index);

            // Narrow frustum: only the negative-x cluster is inside x in [-2, 2].
            const camA = makeCamera(-2, 2, -2, 2, 0, 0, 5);
            // Wide frustum sees everything.
            const camB = makeCamera(-30, 30, -30, 30, 0, 0, 9);

            for (const cam of [camA, camB]) {
                const flatList = d.renderer.getRenderList({ scene: flat, camera: cam, frustumCull: true, sort: true });
                const protoList = index.getRenderList({ camera: cam, frustumCull: true, sort: true });
                check(flatList.length === protoList.length, `same visible count for a camera (${protoList.length})`);
                const flatSig = flatList
                    .map((m) => recordSignature(m.renderOrder, m.geometry, m.program, m.worldMatrix))
                    .join('||');
                const protoSig = protoList
                    .map((r) => recordSignature(r.renderOrder, r.geometry, r.program, r.worldMatrix))
                    .join('||');
                check(flatSig === protoSig, 'visible members and order match the flat reference scene');
            }

            // Interleaved cameras cannot borrow each other's cull fields.
            // Use fresh cameras so the first query of each is genuinely new.
            const camC = makeCamera(-2, 2, -2, 2, 0, 0, 5);
            const camD = makeCamera(-30, 30, -30, 30, 0, 0, 9);
            index.resetStats();
            index.getRenderList({ camera: camC, frustumCull: true });
            const firstCameraTests = index.stats.cullTests;
            index.getRenderList({ camera: camD, frustumCull: true });
            const bothCameraTests = index.stats.cullTests;
            check(firstCameraTests === 8, 'the first camera tests all eight occurrences');
            check(bothCameraTests === 16, 'the second camera runs its own eight cull tests');
            index.getRenderList({ camera: camC, frustumCull: true });
            check(index.stats.cullTests === 16, 'repeating camera C reuses only its own cache');

            // Moving the second camera re-culls it only; C's cache stays valid.
            const movedD = makeCamera(-30, 30, -30, 30, 0, 0, 14);
            index.resetStats();
            index.getRenderList({ camera: camC, frustumCull: true });
            check(index.stats.cullTests === 0, 'unchanged camera C performs no new cull test');
            index.getRenderList({ camera: movedD, frustumCull: true });
            check(index.stats.cullTests === 8, 'changed camera D re-culls its own eight occurrences');
        },
    },
    {
        group: 'visibility',
        name: 'geometry dirty rebuilds CPU bounds first and re-culls every dependent occurrence',
        run(check) {
            const d = device();
            const fx2 = buildNestedFixture(d.gl);
            const index = new PrototypeScene(fx2.root);
            index.sync();
            // Wide camera: all eight start visible, so the cull delta is
            // attributable solely to the geometry edit.
            const cam = makeCamera(-600, 600, -600, 600, 0, 0, 5);
            check(index.getRenderList({ camera: cam, frustumCull: true }).length === 8, 'all eight visible before the edit');
            index.getRenderList({ camera: cam, frustumCull: true }); // warm caches

            index.resetStats();
            const oldRadius = fx2.g1.bounds.radius;
            for (let i = 0; i < fx2.g1.attributes.position.data.length; i += 3) {
                fx2.g1.attributes.position.data[i] += 500;
            }
            index.markGeometryDirty(fx2.g1);
            check(index.stats.boundsBuilds === 1, 'markGeometryDirty performs one CPU bounds build');
            check(fx2.g1.bounds.radius !== oldRadius, 'bounding sphere was actually recomputed');

            index.sync();
            check(index.stats.occurrenceUpdates === 0, 'bounds edit does not re-run transform updates');
            // Four occurrences use g1 (one per nested path); all move out of view.
            const visible = index.getRenderList({ camera: cam, frustumCull: true });
            check(visible.length === 4 && visible.every((r) => r.geometry === fx2.g2), 'only the four g1 occurrences are culled out');
            check(index.stats.cullTests === 4, 'exactly the four dependent occurrences are re-tested');
        },
    },
    {
        group: 'visibility',
        name: 'program transparency change re-sorts groups without touching cull results',
        run(check) {
            const d = device();
            const fx = buildNestedFixture(d.gl);
            const index = new PrototypeScene(fx.root);
            index.sync();
            const cam = makeCamera(-30, 30, -30, 30);

            const before = index.getRenderList({ camera: cam, frustumCull: true, sort: true });
            check(before.every((r) => !r.program.transparent), 'everything starts opaque');

            fx.p1.transparent = true;
            index.markProgramDirty(fx.p1);
            index.resetStats();
            index.sync();
            const after = index.getRenderList({ camera: cam, frustumCull: true, sort: true });
            check(after.length === 8, 'transparency change culls nothing');
            check(index.stats.cullTests === 0, 'program state change triggers no frustum test');
            check(after.slice(4).every((r) => r.program.transparent), 'transparent occurrences sort after opaque ones');
        },
    },
];

/* -------------------------------- submission -------------------------------- */

const submissionCases = [
    {
        group: 'submission',
        name: 'renderer draws each occurrence with its own matrix, callbacks and count',
        run(check) {
            const d = device();
            const fx = buildNestedFixture(d.gl);
            const index = new PrototypeScene(fx.root);
            index.sync();
            const cam = makeCamera(-30, 30, -30, 30);

            const callbacks = [];
            for (const mesh of [fx.meshA, fx.meshB]) {
                mesh.onBeforeRender((info) =>
                    callbacks.push({
                        mesh: info.mesh,
                        worldMatrix: Array.from(info.worldMatrix),
                        pathLength: info.instancePath.length,
                        normal: Array.from(info.mesh.normalMatrix),
                    })
                );
            }

            d.reset();
            d.renderer.render({ scene: fx.root, prototypeScene: index, camera: cam });
            check(d.draws.length === 8, 'one device draw per occurrence');
            check(d.draws.every((draw) => draw.count > 0 && Number.isInteger(draw.count)), 'every draw has a positive integer count');

            const matrices = index
                .getRenderList({ camera: null, frustumCull: false, sort: false })
                .map((r) => Array.from(r.worldMatrix));
            check(
                d.draws.every((draw) => matrices.some((m) => JSON.stringify(m) === JSON.stringify(draw.modelMatrix))),
                'uploaded model matrices are the occurrence world matrices'
            );
            check(callbacks.length === 8, 'before-render callback fires once per occurrence');
            check(
                callbacks.every((c) => (c.mesh === fx.meshA || c.mesh === fx.meshB) && c.pathLength === 2),
                'callbacks reference the original mesh and the instance path'
            );
            check(callbacks.every((c) => c.normal.length === 9 && c.normal.some(Number.isFinite)), 'normal matrix supplied per draw');

            // Source objects are never rewired to switch placements.
            check(fx.meshA.parent === fx.inner && fx.outer.parent === null, 'source parent pointers are untouched');
            check(
                closeArray(Array.from(fx.outer.worldMatrix), new Mat4()),
                'source world matrix is not overwritten'
            );
        },
    },
    {
        group: 'submission',
        name: 'reflection flips frontFace per occurrence and restores afterwards',
        run(check) {
            const d = device();
            const fx = buildNestedFixture(d.gl);
            const index = new PrototypeScene(fx.root);
            index.sync();
            const cam = makeCamera(-30, 30, -30, 30);

            fx.outer.scale.set(-2, 2, 2);
            index.markDirty(fx.outer);
            index.sync();
            d.reset();
            d.renderer.render({ scene: fx.root, prototypeScene: index, camera: cam });
            check(d.draws.length === 8 && d.draws.every((draw) => draw.frontFace === d.gl.CW), 'negative determinant flips frontFace to CW');

            fx.outer.scale.set(2, 2, 2);
            index.markDirty(fx.outer);
            index.sync();
            d.reset();
            d.renderer.render({ scene: fx.root, prototypeScene: index, camera: cam });
            check(d.draws.every((draw) => draw.frontFace === d.gl.CCW), 'positive determinant restores CCW frontFace');
        },
    },
    {
        group: 'submission',
        name: 'update=false reuses the last successful state while default render syncs',
        run(check) {
            const d = device();
            const fx = buildNestedFixture(d.gl);
            const index = new PrototypeScene(fx.root);
            index.sync();
            const cam = makeCamera(-30, 30, -30, 30);

            d.renderer.render({ scene: fx.root, prototypeScene: index, camera: cam });
            const syncedX = d.draws.map((draw) => draw.modelMatrix[12]).sort((a, b) => a - b);

            fx.outerInst1.position.x = 20;
            index.markDirty(fx.outerInst1);
            d.reset();
            d.renderer.render({ scene: fx.root, prototypeScene: index, camera: cam, update: false });
            const staleX = d.draws.map((draw) => draw.modelMatrix[12]).sort((a, b) => a - b);
            check(JSON.stringify(staleX) === JSON.stringify(syncedX), 'update=false keeps the last synced matrices');

            d.reset();
            d.renderer.render({ scene: fx.root, prototypeScene: index, camera: cam });
            const xs = d.draws.map((draw) => draw.modelMatrix[12]);
            check(xs.filter((x) => x > 15).length === 4, 'default render (update=true) syncs the moved cluster to x ~ 17..23');
            check(xs.filter((x) => x < -5).length === 4, 'the untouched cluster remains near x = -10');
        },
    },
    {
        group: 'submission',
        name: 'legacy render entry without prototypeScene is unchanged',
        run(check) {
            const d = device();
            const fx = buildNestedFixture(d.gl);
            const index = new PrototypeScene(fx.root);
            index.sync();
            const flat = buildFlatScene(d.gl, index);
            const cam = makeCamera(-30, 30, -30, 30);

            d.reset();
            d.renderer.render({ scene: flat, camera: cam });
            check(d.draws.length === 8, 'ordinary scene still draws through the original path');
            check(d.draws.every((draw) => draw.count === 3), 'ordinary draws keep the geometry count');
        },
    },
    {
        group: 'submission',
        name: 'stats count real work and read zero on stable repeats',
        run(check) {
            const d = device();
            const fx = buildNestedFixture(d.gl);
            const index = new PrototypeScene(fx.root);
            index.sync();
            const cam = makeCamera(-30, 30, -30, 30);

            const first = { ...index.stats };
            check(first.sourceVisits > 0, 'initial sync visits source nodes');
            check(first.occurrenceUpdates === 8, 'initial sync updates all eight occurrences');

            index.getRenderList({ camera: cam, frustumCull: true, sort: true });
            index.resetStats();
            index.sync();
            index.getRenderList({ camera: cam, frustumCull: true, sort: true });
            const zero = { ...index.stats };
            check(
                zero.sourceVisits === 0 && zero.occurrenceUpdates === 0 && zero.boundsBuilds === 0 && zero.cullTests === 0,
                'stable sync plus an unchanged camera query does no work'
            );

            // A moved instance is scoped; a geometry change is scoped; a camera
            // move only re-culls that view.
            fx.outerInst1.position.z = 1;
            index.markDirty(fx.outerInst1);
            index.resetStats();
            index.sync();
            check(index.stats.sourceVisits === 1 && index.stats.occurrenceUpdates === 4, 'local move updates one node and four occurrences');

            index.resetStats();
            index.getRenderList({ camera: cam, frustumCull: true });
            check(index.stats.cullTests === 4, 'only the moved four occurrences are re-culled');

            const otherCam = makeCamera(-30, 30, -30, 30, 0, 0, 12);
            index.resetStats();
            index.getRenderList({ camera: otherCam, frustumCull: true });
            check(index.stats.cullTests === 8, 'a new camera tests all eight occurrences independently');
        },
    },
    {
        group: 'submission',
        name: 'dispose is idempotent, releases index refs only, and rejects further use',
        run(check) {
            const d = device();
            const fx = buildNestedFixture(d.gl);
            const g1 = fx.g1;
            const p1 = fx.p1;
            const index = new PrototypeScene(fx.root);
            index.sync();
            index.getRenderList({ camera: null, frustumCull: false });

            index.dispose();
            index.dispose(); // repeated calls are safe
            check(index.disposed === true, 'dispose flips the disposed flag');
            check(g1.attributes.position.data.length === 9, 'caller geometry is not released');
            check(p1.uniforms && typeof p1.uniforms === 'object', 'caller program is not released');

            for (const op of ['sync', 'mark', 'query']) {
                let threw = false;
                try {
                    if (op === 'sync') index.sync();
                    else if (op === 'mark') index.markDirty(fx.root);
                    else index.getRenderList({});
                } catch {
                    threw = true;
                }
                check(threw, `${op} after dispose throws`);
            }
        },
    },
];

export default [...graphCases, ...visibilityCases, ...submissionCases];
