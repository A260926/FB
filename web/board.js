// board.js：编辑页与只读场地图共用的渲染逻辑。
// 不依赖任何框架；拖拽只作用于“接发站位层”，轮换位永远不可拖动。

export const POS_COUNT = 6;
export const FRONT = [2, 3, 4]; // 3/4/5 号位（索引）
export const BACK = [5, 0, 1];  // 6/1/2 号位（展示顺序）
export const COURT_ROWS = [FRONT, BACK];

export function positionLabel(pos) {
  return `${pos + 1}号位`;
}

export function isFront(pos) {
  return pos >= 2 && pos <= 4;
}

export function playerMap(match) {
  const map = new Map();
  for (const p of match.players || []) map.set(p.id, p);
  return map;
}

export function playerName(match, id) {
  const p = (match.players || []).find((x) => x.id === id);
  return p ? p.name : id;
}

// 与服务端 engine.Occupant 同构：取该轮转位置上实际站着的人（含替换）。
export function occupant(view, pos) {
  for (let i = view.subs.length - 1; i >= 0; i--) {
    if (view.subs[i].position === pos) return view.subs[i].benchId;
  }
  return view.rotation[pos];
}

export function subAt(view, pos) {
  return view.subs.find((s) => s.position === pos) || null;
}

export function activeLibero(view) {
  return view.subs.find((s) => s.kind === "libero") || null;
}

// 把 Match 或回放 Turn 统一成渲染所需结构。
// Match 自带 players 名册；Turn 快照没有 players，需要第二个参数提供名册。
export function normalizeView(source, match) {
  if (source.players) {
    // Match 实时状态
    return {
      rotation: source.rotation,
      subs: source.subs || [],
      placement: source.placement || {},
      warnings: source.warnings || [],
      players: source.players,
      liberoId: source.liberoId,
      set: source.currentSet,
      turnNo: source.turns && source.turns.length ? source.turns[source.turns.length - 1].no : 0,
      note: source.note,
      server: source.server,
      scoreHome: source.scoreHome,
      scoreAway: source.scoreAway,
    };
  }
  // Turn 回合快照
  return {
    rotation: source.rotation,
    subs: source.subs || [],
    placement: source.placement || {},
    warnings: source.warnings || [],
    players: (match && match.players) || [],
    liberoId: match && match.liberoId,
    set: source.set,
    turnNo: source.no,
    note: source.note,
    server: source.server,
    scoreHome: source.scoreHome,
    scoreAway: source.scoreAway,
  };
}

function el(tag, className, text) {
  const node = document.createElement(tag);
  if (className) node.className = className;
  if (text !== undefined) node.textContent = text;
  return node;
}

function chip(match, playerId, extraClass) {
  const p = (match.players || []).find((x) => x.id === playerId);
  const node = el("div", `chip ${extraClass || ""}`);
  const name = el("span", null, p ? p.name : playerId);
  node.appendChild(name);
  if (p && p.libero) {
    const b = el("span", "mini-badge libero", "自由人");
    node.appendChild(b);
  }
  return node;
}

// 轮换位球场：六个号位固定不动，展示轮转序号与当前实际占用人。
// options: { selectable, selectedPos, onSelect(pos), readonly }
export function renderRotationCourt(container, view, options = {}) {
  container.innerHTML = "";
  const court = el("div", "court");
  COURT_ROWS.forEach((row, rowIdx) => {
    const rowNode = el("div", "court-row");
    row.forEach((pos) => {
      const cell = el("div", `cell ${isFront(pos) ? "front" : "back"}`);
      cell.dataset.pos = String(pos);
      cell.appendChild(el("span", "pos-badge", positionLabel(pos)));
      cell.appendChild(el("span", "pos-name", positionLabel(pos)));

      const who = occupant(view, pos);
      const sub = subAt(view, pos);
      const p = (view.players || []).find((x) => x.id === who);
      const c = chip(view, who, p && p.libero ? "libero" : sub ? "sub" : "");
      if (!options.readonly) c.draggable = false; // 轮换位严禁拖动
      cell.appendChild(c);

      if (sub && sub.kind === "libero") {
        cell.appendChild(el("div", "muted", `替 ${playerName(view, sub.courtId)}（身份保留）`));
      } else if (sub && sub.kind === "normal") {
        cell.appendChild(el("div", "muted", `替 ${playerName(view, sub.courtId)} · 组合 ${sub.pairKey}`));
      }
      if (pos === 0) {
        const srv = el("span", "mini-badge serve", "发球位");
        cell.appendChild(srv);
      }
      if (options.selectable) {
        cell.style.cursor = "pointer";
        if (options.selectedPos === pos) cell.classList.add("selected");
        cell.addEventListener("click", () => options.onSelect && options.onSelect(pos));
      }
      rowNode.appendChild(cell);
    });
    court.appendChild(rowNode);
    if (rowIdx === 0) {
      const net = el("div", "net");
      net.appendChild(el("span", null, "球网"));
      court.appendChild(net);
    }
  });
  container.appendChild(court);
}

// 接发站位球场：六个实际站位槽，可拖拽互换；轮转序号只作小标签提示。
// options: { onDrop(fromSlot,toSlot), readonly }
export function renderPlacementCourt(container, view, options = {}) {
  container.innerHTML = "";
  const court = el("div", "court");
  COURT_ROWS.forEach((row, rowIdx) => {
    const rowNode = el("div", "court-row");
    row.forEach((pos) => {
      const slot = `s${pos}`;
      const cell = el("div", `cell ${isFront(pos) ? "front" : "back"}`);
      cell.dataset.slot = slot;
      cell.appendChild(el("span", "pos-badge", `对应${positionLabel(pos)}`));
      cell.appendChild(el("span", "pos-name", `实际站位 ${pos + 1}`));

      const who = view.placement[slot];
      if (who) {
        const p = (view.players || []).find((x) => x.id === who);
        const c = chip(view, who, p && p.libero ? "libero" : "");
        if (!options.readonly) {
          c.draggable = true;
          c.addEventListener("dragstart", (ev) => {
            ev.dataTransfer.setData("text/plain", slot);
            ev.dataTransfer.effectAllowed = "move";
            c.classList.add("dragging");
          });
          c.addEventListener("dragend", () => c.classList.remove("dragging"));
        }
        cell.appendChild(c);
      }
      if (!options.readonly) {
        cell.addEventListener("dragover", (ev) => {
          ev.preventDefault();
          cell.classList.add("dragover");
        });
        cell.addEventListener("dragleave", () => cell.classList.remove("dragover"));
        cell.addEventListener("drop", (ev) => {
          ev.preventDefault();
          cell.classList.remove("dragover");
          const from = ev.dataTransfer.getData("text/plain");
          if (from && from !== slot && options.onDrop) options.onDrop(from, slot);
        });
        cell.appendChild(el("div", "drop-hint", "拖动调整实际站位（不改轮转序号）"));
      }
      rowNode.appendChild(cell);
    });
    court.appendChild(rowNode);
    if (rowIdx === 0) {
      const net = el("div", "net");
      net.appendChild(el("span", null, "球网"));
      court.appendChild(net);
    }
  });
  container.appendChild(court);
}

// 合法性提示：硬警告（自由人在前排/发球位）红色，前瞻提示橙色，换人信息蓝色。
export function renderWarnings(container, view) {
  container.innerHTML = "";
  const wrap = el("div", "warnings");
  const hard = [];
  const soft = [];
  const info = [];
  for (const w of view.warnings || []) {
    if (w.startsWith("⚠")) hard.push(w);
    else if (w.startsWith("提示")) soft.push(w);
    else info.push(w);
  }
  for (const w of hard) wrap.appendChild(el("div", "warning warn-hard", w));
  for (const w of soft) wrap.appendChild(el("div", "warning warn-soft", w));
  for (const w of info) wrap.appendChild(el("div", "warning warn-info", w));
  if (!hard.length && !soft.length && !info.length) {
    wrap.appendChild(el("div", "all-clear", "当前没有合法性提示。"));
  }
  container.appendChild(wrap);
}

export function renderPairings(container, match) {
  container.innerHTML = "";
  const wrap = el("div", "pair-list");
  if (!match.pairings || !match.pairings.length) {
    wrap.appendChild(el("div", "muted", "本局尚未登记普通换人组合。"));
  } else {
    for (const p of match.pairings) {
      wrap.appendChild(
        el("div", "pair-item", `组合 ${p.key}：${playerName(match, p.benchId)} ↔ ${playerName(match, p.courtId)}（本局锁定原搭档）`)
      );
    }
  }
  container.appendChild(wrap);
}
