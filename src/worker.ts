const fs = require('fs');
import * as path from "path";
import {ManageMessageType, ManagerMessage, ReplayWorkMessage, WorkerMessageType} from "./protocol";

const {createInstrumenter} = require('istanbul-lib-instrument');
const {hookRequire} = require('istanbul-lib-hook');
const Module = require('module');
const crypto = require('crypto');
let sigint = false;
process.on('SIGINT', function() {
    console.log('Received SIGINT. shutting down gracefully');
    sigint = true;
});

const instrumenter = createInstrumenter({compact: true});

function sha256(buf: Buffer): string {
    return crypto.createHash('sha256').update(buf).digest('hex');
}

function isInside(root: string, candidate: string): boolean {
    const rel = path.relative(root, candidate);
    return rel === '' || (!rel.startsWith('..' + path.sep) && rel !== '..' &&
        !path.isAbsolute(rel));
}

class Worker {
    private readonly fn: (buf: Buffer) => void;

    constructor(fn: (buf:Buffer) => void) {
        this.fn = fn;
    }

    getTotalCoverage() {
        let total = 0;
        for (const filePath in global.__coverage__) {
            for (const s in global.__coverage__[filePath].s) {
                total += global.__coverage__[filePath].s[s] ? 1 : 0;
            }
            for (const f in global.__coverage__[filePath].f) {
                total += global.__coverage__[filePath].f[f] ? 1 : 0;
            }
            for (const b in global.__coverage__[filePath].b) {
                for (const i of global.__coverage__[filePath].b[b]) {
                    total += i ? 1 : 0;
                }
            }
        }

        return total
    }

    dump_coverage() {
        const data = JSON.stringify(global.__coverage__);
        if (!fs.existsSync('./.nyc_output')){
            fs.mkdirSync('./.nyc_output');
        }
        fs.writeFileSync('./.nyc_output/cov.json', data);
    }

    start() {
        process.on('message', async (m: ManagerMessage) => {
            try {
                if (m.type === ManageMessageType.WORK) {
                    if (sigint) {
                        this.dump_coverage();
                        process.exit(0);
                    }
                    if (this.fn.constructor.name === 'AsyncFunction') {
                        // @ts-ignore
                        await this.fn(Buffer.from(m.buf.data));
                    } else {
                        // @ts-ignore
                        this.fn(Buffer.from(m.buf.data));
                    }

                    // @ts-ignore
                    process.send({
                        type: WorkerMessageType.RESULT,
                        coverage: this.getTotalCoverage()
                    })
                }
            } catch (e) {
                console.log("=================================================================");
                console.log(e);
                this.dump_coverage();
                // @ts-ignore
                process.send({
                    type: WorkerMessageType.CRASH,
                });
                process.exit(1);
            }
        });
    }

    /**
     * Deterministic replay mode.
     *
     * Instrumentation happens while modules are loaded, before their code
     * runs, and only for modules that live inside the target directory.  Any
     * other (non-node_modules, non-builtin) module required while the target
     * is active is treated as an escaping target module and aborts the
     * session.  Source digests are computed from the original bytes, before
     * the instrumenter touches them.
     */
    startReplay(config: any) {
        const sessionId: string = config.sessionId;
        const generation: number = config.generation;
        const rootDir: string = fs.realpathSync(config.rootDir);

        const relatives: { [absPath: string]: string } = {};
        const digests: { [absPath: string]: string } = {};
        let fatal: Error | null = null;

        class EscapeError extends Error {
            constructor(public file: string) {
                super(`instrumented target module escaped target directory: ${file}`);
                this.name = 'ReplayEscapeError';
            }
        }

        const originalJs = Module._extensions['.js'];
        Module._extensions['.js'] = function(mod: any, filename: string) {
            let real: string;
            try {
                real = fs.realpathSync(filename);
            } catch (e) {
                return originalJs(mod, filename);
            }
            if (!isInside(rootDir, real)) {
                const segments = real.split(path.sep);
                if (segments.indexOf('node_modules') !== -1) {
                    // Third party dependency: never instrumented, never
                    // reported as a target module.
                    return originalJs(mod, filename);
                }
                const err = new EscapeError(real);
                fatal = err;
                throw err;
            }
            const raw = fs.readFileSync(real);
            const code = raw.toString('utf8');
            const rel = path.relative(rootDir, real).split(path.sep).join('/');
            relatives[real] = rel;
            digests[real] = sha256(raw);
            const instrumented = instrumenter.instrumentSync(code, real);
            mod._compile(instrumented, real);
        };

        let loaded: any;
        try {
            loaded = require(config.target);
        } catch (e) {
            // @ts-ignore
            process.send({
                type: WorkerMessageType.REPLAY_ERROR,
                sessionId,
                generation,
                phase: 'load',
                message: String(e && e.stack || e),
            });
            process.exit(1);
            return;
        }
        const fn = loaded && loaded.fuzz;

        const collect = () => {
            const features = new Set<string>();
            const modules: { [relativePath: string]: string } = {};
            for (const absPath of Object.keys(global.__coverage__ || {})) {
                const rel = relatives[absPath];
                if (!rel) {
                    continue;
                }
                const digest = digests[absPath];
                modules[rel] = digest;
                const cov = global.__coverage__[absPath];
                for (const s of Object.keys(cov.s || {})) {
                    if (cov.s[s] > 0) {
                        features.add(JSON.stringify([rel, digest, 's', s, 0]));
                    }
                }
                for (const f of Object.keys(cov.f || {})) {
                    if (cov.f[f] > 0) {
                        features.add(JSON.stringify([rel, digest, 'f', f, 0]));
                    }
                }
                for (const b of Object.keys(cov.b || {})) {
                    const counts = cov.b[b] || [];
                    for (let i = 0; i < counts.length; i++) {
                        if (counts[i] > 0) {
                            features.add(JSON.stringify([rel, digest, 'b', b, i]));
                        }
                    }
                }
            }
            return {features: Array.from(features).sort(), modules};
        };

        let lastSeq = -1;
        process.on('message', async (m: ReplayWorkMessage) => {
            if (!m || (m.type !== ManageMessageType.REPLAY_WORK &&
                m.type !== ManageMessageType.WORK)) {
                return;
            }
            if (m.sessionId !== sessionId || m.generation !== generation) {
                return;
            }
            // Duplicated or out-of-order requests are discarded instead of
            // being executed against the target's current memory state.
            if (typeof m.seq !== 'number' || m.seq <= lastSeq) {
                return;
            }
            lastSeq = m.seq;
            try {
                if (fatal) {
                    throw fatal;
                }
                if (sigint) {
                    this.dump_coverage();
                    process.exit(0);
                }
                const input = Buffer.isBuffer(m.buf) ? m.buf :
                    Buffer.from((m.buf as any).data || m.buf);
                if (typeof fn !== 'function') {
                    throw new Error('target module does not export fuzz()');
                }
                const returned = fn(input);
                if (returned && typeof returned.then === 'function') {
                    await returned;
                }
                if (fatal) {
                    throw fatal;
                }
                const result = collect();
                // @ts-ignore
                process.send({
                    type: WorkerMessageType.REPLAY_RESULT,
                    sessionId,
                    generation,
                    seq: m.seq,
                    features: result.features,
                    modules: result.modules,
                });
            } catch (e) {
                // @ts-ignore
                process.send({
                    type: WorkerMessageType.REPLAY_ERROR,
                    sessionId,
                    generation,
                    seq: m.seq,
                    phase: 'execute',
                    message: String(e && e.stack || e),
                });
                process.exit(1);
            }
        });

        // @ts-ignore
        process.send({
            type: WorkerMessageType.REPLAY_READY,
            sessionId,
            generation,
        });
    }
}

const replayArgIndex = process.argv.indexOf('--replay-config');
if (replayArgIndex !== -1) {
    const config = JSON.parse(
        Buffer.from(process.argv[replayArgIndex + 1], 'base64').toString('utf8'));
    const worker = new Worker(null as any);
    worker.startReplay(config);
} else {
    // @ts-ignore
    hookRequire((filePath) => true, (code, {filename}) => {
        const newCode = instrumenter.instrumentSync(code, filename);
        return newCode;
    });


    // @ts-ignore
    const fuzzTargetPath = path.join(process.cwd(), process.argv[2]);
    const fuzzTargetFn = require(fuzzTargetPath).fuzz;
    const worker = new Worker(fuzzTargetFn);
    worker.start();
}
