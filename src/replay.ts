import * as fs from "fs";
import * as path from "path";
import {ChildProcess} from "child_process";
import {Corpus} from "./corpus";
import {
    ManageMessageType,
    ReplayResultMessage,
    WorkerMessageType,
    spawnWorker,
} from "./protocol";

const crypto = require('crypto');

export interface ReplayState {
    stage: number;
    cursor: number;
    executions: number;
    corpusSize: number;
    coverage: string[];
}

interface PlanItem {
    stage: number;
    cursor: number;
}

interface FeedbackRecord {
    stage: number;
    cursor: number;
    executions: number;
    features: string[];
    modules: Array<[string, string]>;
}

interface Pending {
    seq: number;
    resolve: (m: ReplayResultMessage) => void;
    reject: (e: Error) => void;
}

const CHECKPOINT_FORMAT = 'jsfuzz-replay-checkpoint';
const CHECKPOINT_VERSION = 1;
const SHA256_RE = /^[0-9a-f]{64}$/;

function sha256(buf: Buffer): string {
    return crypto.createHash('sha256').update(buf).digest('hex');
}

function decodeBase64(value: any): Buffer {
    if (typeof value !== 'string' || value.length % 4 !== 0 ||
        !/^[A-Za-z0-9+/]*={0,2}$/.test(value)) {
        throw new Error('invalid base64 byte string in checkpoint');
    }
    const decoded = Buffer.from(value, 'base64');
    if (decoded.toString('base64') !== value) {
        throw new Error('non-canonical base64 byte string in checkpoint');
    }
    return decoded;
}

function encodeBase64(buf: Buffer): string {
    return buf.toString('base64');
}

function isSafeRelative(rel: any): boolean {
    if (typeof rel !== 'string' || rel.length === 0) {
        return false;
    }
    if (rel.charAt(0) === '/' || rel.indexOf('\\') !== -1) {
        return false;
    }
    const segments = rel.split('/');
    for (const segment of segments) {
        if (segment === '..' || segment === '' || segment === '.') {
            return false;
        }
    }
    return true;
}

function parseFeature(feature: any): any[] {
    if (typeof feature !== 'string') {
        throw new Error('coverage feature is not a string');
    }
    let parsed: any;
    try {
        parsed = JSON.parse(feature);
    } catch (e) {
        throw new Error('coverage feature is not valid JSON');
    }
    if (!Array.isArray(parsed) || parsed.length !== 5) {
        throw new Error('coverage feature is not a 5-tuple');
    }
    const [rel, digest, kind, id, index] = parsed;
    if (!isSafeRelative(rel)) {
        throw new Error('coverage feature escapes target directory');
    }
    if (typeof digest !== 'string' || !SHA256_RE.test(digest)) {
        throw new Error('coverage feature has invalid source digest');
    }
    if (kind !== 's' && kind !== 'f' && kind !== 'b') {
        throw new Error('coverage feature has invalid kind');
    }
    if (typeof id !== 'string' || !/^(0|[1-9][0-9]*)$/.test(id)) {
        throw new Error('coverage feature has invalid id');
    }
    if (typeof index !== 'number' || !Number.isInteger(index) || index < 0) {
        throw new Error('coverage feature has invalid index');
    }
    if ((kind === 's' || kind === 'f') && index !== 0) {
        throw new Error('statement/function feature must use index 0');
    }
    return parsed;
}

function validateFeatures(features: any): string[] {
    if (!Array.isArray(features)) {
        throw new Error('coverage features must be an array');
    }
    const seen = new Set<string>();
    let previous: string | null = null;
    for (const feature of features) {
        parseFeature(feature);
        if (seen.has(feature)) {
            throw new Error('coverage feature set is not de-duplicated');
        }
        if (previous !== null && feature <= previous) {
            throw new Error('coverage feature set is not sorted');
        }
        seen.add(feature);
        previous = feature;
    }
    return features.slice();
}

function validateModules(modules: any): Array<[string, string]> {
    if (!modules || typeof modules !== 'object' || Array.isArray(modules)) {
        throw new Error('module digest map must be an object');
    }
    const out: Array<[string, string]> = [];
    for (const rel of Object.keys(modules)) {
        if (!isSafeRelative(rel)) {
            throw new Error('module path escapes target directory');
        }
        const digest = modules[rel];
        if (typeof digest !== 'string' || !SHA256_RE.test(digest)) {
            throw new Error('module source digest is invalid');
        }
        out.push([rel, digest]);
    }
    out.sort((a, b) => a[0] < b[0] ? -1 : a[0] > b[0] ? 1 : 0);
    return out;
}

function modulePairs(modules: { [relativePath: string]: string }):
    Array<[string, string]> {
    return validateModules(modules);
}

// Checkpoint payloads store module digests as [relativePath, digest] pairs so
// the archive is self-contained and ordered deterministically.
function validateModulePairs(pairs: any): Array<[string, string]> {
    if (!Array.isArray(pairs)) {
        throw new Error('module digest pairs must be an array');
    }
    const seen = new Set<string>();
    let previous: string | null = null;
    for (const pair of pairs) {
        if (!Array.isArray(pair) || pair.length !== 2) {
            throw new Error('module digest pair is malformed');
        }
        const [rel, digest] = pair;
        if (!isSafeRelative(rel)) {
            throw new Error('module path escapes target directory');
        }
        if (typeof digest !== 'string' || !SHA256_RE.test(digest)) {
            throw new Error('module source digest is invalid');
        }
        if (seen.has(rel)) {
            throw new Error('module digest pairs contain duplicate paths');
        }
        if (previous !== null && rel <= previous) {
            throw new Error('module digest pairs are not sorted');
        }
        seen.add(rel);
        previous = rel;
    }
    return pairs.map((pair: [string, string]) => [pair[0], pair[1]]);
}

function isInside(root: string, candidate: string): boolean {
    const rel = path.relative(root, candidate);
    return rel === '' ||
        (!rel.startsWith('..' + path.sep) && rel !== '..' && !path.isAbsolute(rel));
}

interface CheckpointPayload {
    format: string;
    version: number;
    buildID: string;
    target: string;
    targetSHA256: string;
    plan: string[][];
    stage: number;
    cursor: number;
    executions: number;
    feedback: Array<{
        stage: number;
        cursor: number;
        executions: number;
        features: string[];
        modules: Array<[string, string]>;
    }>;
    corpus: string[];
}

/**
 * Deterministic, bounded replay over a fixed plan of corpora.
 *
 * A controller owns one real worker child process; every step is executed by
 * that worker through the same instrumented path the fuzzer uses.  The
 * controller only ever *reports* coverage the worker actually produced.
 */
export class ReplayController {
    private readonly targetPath: string;
    private readonly targetDir: string;
    private readonly targetName: string;
    private readonly buildID: string;
    private readonly plan: Buffer[][];
    private readonly planItems: PlanItem[];
    private readonly total: number;
    private readonly sessionId: string;

    private generation: number;
    private worker: ChildProcess | null;
    private ready: boolean;

    private executions: number;
    private feedback: FeedbackRecord[];
    private coverageSet: Set<string>;
    private coverageArray: string[];
    private corpus: Corpus;
    private corpusKeys: Set<string>;
    private modules: Array<[string, string]>;

    private pending: Pending | null;
    private inFlight: boolean;
    private terminated: boolean;
    private closed: boolean;
    private failure: Error | null;
    private disposePromise: Promise<void> | null;
    private readyResolve: (() => void) | null;
    private readyReject: ((e: Error) => void) | null;

    private constructor(targetPath: string,
                        targetDir: string,
                        targetName: string,
                        buildID: string,
                        plan: Buffer[][]) {
        this.targetPath = targetPath;
        this.targetDir = targetDir;
        this.targetName = targetName;
        this.buildID = buildID;
        this.plan = plan;
        this.planItems = ReplayController.flattenPlan(plan);
        this.total = this.planItems.length;
        this.sessionId = crypto.randomBytes(16).toString('hex');
        this.generation = 1;
        this.worker = null;
        this.ready = false;
        this.executions = 0;
        this.feedback = [];
        this.coverageSet = new Set<string>();
        this.coverageArray = [];
        this.corpus = new Corpus([], false);
        this.corpusKeys = new Set<string>();
        this.modules = [];
        this.pending = null;
        this.inFlight = false;
        this.terminated = false;
        this.closed = false;
        this.failure = null;
        this.disposePromise = null;
        this.readyResolve = null;
        this.readyReject = null;
    }

    static async create(target: string,
                        stages: Buffer[][],
                        buildID: string): Promise<ReplayController> {
        const info = ReplayController.inspectTarget(target);
        ReplayController.validateBuildID(buildID);
        const plan = ReplayController.copyPlan(stages);
        const controller = new ReplayController(
            info.targetPath, info.targetDir, info.targetName, buildID, plan);
        try {
            await controller.startWorker();
        } catch (e) {
            await controller.disposeWorker();
            throw e;
        }
        return controller;
    }

    static async restore(target: string,
                         checkpoint: Buffer,
                         buildID: string): Promise<ReplayController> {
        ReplayController.validateBuildID(buildID);
        const info = ReplayController.inspectTarget(target);
        const payload = ReplayController.decodeCheckpoint(checkpoint);
        const plan = ReplayController.validatePayload(payload, info, buildID);

        const controller = new ReplayController(
            info.targetPath, info.targetDir, info.targetName, buildID, plan);
        try {
            // Rebuild the target's in-memory state by executing the committed
            // prefix against a brand new worker.  Recorded coverage is never
            // injected into the worker: each item is genuinely re-executed and
            // its feature set compared to the archive.
            await controller.startWorker();
            await controller.replayPrefix(payload);
        } catch (e) {
            await controller.disposeWorker();
            controller.terminated = true;
            controller.failure = e instanceof Error ? e : new Error(String(e));
            throw e;
        }
        return controller;
    }

    // ---- construction helpers -------------------------------------------

    private static inspectTarget(target: string):
        {targetPath: string, targetDir: string, targetName: string} {
        if (typeof target !== 'string' || target.length === 0) {
            throw new Error('target must be a non-empty string');
        }
        const targetPath = path.resolve(target);
        let stat;
        try {
            stat = fs.statSync(targetPath);
        } catch (e) {
            throw new Error(`target does not exist: ${target}`);
        }
        if (!stat.isFile()) {
            throw new Error(`target is not a file: ${target}`);
        }
        const realTarget = fs.realpathSync(targetPath);
        const targetDir = fs.realpathSync(path.dirname(realTarget));
        return {
            targetPath: realTarget,
            targetDir,
            targetName: path.basename(realTarget),
        };
    }

    private static validateBuildID(buildID: any): void {
        if (typeof buildID !== 'string' || buildID.length === 0) {
            throw new Error('buildID must be a non-empty string');
        }
    }

    private static copyPlan(stages: any): Buffer[][] {
        if (!Array.isArray(stages)) {
            throw new Error('stages must be an array of arrays of Buffers');
        }
        return stages.map((stage: any) => {
            if (!Array.isArray(stage)) {
                throw new Error('every stage must be an array of Buffers');
            }
            return stage.map((item: any) => {
                if (!Buffer.isBuffer(item)) {
                    throw new Error('every stage item must be a Buffer');
                }
                return Buffer.from(item);
            });
        });
    }

    private static flattenPlan(plan: Buffer[][]): PlanItem[] {
        const items: PlanItem[] = [];
        for (let stage = 0; stage < plan.length; stage++) {
            for (let cursor = 0; cursor < plan[stage].length; cursor++) {
                items.push({stage, cursor});
            }
        }
        return items;
    }

    // ---- checkpoint decoding / structural validation --------------------

    private static decodeCheckpoint(checkpoint: any): CheckpointPayload {
        if (!Buffer.isBuffer(checkpoint)) {
            throw new Error('checkpoint must be a Buffer');
        }
        const text = checkpoint.toString('utf8');
        if (Buffer.from(text, 'utf8').compare(checkpoint) !== 0) {
            throw new Error('checkpoint is not valid UTF-8');
        }
        let archive: any;
        try {
            archive = JSON.parse(text);
        } catch (e) {
            throw new Error('checkpoint is not valid JSON (truncated or corrupt)');
        }
        // Canonical form: the serialized archive must round-trip byte for byte.
        // This rejects trailing content, duplicate keys and non-canonical
        // whitespace instead of silently accepting them.
        if (JSON.stringify(archive) !== text) {
            throw new Error('checkpoint is not in canonical serialized form');
        }
        if (!archive || typeof archive !== 'object' || Array.isArray(archive)) {
            throw new Error('checkpoint archive must be an object');
        }
        const keys = Object.keys(archive).sort();
        if (keys.length !== 2 || keys[0] !== 'payload' || keys[1] !== 'sha256') {
            throw new Error('checkpoint archive has an unexpected shape');
        }
        if (typeof archive.sha256 !== 'string' || !SHA256_RE.test(archive.sha256)) {
            throw new Error('checkpoint digest is missing or malformed');
        }
        const body = Buffer.from(JSON.stringify(archive.payload), 'utf8');
        if (sha256(body) !== archive.sha256) {
            throw new Error('checkpoint digest does not match its payload');
        }
        // The digest commits to the exact serialization of the payload and the
        // archive is canonical, so any altered byte, truncation or appended
        // content fails here.
        const payload = archive.payload;
        if (!payload || typeof payload !== 'object' || Array.isArray(payload)) {
            throw new Error('checkpoint payload must be an object');
        }
        return payload as CheckpointPayload;
    }

    private static validatePayload(payload: CheckpointPayload,
                                   info: {targetPath: string, targetDir: string, targetName: string},
                                   buildID: string): Buffer[][] {
        if (payload.format !== CHECKPOINT_FORMAT) {
            throw new Error('checkpoint format marker is invalid');
        }
        if (payload.version !== CHECKPOINT_VERSION) {
            throw new Error(`unsupported checkpoint version: ${payload.version}`);
        }
        if (typeof payload.buildID !== 'string' || payload.buildID.length === 0) {
            throw new Error('checkpoint buildID is invalid');
        }
        if (payload.buildID !== buildID) {
            throw new Error('checkpoint was produced for a different buildID');
        }
        if (typeof payload.target !== 'string' ||
            payload.target !== path.basename(payload.target) ||
            payload.target !== info.targetName) {
            throw new Error('checkpoint was produced for a different target');
        }
        if (typeof payload.targetSHA256 !== 'string' ||
            !SHA256_RE.test(payload.targetSHA256)) {
            throw new Error('checkpoint target digest is invalid');
        }
        if (payload.targetSHA256 !== sha256(fs.readFileSync(info.targetPath))) {
            throw new Error('target file changed since the checkpoint was written');
        }

        if (!Array.isArray(payload.plan)) {
            throw new Error('checkpoint plan is missing');
        }
        const plan: Buffer[][] = payload.plan.map((stage: any) => {
            if (!Array.isArray(stage)) {
                throw new Error('checkpoint plan stage is malformed');
            }
            return stage.map((item: any) => decodeBase64(item));
        });
        const items = ReplayController.flattenPlan(plan);

        if (!Number.isInteger(payload.executions) ||
            payload.executions < 0 || payload.executions > items.length) {
            throw new Error('checkpoint execution count is out of range');
        }
        if (!Array.isArray(payload.feedback) ||
            payload.feedback.length !== payload.executions) {
            throw new Error('checkpoint feedback does not match execution count');
        }
        const expectedPosition = payload.executions < items.length ?
            items[payload.executions] : {stage: plan.length, cursor: 0};
        if (payload.stage !== expectedPosition.stage ||
            payload.cursor !== expectedPosition.cursor) {
            throw new Error('checkpoint cursor is inconsistent with its plan');
        }

        let previous = new Set<string>();
        let previousModules = new Map<string, string>();
        for (let i = 0; i < payload.feedback.length; i++) {
            const entry = payload.feedback[i];
            if (!entry || typeof entry !== 'object') {
                throw new Error('checkpoint feedback entry is malformed');
            }
            if (entry.stage !== items[i].stage || entry.cursor !== items[i].cursor) {
                throw new Error('checkpoint feedback is out of plan order');
            }
            if (entry.executions !== i + 1) {
                throw new Error('checkpoint feedback execution index is inconsistent');
            }
            const features = validateFeatures(entry.features);
            for (const feature of previous) {
                if (features.indexOf(feature) === -1) {
                    throw new Error('checkpoint coverage feedback is not cumulative');
                }
            }
            const modules = validateModulePairs(entry.modules);
            const moduleMap = new Map<string, string>();
            for (const [rel, digest] of modules) {
                const known = previousModules.get(rel);
                if (known !== undefined && known !== digest) {
                    throw new Error('checkpoint module digest changed mid-session');
                }
                moduleMap.set(rel, digest);
                // Target-change detection before the worker is started.
                const filePath = path.join(info.targetDir, rel);
                if (!isInside(info.targetDir, path.resolve(filePath))) {
                    throw new Error('checkpoint module path escapes target directory');
                }
                let raw: Buffer;
                try {
                    raw = fs.readFileSync(filePath);
                } catch (e) {
                    throw new Error(`target module is missing: ${rel}`);
                }
                if (sha256(raw) !== digest) {
                    throw new Error(`target module changed since checkpoint: ${rel}`);
                }
            }
            for (const [rel, digest] of previousModules) {
                if (moduleMap.get(rel) !== digest) {
                    throw new Error('checkpoint module set is not cumulative');
                }
            }
            previous = new Set(features);
            previousModules = moduleMap;
        }

        if (!Array.isArray(payload.corpus)) {
            throw new Error('checkpoint corpus is missing');
        }
        if (payload.corpus.length > payload.executions) {
            throw new Error('checkpoint corpus is larger than execution count');
        }
        const corpusHashes = new Set<string>();
        for (const encoded of payload.corpus) {
            const input = decodeBase64(encoded);
            const digest = sha256(input);
            if (corpusHashes.has(digest)) {
                throw new Error('checkpoint corpus contains duplicate inputs');
            }
            corpusHashes.add(digest);
        }
        return plan;
    }

    // ---- worker lifecycle ------------------------------------------------

    private startWorker(): Promise<void> {
        const config = {
            sessionId: this.sessionId,
            generation: this.generation,
            rootDir: this.targetDir,
            target: this.targetPath,
        };
        const encoded = Buffer.from(JSON.stringify(config), 'utf8').toString('base64');
        const worker = spawnWorker(this.targetPath, {
            args: ['--replay-config', encoded],
            // Stdout/stderr are intentionally discarded: replay never parses
            // them and an unconsumed pipe could block the worker.
            stdio: ['ignore', 'ignore', 'ignore', 'ipc'],
        });
        this.worker = worker;
        this.ready = false;

        return new Promise<void>((resolve, reject) => {
            this.readyResolve = resolve;
            this.readyReject = reject;

            worker.on('message', (m: any) => this.onMessage(m));
            worker.on('error', (e: Error) => this.onWorkerFailure(e));
            worker.on('exit', (code: number | null, signal: string | null) => {
                this.onWorkerFailure(new Error(
                    `replay worker exited unexpectedly (code=${code}, signal=${signal})`));
            });
        });
    }

    private onMessage(message: any): void {
        if (!message || message.sessionId !== this.sessionId ||
            message.generation !== this.generation) {
            return;
        }
        if (message.type === WorkerMessageType.REPLAY_READY) {
            if (this.readyReject) {
                const resolve = this.readyResolve;
                this.readyResolve = null;
                this.readyReject = null;
                this.ready = true;
                if (resolve) {
                    resolve();
                }
            }
            return;
        }
        if (message.type === WorkerMessageType.REPLAY_RESULT) {
            const pending = this.pending;
            // Duplicate, late or out-of-order responses are dropped without
            // touching the cursor, counters or corpus.
            if (!pending || message.seq !== pending.seq) {
                return;
            }
            this.pending = null;
            try {
                const features = validateFeatures(message.features);
                // Validate the module map but pass it through unchanged.
                validateModules(message.modules);
                pending.resolve({
                    type: message.type,
                    sessionId: message.sessionId,
                    generation: message.generation,
                    seq: message.seq,
                    features,
                    modules: message.modules,
                });
            } catch (e) {
                pending.reject(e instanceof Error ? e : new Error(String(e)));
            }
            return;
        }
        if (message.type === WorkerMessageType.REPLAY_ERROR) {
            const pending = this.pending;
            if (pending) {
                if (message.seq !== undefined && message.seq !== pending.seq) {
                    return;
                }
                this.pending = null;
                pending.reject(new Error(
                    `replay worker failed during ${message.phase || 'execution'}: ${message.message}`));
                return;
            }
            if (this.readyReject) {
                const reject = this.readyReject;
                this.readyResolve = null;
                this.readyReject = null;
                reject(new Error(
                    `replay worker failed during ${message.phase || 'startup'}: ${message.message}`));
            }
        }
    }

    private onWorkerFailure(error: Error): void {
        if (this.pending) {
            const pending = this.pending;
            this.pending = null;
            pending.reject(error);
        }
        if (this.readyReject) {
            const reject = this.readyReject;
            this.readyResolve = null;
            this.readyReject = null;
            reject(error);
        }
        if (!this.closed && !this.terminated) {
            this.terminated = true;
            this.failure = error;
            this.disposeWorker().catch(() => {});
        }
    }

    private disposeWorker(): Promise<void> {
        if (this.disposePromise) {
            return this.disposePromise;
        }
        const worker = this.worker;
        this.worker = null;
        this.ready = false;
        if (!worker) {
            return Promise.resolve();
        }
        if (this.pending) {
            const pending = this.pending;
            this.pending = null;
            pending.reject(new Error('replay worker is shutting down'));
        }
        const exited = new Promise<void>(resolve => {
            const w = worker as any;
            if (w.exitCode !== null && w.exitCode !== undefined ||
                w.signalCode !== null && w.signalCode !== undefined) {
                resolve();
                return;
            }
            worker.once('exit', () => resolve());
            // Detach data pipes; we never consume them.
            if (worker.stdout) {
                worker.stdout.resume();
            }
            if (worker.stderr) {
                worker.stderr.resume();
            }
        });
        try {
            worker.kill('SIGKILL');
        } catch (e) {
            // Already gone.
        }
        this.disposePromise = exited;
        return exited;
    }

    private fail(error: any): void {
        const err = error instanceof Error ? error : new Error(String(error));
        if (!this.terminated) {
            this.terminated = true;
            this.failure = err;
        }
        const pending = this.pending;
        this.pending = null;
        if (pending) {
            pending.reject(err);
        }
        this.disposeWorker().catch(() => {});
    }

    // ---- live execution --------------------------------------------------

    private async request(seq: number, input: Buffer): Promise<ReplayResultMessage> {
        const worker = this.worker;
        if (!worker || !this.ready || !worker.connected) {
            throw new Error('replay worker is not available');
        }
        return new Promise<ReplayResultMessage>((resolve, reject) => {
            this.pending = {seq, resolve, reject};
            worker.send({
                type: ManageMessageType.REPLAY_WORK,
                sessionId: this.sessionId,
                generation: this.generation,
                seq,
                buf: input,
            }, (error: Error | null) => {
                if (error) {
                    const pending = this.pending;
                    if (pending && pending.seq === seq) {
                        this.pending = null;
                        pending.reject(error);
                    }
                }
            });
        });
    }

    private commit(item: PlanItem,
                   input: Buffer,
                   result: ReplayResultMessage): void {
        const features = result.features;
        for (const feature of this.coverageSet) {
            if (features.indexOf(feature) === -1) {
                throw new Error('worker coverage feedback is not cumulative');
            }
        }
        let gained = false;
        for (const feature of features) {
            if (!this.coverageSet.has(feature)) {
                this.coverageSet.add(feature);
                gained = true;
            }
        }
        this.coverageArray = features.slice();
        if (gained) {
            const key = sha256(input);
            if (!this.corpusKeys.has(key)) {
                this.corpus.putBuffer(Buffer.from(input));
                this.corpusKeys.add(key);
            }
        }
        this.feedback.push({
            stage: item.stage,
            cursor: item.cursor,
            executions: this.executions + 1,
            features: features.slice(),
            modules: modulePairs(result.modules),
        });
        this.modules = modulePairs(result.modules);
        this.executions++;
    }

    async step(): Promise<boolean> {
        if (this.closed) {
            throw new Error('replay session is closed');
        }
        if (this.terminated) {
            throw new Error(`replay session terminated: ${this.failure ? this.failure.message : 'unknown error'}`);
        }
        if (this.inFlight) {
            throw new Error('replay session is busy');
        }
        if (this.executions >= this.total) {
            return false;
        }
        this.inFlight = true;
        const item = this.planItems[this.executions];
        const input = this.plan[item.stage][item.cursor];
        try {
            const result = await this.request(this.executions, input);
            this.commit(item, input, result);
            return true;
        } catch (e) {
            this.fail(e);
            throw e;
        } finally {
            this.inFlight = false;
        }
    }

    state(): ReplayState {
        const position = this.executions < this.total ?
            this.planItems[this.executions] : {stage: this.plan.length, cursor: 0};
        return {
            stage: position.stage,
            cursor: position.cursor,
            executions: this.executions,
            corpusSize: this.corpus.getLength(),
            coverage: this.coverageArray.slice(),
        };
    }

    // ---- checkpointing ---------------------------------------------------

    async checkpoint(): Promise<Buffer> {
        if (this.closed) {
            throw new Error('replay session is closed');
        }
        if (this.terminated) {
            throw new Error(`replay session terminated: ${this.failure ? this.failure.message : 'unknown error'}`);
        }
        if (this.inFlight) {
            throw new Error('replay session is busy');
        }
        this.inFlight = true;
        try {
            const position = this.executions < this.total ?
                this.planItems[this.executions] : {stage: this.plan.length, cursor: 0};
            const payload: CheckpointPayload = {
                format: CHECKPOINT_FORMAT,
                version: CHECKPOINT_VERSION,
                buildID: this.buildID,
                target: this.targetName,
                targetSHA256: sha256(fs.readFileSync(this.targetPath)),
                plan: this.plan.map(stage => stage.map(encodeBase64)),
                stage: position.stage,
                cursor: position.cursor,
                executions: this.executions,
                feedback: this.feedback.map(entry => ({
                    stage: entry.stage,
                    cursor: entry.cursor,
                    executions: entry.executions,
                    features: entry.features.slice(),
                    modules: entry.modules.map(pair => [pair[0], pair[1]] as [string, string]),
                })),
                corpus: this.corpus.getInputs().map(encodeBase64),
            };
            const body = Buffer.from(JSON.stringify(payload), 'utf8');
            const archive = {
                payload,
                sha256: sha256(body),
            };
            return Buffer.from(JSON.stringify(archive), 'utf8');
        } finally {
            this.inFlight = false;
        }
    }

    // ---- restoration replay ---------------------------------------------

    private async replayPrefix(payload: CheckpointPayload): Promise<void> {
        const recordedCorpus = payload.corpus.map(decodeBase64);
        const derivedCoverage = new Set<string>();
        const derivedCorpus: Buffer[] = [];
        const derivedKeys = new Set<string>();

        for (let i = 0; i < payload.executions; i++) {
            const item = this.planItems[i];
            const input = this.plan[item.stage][item.cursor];
            const result = await this.request(i, input);
            const expected = payload.feedback[i];
            if (result.features.length !== expected.features.length ||
                result.features.some((feature, index) => feature !== expected.features[index])) {
                throw new Error(
                    `checkpoint feedback mismatch while replaying item ${i}: target or archive changed`);
            }
            const expectedModules = expected.modules;
            const actualModules = validateModules(result.modules);
            if (JSON.stringify(actualModules) !== JSON.stringify(expectedModules)) {
                throw new Error(
                    `checkpoint module mismatch while replaying item ${i}: target changed`);
            }
            let gained = false;
            for (const feature of expected.features) {
                if (!derivedCoverage.has(feature)) {
                    derivedCoverage.add(feature);
                    gained = true;
                }
            }
            if (gained) {
                const key = sha256(input);
                if (!derivedKeys.has(key)) {
                    derivedCorpus.push(Buffer.from(input));
                    derivedKeys.add(key);
                }
            }
        }

        if (derivedCorpus.length !== recordedCorpus.length ||
            derivedCorpus.some((input, index) => input.compare(recordedCorpus[index]) !== 0)) {
            throw new Error('checkpoint corpus is inconsistent with replayed coverage');
        }
        if (payload.executions > 0) {
            const last = payload.feedback[payload.executions - 1].features;
            if (derivedCoverage.size !== last.length ||
                last.some(feature => !derivedCoverage.has(feature))) {
                throw new Error('replayed cumulative coverage differs from checkpoint feedback');
            }
        }

        // Only after the whole prefix has been verified do we adopt the
        // recorded state.  No executions or corpus entries were added during
        // the rebuild.
        this.coverageSet = derivedCoverage;
        this.coverageArray = Array.from(derivedCoverage).sort();
        this.corpus = new Corpus([], false);
        for (const input of recordedCorpus) {
            this.corpus.putBuffer(Buffer.from(input));
        }
        this.corpusKeys = new Set(recordedCorpus.map(sha256));
        this.feedback = payload.feedback.map(entry => ({
            stage: entry.stage,
            cursor: entry.cursor,
            executions: entry.executions,
            features: entry.features.slice(),
            modules: entry.modules.map(pair => [pair[0], pair[1]] as [string, string]),
        }));
        this.executions = payload.executions;
        this.modules = payload.feedback.length > 0 ?
            validateModules(payload.feedback[payload.feedback.length - 1].modules
                .reduce((acc, [rel, digest]) => {
                    acc[rel] = digest;
                    return acc;
                }, {} as { [rel: string]: string })) : [];
    }

    // ---- shutdown --------------------------------------------------------

    async close(): Promise<void> {
        if (this.closed) {
            await this.disposeWorker();
            return;
        }
        this.closed = true;
        if (this.pending) {
            const pending = this.pending;
            this.pending = null;
            pending.reject(new Error('replay session closed'));
        }
        await this.disposeWorker();
    }
}
