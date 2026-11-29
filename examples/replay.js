"use strict";
// Required replay example.
//
// `node examples/replay.js <transcript>` runs the same finite replay plan three
// ways, each in its own parent process:
//
//   full     - one uninterrupted session
//   save     - executes a prefix, writes a checkpoint and exits
//   restore  - starts from the checkpoint in a brand new process and finishes
//
// The transcript records `stateful_replay_ok` plus the observed states when the
// restored suffix matches the uninterrupted run exactly.

const crypto = require('crypto');
const fs = require('fs');
const os = require('os');
const path = require('path');
const {spawnSync} = require('child_process');

function productionModule(name) {
  const base = process.env.TASK_BUILD ?
    path.join(process.env.TASK_BUILD, 'src') :
    path.resolve(__dirname, '..', 'build', 'src');
  return require(path.join(base, name + '.js'));
}

const TARGET_SOURCE = `"use strict";
let phase = 0;
let score = 0;
exports.fuzz = function fuzz(buf) {
  const command = buf.toString('utf8');
  if (command === 'open') { phase = 1; score += 1; return; }
  if (command === 'read') { if (phase === 1) { phase = 2; score += 2; } return; }
  if (command === 'write') { if (phase === 2) { phase = 3; score += 4; } return; }
  if (command === 'close') { if (phase === 3) { phase = 4; score += 8; } return; }
  if (command === 'reset') { if (phase === 4) { phase = 0; score += 16; } return; }
  if (command.length === 0) { return; }
  score += 1;
};
`;

const PLAN = [
  ['open', ''],
  ['read', 'write'],
  ['close'],
  ['reset', 'open'],
];

function planAsBuffers() {
  return PLAN.map(stage => stage.map(text => Buffer.from(text)));
}

function writeTarget(dir) {
  const target = path.join(dir, 'stateful_target.js');
  fs.writeFileSync(target, TARGET_SOURCE);
  return target;
}

function stateRecord(label, state, extra) {
  return Object.assign({label, state}, extra || {});
}

async function runFull(target) {
  const {ReplayController} = productionModule('replay');
  const controller = await ReplayController.create(target, planAsBuffers(), 'example-build');
  const states = [];
  try {
    while (true) {
      const more = await controller.step();
      states.push(controller.state());
      if (!more) {
        break;
      }
    }
    return {states, final: controller.state()};
  } finally {
    await controller.close();
  }
}

async function runSave(target, checkpointPath, prefix) {
  const {ReplayController} = productionModule('replay');
  const controller = await ReplayController.create(target, planAsBuffers(), 'example-build');
  const states = [];
  try {
    for (let i = 0; i < prefix; i++) {
      await controller.step();
      states.push(controller.state());
    }
    const checkpoint = await controller.checkpoint();
    fs.writeFileSync(checkpointPath, checkpoint);
    return {states, final: controller.state(), checkpointBytes: checkpoint.length};
  } finally {
    await controller.close();
  }
}

async function runRestore(target, checkpointPath) {
  const {ReplayController} = productionModule('replay');
  const checkpoint = fs.readFileSync(checkpointPath);
  const controller = await ReplayController.restore(target, checkpoint, 'example-build');
  const states = [];
  try {
    const restoredAt = controller.state();
    while (true) {
      const more = await controller.step();
      states.push(controller.state());
      if (!more) {
        break;
      }
    }
    return {restoredAt, states, final: controller.state()};
  } finally {
    await controller.close();
  }
}

function parsePlanCount() {
  return PLAN.reduce((sum, stage) => sum + stage.length, 0);
}

function sessionChild(mode, target, checkpointPath, prefix, resultPath) {
  let run;
  if (mode === 'full') {
    run = runFull(target);
  } else if (mode === 'save') {
    run = runSave(target, checkpointPath, prefix);
  } else {
    run = runRestore(target, checkpointPath);
  }
  return run.then(result => {
    fs.writeFileSync(resultPath, JSON.stringify(result));
  });
}

function runSessionProcess(mode, target, checkpointPath, prefix, resultPath) {
  // Each session runs in its own parent process.  This is what makes the
  // save/restore check meaningful: the restoring process starts cold.
  const child = spawnSync(process.execPath,
    [__filename, '__session', mode, target, checkpointPath, String(prefix), resultPath],
    {stdio: 'inherit', env: process.env, timeout: 20000});
  if (child.error) {
    throw child.error;
  }
  if (child.status !== 0) {
    throw new Error(`${mode} session failed with code ${child.status}`);
  }
  return JSON.parse(fs.readFileSync(resultPath, 'utf8'));
}

function main() {
  if (process.argv[2] === '__session') {
    const mode = process.argv[3];
    const target = process.argv[4];
    const checkpointPath = process.argv[5];
    const prefix = Number(process.argv[6]);
    const resultPath = process.argv[7];
    sessionChild(mode, target, checkpointPath, prefix, resultPath)
      .catch(error => {
        console.error(error);
        process.exitCode = 1;
      });
    return;
  }

  const transcriptPath = path.resolve(process.argv[2]);
  const workDir = fs.mkdtempSync(path.join(os.tmpdir(), 'jsfuzz-replay-example-'));
  const target = writeTarget(workDir);
  const checkpointPath = path.join(workDir, 'checkpoint.bin');
  const prefix = 3;
  const lines = [];

  try {
    const full = runSessionProcess('full', target, checkpointPath, prefix,
      path.join(workDir, 'full.json'));
    const saved = runSessionProcess('save', target, checkpointPath, prefix,
      path.join(workDir, 'save.json'));
    const restored = runSessionProcess('restore', target, checkpointPath, prefix,
      path.join(workDir, 'restore.json'));

    lines.push(stateRecord('full', full.final, {
      executions: full.final.executions,
      coverage: full.final.coverage.length,
    }));
    lines.push(stateRecord('save', saved.final, {
      checkpointBytes: saved.checkpointBytes,
    }));
    lines.push(stateRecord('restore', restored.final, {
      restoredExecutions: restored.restoredAt.executions,
    }));

    const expectedSuffix = JSON.stringify(full.states.slice(prefix));
    const actualSuffix = JSON.stringify(restored.states);
    const stateMatches = JSON.stringify(full.final) === JSON.stringify(restored.final);
    const savedMatches = JSON.stringify(restored.restoredAt) === JSON.stringify(saved.final);
    const countMatches = full.states.length === parsePlanCount() + 1 &&
      restored.states.length === parsePlanCount() - prefix + 1;

    const ok = stateMatches && savedMatches && countMatches &&
      expectedSuffix === actualSuffix &&
      restored.final.executions === parsePlanCount() &&
      restored.final.coverage.length > 0 &&
      crypto.createHash('sha256').update(fs.readFileSync(checkpointPath)).digest('hex')
        .length === 64;

    for (const record of lines) {
      fs.appendFileSync(transcriptPath, JSON.stringify(record) + '\n');
    }
    if (ok) {
      fs.appendFileSync(transcriptPath, 'stateful_replay_ok\n');
      console.log('stateful_replay_ok');
    } else {
      console.error('stateful replay mismatch');
      console.error(JSON.stringify({full, saved, restored}, null, 2));
      process.exitCode = 1;
    }
  } finally {
    try {
      fs.rmSync(workDir, {recursive: true, force: true});
    } catch (e) {
      // best effort
    }
  }
}

main();
