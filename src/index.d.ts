import { BufferGeometry } from 'three';

export declare type ModifyParams = {
    split?: boolean
    uvSmooth?: boolean
    preserveEdges?: boolean
    flatOnly?: boolean
    maxTriangles?: number
    weight?: number
    /**
     * Preserve the true control cage topology using explicit control point identities.
     *
     * When true, adjacency and edge opposite points are found through
     * geometry.userData.loopVertexIds instead of hashed positions: corners split by UV seams
     * can share one identity while coincident corners of disconnected components keep
     * different identities. The output stays non-indexed and carries its own
     * userData.loopVertexIds, with deterministic ids for newly created edge points.
     *
     * Indexed geometry without loopVertexIds uses the original vertex indices as identities.
     * Non-indexed geometry must provide loopVertexIds, an array of non-negative safe integers
     * with one entry per position element. Throws when the array is missing, malformed, or when
     * corners sharing an identity have inconsistent positions / position morph values.
     * Cannot be combined with uvSmooth = true.
     */
    topologyAware?: boolean
}

export declare class LoopSubdivision {
    static modify(bufferGeometry: BufferGeometry, iterations: number = 1, params: ModifyParams = {}): BufferGeometry
    static edgeSplit(geometry: BufferGeometry, params?: ModifyParams): BufferGeometry
    static flat(geometry: BufferGeometry, params?: ModifyParams): BufferGeometry
    static smooth(geometry: BufferGeometry, params?: ModifyParams): BufferGeometry
}
