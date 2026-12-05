// app.js：教练编辑页交互。所有规则判定都在服务端 engine 完成，
// 前端只负责发请求、渲染状态，以及保证拖拽仅作用于接发站位层。
import {
  normalizeView,
  renderRotationCourt,
  renderPlacementCourt,
  renderWarnings,
  renderPairings,
  positionLabel,
  playerName,
} from "./board.js";

const $ = (id) => document.getElementById(id);

const state = {
  match: null,
  demoLog: null,
  rules: [],
  selectedPos: null,
  replay: null, // { scope: "live" | 归档局序号, turnNo }
};

async function api(path, body) {
  const res = await fetch(path, {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: body === undefined ? null : JSON.stringify(body),
  });
  const data = await res.json().catch(() => ({}));
  if (!res.ok) {
    throw new Error(data.error || `请求失败（${res.status}）`);
  }
  return data;
}

function toast(msg, ok = false) {
  const t = $("toast");
  t.textContent = msg;
  t.className = `toast ${ok ? "ok" : "err"}`;
  t.hidden = false;
  clearTimeout(toast._timer);
  toast._timer = setTimeout(() => (t.hidden = true), 3600);
}

function applyPayload(payload, exitReplay = true) {
  if (payload.match) state.match = payload.match;
  if (payload.demoLog !== undefined) state.demoLog = payload.demoLog;
  if (payload.rules) state.rules = payload.rules;
  if (exitReplay) state.replay = null;
  render();
}

async function mutate(promise, okMsg) {
  try {
    const payload = await promise;
    applyPayload(payload);
    if (okMsg) toast(okMsg, true);
  } catch (err) {
    toast(err.message);
    // 失败后重新拉取状态，确保界面与服务端一致。
    try {
      const fresh = await fetch("/api/state").then((r) => r.json());
      applyPayload(fresh, false);
    } catch {
      /* 忽略刷新失败 */
    }
  }
}

function benchPlayers() {
  const court = new Set(state.match.rotation);
  const onCourt = new Set((state.match.subs || []).map((s) => s.benchId));
  return state.match.players.filter((p) => !p.libero && !court.has(p.id) && !onCourt.has(p.id));
}

function renderRules() {
  const ol = $("rulesList");
  ol.innerHTML = "";
  for (const r of state.rules) {
    const li = document.createElement("li");
    li.textContent = r;
    ol.appendChild(li);
  }
}

function renderHeader() {
  const m = state.match;
  $("boardId").textContent = `板 ID：${m.id}`;
  $("scoreHome").textContent = m.scoreHome;
  $("scoreAway").textContent = m.scoreAway;
  $("srvHome").hidden = m.server !== "home";
  $("srvAway").hidden = m.server !== "away";
  $("setNo").textContent = m.currentSet;
  $("rotCount").textContent = m.rotCount;
  const lastTurn = m.turns[m.turns.length - 1];
  $("turnNo").textContent = lastTurn ? lastTurn.no : 0;
  $("noteLine").textContent = m.note || "";
  $("selectedPos").textContent = state.selectedPos === null ? "未选择" : positionLabel(state.selectedPos);
}

function renderControls() {
  const sel = $("benchSelect");
  const current = sel.value;
  sel.innerHTML = "";
  for (const p of benchPlayers()) {
    const opt = document.createElement("option");
    opt.value = p.id;
    opt.textContent = p.name;
    sel.appendChild(opt);
  }
  if ([...sel.options].some((o) => o.value === current)) sel.value = current;
}

function renderCourts() {
  const view = normalizeView(state.match);
  renderRotationCourt($("rotationCourt"), view, {
    selectable: true,
    selectedPos: state.selectedPos,
    onSelect: (pos) => {
      state.selectedPos = pos;
      renderHeader();
      renderCourts();
    },
  });
  renderPlacementCourt($("placementCourt"), view, {
    onDrop: (fromSlot, toSlot) => {
      mutate(api("/api/placement", { fromSlot, toSlot }), "接发站位已调整（轮转序号不变）");
    },
  });
  renderWarnings($("warningsBox"), view);
  renderPairings($("pairingsBox"), state.match);
}

function renderDemoLog() {
  const tbody = $("demoLogTable").querySelector("tbody");
  tbody.innerHTML = "";
  const events = state.demoLog || [];
  $("demoLogEmpty").hidden = events.length > 0;
  for (const ev of events) {
    const tr = document.createElement("tr");
    tr.innerHTML = `<td>${ev.seq}</td><td></td><td class="${ev.ok ? "ok" : "blocked"}"></td>`;
    tr.children[1].textContent = ev.action;
    tr.children[2].textContent = (ev.ok ? "通过：" : "拦截：") + ev.detail;
    tbody.appendChild(tr);
  }
}

function scopeTurns(scope) {
  if (scope === "live") return state.match.turns;
  const setRecord = state.match.sets[Number(scope)];
  return setRecord ? setRecord.turns : [];
}

function renderReplayPicker() {
  const sel = $("replaySetSelect");
  const prev = sel.value || "live";
  sel.innerHTML = "";
  const liveOpt = document.createElement("option");
  liveOpt.value = "live";
  liveOpt.textContent = `当前第 ${state.match.currentSet} 局（实时）`;
  sel.appendChild(liveOpt);
  state.match.sets.forEach((s, idx) => {
    const opt = document.createElement("option");
    opt.value = String(idx);
    opt.textContent = `已归档第 ${s.number} 局（${s.scoreHome}:${s.scoreAway}，${s.turns.length} 个回合）`;
    sel.appendChild(opt);
  });
  sel.value = [...sel.options].some((o) => o.value === prev) ? prev : "live";

  const scope = sel.value;
  const timeline = $("turnTimeline");
  timeline.innerHTML = "";
  const turns = scopeTurns(scope);
  turns.forEach((t) => {
    const btn = document.createElement("button");
    btn.className = "small turn-btn";
    btn.textContent = t.no;
    btn.title = `${t.note || ""}｜${t.scoreHome}:${t.scoreAway}`;
    if (state.replay && state.replay.scope === scope && state.replay.turnNo === t.no) {
      btn.classList.add("active");
    }
    btn.addEventListener("click", () => {
      state.replay = { scope, turnNo: t.no };
      renderReplayPicker();
      renderReplaySnapshot();
    });
    timeline.appendChild(btn);
  });
  if (state.replay) renderReplaySnapshot();
  else $("replayBox").innerHTML = "";
}

function renderReplaySnapshot() {
  const box = $("replayBox");
  box.innerHTML = "";
  if (!state.replay) return;
  const turn = scopeTurns(state.replay.scope).find((t) => t.no === state.replay.turnNo);
  if (!turn) return;

  const banner = document.createElement("div");
  banner.className = "snapshot-banner";
  banner.innerHTML =
    `<span>正在查看${state.replay.scope === "live" ? "当前局" : "归档局"}第 <b>${turn.no}</b> 回合队形` +
    `（第 ${turn.set} 局 · 比分 ${turn.scoreHome}:${turn.scoreAway} · ${turn.server === "home" ? "主队" : "客队"}发球）</span>`;
  const back = document.createElement("button");
  back.className = "small";
  back.textContent = "关闭回放";
  back.addEventListener("click", () => {
    state.replay = null;
    renderReplayPicker();
  });
  banner.appendChild(back);
  box.appendChild(banner);

  const note = document.createElement("p");
  note.className = "note-line";
  note.textContent = turn.note || "";
  box.appendChild(note);

  const grid = document.createElement("div");
  grid.className = "grid two";
  const left = document.createElement("div");
  const right = document.createElement("div");
  const warn = document.createElement("div");
  const h1 = document.createElement("h3");
  h1.textContent = "当时轮转序号板";
  const h2 = document.createElement("h3");
  h2.textContent = "当时实际接发站位";
  const h3 = document.createElement("h3");
  h3.textContent = "当时合法性提示";
  left.appendChild(h1);
  const rotBox = document.createElement("div");
  left.appendChild(rotBox);
  right.appendChild(h2);
  const placeBox = document.createElement("div");
  right.appendChild(placeBox);
  warn.appendChild(h3);
  const warnBox = document.createElement("div");
  warn.appendChild(warnBox);
  grid.appendChild(left);
  grid.appendChild(right);
  box.appendChild(grid);
  box.appendChild(warn);

  const view = normalizeView(turn, state.match);
  renderRotationCourt(rotBox, view, { readonly: true });
  renderPlacementCourt(placeBox, view, { readonly: true });
  renderWarnings(warnBox, view);
}

function render() {
  if (!state.match) return;
  $("workspace").hidden = false;
  renderRules();
  renderHeader();
  renderControls();
  renderCourts();
  renderDemoLog();
  renderReplayPicker();
}

async function refreshBoards() {
  try {
    const data = await fetch("/api/boards").then((r) => r.json());
    const sel = $("boardSelect");
    sel.innerHTML = '<option value="">选择已保存的板…</option>';
    for (const id of data.boards || []) {
      const opt = document.createElement("option");
      opt.value = id;
      opt.textContent = id;
      sel.appendChild(opt);
    }
  } catch {
    /* 忽略 */
  }
}

// ---- 事件绑定 ----
$("btnDemo").addEventListener("click", () => mutate(api("/api/demo"), "示例训练过程已载入"));
$("btnNew").addEventListener("click", () =>
  mutate(
    api("/api/new", {
      id: `board-${new Date().toISOString().slice(0, 19).replace(/[:T]/g, "-")}`,
      liberoId: "l",
      rotation: ["p1", "p2", "p3", "p4", "p5", "p6"],
      server: "home",
    }),
    "已新建空白板"
  )
);
$("btnLoad").addEventListener("click", () => {
  const id = $("boardSelect").value;
  if (!id) return toast("请先选择一块已保存的板");
  mutate(api("/api/load", { id }), `已载入 ${id}`);
});
$("btnSave").addEventListener("click", async () => {
  try {
    const data = await api("/api/save");
    applyPayload(data);
    toast(`已保存：${data.id}，逐回合队形可在下方回放`, true);
    refreshBoards();
  } catch (err) {
    toast(err.message);
  }
});
$("btnScoreHome").addEventListener("click", () => mutate(api("/api/score", { winner: "home" })));
$("btnScoreAway").addEventListener("click", () => mutate(api("/api/score", { winner: "away" })));
$("btnUndo").addEventListener("click", () => mutate(api("/api/undo"), "已撤销上一次得分"));
$("btnEndSet").addEventListener("click", () => mutate(api("/api/endset"), "本局已归档，替换资格已清空"));
$("btnLibero").addEventListener("click", () => {
  if (state.selectedPos === null) return toast("请先在轮转序号板点选一个号位");
  mutate(api("/api/libero", { position: state.selectedPos }));
});
$("btnNormalSub").addEventListener("click", () => {
  if (state.selectedPos === null) return toast("请先在轮转序号板点选一个号位");
  const pairKey = $("pairKey").value.trim();
  const benchId = $("benchSelect").value;
  if (!pairKey) return toast("请填写换人组合编号");
  if (!benchId) return toast("没有可用替补");
  mutate(api("/api/sub", { pairKey, benchId, position: state.selectedPos }));
});
$("replaySetSelect").addEventListener("change", () => {
  state.replay = null;
  renderReplayPicker();
});
$("btnReplayLive").addEventListener("click", () => {
  state.replay = null;
  $("replaySetSelect").value = "live";
  renderReplayPicker();
});

// 启动：先拉规则，再尝试打开当前板。
(async function init() {
  try {
    const rs = await fetch("/api/rules").then((r) => r.json());
    state.rules = rs.rules;
    renderRules();
  } catch {
    /* 忽略 */
  }
  try {
    const data = await fetch("/api/state").then((r) => r.json());
    if (data.match) applyPayload(data);
  } catch {
    /* 无当前板时保持空页 */
  }
  refreshBoards();
})();
