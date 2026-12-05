// view.js：只读场地图。只能选择已保存的板并按回合回放，
// 不渲染任何编辑控件，拖拽也处于禁用状态。
import {
  normalizeView,
  renderRotationCourt,
  renderPlacementCourt,
  renderWarnings,
  playerName,
} from "./board.js";

const $ = (id) => document.getElementById(id);

const state = { match: null, scope: "live", turnNo: null };

async function getJSON(path) {
  const res = await fetch(path);
  const data = await res.json().catch(() => ({}));
  if (!res.ok) throw new Error(data.error || `请求失败（${res.status}）`);
  return data;
}

function openMatch(match) {
  state.match = match;
  state.scope = "live";
  const turns = match.turns || [];
  state.turnNo = turns.length ? turns[turns.length - 1].no : 0;
  $("viewer").hidden = false;
  $("boardMeta").textContent =
    `板 ${match.id} · 第 ${match.currentSet} 局 · 已归档 ${match.sets.length} 局`;
  renderSetPicker();
  renderTimeline();
  renderSnapshot();
}

function scopeTurns() {
  if (state.scope === "live") return state.match.turns || [];
  const setRecord = state.match.sets[Number(state.scope)];
  return setRecord ? setRecord.turns : [];
}

function renderSetPicker() {
  const sel = $("replaySetSelect");
  sel.innerHTML = "";
  const live = document.createElement("option");
  live.value = "live";
  live.textContent = `当前第 ${state.match.currentSet} 局`;
  sel.appendChild(live);
  state.match.sets.forEach((s, idx) => {
    const opt = document.createElement("option");
    opt.value = String(idx);
    opt.textContent = `已归档第 ${s.number} 局（${s.scoreHome}:${s.scoreAway}）`;
    sel.appendChild(opt);
  });
  sel.value = state.scope;
  // onchange 赋值而非 addEventListener，避免重复打开板时叠加监听。
  sel.onchange = () => {
    state.scope = sel.value;
    const turns = scopeTurns();
    state.turnNo = turns.length ? turns[turns.length - 1].no : 0;
    renderTimeline();
    renderSnapshot();
  };
}

function renderTimeline() {
  const timeline = $("turnTimeline");
  timeline.innerHTML = "";
  scopeTurns().forEach((t) => {
    const btn = document.createElement("button");
    btn.className = `small turn-btn ${t.no === state.turnNo ? "active" : ""}`;
    btn.textContent = t.no;
    btn.title = `${t.note || ""}｜${t.scoreHome}:${t.scoreAway}`;
    btn.addEventListener("click", () => {
      state.turnNo = t.no;
      renderTimeline();
      renderSnapshot();
    });
    timeline.appendChild(btn);
  });
}

function renderSnapshot() {
  const turn = scopeTurns().find((t) => t.no === state.turnNo);
  if (!turn) return;
  $("scoreHome").textContent = turn.scoreHome;
  $("scoreAway").textContent = turn.scoreAway;
  $("scoreMeta").textContent =
    `第 ${turn.set} 局 · 第 ${turn.no} 回合 · ${turn.server === "home" ? "主队" : "客队"}发球`;
  $("noteLine").textContent = turn.note || "";

  const view = normalizeView(turn, state.match);
  renderRotationCourt($("rotationCourt"), view, { readonly: true });
  renderPlacementCourt($("placementCourt"), view, { readonly: true });
  renderWarnings($("warningsBox"), view);

  const subsBox = $("subsBox");
  subsBox.innerHTML = "";
  if (!turn.subs.length) {
    const p = document.createElement("div");
    p.className = "muted";
    p.textContent = "该回合没有生效中的替换。";
    subsBox.appendChild(p);
  }
  for (const s of turn.subs) {
    const div = document.createElement("div");
    div.className = "pair-item";
    div.textContent =
      s.kind === "libero"
        ? `自由人 ${playerName(state.match, s.benchId)} 替换 ${playerName(state.match, s.courtId)}（身份保留，随轮转移动）`
        : `普通换人组合 ${s.pairKey}：${playerName(state.match, s.benchId)} 顶替 ${playerName(state.match, s.courtId)}`;
    subsBox.appendChild(div);
  }
}

async function init() {
  try {
    const rs = await getJSON("/api/rules");
    const ol = $("rulesList");
    for (const r of rs.rules) {
      const li = document.createElement("li");
      li.textContent = r;
      ol.appendChild(li);
    }
  } catch {
    /* 规则拉取失败不阻断页面 */
  }

  const sel = $("boardSelect");
  try {
    const data = await getJSON("/api/boards");
    sel.innerHTML = "";
    if (!(data.boards || []).length) {
      const opt = document.createElement("option");
      opt.value = "";
      opt.textContent = "暂无已保存的板，请先在编辑页保存";
      sel.appendChild(opt);
    }
    for (const id of data.boards || []) {
      const opt = document.createElement("option");
      opt.value = id;
      opt.textContent = id;
      sel.appendChild(opt);
    }
  } catch {
    /* 忽略 */
  }

  $("btnOpen").addEventListener("click", async () => {
    const id = sel.value;
    if (!id) return;
    try {
      const data = await getJSON(`/api/board?id=${encodeURIComponent(id)}`);
      openMatch(data.match);
    } catch (err) {
      $("boardMeta").textContent = err.message;
    }
  });
  $("btnLive").addEventListener("click", async () => {
    try {
      const data = await getJSON("/api/state");
      if (!data.match) {
        $("boardMeta").textContent = "编辑页当前没有打开的板";
        return;
      }
      openMatch(data.match);
    } catch (err) {
      $("boardMeta").textContent = err.message;
    }
  });
}

init();
