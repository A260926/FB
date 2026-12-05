// SVG 渲染层：把 layout.mjs 的几何描述画成 SVG 节点。
// 只负责绘制与 data-* 动作标记；交互状态与事件由 app.mjs 处理。
import { BOARD, stripGeometry } from './layout.mjs';

export const SVG_NS = 'http://www.w3.org/2000/svg';

export function svgEl(tag, attrs = {}, children = []) {
  const node = document.createElementNS(SVG_NS, tag);
  for (const [k, v] of Object.entries(attrs)) {
    if (v === null || v === undefined) continue;
    node.setAttribute(k, String(v));
  }
  for (const child of [].concat(children)) {
    if (child == null) continue;
    node.appendChild(typeof child === 'string' ? document.createTextNode(child) : child);
  }
  return node;
}

function textNode(content, attrs = {}) {
  return svgEl('text', { 'text-anchor': 'middle', ...attrs }, [content]);
}

// 主扫描板。model 来自 computeBoardLayout。
export function renderBoard(svg, model, ui = {}) {
  svg.replaceChildren();
  svg.setAttribute('width', model.width);
  svg.setAttribute('height', model.height);
  svg.setAttribute('viewBox', `0 0 ${model.width} ${model.height}`);
  svg.classList.add('scan-board');

  const { selectedSlotIndex = null, selectedUid = null } = ui;

  // 1) 来源连接线（词片 -> 音节列；省并列两条不同颜色汇合）
  const connectors = svgEl('g', { class: 'connectors' });
  for (const c of model.connectors) {
    connectors.appendChild(svgEl('path', {
      d: c.d,
      fill: 'none',
      stroke: c.color,
      'stroke-width': 1.6,
      'stroke-opacity': 0.55,
      'stroke-linecap': 'round'
    }));
  }
  svg.appendChild(connectors);

  // 2) 音步括号与标签
  const feet = svgEl('g', { class: 'feet' });
  for (const f of model.feet) {
    feet.appendChild(svgEl('path', {
      d: `M ${f.x1} ${f.y - 6} V ${f.y} H ${f.x2} V ${f.y - 6}`,
      fill: 'none',
      stroke: '#9aa3b2',
      'stroke-width': 1.5,
      'stroke-linecap': 'round'
    }));
    feet.appendChild(textNode(f.label, { x: f.center, y: f.y + 17, class: 'foot-label' }));
  }
  svg.appendChild(feet);

  // 3) 模板层 + 偏离虚线
  const meterLayer = svgEl('g', { class: 'meter-layer' });
  for (const col of model.columns) {
    const { cx, expected, matched } = col;
    const color = matched ? '#389e0d' : '#cf1322';
    if (!matched) {
      meterLayer.appendChild(svgEl('line', {
        x1: cx, y1: BOARD.stressY + 15, x2: cx, y2: BOARD.meterY - 10,
        stroke: '#cf1322', 'stroke-width': 1.4, 'stroke-dasharray': '3 3', 'stroke-opacity': 0.7
      }));
    }
    if (expected === 1) {
      meterLayer.appendChild(svgEl('rect', {
        x: cx - 9, y: BOARD.meterY - 4.5, width: 18, height: 9, rx: 4.5,
        fill: matched ? '#52c41a' : '#cf1322'
      }));
    } else {
      meterLayer.appendChild(svgEl('circle', {
        cx, cy: BOARD.meterY, r: 6,
        fill: matched ? '#f6ffed' : '#fff1f0',
        stroke: color, 'stroke-width': 2
      }));
    }
    meterLayer.appendChild(textNode(expected === 1 ? '强' : '弱', {
      x: cx + 15, y: BOARD.meterY + 4, class: 'meter-char',
      fill: color
    }));
  }
  svg.appendChild(meterLayer);

  // 4) 重音层（音节文字 + 实际重音标记 + 偏离环），整列可点选
  const stressLayer = svgEl('g', { class: 'stress-layer' });
  for (const col of model.columns) {
    const g = svgEl('g', { class: 'slot-col', 'data-act': 'select-slot', 'data-index': col.index });
    const isSel = selectedSlotIndex === col.index;
    const hasMismatch = !col.matched;

    g.appendChild(textNode(col.slot.text, {
      x: col.cx, y: BOARD.slotTextY,
      class: `syllable-text${col.slot.kind === 'merged' ? ' is-merged' : ''}`
    }));

    if (hasMismatch) {
      g.appendChild(svgEl('circle', {
        cx: col.cx, cy: BOARD.stressY, r: 15,
        fill: 'none', stroke: '#cf1322', 'stroke-width': 2.2,
        class: 'mismatch-ring'
      }));
    }
    if (isSel) {
      g.appendChild(svgEl('circle', {
        cx: col.cx, cy: BOARD.stressY, r: 18,
        fill: 'none', stroke: '#fa8c16', 'stroke-width': 2.6
      }));
    }
    if (col.actual === 1) {
      g.appendChild(svgEl('circle', { cx: col.cx, cy: BOARD.stressY, r: 10, fill: '#2f54eb' }));
      g.appendChild(svgEl('circle', { cx: col.cx, cy: BOARD.stressY, r: 3.4, fill: '#ffffff' }));
    } else {
      g.appendChild(svgEl('circle', {
        cx: col.cx, cy: BOARD.stressY, r: 8,
        fill: '#ffffff', stroke: '#5b6172', 'stroke-width': 2.2
      }));
    }
    const tip = svgEl('title', {}, [
      `位置 ${col.index + 1}：${col.slot.text}（${col.actual === 1 ? '强' : '弱'}）｜模板 ${col.expected === 1 ? '强' : '弱'}${col.matched ? '｜匹配' : '｜偏离'}`
    ]);
    g.appendChild(tip);
    stressLayer.appendChild(g);
  }
  svg.appendChild(stressLayer);

  // 5) 来源映射标签（省并列两行、两种颜色，分别指回两个原词）
  const sourceLayer = svgEl('g', { class: 'source-layer' });
  for (const col of model.columns) {
    col.slot.sources.forEach((src, k) => {
      const color = model.colorByUid.get(src.uid) ?? '#5b6172';
      const label = `${src.wordText}·${src.syllableText}`;
      const t = textNode(label, {
        x: col.cx,
        y: BOARD.sourceY0 + k * BOARD.sourceRowH,
        class: 'source-tag',
        fill: color
      });
      t.appendChild(svgEl('title', {}, [
        `来源：${src.wordText}（${src.wordId}）读法「${src.readingLabel}」第 ${src.syllableIndex + 1} 音节 ${src.syllableText}`
      ]));
      sourceLayer.appendChild(t);
    });
  }
  svg.appendChild(sourceLayer);

  // 6) 词片层
  const chipLayer = svgEl('g', { class: 'chip-layer' });
  for (const chip of model.chips) {
    if (chip.kind === 'pause') {
      const g = svgEl('g', {
        class: `chip chip-pause${selectedUid === chip.uid ? ' is-selected' : ''}`,
        'data-uid': chip.uid
      });
      g.appendChild(svgEl('rect', {
        x: chip.x, y: chip.y, width: chip.w, height: chip.h, rx: 12,
        fill: '#f2f3f7', stroke: selectedUid === chip.uid ? '#fa8c16' : '#c9cedb', 'stroke-width': 1.6
      }));
      g.appendChild(textNode(chip.pauseType === 'breath' ? '︱' : '‖', {
        x: chip.cx, y: chip.y + 32, class: 'pause-symbol'
      }));
      const del = svgEl('g', {
        class: 'chip-btn', 'data-act': 'remove-item', 'data-uid': chip.uid, 'data-no-drag': '1'
      });
      del.appendChild(svgEl('circle', { cx: chip.x + chip.w - 3, cy: chip.y + 5, r: 9, fill: '#ffffff', stroke: '#cf1322', 'stroke-width': 1.5 }));
      del.appendChild(textNode('×', { x: chip.x + chip.w - 3, y: chip.y + 9.5, class: 'chip-btn-x' }));
      g.appendChild(del);
      g.appendChild(svgEl('title', {}, ['停顿片：点击查看类型与移除']));
      chipLayer.appendChild(g);
      continue;
    }

    const g = svgEl('g', {
      class: `chip chip-word${chip.locked ? ' is-locked' : ''}${selectedUid === chip.uid ? ' is-selected' : ''}`,
      'data-uid': chip.uid
    });
    if (selectedUid === chip.uid) {
      g.appendChild(svgEl('rect', {
        x: chip.x - 3, y: chip.y - 3, width: chip.w + 6, height: chip.h + 6, rx: 15,
        fill: 'none', stroke: '#fa8c16', 'stroke-width': 2
      }));
    }
    g.appendChild(svgEl('rect', {
      x: chip.x, y: chip.y, width: chip.w, height: chip.h, rx: 12,
      fill: '#ffffff',
      stroke: chip.locked ? '#2f54eb' : '#d4d8e3',
      'stroke-width': chip.locked ? 2.2 : 1.6
    }));
    g.appendChild(svgEl('rect', {
      x: chip.x + 7, y: chip.y + 10, width: 4, height: chip.h - 20, rx: 2,
      fill: model.colorByUid.get(chip.uid) ?? '#2f54eb'
    }));
    g.appendChild(textNode(chip.text, {
      x: chip.cx + 5, y: chip.y + 22, class: 'chip-word-text'
    }));

    // 检视候选中该词片所用读法的重音小点
    const stresses = chip.stresses ?? [];
    const pitch = 12;
    const startX = chip.cx + 5 - ((stresses.length - 1) * pitch) / 2;
    stresses.forEach((s, i) => {
      g.appendChild(svgEl('circle', {
        cx: startX + i * pitch, cy: chip.y + 37, r: 3.4,
        fill: s === 1 ? '#2f54eb' : '#ffffff',
        stroke: s === 1 ? '#2f54eb' : '#9aa3b2',
        'stroke-width': 1.4
      }));
    });

    if (chip.locked) {
      g.appendChild(svgEl('circle', { cx: chip.x + chip.w - 11, cy: chip.y + 11, r: 9, fill: '#2f54eb' }));
      g.appendChild(textNode('锁', { x: chip.x + chip.w - 11, y: chip.y + 14.5, class: 'lock-badge-text' }));
    }
    g.appendChild(svgEl('title', {}, [
      `${chip.text}${chip.gloss ? `（${chip.gloss}）` : ''}｜拖动可调整词序；点击查看/锁定读法${chip.lockReadingId ? `｜已锁定 ${chip.lockReadingId}` : ''}`
    ]));
    chipLayer.appendChild(g);
  }
  svg.appendChild(chipLayer);

  // 7) 间隙“+ 插入停顿”按钮
  const gapLayer = svgEl('g', { class: 'gap-layer' });
  for (const gap of model.gaps) {
    const g = svgEl('g', { class: 'gap-btn', 'data-act': 'insert-pause', 'data-index': gap.index });
    g.appendChild(svgEl('circle', { cx: gap.x, cy: gap.y, r: 10, fill: '#ffffff', stroke: '#2f54eb', 'stroke-width': 1.6 }));
    g.appendChild(textNode('+', { x: gap.x, y: gap.y + 5.5, class: 'gap-plus' }));
    g.appendChild(svgEl('title', {}, ['在这两个词片之间插入停顿']));
    gapLayer.appendChild(g);
  }
  svg.appendChild(gapLayer);

  // 8) 省音边界控件
  const pillLayer = svgEl('g', { class: 'pill-layer' });
  for (const p of model.boundaryPills) {
    if (!p.eligible && !p.elided) continue;
    const g = svgEl('g', {
      class: `boundary-pill${p.elided ? ' is-elided' : ''}`,
      'data-act': 'toggle-elision', 'data-key': p.key
    });
    g.appendChild(svgEl('rect', {
      x: p.gx - p.w / 2, y: p.y - p.h / 2, width: p.w, height: p.h, rx: p.h / 2,
      fill: p.elided ? '#f0fff4' : '#eef3ff',
      stroke: p.elided ? '#389e0d' : '#2f54eb', 'stroke-width': 1.5
    }));
    g.appendChild(textNode(p.elided ? '省并中 · 撤销' : '允许省音', {
      x: p.gx, y: p.y + 4.2,
      class: 'pill-text',
      fill: p.elided ? '#237804' : '#1d39c4'
    }));
    g.appendChild(svgEl('title', {}, [
      p.elided
        ? `已按规则省并该边界；点击撤销省音并重新计算边界${p.ruleName ? `（${p.ruleName}）` : ''}`
        : `该边界元音对符合教师规则${p.matchRuleIds.length ? `：${p.matchRuleIds.join('、')}` : ''}；点击应用省音`
    ]));
    pillLayer.appendChild(g);
  }
  svg.appendChild(pillLayer);

  // 拖拽指示层（app 直接操作其中的线）
  svg.appendChild(svgEl('g', { id: 'drag-layer' }));

  if (model.empty) {
    svg.appendChild(textNode('输入诗行，或从右侧「课堂材料」载入一组练习', {
      x: model.width / 2, y: 180, class: 'empty-hint'
    }));
  }
}

// 候选比较卡片里的迷你 SVG 对照条。
export function renderMiniStrip(candidate) {
  const svg = svgEl('svg', {
    class: 'mini-strip',
    width: stripGeometry(candidate).width,
    height: 46,
    viewBox: `0 0 ${stripGeometry(candidate).width} 46`,
    role: 'img',
    'aria-label': `候选重音对照，偏离 ${candidate.score} 处`
  });
  const geo = stripGeometry(candidate);
  for (const col of geo.cols) {
    if (col.mismatch) {
      svg.appendChild(svgEl('rect', {
        x: col.cx - 11, y: 2, width: 22, height: 42, rx: 6,
        fill: '#fff1f0'
      }));
    }
    // 模板行（下）
    if (col.expected === 1) {
      svg.appendChild(svgEl('rect', {
        x: col.cx - 5.5, y: 30.5, width: 11, height: 5, rx: 2.5,
        fill: col.mismatch ? '#cf1322' : '#8a919f'
      }));
    } else {
      svg.appendChild(svgEl('circle', {
        cx: col.cx, cy: 33, r: 4, fill: '#ffffff',
        stroke: col.mismatch ? '#cf1322' : '#8a919f', 'stroke-width': 1.5
      }));
    }
    // 实际行（上）
    if (col.actual === 1) {
      svg.appendChild(svgEl('circle', { cx: col.cx, cy: 13, r: 5, fill: '#2f54eb' }));
    } else {
      svg.appendChild(svgEl('circle', { cx: col.cx, cy: 13, r: 4, fill: '#ffffff', stroke: '#5b6172', 'stroke-width': 1.5 }));
    }
    if (col.mismatch) {
      svg.appendChild(svgEl('circle', { cx: col.cx, cy: 13, r: 7.5, fill: 'none', stroke: '#cf1322', 'stroke-width': 1.4 }));
    }
  }
  svg.appendChild(svgEl('title', {}, [
    `实际：[${candidate.stresses.join(',')}] 模板：[${candidate.target.join(',')}] 偏离 ${candidate.score}`
  ]));
  return svg;
}
