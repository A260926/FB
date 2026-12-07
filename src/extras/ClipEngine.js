// CPU local clipping for InstancedMesh.
//
// Convention: geometry `position` lives in the shared geometry-local domain.
// An instance transform's worldMatrix maps it to the world domain, and the
// uploaded instanceMatrix is that same world matrix (the mesh world matrix is
// never applied a second time). Clip planes are authored in a Transform's
// local domain; each plane [nx, ny, nz, d] keeps the half-space
// nx*x + ny*y + nz*z + d >= 0.
//
// Everything here is temporary. The source Geometry's coordinates and
// attributes are never written to; all sliced data lives in reusable buffers
// owned by the mesh and is released in disableClipping().

import { Mat4 } from '../math/Mat4.js';

const EPS = 1e-12;

// Transform a plane [n, d] by the transpose of m. If m maps geometry-local
// points into the plane node's local domain, its transpose maps the local
// plane back into geometry-local coordinates (correct under non-uniform
// scale, reflection and translation).
function transformPlane(out, m, plane) {
    // g = m^T p, with m stored column-major: m[k][i] lives at m[i * 4 + k].
    for (let i = 0; i < 4; i++) {
        out[i] =
            m[i * 4] * plane[0] +
            m[i * 4 + 1] * plane[1] +
            m[i * 4 + 2] * plane[2] +
            m[i * 4 + 3] * plane[3];
    }
    return out;
}

function planeDistance(plane, p) {
    return plane[0] * p[0] + plane[1] * p[1] + plane[2] * p[2] + plane[3];
}

// Squared doubled area of a triangle; zero means the three points are
// collinear or coincident (no renderable area).
function triangleAreaSq(a, b, c) {
    const ux = b[0] - a[0], uy = b[1] - a[1], uz = b[2] - a[2];
    const vx = c[0] - a[0], vy = c[1] - a[1], vz = c[2] - a[2];
    const cx = uy * vz - uz * vy;
    const cy = uz * vx - ux * vz;
    const cz = ux * vy - uy * vx;
    return cx * cx + cy * cy + cz * cz;
}

// Growable Float32 chunk reused across frames.
class Chunk {
    constructor(size) {
        this.size = size;
        this.count = 0; // number of elements (vertices / instances)
        this.data = new Float32Array(0);
    }

    reset() {
        this.count = 0;
    }

    ensure(extra) {
        const required = (this.count + extra) * this.size;
        if (required <= this.data.length) return;
        let length = this.data.length || Math.max(required, 16);
        while (length < required) length *= 2;
        const next = new Float32Array(length);
        next.set(this.data);
        this.data = next;
    }

    push(values, offset = 0) {
        this.ensure(1);
        const base = this.count * this.size;
        for (let i = 0; i < this.size; i++) this.data[base + i] = values[offset + i];
        this.count++;
    }

    view() {
        return this.data.subarray(0, this.count * this.size);
    }
}

// Interpolate every carried field of two clipping vertices. t moves a -> b.
function lerpVertex(a, b, t) {
    const out = { p: [0, 0, 0], w: [0, 0, 0], attrs: {} };
    for (let i = 0; i < 3; i++) {
        out.p[i] = a.p[i] + (b.p[i] - a.p[i]) * t;
        out.w[i] = a.w[i] + (b.w[i] - a.w[i]) * t;
    }
    for (const key in a.attrs) {
        const sa = a.attrs[key], sb = b.attrs[key], size = sa.length;
        const o = new Float32Array(size);
        for (let i = 0; i < size; i++) o[i] = sa[i] + (sb[i] - sa[i]) * t;
        out.attrs[key] = o;
    }
    return out;
}

// Clip a convex polygon against one plane keeping the d >= 0 side.
function clipPolygon(poly, plane) {
    const out = [];
    const n = poly.length;
    for (let i = 0; i < n; i++) {
        const cur = poly[i];
        const prev = poly[(i + n - 1) % n];
        const dc = planeDistance(plane, cur.p);
        const dp = planeDistance(plane, prev.p);
        const curIn = dc >= 0;
        const prevIn = dp >= 0;
        if (curIn) {
            if (!prevIn) out.push(lerpVertex(prev, cur, dp / (dp - dc)));
            out.push(cur);
        } else if (prevIn) {
            out.push(lerpVertex(prev, cur, dp / (dp - dc)));
        }
    }
    return out;
}

export class ClipEngine {
    constructor(mesh) {
        this.mesh = mesh;
        const gl = mesh.gl;
        this.gl = gl;

        // Per-vertex source attributes (Float32, non-interleaved, divisor 0).
        this.vertexKeys = [];
        for (const key in mesh.geometry.attributes) {
            if (key === 'index') continue;
            const attr = mesh.geometry.attributes[key];
            if (attr.divisor) continue; // instanceMatrix / lightmapScaleOffset
            this.vertexKeys.push(key);
        }

        this.hasLightmap = !!mesh.geometry.attributes.lightmapScaleOffset;

        // Reusable CPU chunks.
        this.matrixChunk = new Chunk(16);
        this.lightmapChunk = new Chunk(4);
        this.sliceChunks = {};
        for (const key of this.vertexKeys) {
            this.sliceChunks[key] = new Chunk(mesh.geometry.attributes[key].size);
        }

        // Reusable GL buffers (our own resources only; caller buffers are
        // never deleted).
        this.matrixBuffer = gl.createBuffer();
        this.lightmapBuffer = this.hasLightmap ? gl.createBuffer() : null;
        this.sliceBuffers = {};
        for (const key of this.vertexKeys) this.sliceBuffers[key] = gl.createBuffer();

        // Slices keep geometry-local positions, so the original shader's
        // instanceMatrix * position still has to land on the source instance.
        // Each emitted vertex carries its source instance world matrix (and
        // lightmap vector) as an ordinary divisor-0 attribute.
        this.sliceMatrixChunk = new Chunk(16);
        this.sliceLightmapChunk = new Chunk(4);
        this.sliceMatrixBuffer = gl.createBuffer();
        this.sliceLightmapBuffer = this.hasLightmap ? gl.createBuffer() : null;

        this.tmpToLocal = new Mat4();
        this.tmpPlane = [0, 0, 0, 0];

        this.lastClipSubmission = null;
    }

    // Walk the instance's own Transform path: visibility is the AND of
    // visible flags, clip planes are the intersection of kept half-spaces.
    collectPath(transform) {
        let visible = true;
        const planeNodes = [];
        let node = transform;
        while (node) {
            if (node.visible === false) visible = false;
            if (node.clipPlanes && node.clipPlanes.length) planeNodes.push(node);
            node = node.parent;
        }
        return { visible, planeNodes };
    }

    // Planes from every ancestor Transform, expressed in geometry-local space.
    buildPlanes(transform, planeNodes) {
        const planes = [];
        const instanceWorld = transform.worldMatrix;
        for (const node of planeNodes) {
            // geo-local -> node-local: inv(W_node) * W_instance
            this.tmpToLocal.inverse(node.worldMatrix);
            this.tmpToLocal.multiply(this.tmpToLocal, instanceWorld);
            for (const local of node.clipPlanes) {
                transformPlane(this.tmpPlane, this.tmpToLocal, local);
                planes.push([this.tmpPlane[0], this.tmpPlane[1], this.tmpPlane[2], this.tmpPlane[3]]);
            }
        }
        return planes;
    }

    // Conservative sphere classification against a geometry-local plane.
    // Returns -1 (all out), 0 (straddles / touches), 1 (all kept). A
    // straddling sphere can never be treated as a whole-instance pass.
    sphereVsPlane(plane, center, radius) {
        const dot = plane[0] * center[0] + plane[1] * center[1] + plane[2] * center[2];
        const nl = Math.hypot(plane[0], plane[1], plane[2]);
        const nearest = plane[3] + dot - radius * nl;
        const farthest = plane[3] + dot + radius * nl;
        if (nearest >= -EPS) return 1;
        if (farthest < -EPS) return -1;
        return 0;
    }

    makeVertex(vertexIndex, weights) {
        const geometry = this.mesh.geometry;
        const position = geometry.attributes.position.data;
        const v = {
            p: [position[vertexIndex * 3], position[vertexIndex * 3 + 1], position[vertexIndex * 3 + 2]],
            w: weights,
            attrs: {},
        };
        for (const key of this.vertexKeys) {
            if (key === 'position') continue;
            const attr = geometry.attributes[key];
            const size = attr.size;
            const o = new Float32Array(size);
            for (let i = 0; i < size; i++) o[i] = attr.data[vertexIndex * size + i];
            v.attrs[key] = o;
        }
        return v;
    }

    emitVertex(v, transform) {
        const positionChunk = this.sliceChunks.position;
        positionChunk.ensure(1);
        const base = positionChunk.count * 3;
        positionChunk.data[base] = v.p[0];
        positionChunk.data[base + 1] = v.p[1];
        positionChunk.data[base + 2] = v.p[2];
        positionChunk.count++;
        for (const key of this.vertexKeys) {
            if (key === 'position') continue;
            this.sliceChunks[key].push(v.attrs[key]);
        }

        // Carry the source instance transform on every emitted vertex so the
        // unmodified shader maps the geometry-local slice onto that instance.
        this.sliceMatrixChunk.ensure(1);
        transform.worldMatrix.toArray(this.sliceMatrixChunk.data, this.sliceMatrixChunk.count * 16);
        this.sliceMatrixChunk.count++;
        if (this.hasLightmap) {
            const lightmapSource = this.mesh.geometry.attributes.lightmapScaleOffset.data;
            this.sliceLightmapChunk.push(lightmapSource, transform.index * 4);
        }
    }

    render({ camera }) {
        const mesh = this.mesh;
        const geometry = mesh.geometry;

        // Fresh bounds every frame: source vertices may have been edited.
        geometry.computeBoundingSphere();
        const center = geometry.bounds.center;
        const radius = geometry.bounds.radius;

        this.matrixChunk.reset();
        this.lightmapChunk.reset();
        this.sliceMatrixChunk.reset();
        this.sliceLightmapChunk.reset();
        for (const key of this.vertexKeys) this.sliceChunks[key].reset();

        const fullInstances = [];
        const fragments = [];
        const lightmapSource = this.hasLightmap ? geometry.attributes.lightmapScaleOffset.data : null;

        for (const transform of mesh.instanceTransforms) {
            const { visible, planeNodes } = this.collectPath(transform);
            if (!visible) continue;

            // Conservative frustum rejection first, using the instance world
            // matrix exactly as the existing instanced culling path does.
            if (camera && camera.frustum && !camera.frustumIntersectsMesh(mesh, transform.worldMatrix)) continue;

            const planes = this.buildPlanes(transform, planeNodes);

            let fullyKept = planes.length > 0;
            let fullyOut = false;
            for (const plane of planes) {
                const result = this.sphereVsPlane(plane, center, radius);
                if (result < 0) {
                    fullyOut = true;
                    break;
                }
                if (result === 0) fullyKept = false;
            }
            if (fullyOut) continue;

            if (fullyKept) {
                this.matrixChunk.ensure(1);
                transform.worldMatrix.toArray(this.matrixChunk.data, this.matrixChunk.count * 16);
                this.matrixChunk.count++;
                if (this.hasLightmap) this.lightmapChunk.push(lightmapSource, transform.index * 4);
                fullInstances.push(transform.index);
                continue;
            }

            // No planes at all: keep the whole instance in the batch.
            if (!planes.length) {
                this.matrixChunk.ensure(1);
                transform.worldMatrix.toArray(this.matrixChunk.data, this.matrixChunk.count * 16);
                this.matrixChunk.count++;
                if (this.hasLightmap) this.lightmapChunk.push(lightmapSource, transform.index * 4);
                fullInstances.push(transform.index);
                continue;
            }

            this.clipInstance(transform, planes, fragments);
        }

        // Rebuild the read-only submission record from this frame's inputs.
        this.lastClipSubmission = Object.freeze({
            full: Object.freeze(fullInstances.slice()),
            fragments: Object.freeze(fragments.map((f) => Object.freeze(f))),
        });

        // No draw calls at all when nothing survived.
        if (fullInstances.length) this.submitFullBatch(fullInstances);
        const sliceVertexCount = this.sliceChunks.position.count;
        if (sliceVertexCount) this.submitSlices(sliceVertexCount);
    }

    clipInstance(transform, planes, fragments) {
        const geometry = this.mesh.geometry;
        const indexAttr = geometry.attributes.index;
        const start = geometry.drawRange.start || 0;
        const count = geometry.drawRange.count;
        // drawRange.count is a number of indices (indexed) or vertices
        // (non-indexed); either way it covers count / 3 triangles.
        const triangleCount = count / 3;

        for (let t = 0; t < triangleCount; t++) {
            let i0, i1, i2;
            if (indexAttr) {
                const o = start + t * 3;
                i0 = indexAttr.data[o];
                i1 = indexAttr.data[o + 1];
                i2 = indexAttr.data[o + 2];
            } else {
                i0 = start + t * 3;
                i1 = i0 + 1;
                i2 = i0 + 2;
            }

            let poly = [
                this.makeVertex(i0, [1, 0, 0]),
                this.makeVertex(i1, [0, 1, 0]),
                this.makeVertex(i2, [0, 0, 1]),
            ];

            for (const plane of planes) {
                poly = clipPolygon(poly, plane);
                if (poly.length < 3) break;
            }
            if (poly.length < 3) continue;

            const sourceTriangle = Math.floor(start / 3) + t;
            // Fan triangulation preserves the source winding order. Skip
            // zero-area fans (on-plane vertices can collapse to coincident
            // points); triangles with no remaining area are never submitted.
            for (let k = 1; k < poly.length - 1; k++) {
                const tri = [poly[0], poly[k], poly[k + 1]];
                if (!triangleAreaSq(tri[0].p, tri[1].p, tri[2].p)) continue;
                fragments.push(
                    Object.freeze({
                        instance: transform.index,
                        triangle: sourceTriangle,
                        weights: Object.freeze(tri.map((v) => Object.freeze([v.w[0], v.w[1], v.w[2]]))),
                    })
                );
                for (const v of tri) this.emitVertex(v, transform);
            }
        }
    }

    uploadBuffer(buffer, target, data) {
        const gl = this.gl;
        gl.bindBuffer(target, buffer);
        gl.renderer.state.boundBuffer = buffer;
        gl.bufferData(target, data, gl.DYNAMIC_DRAW);
    }

    submitFullBatch(fullInstances) {
        const mesh = this.mesh;
        const gl = this.gl;
        const geometry = mesh.geometry;

        this.uploadBuffer(this.matrixBuffer, gl.ARRAY_BUFFER, this.matrixChunk.view());
        const attributes = {};
        for (const key of this.vertexKeys) attributes[key] = geometry.attributes[key]; // read-only reuse
        if (geometry.attributes.index) attributes.index = geometry.attributes.index; // read-only reuse
        attributes.instanceMatrix = {
            size: 16,
            type: gl.FLOAT,
            target: gl.ARRAY_BUFFER,
            normalized: false,
            stride: 0,
            offset: 0,
            divisor: 1,
            buffer: this.matrixBuffer,
            count: fullInstances.length,
            needsUpdate: false,
        };
        if (this.hasLightmap) {
            this.uploadBuffer(this.lightmapBuffer, gl.ARRAY_BUFFER, this.lightmapChunk.view());
            attributes.lightmapScaleOffset = {
                size: 4,
                type: gl.FLOAT,
                target: gl.ARRAY_BUFFER,
                normalized: false,
                stride: 0,
                offset: 0,
                divisor: 1,
                buffer: this.lightmapBuffer,
                count: fullInstances.length,
                needsUpdate: false,
            };
        }

        const holder = this.getBatchHolder();
        holder.attributes = attributes;
        holder.isInstanced = true;
        holder.instancedCount = fullInstances.length;
        holder.drawRange.start = geometry.drawRange.start || 0;
        holder.drawRange.count = geometry.drawRange.count;
        holder.draw({ program: mesh.program, mode: mesh.mode });
    }

    submitSlices(vertexCount) {
        const mesh = this.mesh;
        const gl = this.gl;
        const attributes = {};
        for (const key of this.vertexKeys) {
            const chunk = this.sliceChunks[key];
            const sourceAttr = mesh.geometry.attributes[key];
            this.uploadBuffer(this.sliceBuffers[key], gl.ARRAY_BUFFER, chunk.view());
            attributes[key] = {
                size: sourceAttr.size,
                type: gl.FLOAT,
                target: gl.ARRAY_BUFFER,
                normalized: false,
                stride: 0,
                offset: 0,
                divisor: 0,
                buffer: this.sliceBuffers[key],
                count: vertexCount,
                needsUpdate: false,
            };
        }

        // Per-vertex source instance matrix (divisor 0): the unmodified
        // shader's instanceMatrix * position then lands each vertex on its
        // source instance without the mesh world matrix being applied twice.
        this.uploadBuffer(this.sliceMatrixBuffer, gl.ARRAY_BUFFER, this.sliceMatrixChunk.view());
        attributes.instanceMatrix = {
            size: 16,
            type: gl.FLOAT,
            target: gl.ARRAY_BUFFER,
            normalized: false,
            stride: 0,
            offset: 0,
            divisor: 0,
            buffer: this.sliceMatrixBuffer,
            count: vertexCount,
            needsUpdate: false,
        };
        if (this.hasLightmap) {
            this.uploadBuffer(this.sliceLightmapBuffer, gl.ARRAY_BUFFER, this.sliceLightmapChunk.view());
            attributes.lightmapScaleOffset = {
                size: 4,
                type: gl.FLOAT,
                target: gl.ARRAY_BUFFER,
                normalized: false,
                stride: 0,
                offset: 0,
                divisor: 0,
                buffer: this.sliceLightmapBuffer,
                count: vertexCount,
                needsUpdate: false,
            };
        }
        const holder = this.getSliceHolder();
        holder.attributes = attributes;
        holder.isInstanced = false;
        holder.instancedCount = 0;
        holder.drawRange.start = 0;
        holder.drawRange.count = vertexCount;
        holder.draw({ program: mesh.program, mode: mesh.mode });
    }

    // Minimal drawable holders that go through Geometry's own draw chain
    // (VAO creation, attribute binding, instanced dispatch) without mutating
    // any source Geometry metadata.
    getBatchHolder() {
        if (this._batchHolder) return this._batchHolder;
        const Geometry = this.mesh.geometry.constructor;
        this._batchHolder = new Geometry(this.gl, {});
        return this._batchHolder;
    }

    getSliceHolder() {
        if (this._sliceHolder) return this._sliceHolder;
        const Geometry = this.mesh.geometry.constructor;
        this._sliceHolder = new Geometry(this.gl, {});
        return this._sliceHolder;
    }

    dispose() {
        const gl = this.gl;
        gl.deleteBuffer(this.matrixBuffer);
        if (this.lightmapBuffer) gl.deleteBuffer(this.lightmapBuffer);
        gl.deleteBuffer(this.sliceMatrixBuffer);
        if (this.sliceLightmapBuffer) gl.deleteBuffer(this.sliceLightmapBuffer);
        for (const key in this.sliceBuffers) gl.deleteBuffer(this.sliceBuffers[key]);
        for (const holder of [this._batchHolder, this._sliceHolder]) {
            if (!holder) continue;
            for (const key in holder.VAOs) gl.renderer.deleteVertexArray(holder.VAOs[key]);
        }
        this.lastClipSubmission = null;
    }
}
