// Target feature suite for the registerable FilePond metadata derivation pipeline.
//
// Executed by task_support/feature.html in a real headless browser against the
// built `../dist/filepond.js` global `FilePond`. Every assertion goes through
// the `check(condition, message)` helper supplied by the page; the page writes
// `TARGET_CASES_OK:<n>` when `run` resolves without a failed check.
//
// The suite drives the REAL public API (registerMetadataDerivation /
// deriveMetadata / removeFile / processFile) and the REAL registered processor
// functions (with manually controllable deferred completion), then asserts:
//   - the data the real processor received is the locked prepare-stage snapshot
//     (field versions included) and is immune to later UI edits;
//   - explicit user writes win per field while untouched fields are still filled;
//   - two derivations can complete in either order without whole-object
//     overwrite;
//   - cancel-prepare, processor failure, revert and item removal release their
//     requests and late results cannot reach removed/other items.

const FP = globalThis.FilePond;

const wait = (ms = 10) => new Promise(resolve => setTimeout(resolve, ms));

const deferred = () => {
    let resolve;
    let reject;
    const promise = new Promise((res, rej) => {
        resolve = res;
        reject = rej;
    });
    return { promise, resolve, reject };
};

const sameJson = (a, b) => {
    try {
        return JSON.stringify(a) === JSON.stringify(b);
    } catch (error) {
        return false;
    }
};

export async function run(check) {
    // ------------------------------------------------------------------
    // 0. API surface (loaded from the real dist bundle)
    // ------------------------------------------------------------------
    check(FP && typeof FP.create === 'function', 'dist exposes global FilePond.create');
    check(typeof FP.registerMetadataDerivation === 'function', 'global FilePond.registerMetadataDerivation exists');

    const host = document.querySelector('#file');
    check(!!host, 'feature.html provides the #file input host');

    const pond = FP.create(host, {
        instantUpload: false,
        allowProcess: false,
        // the suite adds several items through the API; the default is
        // allowMultiple:false + allowReplace:true which would replace items
        allowMultiple: true
    });
    check(typeof pond.registerMetadataDerivation === 'function', 'pond.registerMetadataDerivation is available');
    check(typeof pond.deriveMetadata === 'function', 'pond.deriveMetadata is available');
    check(typeof pond.cancelMetadataDerivation === 'function', 'pond.cancelMetadataDerivation is available');
    check(typeof pond.getMetadataDerivation === 'function', 'pond.getMetadataDerivation is available');

    const events = [];
    const recordEvent = bucket => payload => bucket.push({ name: 'event', payload });
    ['metadata-derivation-snapshot', 'metadata-derivation-start', 'metadata-derivation-complete',
        'metadata-derivation-error', 'metadata-derivation-cancel'].forEach(name => {
        pond.on(name, payload => events.push({ name, payload }));
    });

    let domSnapshotEvents = 0;
    pond.element.addEventListener('FilePond:metadata-derivation-snapshot', () => {
        domSnapshotEvents += 1;
    });

    const findEvent = (name, requestId, bucket = events) =>
        bucket.find(event => event.name === name && event.payload.requestId === requestId);

    // ------------------------------------------------------------------
    // 1. Add an item with initial metadata; the version ledger starts here
    // ------------------------------------------------------------------
    const mainFile = new File(['caption-test-content'], 'caption-test.txt', { type: 'text/plain' });
    const item = await pond.addFile(mainFile, {
        metadata: { caption: 'seed caption', topic: 'seed-topic' }
    });

    check(pond.getFiles().length === 1, 'main item added to the pond');
    check(item.getMetadata('caption') === 'seed caption', 'initial caption metadata readable via getMetadata');
    check(item.getMetadata('topic') === 'seed-topic', 'initial topic metadata readable');
    check(typeof item.getMetadataSnapshot === 'function', 'item exposes getMetadataSnapshot version ledger');

    const initialSnapshot = item.getMetadataSnapshot();
    check(initialSnapshot.versions.caption === 1, 'initial caption write recorded field version 1');
    check(initialSnapshot.versions.topic === 1, 'initial topic write recorded field version 1');
    check(initialSnapshot.userVersions.caption === undefined, 'item-creation metadata is tagged initial, not user');

    // ------------------------------------------------------------------
    // 2. Two registered processors with manually controlled completion order
    // ------------------------------------------------------------------
    const callsA = [];
    const dA = deferred();
    pond.registerMetadataDerivation({
        id: 'case-caption-deriver',
        fields: ['caption', 'hint'],
        process(input, context) {
            callsA.push({ input, context });
            return dA.promise;
        }
    });

    const callsB = [];
    const dB = deferred();
    pond.registerMetadataDerivation({
        id: 'case-meta-deriver',
        fields: ['description', 'width'],
        process(input) {
            callsB.push(input);
            return dB.promise;
        }
    });

    // Start derivation A (it reads the current metadata versions)
    const hA = pond.deriveMetadata(item, 'case-caption-deriver');
    await wait(10); // let the promise-chain pipeline reach the processor

    check(callsA.length === 1, 'the REAL registered processor A was invoked exactly once');
    check(!!findEvent('metadata-derivation-snapshot', hA.id), 'snapshot event published for request A');
    check(!!findEvent('metadata-derivation-start', hA.id), 'start event published when process began');
    check(findEvent('metadata-derivation-snapshot', hA.id).payload.snapshot.versions.caption === 1,
        'request A recorded caption field version 1');
    check(callsA[0].input.values.caption === 'seed caption',
        'real processor A received the prepare-time caption value');
    check(callsA[0].input.versions.caption === 1,
        'real processor A received the field version ledger');
    check(sameJson(callsA[0].input, hA.request.snapshot),
        'payload sent to processor A is identical to the locked prepare snapshot');
    check(typeof callsA[0].context.isCancelled === 'function',
        'processor context exposes cancellation state');
    check(domSnapshotEvents >= 1, 'FilePond:metadata-derivation-snapshot DOM event dispatched on pond element');

    // The user edits the caption while A is still waiting on its async processor
    item.setMetadata('caption', 'user edited caption');
    await wait(10);

    check(item.getMetadata('caption') === 'user edited caption', 'user edit is visible through getMetadata immediately');
    check(item.getMetadataVersion('caption') === 2, 'user write advanced caption version to 2');
    check(item.getMetadataUserVersion('caption') === 2, 'user-write ledger records the explicit edit');
    check(callsA[0].input.values.caption === 'seed caption',
        'in-flight processor A payload stays locked to the prepare snapshot (UI edit does not change it)');
    check(callsA[0].input.versions.caption === 1,
        'in-flight processor A still reads version 1, not the edited version 2');

    // A second run started after the edit belongs to the next processing round
    const hB = pond.deriveMetadata(item, 'case-meta-deriver');
    await wait(10);

    check(callsB.length === 1, 'the REAL registered processor B was invoked');
    check(callsB[0].values.caption === 'user edited caption',
        'next processing run B sees the user edit');
    check(callsB[0].versions.caption === 2,
        'B snapshot records the post-edit caption version 2');

    // Manually force completion order: B resolves FIRST even though A started first
    dB.resolve({ description: 'derived description', width: 2048 });
    const stateB = await hB.promise;
    await wait(15);

    check(stateB.status === 'complete', 'derivation B completed');
    check(item.getMetadata('description') === 'derived description', 'B filled the untouched description field');
    check(item.getMetadata('width') === 2048, 'B filled the width field');
    const completeB = findEvent('metadata-derivation-complete', hB.id);
    check(!!completeB && completeB.payload.source === 'derivation',
        'B complete event is tagged with derivation source');
    check(completeB.payload.applied.description === 'derived description',
        'B complete event reports the applied fields');
    check(completeB.payload.skipped.length === 0, 'B skipped no fields');

    // Now A completes LATER with a stale caption suggestion plus a fresh hint
    dA.resolve({
        caption: 'derived caption must not override the user',
        hint: 'derived hint value'
    });
    const stateA = await hA.promise;
    await wait(15);

    check(stateA.status === 'complete', 'derivation A settled after late completion');
    check(item.getMetadata('caption') === 'user edited caption',
        'USER FIELD PRIORITY: late derivation result did not overwrite the user-edited caption');
    check(item.getMetadata('hint') === 'derived hint value',
        'plugin still filled the other, user-unmodified field (hint)');
    check(item.getMetadata('description') === 'derived description',
        'B description survived A result (field-level merge, never whole-object overwrite)');
    check(item.getMetadata('width') === 2048, 'B width survived A result');
    check(item.getMetadata('topic') === 'seed-topic', 'pre-existing fields untouched by derivation merges');

    const completeA = findEvent('metadata-derivation-complete', hA.id);
    check(!!completeA, 'A complete event published');
    check(completeA.payload.skipped.some(skip => skip.field === 'caption' && skip.reason === 'user-written'),
        'A reports caption skipped with reason user-written');
    check(completeA.payload.applied.hint === 'derived hint value',
        'A reports hint applied');
    check(callsA[0].input.values.caption === 'seed caption',
        'the real processor A genuinely received the old locked data (not live edited metadata)');

    // ------------------------------------------------------------------
    // 3. Global registration path (FilePond.registerMetadataDerivation)
    // ------------------------------------------------------------------
    const globalId = FP.registerMetadataDerivation(async snapshot => ({
        globalField: 'global:' + (snapshot.values.topic || 'none')
    }));
    check(typeof globalId === 'string' && globalId.length > 0, 'global registration returns a deriver id');

    const hG = pond.deriveMetadata(item, globalId);
    const stateG = await hG.promise;
    await wait(15);
    check(stateG.status === 'complete', 'globally registered deriver ran on the pond');
    check(item.getMetadata('globalField') === 'global:seed-topic',
        'global deriver received the locked snapshot and wrote its field');

    // ------------------------------------------------------------------
    // 4. Cancelling during the prepare phase releases the request; the
    //    processor must never be called and nothing is written
    // ------------------------------------------------------------------
    const itemCancel = await pond.addFile(new File(['cancel'], 'cancel-case.txt', { type: 'text/plain' }));
    const dPrepare = deferred();
    let prepareProcessorCalled = false;
    pond.registerMetadataDerivation({
        id: 'case-prepare-cancel',
        prepare: () => dPrepare.promise,
        process: () => {
            prepareProcessorCalled = true;
            return { prepareOnly: 'should not land' };
        }
    });

    const hC = pond.deriveMetadata(itemCancel, 'case-prepare-cancel');
    await wait(15);
    check(hC.request.status === 'prepare', 'cancel case: request is in the prepare phase');
    check(hC.cancel('cancel-prepare') === true, 'handle.cancel releases the prepare request');
    dPrepare.resolve({ ready: true });
    const stateC = await hC.promise;
    await wait(15);

    check(stateC.status === 'cancelled', 'prepare-cancelled request settles as cancelled');
    check(prepareProcessorCalled === false, 'processor never invoked after prepare cancellation');
    check(itemCancel.getMetadata('prepareOnly') === undefined, 'cancelled preparation wrote no metadata');
    const cancelC = findEvent('metadata-derivation-cancel', hC.id);
    check(!!cancelC && cancelC.payload.reason === 'cancel-prepare',
        'cancel event records reason cancel-prepare');

    // ------------------------------------------------------------------
    // 5. Processor failure releases the request and the pipeline keeps working
    // ------------------------------------------------------------------
    const itemFail = await pond.addFile(new File(['fail'], 'fail-case.txt', { type: 'text/plain' }));
    pond.registerMetadataDerivation({
        id: 'case-failing-deriver',
        process: async () => {
            throw new Error('processor boom');
        }
    });

    const hF = pond.deriveMetadata(itemFail, 'case-failing-deriver');
    const stateF = await hF.promise;
    await wait(15);

    check(stateF.status === 'error', 'failed processor settles request as error');
    check(stateF.error && /processor boom/.test(stateF.error.message), 'processor error message captured');
    check(!!findEvent('metadata-derivation-error', hF.id), 'metadata-derivation-error event published');
    check(itemFail.getMetadata('recovered') === undefined, 'failed run wrote no partial result');

    pond.registerMetadataDerivation({
        id: 'case-recovery-deriver',
        process: async snapshot => ({ recovered: 'ok-' + (snapshot.values.marker || 'x') })
    });
    itemFail.setMetadata('marker', 'v');
    const hR = pond.deriveMetadata(itemFail, 'case-recovery-deriver');
    const stateR = await hR.promise;
    await wait(15);
    check(stateR.status === 'complete', 'pipeline runs a new derivation after a failure');
    check(itemFail.getMetadata('recovered') === 'ok-v', 'recovery derivation applied its field');

    // ------------------------------------------------------------------
    // 6. Removing an item releases its request; late results cannot write
    //    to the removed record or to another item
    // ------------------------------------------------------------------
    const itemRemove = await pond.addFile(new File(['remove'], 'remove-case.txt', { type: 'text/plain' }));
    const itemKeep = await pond.addFile(new File(['keep'], 'keep-case.txt', { type: 'text/plain' }));
    const dRemove = deferred();
    pond.registerMetadataDerivation({
        id: 'case-remove-deriver',
        process: () => dRemove.promise
    });

    const hRm = pond.deriveMetadata(itemRemove, 'case-remove-deriver');
    await wait(10);

    const removed = pond.removeFile(itemRemove);
    check(removed === true, 'pond.removeFile returns true for the removed item');
    await wait(40); // let the removefile event route through the frame/event loop

    dRemove.resolve({ caption: 'late result after removal' });
    const stateRm = await hRm.promise;
    await wait(15);

    check(stateRm.status === 'cancelled', 'removal released the in-flight derivation request');
    check(itemRemove.getMetadata('caption') === undefined,
        'late derivation result did not write to the removed item');
    check(itemKeep.getMetadata('caption') === undefined,
        'late derivation result cannot write to a different item');
    const cancelRm = findEvent('metadata-derivation-cancel', hRm.id);
    check(!!cancelRm && cancelRm.payload.reason === 'remove',
        'remove release emits cancel event with reason remove');
    check(pond.getFiles().length === 4, 'active file list reflects the removal (main/cancel/fail/keep)');

    // ------------------------------------------------------------------
    // 7. Revert releases the item's requests through the real FilePond
    //    processfilerevert event path (stub server process + revert)
    // ------------------------------------------------------------------
    const revertHost = document.createElement('input');
    revertHost.type = 'file';
    document.body.appendChild(revertHost);

    const revertEvents = [];
    const pondRevert = FP.create(revertHost, {
        instantUpload: false,
        allowMinimumUploadDuration: false,
        server: {
            process(fieldName, file, metadata, load) {
                setTimeout(() => load('srv-revert-id-1'), 10);
                return { abort() {} };
            },
            revert(serverId, load) {
                setTimeout(() => load(), 10);
                return { abort() {} };
            }
        }
    });
    ['metadata-derivation-cancel', 'metadata-derivation-complete'].forEach(name => {
        pondRevert.on(name, payload => revertEvents.push({ name, payload }));
    });

    const itemRevert = await pondRevert.addFile(new File(['revert'], 'revert-case.txt', { type: 'text/plain' }));
    await pondRevert.processFile(itemRevert);
    await wait(20);
    check(itemRevert.serverId === 'srv-revert-id-1', 'stub server processing assigned a server id (revert is possible)');

    const dRevert = deferred();
    pondRevert.registerMetadataDerivation({
        id: 'case-revert-deriver',
        process: () => dRevert.promise
    });
    const hRev = pondRevert.deriveMetadata(itemRevert, 'case-revert-deriver');
    await wait(10);

    // remove with revert:true drives the real item.revert -> processfilerevert route
    const reverted = pondRevert.removeFile(itemRevert, { revert: true });
    check(reverted === true, 'removeFile with revert requested succeeds');
    await wait(60); // allow revert callback + event routing + manager release

    dRevert.resolve({ caption: 'late result after revert' });
    const stateRev = await hRev.promise;
    await wait(20);

    check(stateRev.status === 'cancelled', 'revert released the derivation request');
    check(itemRevert.getMetadata('caption') === undefined,
        'late result after revert did not rewrite the reverted record');
    check(revertEvents.some(event => event.name === 'metadata-derivation-cancel'
        && event.payload.requestId === hRev.id
        && (event.payload.reason === 'revert' || event.payload.reason === 'remove')),
        'revert/remove lifecycle emitted a release cancel event');

    pondRevert.destroy();

    // ------------------------------------------------------------------
    // 8. Destroy the main pond; all requests are released
    // ------------------------------------------------------------------
    pond.destroy();
    await wait(20);

    check(events.filter(event => event.name === 'metadata-derivation-complete').length >= 3,
        'multiple derivation completions were observed through the event bus');
    check(events.filter(event => event.name === 'metadata-derivation-cancel').length >= 2,
        'prepare-cancel and removal cancellations were observed through the event bus');
}
