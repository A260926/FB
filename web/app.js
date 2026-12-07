import {
  computeCloth,
  cellExplanation,
  cycleThreading,
  setThreading,
  toggleTieup,
  toggleTreadling,
  setTreadling,
  cycleTreadling,
  cycleTarget,
  tieupLockValue,
  treadlingLockValue,
  toggleTieupLock,
  toggleTreadlingLock,
  clothMatchesTarget,
  validateProject,
} from "/model.js";

const $ = (id) => document.getElementById(id);

const state = {
  project: null,
  preview: null, // { proposal, cloth, cost } 仅预览，未 apply
  lockMode: false,
  selected: { pick: 0, warp: 0 },
};

async function api(path, options) {
  const res = await fetch(path, options);
  const body = await res.json().catch(() => ({}));
  if (!res.ok) throw new Error(body.error || `HTTP ${res.status}`);
  return body;
}

function banner(message, kind = "info") {
  const el = $("banner");
  el.textContent = message;
  el.className = `banner ${kind}`;
}

function clearBanner() {
  $("banner").className = "banner hidden";
  $("banner").textContent = "";
}

// 任何本地编辑都以完整项目回传 /api/import，保证浏览器状态与 Go 服务端逐格一致。
async function persist(next) {
  if (state.preview) {
    banner("候选预览中不能编辑：请先“应用候选”或“取消预览”。", "error");
    return;
  }
  const err = validateProject(next);
  if (err) {
    banner(`本地校验未通过：${err}`, "error");
    return;
  }
  try {
    const saved = await api("/api/import", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify(next),
    });
    state.project = saved;
    render();
  } catch (e) {
    banner(`保存失败（本地设计未改变）：${e.message}`, "error");
  }
}

// 重渲染会重建所有格子；记录并恢复焦点，键盘操作才能连续生效。
function captureFocus() {
  const el = document.activeElement;
  if (!el || el.tagName !== "BUTTON" || !el.dataset) return null;
  const grid = el.closest(".grid");
  return { gridId: grid ? grid.id : null, attrs: { ...el.dataset } };
}

function restoreFocus(saved) {
  if (!saved) return;
  const scope = saved.gridId ? document.getElementById(saved.gridId) : document;
  if (!scope) return;
  for (const btn of scope.querySelectorAll("button.cell")) {
    if (Object.entries(saved.attrs).every(([k, v]) => btn.dataset[k] === v)) {
      btn.focus();
      return;
    }
  }
}

function cell(label, { className = "", aria, dataset = {}, onClick, onKey } = {}) {
  const btn = document.createElement("button");
  btn.type = "button";
  btn.className = `cell ${className}`.trim();
  btn.textContent = label;
  if (aria) btn.setAttribute("aria-label", aria);
  for (const [k, v] of Object.entries(dataset)) btn.dataset[k] = v;
  if (onClick) btn.addEventListener("click", onClick);
  btn.addEventListener("contextmenu", (e) => {
    e.preventDefault();
    onClick?.(e, true);
  });
  if (onKey) btn.addEventListener("keydown", onKey);
  return btn;
}

function renderThreading(p) {
  const grid = $("grid-threading");
  grid.innerHTML = "";
  grid.style.setProperty("--shafts", p.shafts);
  for (let w = 0; w < p.threading.length; w++) {
    for (let s = 0; s < p.shafts; s++) {
      const on = p.threading[w] === s;
      grid.appendChild(
        cell(String(s), {
          className: on ? "choice-on" : "",
          aria: `经线 ${w} 综框 ${s}${on ? "（当前）" : ""}`,
          dataset: { warp: w, shaft: s },
          onClick: () => persist(setThreading(p, w, s)),
          onKey: (e) => {
            if (e.key === "ArrowUp" || e.key === "ArrowDown") {
              e.preventDefault();
              persist(cycleThreading(p, w));
            } else if (/^[0-9]$/.test(e.key) && Number(e.key) < p.shafts) {
              persist(setThreading(p, w, Number(e.key)));
            }
          },
        }),
      );
    }
  }
}

function renderTieup(p) {
  const grid = $("grid-tieup");
  grid.innerHTML = "";
  grid.style.setProperty("--shafts", p.shafts);
  for (let t = 0; t < p.treadles; t++) {
    for (let s = 0; s < p.shafts; s++) {
      const bit = p.tieup[t][s];
      const lock = tieupLockValue(p, t, s);
      const locked = lock !== null;
      const handle = (_e, forceLock = false) => {
        if (state.lockMode || forceLock) {
          persist(toggleTieupLock(p, t, s));
        } else if (!locked) {
          persist(toggleTieup(p, t, s));
        } else {
          banner(`tieup[${t}][${s}] 已锁定为 ${lock}，先解除锁定才能修改。`, "error");
        }
      };
      grid.appendChild(
        cell(String(bit), {
          className: `${bit === 1 ? "choice-on" : "weft-up"} ${locked ? "locked" : ""}`,
          aria: `踏板 ${t} 综框 ${s} = ${bit}${locked ? `，已锁定 ${lock}` : ""}`,
          dataset: { treadle: t, shaft: s },
          onClick: handle,
          onKey: (e) => {
            if (e.key === "Enter" || e.key === " ") {
              e.preventDefault();
              handle(e, e.shiftKey);
            } else if (e.key.toLowerCase() === "l") {
              persist(toggleTieupLock(p, t, s));
            }
          },
        }),
      );
    }
  }
}

function renderTreadling(p) {
  const grid = $("grid-treadling");
  grid.innerHTML = "";
  grid.style.setProperty("--treadles", p.treadles);
  for (let i = 0; i < p.treadling.length; i++) {
    const lockedTreadle = treadlingLockValue(p, i);
    for (let t = 0; t < p.treadles; t++) {
      const on = p.treadling[i] === t;
      const locked = lockedTreadle !== null;
      const handle = (_e, forceLock = false) => {
        if (state.lockMode || forceLock) {
          persist(toggleTreadlingLock(p, i));
        } else if (!locked) {
          persist(setTreadling(p, i, t));
        } else {
          banner(`纬次 ${i} 的踏板已锁定为 ${lockedTreadle}，先解除锁定才能修改。`, "error");
        }
      };
      grid.appendChild(
        cell(String(t), {
          className: `${on ? "choice-on" : ""} ${locked ? "locked" : ""}`,
          aria: `纬次 ${i} 踏板 ${t}${on ? "（当前）" : ""}${locked ? "，已锁定" : ""}`,
          dataset: { pick: i, treadle: t },
          onClick: handle,
          onKey: (e) => {
            if (e.key === "Enter" || e.key === " ") {
              e.preventDefault();
              handle(e, e.shiftKey);
            } else if (e.key === "ArrowUp" || e.key === "ArrowDown") {
              e.preventDefault();
              if (!locked) persist(cycleTreadling(p, i));
            } else if (/^[0-9]$/.test(e.key) && Number(e.key) < p.treadles) {
              if (!locked) persist(setTreadling(p, i, Number(e.key)));
            } else if (e.key.toLowerCase() === "l") {
              persist(toggleTreadlingLock(p, i));
            }
          },
        }),
      );
    }
  }
}

function targetClass(v) {
  if (v === null) return "target-null";
  return v === 1 ? "warp-up" : "weft-up";
}

function renderTarget(p) {
  const grid = $("grid-target");
  grid.innerHTML = "";
  grid.style.setProperty("--warps", p.threading.length);
  for (let i = 0; i < p.target.length; i++) {
    for (let w = 0; w < p.target[i].length; w++) {
      const v = p.target[i][w];
      grid.appendChild(
        cell(v === null ? "·" : String(v), {
          className: targetClass(v),
          aria: `目标 纬次 ${i} 经线 ${w} = ${v === null ? "不约束" : v === 1 ? "经在上" : "纬在上"}`,
          dataset: { pick: i, warp: w },
          onClick: () => persist(cycleTarget(p, i, w)),
        }),
      );
    }
  }
}

function renderCloth(p, cloth, selectedCloth) {
  const grid = $("grid-cloth");
  grid.innerHTML = "";
  grid.style.setProperty("--warps", p.threading.length);
  for (let i = 0; i < cloth.length; i++) {
    for (let w = 0; w < cloth[i].length; w++) {
      const bit = cloth[i][w];
      const sel = state.selected.pick === i && state.selected.warp === w;
      grid.appendChild(
        cell(String(bit), {
          className: `${bit === 1 ? "warp-up" : "weft-up"} ${sel ? "selected" : ""}`,
          aria: `成布 纬次 ${i} 经线 ${w} = ${bit === 1 ? "经在上" : "纬在上"}`,
          dataset: { pick: i, warp: w },
          onClick: () => {
            state.selected = { pick: i, warp: w };
            render();
          },
          onKey: (e) => {
            const moves = {
              ArrowUp: [-1, 0], ArrowDown: [1, 0],
              ArrowLeft: [0, -1], ArrowRight: [0, 1],
            };
            const m = moves[e.key];
            if (!m) return;
            e.preventDefault();
            state.selected = {
              pick: Math.min(Math.max(state.selected.pick + m[0], 0), cloth.length - 1),
              warp: Math.min(Math.max(state.selected.warp + m[1], 0), cloth[i].length - 1),
            };
            render();
          },
        }),
      );
    }
  }
  const ex = cellExplanation(p, state.selected.pick, state.selected.warp);
  const mismatch = p.target[ex.pick][ex.warp] !== null && p.target[ex.pick][ex.warp] !== ex.bit;
  $("explanation").textContent =
    ex.text + (mismatch ? "　⚠ 与目标层要求不一致。" : "") +
    (selectedCloth ? "　（当前为候选预览，尚未应用）" : "");
}

function renderLegend(p, cloth) {
  const ok = clothMatchesTarget(cloth, p.target);
  $("legend").innerHTML =
    `<span class="lg-warp">1 经线在上</span>` +
    `<span class="lg-weft">0 纬线在上</span>` +
    `<span class="lg-null">目标 null：不约束</span>` +
    `<span>${ok ? "✓ 实际成布满足全部目标约束" : "⚠ 存在未满足的目标格，可请求最小改动候选"}</span>`;
}

function render() {
  const focus = captureFocus();
  const p = state.project;
  if (!p) return;
  document.body.classList.toggle("previewing", !!state.preview);

  // 预览期展示候选的 tieup/treadling 与服务端计算的成布，但不写回当前设计。
  const view = state.preview
    ? { ...p, tieup: state.preview.proposal.tieup, treadling: state.preview.proposal.treadling }
    : p;
  const cloth = state.preview ? state.preview.cloth : computeCloth(p);

  renderThreading(view);
  renderTieup(view);
  renderTreadling(view);
  renderTarget(p);
  renderCloth(view, cloth, !!state.preview);
  renderLegend(p, cloth);

  $("btn-apply").disabled = !state.preview;
  $("btn-cancel").disabled = !state.preview;
  $("btn-solve").disabled = !!state.preview;
  restoreFocus(focus);
}

async function requestSolve() {
  clearBanner();
  try {
    const sol = await api("/api/solve", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ target: state.project.target, locks: state.project.locks }),
    });
    if (!sol.feasible) {
      banner(
        `不可实现：${sol.reason}\n受影响纬次 contradictionRows：[${sol.contradictionRows.join(", ")}]\n` +
        `不会返回近似候选，请调整目标或锁定。`,
        "error",
      );
      return;
    }
    state.preview = { proposal: sol.proposal, cloth: sol.cloth, cost: sol.cost };
    banner(
      `候选仅为预览：最小代价 cost=${sol.cost}（踏盘改位 + 换踏板纬次数）。\n` +
      `“应用候选”才会写回当前设计；“取消预览”保留原设计。`,
    );
    render();
  } catch (err) {
    banner(`求解请求被拒绝：${err.message}`, "error");
  }
}

async function applyPreview() {
  if (!state.preview) return;
  try {
    const saved = await api("/api/apply", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify(state.preview.proposal),
    });
    state.project = saved;
    state.preview = null;
    banner("候选已应用，当前设计已更新。");
    render();
  } catch (err) {
    banner(`应用失败：${err.message}`, "error");
  }
}

function cancelPreview() {
  state.preview = null;
  banner("已取消预览，原设计保持不变。");
  render();
}

async function exportProject() {
  const res = await fetch("/api/export");
  if (!res.ok) {
    banner(`导出失败：HTTP ${res.status}`, "error");
    return;
  }
  const blob = await res.blob();
  const url = URL.createObjectURL(blob);
  const a = document.createElement("a");
  a.href = url;
  a.download = "loom-project.json";
  a.click();
  URL.revokeObjectURL(url);
}

function importProject(file) {
  const reader = new FileReader();
  reader.onload = async () => {
    try {
      const parsed = JSON.parse(reader.result);
      const saved = await api("/api/import", {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify(parsed),
      });
      state.project = saved;
      state.preview = null;
      state.selected = { pick: 0, warp: 0 };
      banner("已导入并校验，设计、目标与锁定全部保留。");
      render();
    } catch (err) {
      banner(`导入失败：${err.message}`, "error");
    }
  };
  reader.readAsText(file);
}

function bind() {
  $("btn-solve").addEventListener("click", requestSolve);
  $("btn-apply").addEventListener("click", applyPreview);
  $("btn-cancel").addEventListener("click", cancelPreview);
  $("btn-lock-mode").addEventListener("click", () => {
    state.lockMode = !state.lockMode;
    const btn = $("btn-lock-mode");
    btn.setAttribute("aria-pressed", String(state.lockMode));
    btn.textContent = `锁定模式：${state.lockMode ? "开" : "关"}`;
  });
  $("btn-export").addEventListener("click", exportProject);
  $("btn-import").addEventListener("click", () => $("file-import").click());
  $("file-import").addEventListener("change", (e) => {
    if (e.target.files[0]) importProject(e.target.files[0]);
    e.target.value = "";
  });
}

bind();
state.project = await api("/api/project");
render();
