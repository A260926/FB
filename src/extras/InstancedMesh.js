import { Transform } from '../core/Transform.js';
import { Mesh } from '../core/Mesh.js';
import { Vec4 } from '../math/Vec4.js';
import { ClipEngine } from './ClipEngine.js';

export class InstancedMesh extends Mesh {
    constructor(...args) {
        super(...args);

        // Skip renderer frustum culling
        this.frustumCulled = false;
        this.isInstancedMesh = true;
        this.clippingEnabled = false;
        this.clipEngine = null;
    }

    addFrustumCull() {
        this.instanceTransforms = null;
        this.instanceLightmapScaleOffset = null;
        this.totalInstanceCount = 0;
        this.frustumCullFunction = null;
        this.instanceRenderList = null;

        // Get instanced mesh
        if (!this.geometry.attributes.instanceMatrix)
            console.error(`mesh ${this.name ? `"${this.name}" ` : ``}missing instanceMatrix attribute; unable to frustum cull`);

        // Make list of transforms from instanceMatrix
        const matrixData = this.geometry.attributes.instanceMatrix.data;
        this.instanceTransforms = [];
        for (let i = 0, j = 0; i < matrixData.length; i += 16, j++) {
            const transform = new Transform();
            transform.index = j;
            transform.matrix.fromArray(matrixData, i);
            transform.decompose();
            this.instanceTransforms.push(transform);
            // Add transforms to parent to update world matrices
            transform.setParent(this.parent);
        }
        this.totalInstanceCount = this.instanceTransforms.length;

        // Check for lightmap attributes - attach to transform
        if (!!this.geometry.attributes.lightmapScaleOffset) {
            const lightmapData = this.geometry.attributes.lightmapScaleOffset.data;
            for (let i = 0, j = 0; i < lightmapData.length; i += 4, j++) {
                this.instanceTransforms[j].lightmapData = new Vec4().fromArray(lightmapData, i);
            }
        }

        this.frustumCullFunction = ({ camera }) => {
            // frustum cull transforms each frame - pass world matrix
            this.instanceRenderList = [];
            this.instanceTransforms.forEach((transform) => {
                if (!camera.frustumIntersectsMesh(this, transform.worldMatrix)) return;
                this.instanceRenderList.push(transform);
            });

            // update instanceMatrix and instancedCount with visible
            this.instanceRenderList.forEach((transform, i) => {
                transform.matrix.toArray(this.geometry.attributes.instanceMatrix.data, i * 16);

                // Update lightmap attr
                if (transform.lightmapData) {
                    transform.lightmapData.toArray(this.geometry.attributes.lightmapScaleOffset.data, i * 4);
                    this.geometry.attributes.lightmapScaleOffset.needsUpdate = true;
                }
            });
            this.geometry.instancedCount = this.instanceRenderList.length;
            this.geometry.attributes.instanceMatrix.needsUpdate = true;
        };

        this.onBeforeRender(this.frustumCullFunction);
    }

    // Local clipping requires the per-instance transform graph built by
    // addFrustumCull(). Renderer.render stays the only submission entry.
    enableClipping() {
        if (this.clippingEnabled) return this;
        if (!this.frustumCullFunction) {
            console.error(`mesh ${this.name ? `"${this.name}" ` : ``}requires addFrustumCull() before enableClipping()`);
            return this;
        }

        // The clip engine performs its own conservative frustum rejection;
        // stop the compaction callback from rewriting source buffers.
        this.offBeforeRender(this.frustumCullFunction);

        // Restore source instance attributes to their full, original ordering
        // (a previous culled frame may have compacted them).
        this.restoreInstanceAttributes();

        this.clipEngine = new ClipEngine(this);
        this.clippingEnabled = true;
        return this;
    }

    disableClipping() {
        if (!this.clippingEnabled) return this;

        // Release every temporary buffer / VAO we created; caller resources
        // (source geometry buffers) are never deleted.
        this.clipEngine.dispose();
        this.clipEngine = null;
        this.clippingEnabled = false;

        // Return to the plain frustum-culled instanced path.
        this.restoreInstanceAttributes();
        this.onBeforeRender(this.frustumCullFunction);
        return this;
    }

    // Read-only record of the latest clipped submission: full-batch source
    // indices plus per-slice source instance / triangle / barycentric weights.
    get lastClipSubmission() {
        return this.clipEngine ? this.clipEngine.lastClipSubmission : null;
    }

    restoreInstanceAttributes() {
        if (!this.instanceTransforms) return;
        this.instanceTransforms.forEach((transform, i) => {
            transform.matrix.toArray(this.geometry.attributes.instanceMatrix.data, i * 16);

            // Update lightmap attr
            if (transform.lightmapData) {
                transform.lightmapData.toArray(this.geometry.attributes.lightmapScaleOffset.data, i * 4);
                this.geometry.attributes.lightmapScaleOffset.needsUpdate = true;
            }
        });
        this.geometry.instancedCount = this.totalInstanceCount;
        this.geometry.attributes.instanceMatrix.needsUpdate = true;
    }

    draw({ camera } = {}) {
        if (!this.clippingEnabled) return super.draw({ camera });

        // Same uniform / program setup as Mesh.draw, but submission is driven
        // by the clip engine through temporary geometries instead of the
        // source Geometry's instanced draw.
        if (camera) {
            // Add empty matrix uniforms to program if unset
            if (!this.program.uniforms.modelMatrix) {
                Object.assign(this.program.uniforms, {
                    modelMatrix: { value: null },
                    viewMatrix: { value: null },
                    modelViewMatrix: { value: null },
                    normalMatrix: { value: null },
                    projectionMatrix: { value: null },
                    cameraPosition: { value: null },
                });
            }

            // Set the matrix uniforms
            this.program.uniforms.projectionMatrix.value = camera.projectionMatrix;
            this.program.uniforms.cameraPosition.value = camera.worldPosition;
            this.program.uniforms.viewMatrix.value = camera.viewMatrix;
            this.modelViewMatrix.multiply(camera.viewMatrix, this.worldMatrix);
            this.normalMatrix.getNormalMatrix(this.modelViewMatrix);
            this.program.uniforms.modelMatrix.value = this.worldMatrix;
            this.program.uniforms.modelViewMatrix.value = this.modelViewMatrix;
            this.program.uniforms.normalMatrix.value = this.normalMatrix;
        }
        this.beforeRenderCallbacks.forEach((f) => f && f({ mesh: this, camera }));

        // determine if faces need to be flipped - when mesh scaled negatively
        const flipFaces = this.program.cullFace && this.worldMatrix.determinant() < 0;
        this.program.use({ flipFaces });
        this.clipEngine.render({ camera });
        this.afterRenderCallbacks.forEach((f) => f && f({ mesh: this, camera }));
    }

    removeFrustumCull() {
        // Clipping resources and callbacks must go as well.
        if (this.clippingEnabled) this.disableClipping();

        this.offBeforeRender(this.frustumCullFunction);
        this.geometry.instancedCount = this.totalInstanceCount;
        this.instanceTransforms.forEach((transform, i) => {
            transform.matrix.toArray(this.geometry.attributes.instanceMatrix.data, i * 16);

            // Update lightmap attr
            if (transform.lightmapData) {
                transform.lightmapData.toArray(this.geometry.attributes.lightmapScaleOffset.data, i * 4);
                this.geometry.attributes.lightmapScaleOffset.needsUpdate = true;
            }
        });
        this.geometry.attributes.instanceMatrix.needsUpdate = true;
    }
}
