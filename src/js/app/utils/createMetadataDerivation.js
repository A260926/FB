import { deepCloneObject } from '../../utils/deepCloneObject';
import { isObject } from '../../utils/isObject';
import { isFunction } from '../../utils/isFunction';
import { isArray } from '../../utils/isArray';
import { getUniqueId } from '../../utils/getUniqueId';

/**
 * Metadata derivation pipeline
 * ---------------------------
 *
 * Plugins register *derivers* (asynchronous field-level metadata processors)
 * with the pond via `pond.registerMetadataDerivation(deriver)` or globally via
 * `FilePond.registerMetadataDerivation(deriver)`.
 *
 * Every derivation request goes through two explicit stages:
 *
 *  1. prepare  - a metadata version snapshot is locked.  The snapshot records
 *                the value and per-field version read for every root field,
 *                plus the last version explicitly written by the user.  An
 *                optional async `prepare` hook (e.g. reading image info) runs
 *                here and can be cancelled.
 *  2. process  - the registered processor is invoked with a deep clone of the
 *                locked payload, so the data it receives is identical to the
 *                preparation snapshot.  UI edits made while the request is in
 *                flight never reach the processor; they belong to the next run.
 *
 * Results are merged field by field through the existing
 * `item.setMetadata` channel (tagged with `source: 'derivation'`).  A field is
 * only written when the request is still alive, the item is still active and
 * the user has not explicitly written that field after the snapshot was taken.
 * Whole-object overwrites with stale snapshots are impossible.
 *
 * Cancelling preparation, processor failure, revert and item removal all
 * release the associated requests; late results are discarded and can never
 * touch another item or a removed record.
 */

// Derivers registered through FilePond.registerMetadataDerivation are shared
// by every pond instance created afterwards.
const globalDerivers = [];

const normalizeDeriver = (deriver, fallbackIndex = 0) => {
    // shorthand: register a plain async function as the processor
    if (isFunction(deriver)) {
        return {
            id: `derivation-${deriver.name || fallbackIndex + 1}`,
            fields: null,
            prepare: null,
            process: deriver,
        };
    }

    if (!isObject(deriver) || !isFunction(deriver.process)) {
        throw new Error('Metadata derivation requires a `process` function');
    }

    return {
        id: deriver.id || `derivation-${fallbackIndex + 1}-${getUniqueId()}`,
        // fields this deriver is expected to produce (used for ownership hints)
        fields: isArray(deriver.fields) ? deriver.fields.slice() : null,
        // optional async preparation, receives the locked snapshot
        prepare: isFunction(deriver.prepare) ? deriver.prepare : null,
        // the real asynchronous derivation processor
        process: deriver.process,
    };
};

export const registerGlobalMetadataDerivation = deriver => {
    const normalized = normalizeDeriver(deriver, globalDerivers.length);
    if (!globalDerivers.some(existing => existing.id === normalized.id)) {
        globalDerivers.push(normalized);
    }
    return normalized.id;
};

export const getGlobalMetadataDerivations = () => globalDerivers.slice();

const normalizeError = error => {
    if (error) {
        return {
            message: error.message || String(error),
            name: error.name || 'Error',
            stack: error.stack || null,
        };
    }
    return { message: 'Unknown derivation error', name: 'Error', stack: null };
};

const requestState = request => ({
    id: request.id,
    itemId: request.itemId,
    deriverId: request.deriverId,
    status: request.status,
    reason: request.reason,
    applied: { ...request.applied },
    skipped: request.skipped.slice(),
    error: request.error,
});

/**
 * Creates the derivation manager for a single FilePond app instance.
 *
 * @param {Object} context
 * @param {(query:*) => Object|null} context.resolveItem     internal item by query/id
 * @param {(itemId:string) => Object|null} context.resolveActiveItem active (non-archived) item
 * @param {(name:string, payload:Object) => void} [context.emit] pond + DOM event sink
 */
export const createMetadataDerivationManager = (context = {}) => {
    const resolveItem = context.resolveItem || (query => (isObject(query) ? query : null));
    const resolveActiveItem = context.resolveActiveItem || resolveItem;
    const emit = isFunction(context.emit) ? context.emit : () => {};

    // derivers registered on this pond instance
    const localDerivers = new Map();

    // every request ever created (kept for inspection / event payloads)
    const requests = new Map();

    // request ids grouped by item id, used by revert / remove / destroy release
    const requestsByItem = new Map();

    let sequence = 0;

    const emitEvent = (name, payload) => {
        // event delivery must never break a running derivation
        try {
            emit(name, payload);
        } catch (error) {
            // eslint-disable-next-line no-console
            console.error(`FilePond metadata derivation event "${name}" failed:`, error);
        }
    };

    const indexRequest = request => {
        requests.set(request.id, request);
        if (!requestsByItem.has(request.itemId)) {
            requestsByItem.set(request.itemId, new Set());
        }
        requestsByItem.get(request.itemId).add(request.id);
    };

    const getDeriver = reference => {
        if (isFunction(reference) || isObject(reference)) {
            return normalizeDeriver(reference, sequence);
        }
        if (typeof reference === 'string') {
            if (localDerivers.has(reference)) return localDerivers.get(reference);
            return globalDerivers.find(deriver => deriver.id === reference) || null;
        }
        return null;
    };

    /**
     * Registers a deriver with this pond. Returns the deriver id.
     */
    const register = deriver => {
        const normalized = normalizeDeriver(deriver, localDerivers.size + globalDerivers.length);
        localDerivers.set(normalized.id, normalized);
        return normalized.id;
    };

    const listDerivers = () =>
        globalDerivers.concat(Array.from(localDerivers.values()));

    /**
     * Marks a request as released. Released requests never apply late results.
     */
    const releaseRequest = (request, reason) => {
        if (!request.active) return request;
        request.active = false;
        request.reason = reason;
        if (reason === 'error') {
            request.status = 'error';
        } else if (reason === 'complete') {
            request.status = 'complete';
        } else {
            request.status = 'cancelled';
            emitEvent('metadata-derivation-cancel', {
                requestId: request.id,
                itemId: request.itemId,
                deriverId: request.deriverId,
                reason,
            });
        }
        return request;
    };

    /**
     * Cancels / releases a single request by id.
     */
    const cancel = (requestId, reason = 'cancel') => {
        const request = requests.get(requestId);
        if (!request) return false;
        releaseRequest(request, reason);
        return true;
    };

    /**
     * Releases every in-flight request of one item (revert / removal).
     */
    const releaseItem = (itemId, reason = 'release') => {
        const ids = requestsByItem.get(itemId);
        if (!ids) return 0;
        let released = 0;
        ids.forEach(id => {
            const request = requests.get(id);
            if (request && request.active) {
                releaseRequest(request, reason);
                released += 1;
            }
        });
        return released;
    };

    /**
     * Releases all requests of this pond (destroy).
     */
    const releaseAll = (reason = 'destroy') => {
        let released = 0;
        requests.forEach(request => {
            if (request.active) {
                releaseRequest(request, reason);
                released += 1;
            }
        });
        return released;
    };

    /**
     * Locks a metadata version snapshot for the request.
     * The item exposes getMetadataSnapshot() (version ledger); fall back to a
     * plain metadata clone when running against a minimal item host.
     */
    const lockSnapshot = item => {
        const snapshot = isFunction(item.getMetadataSnapshot)
            ? item.getMetadataSnapshot()
            : { values: item.getMetadata ? item.getMetadata() : {}, versions: {}, userVersions: {} };

        return {
            // deep clone: the locked payload is immune to later UI edits
            values: deepCloneObject(snapshot.values || {}),
            versions: { ...(snapshot.versions || {}) },
            userVersions: { ...(snapshot.userVersions || {}) },
            lockedAt: Date.now(),
        };
    };

    const buildContext = request => ({
        requestId: request.id,
        itemId: request.itemId,
        deriverId: request.deriverId,
        // live metadata access for plugins that need it (the processor itself
        // always receives the locked snapshot, not this live view)
        getMetadata: () => (request.item.getMetadata ? request.item.getMetadata() : {}),
        isCancelled: () => !request.active,
    });

    const applyResult = (request, result) => {
        const fields = isObject(result) ? result : {};
        const item = request.item;

        Object.keys(fields).forEach(field => {
            const value = fields[field];

            // the item may have been removed (archived) while the processor ran
            const activeItem = resolveActiveItem(request.itemId);
            if (!activeItem) {
                request.skipped.push({ field, reason: 'item-removed' });
                releaseRequest(request, 'remove');
                return;
            }

            const snapshotUserVersion = request.snapshot.userVersions[field] || 0;
            const currentUserVersion = isFunction(item.getMetadataUserVersion)
                ? item.getMetadataUserVersion(field)
                : 0;

            // a field the user explicitly wrote after this snapshot wins;
            // the stale derivation value for that field is dropped
            if (currentUserVersion > snapshotUserVersion) {
                request.skipped.push({
                    field,
                    reason: 'user-written',
                    userVersion: currentUserVersion,
                    snapshotUserVersion,
                });
                return;
            }

            // field-level merge through the existing metadata channel, tagged as
            // a derivation write so event sources stay distinguishable
            item.setMetadata(field, value, {
                source: 'derivation',
                requestId: request.id,
            });
            request.applied[field] = deepCloneObject(value);
        });
    };

    const runRequest = async (request, deriver) => {
        const context = buildContext(request);

        try {
            // ---- prepare stage: optional async preparation ----
            let preparedInput;
            if (isFunction(deriver.prepare)) {
                request.status = 'prepare';
                const prepared = await deriver.prepare(deepCloneObject(request.snapshot), context);

                // cancelled while preparing (e.g. cancel-prepare)
                if (!request.active) return requestState(request);

                preparedInput = prepared === undefined || prepared === null
                    ? deepCloneObject(request.snapshot)
                    : prepared;
            } else {
                preparedInput = deepCloneObject(request.snapshot);
            }

            if (!request.active) return requestState(request);

            // ---- process stage: lock the exact payload sent to the processor ----
            const processorInput = deepCloneObject(preparedInput);
            request.processorInput = processorInput;
            request.status = 'processing';

            emitEvent('metadata-derivation-start', {
                requestId: request.id,
                itemId: request.itemId,
                deriverId: request.deriverId,
                source: 'derivation',
            });

            const result = await deriver.process(processorInput, context);

            // late result after cancel / revert / remove / destroy
            if (!request.active) return requestState(request);

            // ---- field-by-field application with priority rules ----
            applyResult(request, result);

            if (!request.active) return requestState(request);

            releaseRequest(request, 'complete');
            emitEvent('metadata-derivation-complete', {
                requestId: request.id,
                itemId: request.itemId,
                deriverId: request.deriverId,
                source: 'derivation',
                applied: { ...request.applied },
                skipped: request.skipped.slice(),
            });

            return requestState(request);
        } catch (error) {
            request.error = normalizeError(error);
            releaseRequest(request, 'error');
            emitEvent('metadata-derivation-error', {
                requestId: request.id,
                itemId: request.itemId,
                deriverId: request.deriverId,
                error: request.error,
            });
            return requestState(request);
        }
    };

    /**
     * Starts a derivation request for an item.
     *
     * @param {string|number|Object} query   item id / index / item API
     * @param {string|Object|Function} deriver deriver id, definition or processor fn
     * @param {Object} [options]
     * @param {string[]} [options.fields]     fields owned/targeted by this run
     * @returns {{id:string, promise:Promise<Object>, cancel:(reason?:string)=>boolean, request:Object}}
     */
    const derive = (query, deriver, options = {}) => {
        const item = resolveItem(query);
        if (!item || !item.id) {
            throw new Error('Metadata derivation: item not found');
        }

        const resolvedDeriver = getDeriver(deriver);
        if (!resolvedDeriver) {
            throw new Error(`Metadata derivation: unknown deriver "${deriver}"`);
        }

        sequence += 1;
        const requestId = `mdr-${getUniqueId()}-${sequence}`;
        const snapshot = lockSnapshot(item);

        const request = {
            id: requestId,
            itemId: item.id,
            item,
            deriverId: resolvedDeriver.id,
            status: 'prepare',
            active: true,
            snapshot,
            fields: isArray(options.fields) ? options.fields.slice() : resolvedDeriver.fields,
            processorInput: null,
            applied: {},
            skipped: [],
            error: null,
            reason: null,
            createdAt: Date.now(),
        };

        indexRequest(request);

        // the preparation-stage read: field versions are recorded here and the
        // snapshot is announced as its own event source
        emitEvent('metadata-derivation-snapshot', {
            requestId,
            itemId: item.id,
            deriverId: resolvedDeriver.id,
            source: 'snapshot',
            snapshot,
        });

        const promise = runRequest(request, resolvedDeriver);

        return {
            id: requestId,
            promise,
            request,
            cancel: (reason = 'cancel') => cancel(requestId, reason),
        };
    };

    /**
     * Runs every registered deriver for one item (used by demos / bulk hooks).
     * Returns the request handles.
     */
    const deriveForItem = (query, options = {}) =>
        listDerivers().map(deriver => derive(query, deriver, options));

    const getRequest = requestId => requests.get(requestId) || null;

    const getRequestsForItem = itemId => {
        const ids = requestsByItem.get(itemId);
        if (!ids) return [];
        return Array.from(ids)
            .map(id => requests.get(id))
            .filter(Boolean)
            .map(requestState);
    };

    const getActiveRequests = itemId => {
        const all = itemId ? getRequestsForItem(itemId) : Array.from(requests.values()).map(requestState);
        return all.filter(request => request.status === 'prepare' || request.status === 'processing');
    };

    return {
        register,
        derive,
        deriveForItem,
        cancel,
        releaseItem,
        releaseAll,
        getRequest,
        getRequestsForItem,
        getActiveRequests,
        listDerivers,
    };
};
