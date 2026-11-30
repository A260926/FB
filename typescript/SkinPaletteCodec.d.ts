import { Mesh } from './Mesh';
import { Texture2D } from './Texture2D';

export interface ISkinPaletteProjection {
    /**
     * Number of basis palettes used by the reconstruction. -1 on fallback.
     */
    rank: number;
    /**
     * Basis coefficients of the reconstruction. Empty when rank <= 0.
     */
    coefficients: Float32Array;
    /**
     * Reconstructed palette (Float64Array), or an independent copy of the
     * input palette (Float32Array) on fallback.
     */
    palette: Float64Array | Float32Array;
    /**
     * Maximum per-vertex euclidean distance between the reconstructed and
     * the input palette positions, in world units.
     */
    error: number;
    /**
     * Conservative bound of error plus the shader float32 accumulation.
     */
    errorBound: number;
    /**
     * True when no basis prefix satisfies maxError and the full palette
     * has to be uploaded instead.
     */
    fallback: boolean;
}

export class SkinPaletteCodec {

    constructor(mesh: Mesh, palettes: Float32Array[], maxRank?: number);

    /**
     * Number of basis palettes kept after training. 0 for a zero rank
     * training set.
     */
    readonly basisCount: number;

    /**
     * Read only RGBA float atlas. Width is 4 * J, height is 1 + basisCount.
     */
    readonly texture: Texture2D;

    /**
     * Project a current palette onto the trained basis.
     */
    project(palette: Float32Array, maxError?: number): ISkinPaletteProjection;
}
