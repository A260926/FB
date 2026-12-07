// 端到端测试：构建并启动真实 Go 服务，通过 HTTP 校验有限数学契约。
// 不依赖任何外部量子服务；所有期望值都是独立小矩阵手算结果。
import { test, before, after } from "node:test";
import assert from "node:assert/strict";
import { spawn } from "node:child_process";
import { mkdtemp, rm } from "node:fs/promises";
import { tmpdir } from "node:os";
import { join } from "node:path";

const dir = await mkdtemp(join(tmpdir(), "editor-test-"));
let child;
let base;

const inv = 1 / Math.SQRT2;
const close = (a, b, eps = 1e-12) => assert.ok(Math.abs(a - b) <= eps, `${a} !~ ${b}`);
const closeC = (c, r, i) => { close(c[0], r); close(c[1], i); };

async function goBuild() {
  await new Promise((ok, no) => {
    const p = spawn("go", ["build", "-o", join(dir, "app"), "."], { stdio: "inherit" });
    p.on("exit", (c) => (c === 0 ? ok() : no(new Error("go build " + c))));
  });
}

function startServer() {
  return new Promise((ok, no) => {
    child = spawn(join(dir, "app"), [], {
      env: { ...process.env, APP_ADDR: "127.0.0.1:0", APP_DATA_FILE: join(dir, "project.json") },
    });
    let text = "";
    const timer = setTimeout(() => no(new Error("startup timeout")), 8000);
    child.stdout.on("data", (b) => {
      text += b;
      const m = text.match(/APP_URL=(http:\/\/[^\s]+)/);
      if (m) { clearTimeout(timer); ok(m[1]); }
    });
    child.on("exit", (c) => { clearTimeout(timer); no(new Error("early exit " + c)); });
  });
}

before(async () => {
  await goBuild();
  base = await startServer();
});

after(async () => {
  child?.kill("SIGTERM");
  await rm(dir, { recursive: true, force: true });
});

async function req(path, init) {
  const r = await fetch(base + path, init);
  const json = await r.json().catch(() => ({}));
  return { status: r.status, json, headers: r.headers };
}
const post = (path, body) =>
  req(path, { method: "POST", headers: { "content-type": "application/json" }, body: JSON.stringify(body) });
const run = (project) => post("/api/run", { project });

const proj = (qubits, initial, gates) => ({ id: "t", format: 1, qubits, initial, gates });

test("页面与静态资源由 Go 标准库服务提供", async () => {
  const page = await req("/");
  assert.equal(page.status, 200);
  assert.match(await (await fetch(base + "/")).text(), /app\.js/);
  const js = await req("/app.js");
  assert.equal(js.status, 200);
});

test("Bell 态：H+CNOT 后 |00> 与 |11> 各 1/sqrt2，rho[0][3]=0.5", async () => {
  const r = await run(proj(2, "00", [
    { id: "h", op: "H", target: 0 },
    { id: "cx", op: "CNOT", control: 0, target: 1 },
  ]));
  assert.equal(r.status, 200);
  assert.equal(r.json.checkpoints.length, 3);
  const cp = r.json.checkpoints.at(-1);
  assert.equal(cp.branches.length, 1);
  close(cp.branches[0].weight, 1);
  closeC(cp.branches[0].amplitudes[0], inv, 0);
  closeC(cp.branches[0].amplitudes[3], inv, 0);
  closeC(cp.density[0][3], 0.5, 0);
  closeC(cp.density[3][0], 0.5, 0); // 共轭项不丢失
  closeC(cp.density[0][0], 0.5, 0);
});

test("相位门 S：H 后 S 把 |1> 分量乘 i，rho[0][1] = -0.5i", async () => {
  const r = await run(proj(1, "0", [
    { id: "h", op: "H", target: 0 },
    { id: "s", op: "S", target: 0 },
  ]));
  assert.equal(r.status, 200);
  const cp = r.json.checkpoints.at(-1);
  closeC(cp.branches[0].amplitudes[0], inv, 0);
  closeC(cp.branches[0].amplitudes[1], 0, inv);
  closeC(cp.density[0][1], 0, -0.5);
  closeC(cp.density[1][0], 0, 0.5);
});

test("两次测量枚举非零分支：保留两条有序历史，第二次测量不新增分支", async () => {
  const r = await run(proj(1, "0", [
    { id: "h", op: "H", target: 0 },
    { id: "ma", op: "MEASURE", target: 0, bit: "a" },
    { id: "mb", op: "MEASURE", target: 0, bit: "b" },
  ]));
  assert.equal(r.status, 200);
  const cp = r.json.checkpoints.at(-1);
  assert.equal(cp.branches.length, 2);
  for (const b of cp.branches) {
    close(b.weight, 0.5);
    assert.equal(b.history.length, 2);
    assert.equal(b.history[0].gate, "ma");
    assert.equal(b.history[1].gate, "mb");
    assert.equal(b.classical.a, b.classical.b);
    closeC(b.amplitudes[b.classical.a], 1, 0);
  }
});

test("经典覆盖与条件跳过：跳过的门仍产生快照且状态不变，执行的门改变状态", async () => {
  const p = proj(1, "0", [
    { id: "x1", op: "X", target: 0 },
    { id: "m", op: "MEASURE", target: 0, bit: "m" },
    { id: "skip", op: "X", target: 0, if: { bit: "m", equals: 0 } },
    { id: "apply", op: "X", target: 0, if: { bit: "m", equals: 1 } },
  ]);
  const r = await run(p);
  assert.equal(r.status, 200);
  const cps = r.json.checkpoints;
  assert.equal(cps.length, 5);
  assert.equal(cps[3].after, "skip"); // 被跳过也有自己的快照
  // 测量后与跳过后振幅必须完全一致（本分支此步不变）。
  assert.deepEqual(cps[2].branches[0].amplitudes, cps[3].branches[0].amplitudes);
  closeC(cps[3].branches[0].amplitudes[1], 1, 0); // 仍在 |1>
  closeC(cps[4].branches[0].amplitudes[0], 1, 0); // 条件成立执行 X 后回到 |0>
  assert.equal(cps[4].branches[0].classical.m, 1);
});

test("FORGET 后是混态：概率与纯态相同但 rho[0][2]=0，纯态对照为 0.5", async () => {
  const mixed = await run(proj(2, "00", [
    { id: "h", op: "H", target: 0 },
    { id: "cx", op: "CNOT", control: 0, target: 1 },
    { id: "m0", op: "MEASURE", target: 0, bit: "m" },
    { id: "feed", op: "X", target: 1, if: { bit: "m", equals: 1 } },
    { id: "forget", op: "FORGET", bit: "m" },
  ]));
  assert.equal(mixed.status, 200);
  const mf = mixed.json.checkpoints.at(-1);
  assert.equal(mf.branches.length, 2);
  close(mf.branches.reduce((s, b) => s + b.weight, 0), 1);
  for (const b of mf.branches) {
    assert.equal(Object.hasOwn(b.classical, "m"), false); // 经典记录已删
    assert.equal(b.history.length, 1); // 调试历史保留
    assert.equal(b.history[0].gate, "m0");
  }
  closeC(mf.density[0][0], 0.5, 0);
  closeC(mf.density[2][2], 0.5, 0);
  closeC(mf.density[0][2], 0, 0); // 关键：混态非对角元为 0
  closeC(mf.density[2][0], 0, 0);

  const pure = await run(proj(2, "00", [{ id: "h", op: "H", target: 0 }]));
  assert.equal(pure.status, 200);
  const pf = pure.json.checkpoints.at(-1);
  closeC(pf.density[0][0], 0.5, 0);
  closeC(pf.density[2][2], 0.5, 0);
  closeC(pf.density[0][2], 0.5, 0); // 同概率纯态保留相干
});

test("保存/导出/重开保留门顺序、条件、bit 名称与稳定 id", async () => {
  const p = proj(2, "00", [
    { id: "h", op: "H", target: 0 },
    { id: "m0", op: "MEASURE", target: 0, bit: "m" },
    { id: "feed", op: "X", target: 1, if: { bit: "m", equals: 1 } },
    { id: "forget", op: "FORGET", bit: "m" },
  ]);
  const saved = await post("/api/project", p);
  assert.equal(saved.status, 200);
  const got = await req("/api/project");
  assert.deepEqual(got.json.gates.map((g) => g.id), ["h", "m0", "feed", "forget"]);
  assert.equal(got.json.gates[2].if.bit, "m");
  assert.equal(got.json.gates[2].if.equals, 1);
  assert.equal(got.json.gates[1].bit, "m");

  const exp = await req("/api/export");
  assert.equal(exp.status, 200);
  const reimport = await post("/api/project", exp.json);
  assert.equal(reimport.status, 200);
  const rerun = await run(exp.json);
  assert.equal(rerun.status, 200);
  assert.equal(rerun.json.checkpoints.length, 5);
  assert.deepEqual(rerun.json.checkpoints.at(-1).branches.map((b) => b.weight).sort(), [0.5, 0.5]);
});

test("非法输入全部 422 且带具体门，失败保存不改动已存项目", async () => {
  const cases = [
    proj(2, "00", [{ id: "dup", op: "H", target: 0 }, { id: "dup", op: "X", target: 0 }]),
    proj(2, "00", [{ id: "cx", op: "CNOT", control: 1, target: 1 }]),
    proj(1, "0", [{ id: "h", op: "H" }]), // 缺 target 不能蒙混成 0 号位
    proj(1, "0", [{ id: "ry", op: "RY", target: 0 }]),
    proj(2, "0x", []),
  ];
  for (const c of cases) {
    const r = await run(c);
    assert.equal(r.status, 422, JSON.stringify(c));
  }
  const dup = await run(cases[0]);
  assert.equal(dup.json.gateId, "dup");

  // 运行期错误：读不到的经典 bit。
  const badIf = await run(proj(1, "0", [
    { id: "g1", op: "X", target: 0, if: { bit: "ghost", equals: 1 } },
  ]));
  assert.equal(badIf.status, 422);
  assert.equal(badIf.json.gateId, "g1");
  const badForget = await run(proj(1, "0", [{ id: "f1", op: "FORGET", bit: "ghost" }]));
  assert.equal(badForget.status, 422);
  assert.equal(badForget.json.gateId, "f1");

  // 未知字段拒绝。
  const unknown = await post("/api/project", { id: "z", format: 1, qubits: 1, initial: "0", gates: [], bogus: 1 });
  assert.equal(unknown.status, 422);

  // 失败保存前后项目不变。
  const before = await req("/api/project");
  const failed = await post("/api/project", cases[0]);
  assert.equal(failed.status, 422);
  const after = await req("/api/project");
  assert.deepEqual(after.json, before.json);
});
