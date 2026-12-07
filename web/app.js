// 测量与经典控制调试台：所有展示数据都来自 /api/run 的实际执行，
// 浏览器只负责编辑线路原文与渲染 checkpoints，不缓存任何“权威计算结果”。

const $ = (sel) => document.querySelector(sel);

const UNITARY = new Set(["H", "X", "Z", "S", "CNOT"]);
const NEEDS_TARGET = new Set(["H", "X", "Z", "S", "CNOT", "MEASURE"]);
const NEEDS_CONTROL = new Set(["CNOT"]);
const NEEDS_BIT = new Set(["MEASURE", "FORGET"]);

const state = {
  project: null,        // 正在编辑的线路原文
  result: null,         // 最近一次成功 /api/run 的结果
  stale: false,         // 当前编辑是否尚未成功执行
  step: 0,              // 选中的 checkpoint 下标（0 = 初态）
  branch: 0,            // 选中的分支下标（只影响查看）
  idCounter: 1,
  compare: null,        // 混态/纯态对照的两次真实执行结果
};

const banner = $("#banner");
function showBanner(kind, text) {
  banner.className = kind;
  banner.textContent = text;
}
function clearBanner() { banner.className = ""; banner.textContent = ""; }

function esc(s) {
  return String(s).replace(/[&<>"']/g, (c) =>
    ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" }[c]));
}
function fmtC(c) {
  const [r, i] = c;
  const nz = (x) => (Math.abs(x) < 1e-12 ? 0 : x);
  const R = nz(r), I = nz(i);
  if (I === 0) return R.toFixed(4).replace(/\.?0+$/, (m) => (m === "." ? "" : m));
  const rs = R.toFixed(4), is = Math.abs(I).toFixed(4);
  const sign = I < 0 ? " − " : " + ";
  return `${rs}${sign}${is}i`;
}
function fmtP(x) {
  if (Math.abs(x) < 1e-12) x = 0;
  return (x * 100).toFixed(3).replace(/\.?0+$/, (m) => (m === "." ? "" : m)) + "%";
}
function bitLabel(index, n) {
  return index.toString(2).padStart(n, "0");
}
function uniqueId() {
  let id;
  const existing = new Set((state.project?.gates ?? []).map((g) => g.id));
  do { id = "g" + state.idCounter++; } while (existing.has(id));
  return id;
}

async function api(path, opts) {
  const r = await fetch(path, opts);
  const body = await r.json().catch(() => ({}));
  if (!r.ok) {
    const e = new Error(body.error || ("HTTP " + r.status));
    e.gateId = body.gateId;
    e.status = r.status;
    throw e;
  }
  return body;
}

async function loadProject() {
  state.project = await api("/api/project");
  state.idCounter = state.project.gates.length + 1;
  $("#in-pid").value = state.project.id;
  $("#in-qubits").value = String(state.project.qubits);
  $("#in-initial").value = state.project.initial;
  renderQubitOptions();
  renderGates();
  await runProject(true);
  await runComparison();
}

function renderQubitOptions() {
  const sel = $("#in-qubits");
  const cur = Number(sel.value) || state.project.qubits;
  sel.innerHTML = "";
  for (let n = 1; n <= 6; n++) {
    const o = document.createElement("option");
    o.value = String(n); o.textContent = String(n);
    sel.appendChild(o);
  }
  sel.value = String(cur);
  const n = state.project.qubits;
  $("#basis-hint").textContent =
    `共 ${1 << n} 个计算基态；基态索引的最高位是 q0，例如 ${n}-qubit 索引 ${Math.min(2, (1 << n) - 1)} 对应比特串 ${bitLabel(Math.min(2, (1 << n) - 1), n)}。`;
}

function defaultGate(op) {
  const g = { id: uniqueId(), op };
  if (NEEDS_TARGET.has(op)) g.target = 0;
  if (NEEDS_CONTROL.has(op)) { g.control = 0; g.target = 1; }
  if (NEEDS_BIT.has(op)) g.bit = "m";
  if (UNITARY.has(op)) {
    // if 默认不带；需要时在编辑器里勾选
  }
  return g;
}

function renderGates() {
  const root = $("#gates");
  const n = state.project.qubits;
  root.innerHTML = "";
  state.project.gates.forEach((g, gi) => {
    const card = document.createElement("div");
    card.className = "gate";
    card.dataset.gi = String(gi);

    const qubitOpts = (sel) => Array.from({ length: n }, (_, q) =>
      `<option value="${q}" ${sel === q ? "selected" : ""}>q${q}</option>`).join("");
    const numInput = (value) =>
      value === null || value === undefined ? "" : String(value);

    let fields = "";
    if (NEEDS_TARGET.has(g.op)) {
      fields += `<label>目标
        <select class="w-num" data-field="target">${qubitOpts(g.target)}</select></label>`;
    }
    if (NEEDS_CONTROL.has(g.op)) {
      fields += `<label>控制
        <select class="w-num" data-field="control">${qubitOpts(g.control)}</select></label>`;
    }
    if (NEEDS_BIT.has(g.op)) {
      fields += `<label>经典 bit
        <input type="text" data-field="bit" value="${esc(g.bit ?? "")}"></label>`;
    }
    if (UNITARY.has(g.op)) {
      const on = !!g.if;
      fields += `<label>经典 if
        <input type="checkbox" data-field="ifEnabled" ${on ? "checked" : ""}></label>`;
      if (on) {
        fields += `<label>bit <input type="text" data-field="ifBit" value="${esc(g.if.bit ?? "")}"></label>
          <label>=
            <select class="w-num" data-field="ifEquals">
              <option value="0" ${g.if.equals === 0 ? "selected" : ""}>0</option>
              <option value="1" ${g.if.equals === 1 ? "selected" : ""}>1</option>
            </select></label>`;
      }
    }

    card.innerHTML = `
      <div class="top">
        <span class="idx">#${gi}</span>
        <label>id <input type="text" data-field="id" value="${esc(g.id)}" style="width:90px"></label>
        <label>操作
          <select data-field="op">
            ${["H", "X", "Z", "S", "CNOT", "MEASURE", "FORGET"]
              .map((o) => `<option ${o === g.op ? "selected" : ""}>${o}</option>`).join("")}
          </select>
        </label>
        <span class="spacer"></span>
        <button class="mini" data-action="up" ${gi === 0 ? "disabled" : ""}>↑</button>
        <button class="mini" data-action="down" ${gi === state.project.gates.length - 1 ? "disabled" : ""}>↓</button>
        <button class="mini" data-action="insert">在此后插入</button>
        <button class="mini danger" data-action="del">删除</button>
      </div>
      <div class="fields">${fields}</div>
      <div class="skipinfo" data-skipinfo="${gi}"></div>`;
    root.appendChild(card);
  });
  renderSkipInfo();
}

// 在选中步骤对应的门上，标出每个分支该门被执行还是被经典条件跳过。
function renderSkipInfo() {
  document.querySelectorAll("[data-skipinfo]").forEach((el) => {
    const gi = Number(el.dataset.skipinfo);
    el.innerHTML = "";
    if (!state.result) return;
    const cpIndex = gi + 1; // 门 gi 之后是 checkpoint gi+1
    if (cpIndex !== state.step) return;
    const g = state.project.gates[gi];
    const cp = state.result.checkpoints[cpIndex];
    const prev = state.result.checkpoints[cpIndex - 1];
    if (g.op === "MEASURE") {
      cp.branches.forEach((b, bi) => {
        // 用测量前的历史前缀找回父分支，零结果被丢弃时也不会错位。
        const prefix = JSON.stringify(b.history.slice(0, -1));
        const parent = prev.branches.find((pb) => JSON.stringify(pb.history) === prefix);
        const cond = parent ? fmtP(b.weight / parent.weight) : "—";
        const last = b.history[b.history.length - 1];
        const tag = document.createElement("span");
        tag.className = "tag apply";
        tag.textContent = `分支${bi}: 测量 ${last.gate} → ${g.bit}=${last.outcome}（条件概率 ${cond}，无条件权重 ${fmtP(b.weight)}）`;
        el.appendChild(tag);
      });
      return;
    }
    if (g.op === "FORGET") {
      const tag = document.createElement("span");
      tag.className = "tag";
      tag.textContent = `FORGET：所有分支删除经典记录 "${g.bit}"，量子态与分支权重不变，不合并不相干相加`;
      el.appendChild(tag);
      return;
    }
    if (g.if) {
      cp.branches.forEach((b, bi) => {
        const v = prev.branches[bi].classical[g.if.bit];
        const tag = document.createElement("span");
        if (v === g.if.equals) {
          tag.className = "tag apply";
          tag.textContent = `分支${bi}: ${g.if.bit}=${v}，条件成立 → 执行 ${g.op}`;
        } else {
          tag.className = "tag skip";
          tag.textContent = `分支${bi}: ${g.if.bit}=${v} ≠ ${g.if.equals} → 跳过 ${g.op}（本分支此步不变）`;
        }
        el.appendChild(tag);
      });
    }
  });
}

let runTimer = null;
function scheduleRun() {
  state.stale = true;
  $("#save-status").textContent = "有未保存的修改";
  clearTimeout(runTimer);
  runTimer = setTimeout(() => runProject(false), 250);
}

async function runProject(initial) {
  try {
    const result = await api("/api/run", {
      method: "POST",
      headers: { "content-type": "application/json" },
      body: JSON.stringify({ project: state.project }),
    });
    state.result = result;
    state.stale = false;
    clearBanner();
    state.step = Math.min(state.step, result.checkpoints.length - 1);
    state.branch = 0;
    renderAll();
  } catch (e) {
    state.stale = true;
    const where = e.gateId ? `（门 id="${e.gateId}"）` : "";
    showBanner("err", `线路校验失败${where}：${e.message}\n不会生成看似完成的后续状态，下方保留上一次成功执行的快照。`);
    $("#state-card").classList.add("stale");
  }
}

function renderAll() {
  $("#state-card").classList.toggle("stale", state.stale);
  renderSteps();
  renderBranches();
  renderAmplitudes();
  renderDensity();
  renderSkipInfo();
}

function renderSteps() {
  const root = $("#steps");
  root.innerHTML = "";
  const cps = state.result.checkpoints;
  const labels = ["初态", ...state.project.gates.map((g) => `${g.op}(${g.id})`)];
  cps.forEach((cp, i) => {
    const b = document.createElement("button");
    b.className = "step" + (i === state.step ? " sel" : "");
    b.textContent = `#${i} ${labels[i] ?? ("快照" + i)}`;
    b.onclick = () => { state.step = i; state.branch = 0; renderAll(); };
    root.appendChild(b);
  });
  const cp = cps[state.step];
  const gate = state.step === 0 ? null : state.project.gates[state.step - 1];
  $("#step-hint").textContent = gate
    ? `光标停在第 ${state.step} 步，门 id="${gate.id}"（${gate.op}）之后；after="${cp.after}"，分支数 ${cp.branches.length}，discardedMass=${cp.discardedMass.toExponential(2)}。`
    : `光标停在初态（快照 0，after=null）：单一分支，权重 1，经典记录为空。`;
}

function classicalTags(classical) {
  const keys = Object.keys(classical);
  if (!keys.length) return `<span class="tag">经典记录为空</span>`;
  return keys.sort().map((k) => `<span class="tag">${esc(k)}=${classical[k]}</span>`).join("");
}

function renderBranches() {
  const cp = state.result.checkpoints[state.step];
  state.branch = Math.min(state.branch, cp.branches.length - 1);
  const root = $("#branches");
  root.innerHTML = "";
  $("#meta").innerHTML = `
    <p class="note">本快照共 <b>${cp.branches.length}</b> 个非零分支；权重之和 =
      <b>${fmtP(cp.branches.reduce((s, b) => s + b.weight, 0))}</b>，
      discardedMass = ${cp.discardedMass.toExponential(3)}。密度矩阵由全部 ${cp.branches.length} 个分支共同决定，与选中哪个分支无关。</p>`;
  cp.branches.forEach((b, bi) => {
    const div = document.createElement("div");
    div.className = "branch" + (bi === state.branch ? " sel" : "");
    const hist = b.history.length
      ? b.history.map((h) => `${esc(h.gate)}→${h.outcome}`).join("，")
      : "（尚无测量）";
    div.innerHTML = `
      <div>分支 #${bi} · 无条件权重 <span class="w">${fmtP(b.weight)}</span>
        （${b.weight.toExponential(4)}，选中后也不会被改成 1）</div>
      <div style="margin-top:4px">${classicalTags(b.classical)}</div>
      <div class="hist">测量历史：${hist}</div>`;
    div.onclick = () => { state.branch = bi; renderBranches(); renderAmplitudes(); };
    root.appendChild(div);
  });
}

function renderAmplitudes() {
  const n = state.project.qubits;
  const cp = state.result.checkpoints[state.step];
  const b = cp.branches[state.branch];
  const root = $("#amplitudes");
  let html = `<p class="note">分支 #${state.branch} 的归一化复振幅（分支内 ∑|ψ|²=1）；其无条件概率权重为 <b>${fmtP(b.weight)}</b>，单独列出、不参与下面的归一化。</p><div class="amps">`;
  b.amplitudes.forEach((a, idx) => {
    const p = a[0] * a[0] + a[1] * a[1];
    html += `<div class="amp"><b>|${bitLabel(idx, n)}⟩</b>（索引 ${idx}）
      <div class="kv">ψ = ${fmtC(a)}</div>
      <div class="muted">分支内概率 ${fmtP(p)}</div>
      <div class="bar"><i style="width:${Math.min(100, p * 100).toFixed(2)}%"></i></div></div>`;
  });
  root.innerHTML = html + "</div>";
}

function renderDensity() {
  const n = state.project.qubits;
  const cp = state.result.checkpoints[state.step];
  const dim = 1 << n;
  const hl = dim >= 4 ? [0, 2] : [0, 1];
  let html = `<p class="note">ρ[i][j] = Σ_branch weight_branch · ψ_branch[i] · conj(ψ_branch[j])，
    复相位与共轭保留；这是该步<strong>所有分支</strong>的加权外积和，不是先把振幅相加。高亮 ρ[${hl[0]}][${hl[1]}] 与共轭项。</p>
    <table class="matrix"><thead><tr><th></th>`;
  for (let j = 0; j < dim; j++) html += `<th>|${bitLabel(j, n)}⟩</th>`;
  html += "</tr></thead><tbody>";
  for (let i = 0; i < dim; i++) {
    html += `<tr><th>|${bitLabel(i, n)}⟩</th>`;
    for (let j = 0; j < dim; j++) {
      const hot = (i === hl[0] && j === hl[1]) || (i === hl[1] && j === hl[0]);
      html += `<td class="${hot ? "hl" : ""}">${fmtC(cp.density[i][j])}</td>`;
    }
    html += "</tr>";
  }
  $("#density").innerHTML = html + "</tbody></table>";
}

// 两次真实 /api/run：测量+FORGET 的混态，对照只做 H(q0) 的同概率纯态。
async function runComparison() {
  const mixed = {
    id: "ref-mixed", format: 1, qubits: 2, initial: "00",
    gates: [
      { id: "h", op: "H", target: 0 },
      { id: "cx", op: "CNOT", control: 0, target: 1 },
      { id: "m0", op: "MEASURE", target: 0, bit: "m" },
      { id: "feed", op: "X", target: 1, if: { bit: "m", equals: 1 } },
      { id: "forget", op: "FORGET", bit: "m" },
    ],
  };
  const pure = {
    id: "ref-pure", format: 1, qubits: 2, initial: "00",
    gates: [{ id: "h", op: "H", target: 0 }],
  };
  const [rm, rp] = await Promise.all([
    api("/api/run", { method: "POST", headers: { "content-type": "application/json" }, body: JSON.stringify({ project: mixed }) }),
    api("/api/run", { method: "POST", headers: { "content-type": "application/json" }, body: JSON.stringify({ project: pure }) }),
  ]);
  state.compare = { mixed: rm.checkpoints.at(-1), pure: rp.checkpoints.at(-1) };
  renderComparison();
}

function renderComparison() {
  const { mixed, pure } = state.compare;
  const col = (title, cp, kind) => {
    const c02 = cp.density[0][2];
    const cls = Math.abs(c02[0]) < 1e-12 && Math.abs(c02[1]) < 1e-12 ? "zero" : "half";
    const branchInfo = cp.branches.map((b) =>
      `权重${fmtP(b.weight)} / ${Object.keys(b.classical).length ? JSON.stringify(b.classical) : "无经典记录"}`).join("<br>");
    return `<div class="amp" style="padding:10px">
      <h3>${title}</h3>
      <div class="kv">P(|00⟩)=ρ[0][0] = <b>${fmtC(cp.density[0][0])}</b></div>
      <div class="kv">P(|10⟩)=ρ[2][2] = <b>${fmtC(cp.density[2][2])}</b></div>
      <div class="kv">非对角 ρ[0][2] = <span class="${cls}">${fmtC(c02)}</span></div>
      <div class="kv">共轭 ρ[2][0] = <span class="${cls}">${fmtC(cp.density[2][0])}</span></div>
      <p class="hist" style="margin-top:6px">分支：<br>${branchInfo}</p>
      <p class="note">${kind}</p>
    </div>`;
  };
  $("#compare").innerHTML =
    col("混态：H→CNOT→测量→经典 X→FORGET", mixed,
      "测量把世界分成两个互不知晓结果的分支；FORGET 只删掉经典 bit，无法恢复分支间的相位关系，所以非对角元为 0。") +
    col("纯态：只做 H(q0)", pure,
      "从未测量，|00⟩ 与 |10⟩ 始终在同一个纯态里相干叠加，外积 |ψ⟩⟨ψ| 保留非对角元 0.5。");
}

// ---- 编辑事件 ----
$("#gates").addEventListener("input", onGateEdit);
$("#gates").addEventListener("change", onGateEdit);
$("#gates").addEventListener("click", onGateAction);

function onGateEdit(e) {
  const field = e.target.dataset.field;
  if (!field) return;
  const card = e.target.closest(".gate");
  const gi = Number(card.dataset.gi);
  const g = state.project.gates[gi];
  if (field === "id") g.id = e.target.value.trim();
  else if (field === "op") { g.op = e.target.value; normalizeGate(g); renderGates(); }
  else if (field === "bit") g.bit = e.target.value;
  else if (field === "target" || field === "control") {
    g[field] = e.target.value === "" ? null : Number(e.target.value);
  } else if (field === "ifEnabled") {
    if (e.target.checked) g.if = { bit: "m", equals: 1 };
    else delete g.if;
    renderGates();
  } else if (field === "ifBit") { g.if.bit = e.target.value; }
  else if (field === "ifEquals") { g.if.equals = Number(e.target.value); }
  scheduleRun();
}

function normalizeGate(g) {
  if (NEEDS_TARGET.has(g.op) && (g.target === undefined || g.target === null)) g.target = 0;
  if (!NEEDS_TARGET.has(g.op)) delete g.target;
  if (NEEDS_CONTROL.has(g.op)) {
    if (g.control === undefined || g.control === null) g.control = 0;
    if ((g.target ?? 1) === g.control) g.target = (g.control + 1) % state.project.qubits;
  }
  if (!NEEDS_CONTROL.has(g.op)) delete g.control;
  if (NEEDS_BIT.has(g.op) && !g.bit) g.bit = "m";
  if (!NEEDS_BIT.has(g.op)) delete g.bit;
  if (!UNITARY.has(g.op)) delete g.if;
}

function onGateAction(e) {
  const action = e.target.dataset.action;
  if (!action) return;
  const gi = Number(e.target.closest(".gate").dataset.gi);
  const gates = state.project.gates;
  if (action === "del") gates.splice(gi, 1);
  else if (action === "up") [gates[gi - 1], gates[gi]] = [gates[gi], gates[gi - 1]];
  else if (action === "down") [gates[gi + 1], gates[gi]] = [gates[gi], gates[gi + 1]];
  else if (action === "insert") gates.splice(gi + 1, 0, defaultGate($("#new-op").value));
  renderGates();
  scheduleRun();
}

$("#btn-add").onclick = () => {
  state.project.gates.push(defaultGate($("#new-op").value));
  renderGates();
  scheduleRun();
};

$("#in-pid").addEventListener("input", (e) => { state.project.id = e.target.value; scheduleRun(); });
$("#in-qubits").addEventListener("change", (e) => {
  const n = Number(e.target.value);
  state.project.qubits = n;
  if (state.project.initial.length !== n) {
    state.project.initial = "0".repeat(n);
    $("#in-initial").value = state.project.initial;
  }
  renderQubitOptions();
  renderGates();
  scheduleRun();
});
$("#in-initial").addEventListener("input", (e) => {
  state.project.initial = e.target.value.trim();
  scheduleRun();
});

$("#btn-save").onclick = async () => {
  try {
    const saved = await api("/api/project", {
      method: "POST",
      headers: { "content-type": "application/json" },
      body: JSON.stringify(state.project),
    });
    state.project = saved;
    state.stale = false;
    $("#save-status").textContent = "已保存，重开后保留线路原文与稳定门 id";
    showBanner("ok", "线路已校验并保存；服务端持久化的是门序列原文，不含任何客户端计算缓存。");
    renderGates();
    await runProject(true);
  } catch (e) {
    const where = e.gateId ? `（门 id="${e.gateId}"）` : "";
    showBanner("err", `保存被拒绝${where}：${e.message}\n服务器上的项目保持不变。`);
  }
};

$("#btn-export").onclick = async () => {
  const r = await fetch("/api/export");
  const blob = await r.blob();
  const url = URL.createObjectURL(blob);
  const a = document.createElement("a");
  a.href = url; a.download = "project.json"; a.click();
  URL.revokeObjectURL(url);
};

$("#btn-import").onclick = () => $("#file-import").click();
$("#file-import").addEventListener("change", async (e) => {
  const file = e.target.files[0];
  if (!file) return;
  try {
    const text = await file.text();
    const imported = JSON.parse(text); // 服务端还会做严格字段校验
    await api("/api/project", {
      method: "POST",
      headers: { "content-type": "application/json" },
      body: JSON.stringify(imported),
    });
    showBanner("ok", "导入成功：门顺序、经典条件与 bit 名称已保留，并已通过服务端校验保存。");
    await loadProject();
  } catch (err) {
    showBanner("err", "导入失败：" + (err.message || err));
  } finally {
    e.target.value = "";
  }
});

loadProject().catch((e) => showBanner("err", "初始化失败：" + e.message));
