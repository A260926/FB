import { Mat4 } from '../math/Mat4.js';
import { Vec3 } from '../math/Vec3.js';
import { PrototypeInstance } from './PrototypeInstance.js';

const tempMat4a = new Mat4();
const tempMat4b = new Mat4();
const tempVec3 = new Vec3();

/**
 * Incremental scene index for shared prototype subtrees.
 *
 * The scene graph itself is never duplicated: PrototypeInstance nodes only
 * reference their source subtree, and this index keeps the dependency
 * information needed to expand every concrete occurrence (mesh placement).
 * Edits are announced through the mark* methods; sync() refreshes only the
 * occurrences that actually depend on the changed nodes or resources.
 */
export class PrototypeScene {
    constructor(root) {
        if (!root) throw new Error('PrototypeScene: a root Transform is required');

        this.root = root;
        this.disposed = false;
        this.everSynced = false;

        this.stats = {
            sourceVisits: 0,
            occurrenceUpdates: 0,
            boundsBuilds: 0,
            cullTests: 0,
        };

        // Pending invalidations - the mark* methods only record.
        this.nodeDirty = new Set();
        this.geometryDirty = new Set();
        this.programDirty = new Set();

        // Node -> structural info; shared source subtrees are indexed once.
        this.nodeInfo = new Map();
        // Geometry / Program -> dependent live occurrences.
        this.geomInfo = new Map();
        this.progInfo = new Map();

        // Live occurrences keyed by their stable, never-reused id.
        this.occurrences = new Map();
        // Same records in current depth-first expansion order.
        this.orderedOccurrences = [];
        this.nextId = 0;
        this.nextInfoId = 0;

        // Per-camera cull/sort state so interleaved cameras never share fields.
        this.views = new Map();

        this.rootInfo = null;
    }

    /* ---------------------------------- marks ---------------------------------- */

    markDirty(node) {
        this._checkAlive();
        if (!node) return;
        this.nodeDirty.add(node);
    }

    markGeometryDirty(geometry) {
        this._checkAlive();
        if (!geometry) return;

        // Rebuild the CPU bounds immediately so culling never has to wait for
        // a vertex upload inside draw().
        if (geometry.attributes && geometry.attributes.position) {
            geometry.computeBoundingBox();
            geometry.computeBoundingSphere();
            this.stats.boundsBuilds++;
            geometry._prototypeBoundsVersion = (geometry._prototypeBoundsVersion || 0) + 1;
        }

        this.geometryDirty.add(geometry);

        // Every occurrence using this geometry must be re-culled for every
        // camera, including ones on hidden branches or outside the frustum.
        const entry = this.geomInfo.get(geometry);
        if (entry) for (const occ of entry.occurrences) this._invalidateCull(occ);
    }

    markProgramDirty(program) {
        this._checkAlive();
        if (!program) return;
        // Only record. Sort groups read live program state at query time, so
        // no cached cull/sort field has to be dropped here.
        this.programDirty.add(program);
    }

    resetStats() {
        this._checkAlive();
        this.stats.sourceVisits = 0;
        this.stats.occurrenceUpdates = 0;
        this.stats.boundsBuilds = 0;
        this.stats.cullTests = 0;
    }

    dispose() {
        if (this.disposed) return;
        this.disposed = true;

        // Only release references owned by this index; caller Geometry and
        // Program resources are intentionally left untouched.
        this.nodeDirty.clear();
        this.geometryDirty.clear();
        this.programDirty.clear();
        this.nodeInfo.clear();
        this.geomInfo.clear();
        this.progInfo.clear();
        this.occurrences.clear();
        this.orderedOccurrences = [];
        this.views.clear();
        this.rootInfo = null;
        this.root = null;
    }

    _checkAlive() {
        if (this.disposed) throw new Error('PrototypeScene has been disposed');
    }

    /* ---------------------------------- sync ----------------------------------- */

    sync() {
        this._checkAlive();

        if (!this.everSynced) {
            const snapshot = this._snapshotStats();
            try {
                this._buildFromScratch();
            } catch (error) {
                // First attempt failed: roll counters back and leave no state.
                this._restoreStats(snapshot);
                throw error;
            }
            this.everSynced = true;
            this._clearDirty();
            return;
        }

        const snapshot = this._snapshotStats();
        try {
            this._syncIncremental();
        } catch (error) {
            // A failed (e.g. cyclic) sync publishes nothing; counters for the
            // aborted attempt are rolled back as well.
            this._restoreStats(snapshot);
            throw error;
        }
    }

    _snapshotStats() {
        return { ...this.stats };
    }

    _restoreStats(snapshot) {
        this.stats.sourceVisits = snapshot.sourceVisits;
        this.stats.occurrenceUpdates = snapshot.occurrenceUpdates;
        this.stats.boundsBuilds = snapshot.boundsBuilds;
        this.stats.cullTests = snapshot.cullTests;
    }

    _syncIncremental() {
        const updatedOccurrences = new Set();
        let structureChanged = false;

        if (this.nodeDirty.size) {
            // Phase 1: plan and validate all structural changes into local
            // state. A prototype cycle throws here, before any published
            // record or GL state is touched.
            const localInfo = new Map();
            const patches = new Map();
            const parentPatches = [];
            const pending = [];
            const planned = new Set();

            for (const node of this.nodeDirty) {
                const info = this.nodeInfo.get(node);
                if (info && !planned.has(info)) {
                    planned.add(info);
                    if (this._planStructure(info, localInfo, patches, parentPatches, pending, planned)) {
                        structureChanged = true;
                    }
                }
            }

            // Cycle validation over newly attached subtrees only. Until this
            // finishes successfully no live info is mutated.
            for (const item of pending) {
                this._validateStructure(item.childInfo, this._sourceStackFor(item.parentInfo, localInfo), localInfo);
            }

            if (structureChanged) {
                // Phase 2: apply the deferred parent/child patches, then merge.
                for (const [info, parentInfo] of parentPatches) info.parentInfo = parentInfo;
                for (const [info, childInfos] of patches) info.childInfos = childInfos;
                for (const [node, info] of localInfo) this.nodeInfo.set(node, info);
                this._pruneUnreachable();
                this._reconcileOccurrences(updatedOccurrences);
            }
        }

        // Phase 3: field updates on surviving nodes / occurrences.
        for (const node of this.nodeDirty) {
            const info = this.nodeInfo.get(node);
            if (!info) continue;
            this.stats.sourceVisits++;
            this._refreshNode(info, updatedOccurrences);
        }

        for (const geometry of this.geometryDirty) {
            const entry = this.geomInfo.get(geometry);
            if (entry) for (const occ of entry.occurrences) this._invalidateCull(occ);
        }
        // programDirty is intentionally only recorded: queries read the live
        // transparency / depth state when building sort groups.

        this._flushOccurrences(updatedOccurrences);
        this._clearDirty();
    }

    _clearDirty() {
        this.nodeDirty.clear();
        this.geometryDirty.clear();
        this.programDirty.clear();
    }

    _buildFromScratch() {
        // A failed first attempt must not leave partial index state behind.
        this.nodeInfo.clear();
        this.geomInfo.clear();
        this.progInfo.clear();
        this.occurrences.clear();
        this.orderedOccurrences = [];
        this.views.clear();
        this.nextId = 0;

        const localInfo = new Map();
        const rootInfo = this._buildInfo(this.root, null, 'root', new Set(), localInfo);
        this._validateStructure(rootInfo, new Set(), localInfo);

        for (const [node, info] of localInfo) this.nodeInfo.set(node, info);
        this.rootInfo = rootInfo;
        const initial = new Set();
        this._reconcileOccurrences(initial);
        this._flushOccurrences(initial);
    }

    /**
     * Build structural info for a node and its whole subtree into localInfo.
     * Source roots are built once and shared by every instance referencing
     * them. Every node entered here is one real source-structure visit.
     */
    _buildInfo(node, parentInfo, type, sourceStack, localInfo) {
        const existing = localInfo.get(node) || this.nodeInfo.get(node);
        if (existing) return existing;

        const info = {
            infoId: this.nextInfoId++,
            node,
            parentInfo,
            type, // 'root' | 'normal' | 'instance' | 'mesh'
            childInfos: [],
            sourceInfo: null, // instance info -> info of its source root
            occurrences: new Set(),
            matrixSig: null,
            visibleSig: node.visible,
            geometrySig: undefined,
            programSig: undefined,
            renderOrderSig: undefined,
        };

        if (node instanceof PrototypeInstance) info.type = 'instance';
        else if (node.draw) info.type = 'mesh';

        localInfo.set(node, info);
        this.stats.sourceVisits++;

        if (info.type === 'instance') {
            const sourceRoot = node.source;
            if (sourceStack.has(sourceRoot)) {
                throw new Error(
                    'PrototypeScene: prototype reference cycle detected through source "' +
                        (sourceRoot.name || sourceRoot.constructor.name) +
                        '"'
                );
            }
            sourceStack.add(sourceRoot);
            info.sourceInfo = this._buildInfo(sourceRoot, null, 'root', sourceStack, localInfo);
            sourceStack.delete(sourceRoot);
        }

        if (node.matrixAutoUpdate) node.updateMatrix();
        info.matrixSig = Array.from(node.matrix);

        if (info.type === 'mesh') {
            info.geometrySig = node.geometry;
            info.programSig = node.program;
            info.renderOrderSig = node.renderOrder;
        }

        for (const child of node.children) {
            const childType = child instanceof PrototypeInstance ? 'instance' : 'normal';
            info.childInfos.push(this._buildInfo(child, info, childType, sourceStack, localInfo));
        }

        return info;
    }

    /**
     * Plan child-list changes of a dirty node. New subtrees are built into
     * localInfo and validated separately, so live child arrays stay untouched
     * until every pending subtree is known cycle-free.
     */
    _planStructure(info, localInfo, patches, parentPatches, pending, planned) {
        const node = info.node;
        const previous = patches.get(info) || info.childInfos;
        const next = [];
        let changed = false;

        if (previous.length !== node.children.length) changed = true;

        for (const child of node.children) {
            let childInfo = localInfo.get(child) || this.nodeInfo.get(child);
            if (!childInfo) {
                const sourceStack = this._sourceStackFor(info, localInfo);
                const childType = child instanceof PrototypeInstance ? 'instance' : 'normal';
                childInfo = this._buildInfo(child, info, childType, sourceStack, localInfo);
                pending.push({ parentInfo: info, childInfo });
                changed = true;
            } else if (childInfo.parentInfo !== info) {
                // Existing subtree moved under a new parent; defer the write.
                parentPatches.push([childInfo, info]);
                changed = true;
            }
            next.push(childInfo);
        }

        for (let i = 0; i < previous.length; i++) {
            if (previous[i].node !== node.children[i]) {
                changed = true;
                break;
            }
        }

        patches.set(info, next);

        for (const childInfo of next) {
            if (this.nodeDirty.has(childInfo.node) && !planned.has(childInfo)) {
                planned.add(childInfo);
                if (this._planStructure(childInfo, localInfo, patches, parentPatches, pending, planned)) {
                    changed = true;
                }
            }
        }

        return changed;
    }

    _sourceStackFor(info, localInfo) {
        // Reconstruct the source-root chain leading here so cycle detection
        // works for subtrees attached deep inside another prototype.
        const stack = new Set();
        let cursor = info;
        while (cursor) {
            if (cursor.type === 'instance' && cursor.sourceInfo) stack.add(cursor.sourceInfo.node);
            cursor = localInfo.get(cursor.parentInfo?.node) || cursor.parentInfo;
        }
        return stack;
    }

    /**
     * Walk an info subtree following instance -> source edges, throwing on a
     * direct or indirect prototype reference cycle. Pure validation: it
     * mutates nothing.
     */
    _validateStructure(info, sourceStack, localInfo) {
        if (info.type === 'instance') {
            const sourceRoot = info.node.source;
            if (sourceStack.has(sourceRoot)) {
                throw new Error(
                    'PrototypeScene: prototype reference cycle detected through source "' +
                        (sourceRoot.name || sourceRoot.constructor.name) +
                        '"'
                );
            }
            const nextStack = new Set(sourceStack);
            nextStack.add(sourceRoot);
            this._validateStructure(info.sourceInfo, nextStack, localInfo);
            return;
        }
        for (const childInfo of info.childInfos) this._validateStructure(childInfo, sourceStack, localInfo);
    }

    _pruneUnreachable() {
        const reachable = new Set();
        const walk = (info) => {
            if (reachable.has(info)) return;
            reachable.add(info);
            if (info.type === 'instance') walk(info.sourceInfo);
            for (const childInfo of info.childInfos) walk(childInfo);
        };
        walk(this.rootInfo);

        for (const [node, info] of this.nodeInfo) {
            if (!reachable.has(info)) this.nodeInfo.delete(node);
        }
    }

    /**
     * Full keyed reconciliation of occurrences. Each concrete path has a
     * stable key derived from its info chain; surviving paths keep their id,
     * new paths take a fresh id, removed paths are revoked and their ids are
     * never reissued. The output array preserves depth-first expansion order.
     */
    _reconcileOccurrences(updatedOccurrences) {
        const entries = [];
        this._collectEntries(this.rootInfo, [], [], entries, new Set());

        const nextByKey = new Map();
        for (const entry of entries) nextByKey.set(entry.key, entry);

        const previousByKey = new Map();
        for (const occ of this.occurrences.values()) previousByKey.set(occ.key, occ);

        // Revoke occurrences whose path disappeared (detach, or a graph
        // rewire that removed the concrete placement).
        for (const [key, occ] of previousByKey) {
            if (!nextByKey.has(key)) this._killOccurrence(occ);
        }

        // Rebuild node/resource dependency sets from the surviving graph.
        for (const info of this.nodeInfo.values()) info.occurrences.clear();
        this.geomInfo.clear();
        this.progInfo.clear();

        const ordered = [];
        for (const entry of entries) {
            const mesh = entry.meshInfo.node;
            let occ = previousByKey.get(entry.key);

            if (!occ) {
                occ = {
                    id: this.nextId++,
                    key: entry.key,
                    source: mesh,
                    instancePath: entry.instancePath.slice(),
                    chain: entry.chain.map((info) => info.node),
                    meshInfo: entry.meshInfo,
                    worldMatrix: new Mat4(),
                    geometry: mesh.geometry,
                    program: mesh.program,
                    renderOrder: mesh.renderOrder,
                    visible: true,
                    _dead: false,
                    _worldDirty: true,
                    _visDirty: true,
                    _worldVersion: 0,
                };
                this.occurrences.set(occ.id, occ);
                updatedOccurrences.add(occ);
            } else {
                const nextChain = entry.chain.map((info) => info.node);
                if (nextChain.some((node, i) => node !== occ.chain[i]) || nextChain.length !== occ.chain.length) {
                    occ.chain = nextChain;
                    occ.instancePath = entry.instancePath.slice();
                    occ._worldDirty = true;
                    occ._visDirty = true;
                    updatedOccurrences.add(occ);
                }
            }

            ordered.push(occ);
            for (const info of entry.chain) info.occurrences.add(occ);
            this._registerResource(this.geomInfo, occ.geometry, occ);
            this._registerResource(this.progInfo, occ.program, occ);
        }

        this.orderedOccurrences = ordered;
    }

    /**
     * Depth-first walk over the cached info graph. Instance edges jump into
     * the shared source info without duplicating it, and nested instances
     * extend the instance path from outer to inner.
     */
    _collectEntries(info, infoChain, instancePath, entries, sourceStack) {
        const nextChain = infoChain.concat(info);

        if (info.type === 'instance') {
            const sourceRoot = info.node.source;
            if (sourceStack.has(sourceRoot)) {
                throw new Error(
                    'PrototypeScene: prototype reference cycle detected through source "' +
                        (sourceRoot.name || sourceRoot.constructor.name) +
                        '"'
                );
            }
            const nextStack = new Set(sourceStack);
            nextStack.add(sourceRoot);
            this._collectEntries(info.sourceInfo, nextChain, instancePath.concat(info.node), entries, nextStack);
            return;
        }

        if (info.type === 'mesh') {
            entries.push({
                meshInfo: info,
                chain: nextChain,
                instancePath: instancePath.slice(),
                key: nextChain.map((item) => item.infoId).join('|'),
            });
            return;
        }

        for (const childInfo of info.childInfos) {
            this._collectEntries(childInfo, nextChain, instancePath, entries, sourceStack);
        }
    }

    _refreshNode(info, updatedOccurrences) {
        const node = info.node;

        if (node.matrixAutoUpdate) node.updateMatrix();
        const matrixSig = Array.from(node.matrix);
        if (!this._sameArray(matrixSig, info.matrixSig)) {
            info.matrixSig = matrixSig;
            for (const occ of info.occurrences) {
                occ._worldDirty = true;
                updatedOccurrences.add(occ);
            }
        }

        if (node.visible !== info.visibleSig) {
            info.visibleSig = node.visible;
            for (const occ of info.occurrences) {
                occ._visDirty = true;
                updatedOccurrences.add(occ);
            }
        }

        if (info.type === 'mesh') {
            if (node.geometry !== info.geometrySig) {
                this._swapResource('geometry', info, node.geometry, updatedOccurrences);
                info.geometrySig = node.geometry;
            }
            if (node.program !== info.programSig) {
                this._swapResource('program', info, node.program, updatedOccurrences);
                info.programSig = node.program;
            }
            if (node.renderOrder !== info.renderOrderSig) {
                info.renderOrderSig = node.renderOrder;
                for (const occ of info.occurrences) {
                    occ.renderOrder = node.renderOrder;
                    updatedOccurrences.add(occ);
                }
            }
        }
    }

    _swapResource(kind, info, nextResource, updatedOccurrences) {
        const key = kind === 'geometry' ? 'geometry' : 'program';
        const registry = kind === 'geometry' ? this.geomInfo : this.progInfo;

        for (const occ of info.occurrences) {
            // Revoke the old reference so stale invalidations cannot reach it.
            const previous = occ[key];
            const previousEntry = registry.get(previous);
            if (previousEntry) previousEntry.occurrences.delete(occ);

            occ[key] = nextResource;
            this._registerResource(registry, nextResource, occ);

            if (kind === 'geometry') this._invalidateCull(occ);
            updatedOccurrences.add(occ);
        }
    }

    _registerResource(registry, resource, occ) {
        let entry = registry.get(resource);
        if (!entry) {
            entry = { occurrences: new Set() };
            registry.set(resource, entry);
        }
        entry.occurrences.add(occ);
    }

    _flushOccurrences(updatedOccurrences) {
        this.stats.occurrenceUpdates += updatedOccurrences.size;

        for (const occ of updatedOccurrences) {
            if (occ._dead) continue;

            if (occ._visDirty) {
                // Visibility is the AND of visible over the whole actual path.
                let visible = true;
                for (const node of occ.chain) {
                    if (!node.visible) {
                        visible = false;
                        break;
                    }
                }
                occ.visible = visible;
                occ._visDirty = false;
                if (visible) this._invalidateCull(occ);
            }

            if (occ._worldDirty) {
                this._composeWorldMatrix(occ);
                this._invalidateCull(occ);
                occ._worldDirty = false;
            }
        }
    }

    /**
     * worldMatrix = outer host path x instance local x source root local x
     * source internal path x ... x mesh local. The source root's former
     * external parent never participates, and source.worldMatrix is never
     * written to switch placements.
     */
    _composeWorldMatrix(occ) {
        tempMat4a.identity();
        for (const node of occ.chain) {
            if (node.matrixAutoUpdate) node.updateMatrix();
            tempMat4b.multiply(tempMat4a, node.matrix);
            tempMat4a.copy(tempMat4b);
        }
        occ.worldMatrix.copy(tempMat4a);
        occ._worldVersion++;
    }

    _killOccurrence(occ) {
        if (occ._dead) return;
        occ._dead = true;
        this.occurrences.delete(occ.id);

        const geomEntry = this.geomInfo.get(occ.geometry);
        if (geomEntry) geomEntry.occurrences.delete(occ);
        const progEntry = this.progInfo.get(occ.program);
        if (progEntry) progEntry.occurrences.delete(occ);

        for (const node of occ.chain) {
            const info = this.nodeInfo.get(node);
            if (info) info.occurrences.delete(occ);
        }
        for (const view of this.views.values()) view.cull.delete(occ);
    }

    _invalidateCull(occ) {
        for (const view of this.views.values()) view.cull.delete(occ);
    }

    /* --------------------------------- queries --------------------------------- */

    getRenderList({ camera, sort = true, frustumCull = true } = {}) {
        this._checkAlive();
        if (!this.everSynced) throw new Error('PrototypeScene: call sync() before getRenderList()');

        if (frustumCull && camera) camera.updateFrustum();

        const view = this._getView(camera);
        const visibleRecords = [];

        // Iterate the cached, DFS-ordered records; this is cache bookkeeping
        // over existing occurrences, not a re-expansion of any source tree,
        // so no stat counters move.
        for (const occ of this.orderedOccurrences) {
            if (occ._dead || !occ.visible) continue;

            let inFrustum = true;
            if (frustumCull && camera && occ.source.frustumCulled) {
                inFrustum = this._cullOccurrence(occ, camera, view);
            }
            if (inFrustum) visibleRecords.push(occ);
        }

        return sort ? this._sort(visibleRecords, camera, view) : visibleRecords;
    }

    _getView(camera) {
        if (!camera) return { camera: null, cull: new Map() };
        let view = this.views.get(camera);
        if (!view) {
            view = { camera, cull: new Map() };
            this.views.set(camera, view);
        }
        return view;
    }

    _frustumSig(camera) {
        return camera ? camera.projectionViewMatrix.join(',') : '';
    }

    _cullOccurrence(occ, camera, view) {
        const geometry = occ.geometry;
        if (!geometry.attributes || !geometry.attributes.position) return true;

        if (!geometry.bounds || geometry.bounds.radius === Infinity) {
            geometry.computeBoundingBox();
            geometry.computeBoundingSphere();
            this.stats.boundsBuilds++;
        }

        const frustumSig = this._frustumSig(camera);
        const boundsSig = geometry._prototypeBoundsVersion || 0;
        let entry = view.cull.get(occ);

        if (
            !entry ||
            entry.frustumSig !== frustumSig ||
            entry.worldVersion !== occ._worldVersion ||
            entry.boundsSig !== boundsSig
        ) {
            // One real sphere test against this camera's frustum.
            this.stats.cullTests++;

            const center = tempVec3;
            center.copy(geometry.bounds.center);
            center.applyMatrix4(occ.worldMatrix);
            const radius = geometry.bounds.radius * occ.worldMatrix.getMaxScaleOnAxis();

            let visible = true;
            for (let i = 0; i < 6; i++) {
                const plane = camera.frustum[i];
                const distance = plane.dot(center) + plane.constant;
                if (distance < -radius) {
                    visible = false;
                    break;
                }
            }

            entry = { frustumSig, worldVersion: occ._worldVersion, boundsSig, visible, zDepth: 0, zValid: false };
            view.cull.set(occ, entry);
        }

        return entry.visible;
    }

    _zDepth(occ, camera, view) {
        if (!camera) return 0;
        // Match the core renderer: z-depth only matters with default order
        // and depth testing enabled.
        if (occ.renderOrder !== 0 || !occ.program.depthTest) return 0;

        const frustumSig = this._frustumSig(camera);
        const entry = view.cull.get(occ);
        if (entry && entry.zValid && entry.frustumSig === frustumSig && entry.worldVersion === occ._worldVersion) {
            return entry.zDepth;
        }

        occ.worldMatrix.getTranslation(tempVec3);
        tempVec3.applyMatrix4(camera.projectionViewMatrix);
        const zDepth = tempVec3.z;

        if (entry) {
            entry.zDepth = zDepth;
            entry.zValid = true;
            entry.frustumSig = frustumSig;
            entry.worldVersion = occ._worldVersion;
        }
        return zDepth;
    }

    _sort(records, camera, view) {
        const opaque = [];
        const transparent = []; // depthTest true
        const ui = []; // depthTest false

        for (const occ of records) {
            if (!occ.program.transparent) opaque.push(occ);
            else if (occ.program.depthTest) transparent.push(occ);
            else ui.push(occ);
        }

        const zDepth = (occ) => this._zDepth(occ, camera, view);

        // Final tie-break is the stable id assigned in first-sync DFS order.
        opaque.sort((a, b) => {
            if (a.renderOrder !== b.renderOrder) return a.renderOrder - b.renderOrder;
            if (a.program.id !== b.program.id) return a.program.id - b.program.id;
            const za = zDepth(a);
            const zb = zDepth(b);
            if (za !== zb) return za - zb;
            return b.id - a.id;
        });

        transparent.sort((a, b) => {
            if (a.renderOrder !== b.renderOrder) return a.renderOrder - b.renderOrder;
            const za = zDepth(a);
            const zb = zDepth(b);
            if (za !== zb) return zb - za;
            return b.id - a.id;
        });

        ui.sort((a, b) => {
            if (a.renderOrder !== b.renderOrder) return a.renderOrder - b.renderOrder;
            if (a.program.id !== b.program.id) return a.program.id - b.program.id;
            return b.id - a.id;
        });

        return opaque.concat(transparent, ui);
    }

    _sameArray(a, b) {
        if (!b || a.length !== b.length) return false;
        for (let i = 0; i < a.length; i++) if (a[i] !== b[i]) return false;
        return true;
    }
}
