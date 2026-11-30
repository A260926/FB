import { Mesh } from '../core/Mesh.js';
import { Mat4 } from '../math/Mat4.js';
import { Texture } from '../core/Texture.js';

const tempMat4 = /* @__PURE__ */ new Mat4();
const identity = /* @__PURE__ */ new Mat4();
const motionIdentity = /* @__PURE__ */ new Mat4();

export class GLTFSkin extends Mesh {
    constructor(gl, { skeleton, geometry, program, mode = gl.TRIANGLES } = {}) {
        super(gl, { geometry, program, mode });
        this.skeleton = skeleton;
        this.program = program;
        this.motionEnabled = false;
        this.motionHistory = null;
        this.motionRenderer = null;
        this.motionResetToken = null;
        this.createBoneTexture();
    }

    createBoneTexture() {
        if (!this.skeleton.joints.length) return;
        const size = Math.max(4, Math.pow(2, Math.ceil(Math.log(Math.sqrt(this.skeleton.joints.length * 4)) / Math.LN2)));
        this.boneMatrices = new Float32Array(size * size * 4);
        this.boneTextureSize = size;
        this.boneTexture = new Texture(this.gl, {
            image: this.boneMatrices,
            generateMipmaps: false,
            type: this.gl.FLOAT,
            internalFormat: this.gl.renderer.isWebgl2 ? this.gl.RGBA32F : this.gl.RGBA,
            minFilter: this.gl.NEAREST,
            magFilter: this.gl.NEAREST,
            flipY: false,
            width: size,
        });
    }

    // Enable or disable dual-pose motion output.
    // Enabling allocates independent previous-pose textures; disabling only
    // releases the textures this feature created, exactly once.
    setMotionHistory(enabled) {
        enabled = !!enabled;
        if (enabled === this.motionEnabled) return this;

        if (enabled) {
            this.motionEnabled = true;
            this.motionHistory = { frame: null, token: null, frozen: false, valid: false };
            if (!this.skeleton.joints.length) return this;

            const size = this.boneTextureSize;
            this.previousBoneMatrices = new Float32Array(size * size * 4);
            this.previousBoneTexture = new Texture(this.gl, {
                image: this.previousBoneMatrices,
                generateMipmaps: false,
                type: this.gl.FLOAT,
                internalFormat: this.gl.renderer.isWebgl2 ? this.gl.RGBA32F : this.gl.RGBA,
                minFilter: this.gl.NEAREST,
                magFilter: this.gl.NEAREST,
                flipY: false,
                width: size,
            });
            this.frozenBoneMatrices = new Float32Array(size * size * 4);
        } else {
            this.motionEnabled = false;
            this.motionHistory = null;
            if (this.previousBoneTexture) {
                this.gl.deleteTexture(this.previousBoneTexture.texture);
                this.previousBoneTexture = null;
                this.previousBoneMatrices = null;
                this.frozenBoneMatrices = null;
            }
        }
        return this;
    }

    updateUniforms() {
        // Update bone texture
        this.skeleton.joints.forEach((bone, i) => {
            // Find difference between current and bind pose
            tempMat4.multiply(bone.worldMatrix, bone.bindInverse);
            this.boneMatrices.set(tempMat4, i * 16);
        });
        this.boneTexture.needsUpdate = true;
        // Reset for programs shared between multiple skins
        this.program.uniforms.boneTexture.value = this.boneTexture;
        this.program.uniforms.boneTextureSize.value = this.boneTextureSize;
    }

    // Whether the active program declares motion-output uniforms. Checked
    // against sampled locations so a program is only classified once compiled.
    programUsesMotion() {
        const locations = this.program.uniformLocations;
        if (!locations) return !!this.program.uniforms.motionHistoryValid;
        for (const activeUniform of locations.keys()) {
            if (activeUniform.uniformName === 'motionHistoryValid') return true;
        }
        return false;
    }

    draw({ camera } = {}) {
        if (!this.program.uniforms.boneTexture) {
            Object.assign(this.program.uniforms, {
                boneTexture: { value: this.boneTexture },
                boneTextureSize: { value: this.boneTextureSize },
            });
        }

        if (this.motionEnabled) {
            if (!this.skeleton.joints.length) {
                this.assertMotionContext(camera);
                this.updateUniforms();
                if (this.program.uniforms.motionHistoryValid) this.program.uniforms.motionHistoryValid.value = false;
            } else {
                if (!this.program.uniforms.previousBoneTexture) {
                    Object.assign(this.program.uniforms, {
                        previousBoneTexture: { value: this.previousBoneTexture },
                        previousBoneTextureSize: { value: this.boneTextureSize },
                        motionViewProjectionMatrix: { value: null },
                        previousMotionViewProjectionMatrix: { value: null },
                        motionHistoryValid: { value: false },
                    });
                }
                this.updateMotionUniforms(camera);
            }
        } else {
            this.updateUniforms();
            // A skin with motion output off must never sample another skin's
            // history through a shared program. Only touch the motion uniforms
            // when the program actually declares them, so legacy shaders and
            // programs keep their exact previous upload path.
            if (this.programUsesMotion()) {
                if (!this.program.uniforms.previousBoneTexture) {
                    Object.assign(this.program.uniforms, {
                        previousBoneTexture: { value: this.boneTexture },
                        previousBoneTextureSize: { value: this.boneTextureSize },
                        motionViewProjectionMatrix: { value: motionIdentity },
                        previousMotionViewProjectionMatrix: { value: motionIdentity },
                        motionHistoryValid: { value: false },
                    });
                }
                this.program.uniforms.previousBoneTexture.value = this.boneTexture;
                this.program.uniforms.previousBoneTextureSize.value = this.boneTextureSize;
                this.program.uniforms.motionViewProjectionMatrix.value = camera ? camera.projectionViewMatrix : motionIdentity;
                this.program.uniforms.previousMotionViewProjectionMatrix.value = camera ? camera.projectionViewMatrix : motionIdentity;
                this.program.uniforms.motionHistoryValid.value = false;
            }
        }

        // Switch the world matrix with identity to ignore any transforms
        // on the mesh itself - only use skeleton's transforms
        const _worldMatrix = this.worldMatrix;
        this.worldMatrix = identity;

        super.draw({ camera });

        // Switch back to leave identity untouched
        this.worldMatrix = _worldMatrix;
    }

    // Required context for any motion-enabled draw, even one with no joints.
    assertMotionContext(camera) {
        const renderer = this.gl.renderer;
        if (!renderer.motionFrameStarted || renderer.motionFrame === null) {
            throw new Error('GLTFSkin motion history requires Renderer.beginMotionFrame(id) and a camera passed to Renderer.render');
        }
        if (!camera) {
            throw new Error('GLTFSkin motion history requires a camera passed to Renderer.render');
        }
    }

    updateMotionUniforms(camera) {
        this.assertMotionContext(camera);
        const renderer = this.gl.renderer;
        const frame = renderer.motionFrame;
        const history = this.motionHistory;

        // If the renderer changed, or was reset, any previously frozen history
        // is void: histories belong to a single renderer instance.
        if (this.motionRenderer !== renderer || this.motionResetToken !== renderer.motionResetToken) {
            history.frame = null;
            history.frozen = false;
            history.valid = false;
            this.motionRenderer = renderer;
            this.motionResetToken = renderer.motionResetToken;
        }

        // First actual draw of this skin in this frame: freeze the bone palette
        if (!history.frozen || history.frame !== frame) {
            const previousValid = history.frozen === true && history.frame === frame - 1;

            this.skeleton.joints.forEach((bone, i) => {
                tempMat4.multiply(bone.worldMatrix, bone.bindInverse);
                this.boneMatrices.set(tempMat4, i * 16);
            });

            // Previous pose comes only from the immediately preceding frozen
            // palette; otherwise it collapses to the current pose (zero motion).
            if (previousValid) this.previousBoneMatrices.set(this.frozenBoneMatrices);
            else this.previousBoneMatrices.set(this.boneMatrices);
            this.frozenBoneMatrices.set(this.boneMatrices);

            this.boneTexture.needsUpdate = true;
            this.previousBoneTexture.needsUpdate = true;

            history.frame = frame;
            history.frozen = true;
            history.valid = previousValid;
        }

        const cameraHistory = renderer.getMotionCamera(camera);
        if (!cameraHistory) {
            throw new Error('GLTFSkin motion history requires the camera to be rendered through Renderer.render in the current motion frame');
        }
        const cameraValid = cameraHistory.frozen === true && cameraHistory.frame === frame && cameraHistory.valid === true;
        const valid = history.valid === true && cameraValid;

        // Bind this skin's own textures to the (possibly shared) program
        this.program.uniforms.boneTexture.value = this.boneTexture;
        this.program.uniforms.boneTextureSize.value = this.boneTextureSize;
        this.program.uniforms.previousBoneTexture.value = this.previousBoneTexture;
        this.program.uniforms.previousBoneTextureSize.value = this.boneTextureSize;
        this.program.uniforms.motionViewProjectionMatrix.value = cameraHistory.frozenMatrix;
        this.program.uniforms.previousMotionViewProjectionMatrix.value = cameraHistory.previousMatrix;
        this.program.uniforms.motionHistoryValid.value = valid;
    }
}
