import {ChildProcess, fork} from "child_process";

export enum WorkerMessageType {
    RESULT,
    CRASH,
    REPLAY_READY,
    REPLAY_RESULT,
    REPLAY_ERROR,
}
export interface WorkerMessage {
    type: WorkerMessageType,
    coverage: number,
    error: number
}

export enum ManageMessageType {
    WORK,
    STOP,
    REPLAY_WORK,
}
export interface ManagerMessage {
    type: ManageMessageType
    buf: string
}

/**
 * A deterministic replay request.  Unlike WORK this is acknowledged with a
 * feature set (not a bare coverage count) and carries the session identity,
 * the worker generation and a strictly increasing sequence number so that a
 * late or duplicated message can be recognised by either side.
 */
export interface ReplayWorkMessage {
    type: ManageMessageType
    sessionId: string
    generation: number
    seq: number
    buf: Buffer
}

/** Sent once the replay target has been loaded and instrumented. */
export interface ReplayReadyMessage {
    type: WorkerMessageType
    sessionId: string
    generation: number
}

/**
 * Cumulative coverage after one replay execution.  `features` is the sorted,
 * de-duplicated set of Istanbul features; `modules` maps the relative path of
 * every instrumented module loaded so far to the SHA-256 of its source bytes
 * taken *before* instrumentation.
 */
export interface ReplayResultMessage {
    type: WorkerMessageType
    sessionId: string
    generation: number
    seq: number
    features: string[]
    modules: { [relativePath: string]: string }
}

export interface ReplayErrorMessage {
    type: WorkerMessageType
    sessionId: string
    generation: number
    seq?: number
    phase?: string
    message: string
}

export interface WorkerSpawnOptions {
    args?: string[];
    execArgv?: string[];
    stdio?: any;
}

/**
 * The single place where fuzzing and replay workers are spawned.  Keeping the
 * worker entry point resolution here means both paths run the same real
 * `worker.js`, and replay can never accidentally substitute a local coverage
 * simulator.
 */
export function spawnWorker(target: string,
                            options: WorkerSpawnOptions = {}): ChildProcess {
    const args = [target].concat(options.args || []);
    const forkOptions: any = {execArgv: options.execArgv || []};
    if (options.stdio) {
        forkOptions.stdio = options.stdio;
    }
    return fork(`${__dirname}/worker.js`, args, forkOptions);
}
