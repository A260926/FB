/* 口腔动作教学板 — SVG 渲染
 * 纯函数：输入姿态与状态，输出 SVG 字符串；内部不保存任何状态。
 *
 * 侧剖视图的所有解剖轮廓均由 model.js 的解剖坐标推导，
 * "画出来的硬腭/牙齿/舌位"与约束检测使用同一套几何。
 */

import {
  CONTROL_IDS,
  CONTROL_META,
  PALATE,
  tongueCeiling,
  projectPoint,
  orientationLabels,
} from './model.js';

export const VIEW_W = 1000;
export const VIEW_H = 660;

/* 侧剖可视区域：解剖坐标 x∈[0,1] → 屏幕。 */
export const SIDE_LAYOUT = { left: 120, top: 96, width: 760, height: 470 };

/* 正面视图：口腔椭圆的内接区域。 */
export const FRONT_LAYOUT = { left: 285, top: 168, width: 430, height: 350 };

const fmt = (n) => (Math.round(n * 100) / 100).toFixed(2);

function escapeXml(s) {
  return String(s)
    .replace(/&/g, '&amp;')
    .replace(/</g, '&lt;')
    .replace(/>/g, '&gt;')
    .replace(/"/g, '&quot;')
    .replace(/'/g, '&#39;');
}

export function toSide(point) {
  return [
    SIDE_LAYOUT.left + point[0] * SIDE_LAYOUT.width,
    SIDE_LAYOUT.top + point[1] * SIDE_LAYOUT.height,
  ];
}

export function toFront(point, mirror) {
  const display = projectPoint(point, 'frontal', mirror);
  return [
    FRONT_LAYOUT.left + display[0] * FRONT_LAYOUT.width,
    FRONT_LAYOUT.top + display[1] * FRONT_LAYOUT.height,
  ];
}

export function fromSideSvg(x, y) {
  return [
    (x - SIDE_LAYOUT.left) / SIDE_LAYOUT.width,
    (y - SIDE_LAYOUT.top) / SIDE_LAYOUT.height,
  ];
}

export function fromFrontSvg(x, y) {
  return [
    (x - FRONT_LAYOUT.left) / FRONT_LAYOUT.width,
    (y - FRONT_LAYOUT.top) / FRONT_LAYOUT.height,
  ];
}

/* ---------- 路径工具 ---------- */

/* Catmull-Rom → 三次贝塞尔，让口腔轮廓平滑且不自交。 */
function smoothPath(points, closed = false) {
  const pts = points.map(toSide);
  if (pts.length < 2) return '';
  const get = (i) => {
    if (closed) return pts[(i + pts.length) % pts.length];
    if (i < 0) return pts[0];
    if (i >= pts.length) return pts[pts.length - 1];
    return pts[i];
  };
  let d = `M ${pts[0][0]} ${pts[0][1]}`;
  const count = closed ? pts.length : pts.length - 1;
  for (let i = 0; i < count; i++) {
    const p0 = get(i - 1);
    const p1 = get(i);
    const p2 = get(i + 1);
    const p3 = get(i + 2);
    const c1 = [p1[0] + (p2[0] - p0[0]) / 6, p1[1] + (p2[1] - p0[1]) / 6];
    const c2 = [p2[0] - (p3[0] - p1[0]) / 6, p2[1] - (p3[1] - p1[1]) / 6];
    d += ` C ${c1[0].toFixed(1)} ${c1[1].toFixed(1)} ${c2[0].toFixed(1)} ${c2[1].toFixed(1)} ${p2[0].toFixed(1)} ${p2[1].toFixed(1)}`;
  }
  if (closed) d += ' Z';
  return d;
}

function linePath(points) {
  return points.map((p, i) => `${i === 0 ? 'M' : 'L'} ${toSide(p).map((n) => n.toFixed(1)).join(' ')}`).join(' ');
}

/* 生成一条带宽度的"牙"（解剖坐标，横向宽度按像素）。 */
function tooth(controlPointX, topY, height, widthPx, fill = '#fffdf8') {
  const [x, y] = toSide([controlPointX, topY]);
  return `<rect x="${(x - widthPx / 2).toFixed(1)}" y="${y.toFixed(1)}" width="${widthPx}" height="${(height * SIDE_LAYOUT.height).toFixed(1)}" rx="4" fill="${fill}" stroke="#bfae9b" stroke-width="1" />`;
}

/* ---------- 侧剖解剖 ---------- */

function headProfile() {
  return `<path class="head-profile" fill="#fcefe6" stroke="#d9b7a7" stroke-width="2" d="${smoothPath([
    [-0.05, -0.10],
    [0.32, -0.14],
    [0.92, -0.12],
    [1.10, 0.08],
    [1.14, 0.50],
    [1.04, 0.92],
    [0.78, 1.10],
    [0.44, 1.13],
    [0.10, 1.02],
    [-0.07, 0.78],
    [-0.10, 0.40],
    [-0.08, 0.06],
  ], true)}" />`;
}

/* 口腔腔体：上界贴硬腭下缘，后界经软腭与咽部，下界为口腔底。 */
function oralCavity() {
  return `<path class="oral-cavity" fill="#6f2a3d" fill-opacity="0.12" stroke="none" d="${smoothPath([
    [0.050, 0.205],
    [0.120, 0.238],
    [0.210, 0.272],
    [0.420, 0.270],
    [0.660, 0.268],
    [0.750, 0.300],
    [0.795, 0.400],
    [0.855, 0.520],
    [0.900, 0.640],
    [0.800, 0.800],
    [0.600, 0.900],
    [0.340, 0.910],
    [0.140, 0.845],
    [0.075, 0.720],
    [0.050, 0.580],
  ], true)}" />`;
}

/* 硬腭组织：上缘略高于保护带，下缘即保护带下缘。 */
function hardPalate() {
  const top = smoothPath([
    [PALATE.xFrom, PALATE.yTop + 0.012],
    [0.32, PALATE.yTop - 0.014],
    [0.50, PALATE.yTop - 0.022],
    [0.64, PALATE.yTop - 0.010],
    [PALATE.xTo, PALATE.yTop + 0.012],
  ]);
  const bottom = smoothPath([
    [PALATE.xTo, PALATE.yBottom],
    [0.60, PALATE.yBottom + 0.004],
    [0.38, PALATE.yBottom + 0.004],
    [PALATE.xFrom, PALATE.yBottom],
  ]);
  return `<path class="hard-palate" fill="#efd8c2" stroke="#b98d6c" stroke-width="1.6"
    d="${top} ${bottom.replace(/^M/, 'L')} Z" />`;
}

/* 硬腭保护区：与约束同一组常量，供学生看到"任何姿态都不进入"。 */
function palateBand() {
  const [x1, y1] = toSide([PALATE.xFrom, PALATE.yTop]);
  const [x2, y2] = toSide([PALATE.xTo, PALATE.yBottom]);
  return `<rect class="palate-band" x="${x1.toFixed(1)}" y="${y1.toFixed(1)}"
      width="${(x2 - x1).toFixed(1)}" height="${(y2 - y1).toFixed(1)}"
      fill="#d2435e" fill-opacity="0.07" stroke="#d2435e" stroke-opacity="0.45"
      stroke-dasharray="4 4" stroke-width="1" />`;
}

function softPalate() {
  return `<g class="soft-palate">
    <path fill="#e3b9a0" stroke="#bd8a70" stroke-width="1.4" d="${smoothPath([
    [PALATE.xTo, PALATE.yTop + 0.012],
    [0.780, 0.230],
    [0.812, 0.330],
    [0.798, 0.420],
    [0.762, 0.402],
    [0.745, 0.300],
    [PALATE.xTo, PALATE.yBottom],
  ], true)}" />
    <ellipse cx="${toSide([0.800, 0.438])[0].toFixed(1)}" cy="${toSide([0.800, 0.438])[1].toFixed(1)}"
      rx="10" ry="20" fill="#e8c2ab" stroke="#bd8a70" stroke-width="1.1" />
    <text class="anatomy-label" x="${toSide([0.792, 0.360])[0].toFixed(1)}" y="${toSide([0.792, 0.360])[1].toFixed(1)}"
      fill="#8a5f47" font-size="12" text-anchor="middle">软腭</text>
  </g>`;
}

function teethRows(jawDelta) {
  const upper = [0.138, 0.158, 0.178, 0.198].map((x) => tooth(x, 0.204, 0.052, 12)).join('');
  const lower = [0.138, 0.158, 0.178].map((x) => tooth(x, 0.606, 0.050, 12)).join('');
  return `<g class="teeth teeth--upper">${upper}</g>
    <g class="teeth teeth--lower" transform="translate(0 ${jawDelta.toFixed(1)})">${lower}</g>`;
}

function lowerJawLine(jawDelta) {
  return `<path class="jaw-line" fill="none" stroke="#c79b82" stroke-width="2" stroke-dasharray="7 5"
    transform="translate(0 ${jawDelta.toFixed(1)})"
    d="${smoothPath([
    [0.060, 0.690],
    [0.230, 0.790],
    [0.500, 0.845],
    [0.820, 0.800],
    [0.900, 0.720],
  ])}" />`;
}

function tongueShape(pose) {
  const tip = pose.points.tongueTip;
  const dorsum = pose.points.tongueDorsum;
  const surfaceY = Math.min(tip[1], dorsum[1]) - 0.006;
  const surfaceC = [((tip[0] + dorsum[0]) / 2), surfaceY];
  const base = [0.905, 0.735];
  const floor = [0.520, 0.930];
  const front = [0.190, 0.870];

  const tipP = toSide(tip);
  const dorsumP = toSide(dorsum);
  const surfC = toSide(surfaceC);
  const baseP = toSide(base);
  const floorP = toSide(floor);
  const frontP = toSide(front);

  return `<g class="tongue-shape">
    <path fill="#e2657c" fill-opacity="0.40" stroke="#c9405a" stroke-width="2"
      d="M ${tipP[0].toFixed(1)} ${tipP[1].toFixed(1)}
        Q ${surfC[0].toFixed(1)} ${surfC[1].toFixed(1)} ${dorsumP[0].toFixed(1)} ${dorsumP[1].toFixed(1)}
        Q ${((dorsumP[0] + baseP[0]) / 2 + 20).toFixed(1)} ${((dorsumP[1] + baseP[1]) / 2).toFixed(1)} ${baseP[0].toFixed(1)} ${baseP[1].toFixed(1)}
        Q ${floorP[0].toFixed(1)} ${(floorP[1] + 10).toFixed(1)} ${frontP[0].toFixed(1)} ${frontP[1].toFixed(1)}
        Q ${(frontP[0] - 14).toFixed(1)} ${((frontP[1] + tipP[1]) / 2).toFixed(1)} ${tipP[0].toFixed(1)} ${tipP[1].toFixed(1)} Z" />
    <path fill="none" stroke="#a92d46" stroke-width="2.6" opacity="0.85"
      d="M ${tipP[0].toFixed(1)} ${tipP[1].toFixed(1)}
        Q ${surfC[0].toFixed(1)} ${surfC[1].toFixed(1)} ${dorsumP[0].toFixed(1)} ${dorsumP[1].toFixed(1)}" />
  </g>`;
}

function lips(pose) {
  const upper = toSide(pose.points.upperLip);
  const lower = toSide(pose.points.lowerLip);
  const x = toSide([0.050, 0])[0];
  return `<g class="lips">
    <path fill="#dd918b" fill-opacity="0.62" stroke="#c4736c" stroke-width="2"
      d="M ${(x + 6).toFixed(1)} ${upper[1].toFixed(1)}
        C ${(x - 24).toFixed(1)} ${(upper[1] - 14).toFixed(1)} ${(x - 34).toFixed(1)} ${(upper[1] + 2).toFixed(1)} ${(x - 26).toFixed(1)} ${(upper[1] + 18).toFixed(1)}" />
    <path fill="#dd918b" fill-opacity="0.62" stroke="#c4736c" stroke-width="2"
      d="M ${(x + 6).toFixed(1)} ${lower[1].toFixed(1)}
        C ${(x - 26).toFixed(1)} ${(lower[1] + 10).toFixed(1)} ${(x - 34).toFixed(1)} ${(lower[1] + 28).toFixed(1)} ${(x - 24).toFixed(1)} ${(lower[1] + 42).toFixed(1)}" />
  </g>`;
}

function sideRanges(selectedControl) {
  return CONTROL_IDS.map((id) => {
    const r = CONTROL_META[id].range;
    const [x1, y1] = toSide(r.min);
    const [x2, y2] = toSide(r.max);
    const isSel = id === selectedControl;
    const meta = CONTROL_META[id];
    return `<rect class="range-rect${isSel ? ' range-rect--selected' : ''}"
        x="${x1.toFixed(1)}" y="${y1.toFixed(1)}" width="${(x2 - x1).toFixed(1)}" height="${(y2 - y1).toFixed(1)}" rx="9"
        stroke="${meta.color}" fill="${meta.color}" fill-opacity="${isSel ? 0.06 : 0.015}"
        stroke-opacity="${isSel ? 0.85 : 0.22}" stroke-width="${isSel ? 2 : 1}" />`
      + (isSel
        ? `<text class="range-label" x="${(x1 + 7).toFixed(1)}" y="${(y1 + 17).toFixed(1)}"
            fill="${meta.color}" font-size="11">${escapeXml(meta.label)}局部活动范围</text>`
        : '');
  }).join('');
}

/* 舌尖的局部上界，用折线精确表达：齿背区 x<=0.20 可到 0.255，
 * 之后必须低于腭带下缘 0.265（这里画 0.27 作为安全线）。 */
function ceilingLine() {
  const xs = [0.16, 0.20, 0.20, 0.60];
  const levels = [0.255, 0.255, 0.27, 0.27];
  const d = xs.map((x, i) => {
    const [px, py] = toSide([x, levels[i]]);
    return `${i === 0 ? 'M' : 'L'} ${px.toFixed(1)} ${py.toFixed(1)}`;
  }).join(' ');
  return `<path class="ceiling-line" d="${d}" fill="none" stroke="#d2435e"
      stroke-width="2" stroke-dasharray="7 5" opacity="0.6" />
    <text class="tiny-label" x="${(toSide([0.16, 0.255])[0] + 4).toFixed(1)}"
      y="${(toSide([0.16, 0.255])[1] - 10).toFixed(1)}" fill="#a33047" font-size="10.5">舌尖局部上界</text>`;
}

function gridMarkup() {
  const L = SIDE_LAYOUT;
  let out = '';
  for (let i = 0; i <= 10; i++) {
    const x = L.left + (i / 10) * L.width;
    const y = L.top + (i / 10) * L.height;
    out += `<line x1="${x}" y1="${L.top}" x2="${x}" y2="${L.top + L.height}" stroke="#c7d2e0" stroke-width="0.7" opacity="0.38" />`;
    out += `<line x1="${L.left}" y1="${y}" x2="${L.left + L.width}" y2="${y}" stroke="#c7d2e0" stroke-width="0.7" opacity="0.38" />`;
  }
  return `<g class="coordinate-grid">${out}</g>`;
}

function axisArrows() {
  const L = SIDE_LAYOUT;
  const y = L.top + L.height * 0.55;
  return `<g class="axis-arrows">
    <path d="M ${L.left - 96} ${y} L ${L.left - 26} ${y}" stroke="#5a6b80" stroke-width="2" marker-end="url(#arrow)" />
    <text x="${L.left - 100}" y="${y + 18}" fill="#5a6b80" font-size="12.5">口腔前</text>
    <path d="M ${L.left + L.width + 20} ${y} L ${L.left + L.width + 88} ${y}" stroke="#5a6b80" stroke-width="2" marker-end="url(#arrow)" />
    <text x="${L.left + L.width + 34}" y="${y + 18}" fill="#5a6b80" font-size="12.5">口腔后</text>
  </g>`;
}

function handleMarkup(point, controlId, view, mirror, selectedControl) {
  const [cx, cy] = view === 'side' ? toSide(point) : toFront(point, mirror);
  const meta = CONTROL_META[controlId];
  const selected = selectedControl === controlId;
  const r = selected ? 11.5 : 8.5;
  const display = projectPoint(point, 'frontal', mirror);
  const chipWidth = view === 'side' ? 118 : 132;
  const chip = selected
    ? `<rect x="${(cx + 13).toFixed(1)}" y="${(cy - 12).toFixed(1)}" width="${chipWidth}" height="23" rx="6"
        fill="#101828" fill-opacity="0.88" />
      <text x="${(cx + 22).toFixed(1)}" y="${(cy + 4).toFixed(1)}" fill="#ffffff" font-size="11.5"
        font-family="ui-monospace, SFMono-Regular, Menlo, monospace">${view === 'side'
    ? `x ${fmt(point[0])} · y ${fmt(point[1])}`
    : `存 ${fmt(point[0])} · 显 ${fmt(display[0])}`}</text>`
    : '';
  return `<g class="handle-group${selected ? ' is-selected' : ''}" data-control-group="${controlId}">
    <circle class="handle" data-control="${controlId}" cx="${cx.toFixed(1)}" cy="${cy.toFixed(1)}" r="${r}"
      fill="${meta.color}" stroke="${selected ? '#101828' : '#ffffff'}" stroke-width="${selected ? 3 : 2}"
      style="cursor:grab" />
    <text class="handle-label" x="${(cx + 14).toFixed(1)}" y="${(cy - 11).toFixed(1)}"
      fill="#243447" font-size="11.5">${escapeXml(meta.label)}</text>
    ${chip}
  </g>`;
}

function directionBadgeSide(pose, selectedControl) {
  if (!selectedControl) return '';
  const [cx, cy] = toSide(pose.points[selectedControl]);
  const meta = CONTROL_META[selectedControl];
  const p = pose.points[selectedControl];
  const towardFront = p[0] < 0.5;
  const dir = towardFront ? '前（唇侧）' : '后（咽侧）';
  const dx = towardFront ? -52 : 52;
  return `<g class="direction-indicator">
    <line x1="${cx.toFixed(1)}" y1="${(cy + 34).toFixed(1)}" x2="${(cx + dx).toFixed(1)}" y2="${(cy + 34).toFixed(1)}"
      stroke="${meta.color}" stroke-width="2.5" marker-end="url(#arrow)" />
    <text x="${(cx + dx + (towardFront ? -70 : 6)).toFixed(1)}" y="${(cy + 52).toFixed(1)}"
      fill="#455468" font-size="12">解剖方向：${dir}</text>
  </g>`;
}

export function renderSideScene({ pose, selectedControl }) {
  const handles = CONTROL_IDS
    .map((id) => handleMarkup(pose.points[id], id, 'side', false, selectedControl))
    .join('');
  const jawDelta = (pose.points.jaw[1] - 0.70) * SIDE_LAYOUT.height * 0.9;
  return `<svg class="stage-svg stage-svg--side" viewBox="0 0 ${VIEW_W} ${VIEW_H}"
    role="img" aria-label="侧面口腔解剖视图">
    <defs>
      <marker id="arrow" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="7" markerHeight="7" orient="auto-start-reverse">
        <path d="M 0 0 L 10 5 L 0 10 z" fill="#5a6b80" />
      </marker>
    </defs>
    ${headProfile()}
    ${oralCavity()}
    <g class="anatomy">
      ${hardPalate()}
      ${palateBand()}
      ${softPalate()}
      ${teethRows(jawDelta)}
      ${lowerJawLine(jawDelta)}
    </g>
    ${gridMarkup()}
    ${sideRanges(selectedControl)}
    ${ceilingLine()}
    ${lips(pose)}
    ${tongueShape(pose)}
    ${axisArrows()}
    <g class="anatomy-labels">
      <text x="${(toSide([0.475, 0])[0]).toFixed(1)}" y="${(toSide([0.475, PALATE.yTop])[1] - 12).toFixed(1)}"
        text-anchor="middle" fill="#8a5f47" font-size="12">硬腭</text>
      <text x="${(toSide([0.34, 0])[0]).toFixed(1)}" y="${(toSide([0.34, 0.90])[1] + 26).toFixed(1)}"
        fill="#8a5f47" font-size="12">下颌</text>
      <text x="${(toSide([0, 0])[0] - 62).toFixed(1)}" y="${(toSide([0, 0.28])[1]).toFixed(1)}"
        fill="#8a5f47" font-size="12">上唇</text>
      <text x="${(toSide([0, 0])[0] - 62).toFixed(1)}" y="${(toSide([0, 0.62])[1]).toFixed(1)}"
        fill="#8a5f47" font-size="12">下唇</text>
    </g>
    ${directionBadgeSide(pose, selectedControl)}
    ${handles}
    <text x="${SIDE_LAYOUT.left}" y="${VIEW_H - 34}" fill="#66758a" font-size="12">
      保存坐标：x=0 唇侧 → x=1 咽侧；y=0 顶部 → y=1 底部。红色虚线框为硬腭保护区，任何姿态都不进入。
    </text>
  </svg>`;
}

/* ---------- 正面视图 ---------- */

function frontalMouthFrame(mirror) {
  const L = orientationLabels('frontal', mirror);
  const cx = VIEW_W / 2;
  return `<g class="frontal-anatomy">
    <ellipse cx="${cx}" cy="${VIEW_H / 2 - 26}" rx="356" ry="292" fill="#fcefe6" stroke="#d9b7a7" stroke-width="2" />
    <line x1="${cx}" y1="54" x2="${cx}" y2="${VIEW_H - 66}" stroke="#9aa7b8" stroke-dasharray="9 8" stroke-width="1.4" />
    <ellipse cx="${cx}" cy="${VIEW_H / 2 - 4}" rx="288" ry="188" fill="#6f2a3d" fill-opacity="0.12" stroke="#c48d7c" stroke-width="2" />
    <text x="${cx + 14}" y="80" fill="#5a6b80" font-size="12.5">中线 / 镜像轴</text>
    <text x="88" y="82" fill="#243447" font-size="19">${escapeXml(L.screenLeft)}</text>
    <text x="${VIEW_W - 88}" y="82" text-anchor="end" fill="#243447" font-size="19">${escapeXml(L.screenRight)}</text>
  </g>`;
}

function frontalLips(pose, mirror) {
  const uy = toFront(pose.points.upperLip, mirror)[1];
  const ly = toFront(pose.points.lowerLip, mirror)[1];
  const cx = VIEW_W / 2;
  const lipLeft = cx - 232;
  const lipRight = cx + 232;
  const closed = ly - uy < 30;
  return `<g class="frontal-lips">
    <path d="M ${lipLeft} ${uy} Q ${cx} ${uy - 40} ${lipRight} ${uy}"
      fill="none" stroke="#d07f78" stroke-width="17" stroke-linecap="round" opacity="0.55" />
    <path d="M ${lipLeft} ${ly} Q ${cx} ${ly + 44} ${lipRight} ${ly}"
      fill="none" stroke="#d07f78" stroke-width="19" stroke-linecap="round" opacity="0.55" />
    ${closed ? `<line x1="${lipLeft + 40}" y1="${(uy + ly) / 2}" x2="${lipRight - 40}" y2="${(uy + ly) / 2}"
      stroke="#9e4f49" stroke-width="2" opacity="0.45" stroke-dasharray="6 4" />` : ''}
  </g>`;
}

function frontalTongue(pose, mirror) {
  const tip = toFront(pose.points.tongueTip, mirror);
  const dorsum = toFront(pose.points.tongueDorsum, mirror);
  const cx = VIEW_W / 2;
  const midY = Math.max(tip[1], dorsum[1]) + 64;
  const rx = Math.max(118, Math.abs(tip[0] - cx) + 70);
  const ry = Math.max(64, midY - Math.min(tip[1], dorsum[1]) + 26);
  return `<g class="frontal-tongue">
    <ellipse cx="${cx}" cy="${midY}" rx="${rx}" ry="${ry}" fill="#e2657c" fill-opacity="0.30"
      stroke="#c9405a" stroke-width="2" />
    <circle cx="${tip[0]}" cy="${tip[1]}" r="15" fill="#e2657c" fill-opacity="0.55" stroke="#b3354c" stroke-width="2" />
    <circle cx="${dorsum[0]}" cy="${dorsum[1]}" r="18" fill="#e2657c" fill-opacity="0.22"
      stroke="#b3354c" stroke-width="1.5" stroke-dasharray="4 3" />
    <text x="${cx}" y="${midY + 4}" text-anchor="middle" fill="#8f3145" font-size="12">舌面</text>
  </g>`;
}

function frontalDirection(pose, mirror, selectedControl) {
  if (!selectedControl) return '';
  const [cx, cy] = toFront(pose.points[selectedControl], mirror);
  const L = orientationLabels('frontal', mirror);
  const leftOfCenter = cx < VIEW_W / 2;
  const color = CONTROL_META[selectedControl].color;
  const sideName = leftOfCenter ? L.screenLeft : L.screenRight;
  return `<g class="direction-indicator">
    <line x1="${VIEW_W / 2}" y1="${cy}" x2="${leftOfCenter ? cx + 24 : cx - 24}" y2="${cy}"
      stroke="${color}" stroke-width="2.5" marker-end="url(#arrow)" />
    <text x="${leftOfCenter ? 92 : VIEW_W - 92}" y="${cy - 8}" text-anchor="${leftOfCenter ? 'start' : 'end'}"
      fill="#455468" font-size="13">显示侧 = ${escapeXml(sideName)}</text>
    <text x="${leftOfCenter ? 92 : VIEW_W - 92}" y="${cy + 10}" text-anchor="${leftOfCenter ? 'start' : 'end'}"
      fill="#8897aa" font-size="11.5">${mirror ? '镜像已翻转指示' : '未镜像'}</text>
  </g>`;
}

function frontRanges(selectedControl, mirror) {
  return CONTROL_IDS.map((id) => {
    const r = CONTROL_META[id].range;
    const a = projectPoint(r.min, 'frontal', mirror);
    const b = projectPoint(r.max, 'frontal', mirror);
    const x1 = FRONT_LAYOUT.left + Math.min(a[0], b[0]) * FRONT_LAYOUT.width;
    const x2 = FRONT_LAYOUT.left + Math.max(a[0], b[0]) * FRONT_LAYOUT.width;
    const y1 = FRONT_LAYOUT.top + Math.min(a[1], b[1]) * FRONT_LAYOUT.height;
    const y2 = FRONT_LAYOUT.top + Math.max(a[1], b[1]) * FRONT_LAYOUT.height;
    const meta = CONTROL_META[id];
    const isSel = id === selectedControl;
    return `<rect class="range-rect${isSel ? ' range-rect--selected' : ''}"
      x="${x1.toFixed(1)}" y="${y1.toFixed(1)}" width="${(x2 - x1).toFixed(1)}" height="${(y2 - y1).toFixed(1)}" rx="9"
      stroke="${meta.color}" fill="${meta.color}" fill-opacity="${isSel ? 0.06 : 0.015}"
      stroke-opacity="${isSel ? 0.85 : 0.22}" stroke-width="${isSel ? 2 : 1}" />`;
  }).join('');
}

export function renderFrontalScene({ pose, selectedControl, mirror }) {
  const L = orientationLabels('frontal', mirror);
  const handles = CONTROL_IDS
    .map((id) => handleMarkup(pose.points[id], id, 'frontal', mirror, selectedControl))
    .join('');
  return `<svg class="stage-svg stage-svg--front" viewBox="0 0 ${VIEW_W} ${VIEW_H}"
    role="img" aria-label="正面镜像口部视图">
    <defs>
      <marker id="arrow" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="7" markerHeight="7" orient="auto-start-reverse">
        <path d="M 0 0 L 10 5 L 0 10 z" fill="#5a6b80" />
      </marker>
    </defs>
    ${frontalMouthFrame(mirror)}
    ${frontRanges(selectedControl, mirror)}
    ${frontalLips(pose, mirror)}
    ${frontalTongue(pose, mirror)}
    ${frontalDirection(pose, mirror, selectedControl)}
    ${handles}
    <text x="${VIEW_W / 2}" y="${VIEW_H - 34}" text-anchor="middle" fill="#66758a" font-size="12">
      镜像只翻转显示与指示方向：屏幕左 = ${escapeXml(L.screenLeft)}，屏幕右 = ${escapeXml(L.screenRight)}；保存的舌位不变。
    </text>
  </svg>`;
}

export function statusBadge(status) {
  if (status === 'palate') return { label: '穿腭 · 已阻断', tone: 'danger' };
  if (status === 'range') return { label: '不能平滑过渡', tone: 'warn' };
  return { label: '平滑过渡', tone: 'ok' };
}
