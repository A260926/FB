import type { Transform } from '../core/Transform.js';
import type { Mesh } from '../core/Mesh.js';
import type { Geometry } from '../core/Geometry.js';
import type { Program } from '../core/Program.js';
import type { Camera } from '../core/Camera.js';
import type { Mat4 } from '../math/Mat4.js';
import type { PrototypeInstance } from './PrototypeInstance.js';

/** One concrete, indexed placement of a source mesh through shared prototypes. */
export interface PrototypeRenderRecord {
    /** The original Mesh that actually draws this occurrence. */
    source: Mesh;

    /** Outer-to-inner PrototypeInstance path; empty for an ordinary mesh. */
    instancePath: PrototypeInstance[];

    /** Composed world matrix for this occurrence only. */
    worldMatrix: Mat4;

    geometry: Geometry;
    program: Program;
    renderOrder: number;
}

export interface PrototypeSceneStats {
    sourceVisits: number;
    occurrenceUpdates: number;
    boundsBuilds: number;
    cullTests: number;
}

export interface PrototypeRenderListOptions {
    camera?: Camera;
    sort?: boolean;
    frustumCull?: boolean;
}

/**
 * Incremental index of shared prototype subtrees attached to an ordinary,
 * parentless scene root. Records are owned by the index and read-only for
 * callers; they are not retained across sync snapshots.
 */
export class PrototypeScene {
    root: Transform;
    stats: PrototypeSceneStats;
    readonly disposed: boolean;

    constructor(root: Transform);

    /** Record an invalidation after TRS/matrix/visible/resource/order/graph edits. */
    markDirty(node: Transform): void;

    /** Rebuild CPU bounds immediately, then re-cull every occurrence of the geometry. */
    markGeometryDirty(geometry: Geometry): void;

    /** Record a program transparency/depth-state change. */
    markProgramDirty(program: Program): void;

    sync(): void;

    getRenderList(options?: PrototypeRenderListOptions): PrototypeRenderRecord[];

    resetStats(): void;

    /** Safe to call repeatedly; never releases caller Geometry/Program resources. */
    dispose(): void;
}
