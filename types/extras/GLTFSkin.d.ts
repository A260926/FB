import { Mesh } from '../core/Mesh.js';
import { Mat4 } from '../math/Mat4.js';
import { Texture } from '../core/Texture.js';

import type { OGLRenderingContext } from '../core/Renderer.js';
import type { Geometry } from '../core/Geometry.js';
import type { Program } from '../core/Program.js';
import type { Camera } from '../core/Camera.js';

export interface GLTFSkinSkeleton {
    joints: { worldMatrix: Mat4; bindInverse: Mat4 }[];
}

export interface GLTFSkinOptions {
    skeleton: GLTFSkinSkeleton;
    geometry: Geometry;
    program: Program;
    mode: GLenum;
}

export interface GLTFSkinMotionHistory {
    frame: number | null;
    token: number | null;
    frozen: boolean;
    valid: boolean;
}

/**
 * A mesh with a skeleton and bones for animation.
 * @see {@link https://github.com/oframe/ogl/blob/master/src/extras/GLTFSkin.js | Source}
 */
export class GLTFSkin<TProgram extends Program = Program> extends Mesh {
    skeleton: GLTFSkinSkeleton;
    program: TProgram;

    boneMatrices: Float32Array;
    boneTextureSize: number;
    boneTexture: Texture;

    /** Whether dual-pose motion output is enabled. */
    motionEnabled: boolean;
    /** Frozen palette when motion output is enabled. */
    frozenBoneMatrices?: Float32Array | null;
    /** Frozen previous-frame palette when motion output is enabled. */
    previousBoneMatrices?: Float32Array | null;
    /** Independent previous-frame bone texture, owned by this skin. */
    previousBoneTexture?: Texture | null;
    /** Per-skin motion frame bookkeeping. */
    motionHistory: GLTFSkinMotionHistory | null;
    /** Renderer instance the frozen history belongs to. */
    motionRenderer: import('../core/Renderer.js').Renderer | null;
    /** Reset token observed when the history was frozen. */
    motionResetToken: number | null;

    constructor(gl: OGLRenderingContext, options?: Partial<GLTFSkinOptions>);

    createBoneTexture(): void;

    /** Enable or disable dual-pose motion output. Returns this. */
    setMotionHistory(enabled: boolean): this;

    updateUniforms(): void;

    updateMotionUniforms(camera?: Camera): void;

    override draw(options?: { camera?: Camera }): void;
}
