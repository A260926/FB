// 把引擎产出的逐步轨迹渲染成“数值解释”面板的 HTML（纯字符串，含转义）。

import { fmt, TIE_POLICIES } from './ad.js';

export function esc(s) {
  return String(s ?? '').replace(/[&<>"']/g, (c) => ({
    '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;',
  }[c]));
}

export function policyName(id) {
  return TIE_POLICIES.find((p) => p.id === id)?.name ?? id;
}

// 当前应高亮/讲解的步骤：优先反向（与播放游标推进顺序一致）。
export function currentStep(run, cursor) {
  if (!run) return null;
  if (cursor.bpos > 0 && cursor.bpos <= run.bsteps.length) {
    return { phase: 'backward', step: run.bsteps[cursor.bpos - 1], index: cursor.bpos - 1 };
  }
  if (cursor.pos > 0 && cursor.pos <= run.fsteps.length) {
    return { phase: 'forward', step: run.fsteps[cursor.pos - 1], index: cursor.pos - 1 };
  }
  return null;
}

function objectiveCard(run) {
  const terms = run.seeds.map((s) => {
    const sign = s.weight < 0 ? '−' : '';
    const w = Math.abs(s.weight);
    return `<span class="hl-num">${sign}${fmt(w)}</span>·${esc(s.tag)}${w === 1 ? '' : ''}（y=${fmt(s.value)}）`;
  }).join(' + ');
  return `<div class="L-card">目标标量&nbsp; L = ${terms}<br>&nbsp;&nbsp;= <span class="L-val">${fmt(run.L)}</span>
    <div style="color:#94a3b8;font-size:11.5px;margin-top:4px">反传种子：每个输出节点收到 ∂L/∂yₖ = wₖ；多输出即向量-雅可比积。</div></div>`;
}

function renderIntro(run) {
  const tieNote = run.tieEvents.length
    ? `<div class="warn-box nondiff" style="margin-top:10px">⚠ 本图含 <b>${run.tieEvents.length}</b> 个 max 折点事件（${run.tieEvents.map((t) => esc(t.tag)).join('、')}）。反传走到该步时会同时展示左右分支导数；中心差分在这些点自动跳过。</div>`
    : '';
  const errNote = run.errors.length
    ? `<div class="warn-box domain" style="margin-top:10px">⚠ 前向存在定义域问题：${run.errors.map((e) => esc(e.message)).join('；')}</div>`
    : '';
  return `
    <div class="step-card">
      <div class="sc-head intro"><span class="sc-phase">准备</span><span class="sc-title">运行 #${run.seq} 的计算带已生成</span></div>
      <div class="sc-body">
        ${objectiveCard(run)}
        <ul class="intro-list">
          <li>点 <b>「单步 ▶」</b> 依次播放 <code>${run.fsteps.length}</code> 个前向步骤：每个节点按拓扑序算出数值。</li>
          <li>前向走完后继续单步，进入 <code>${run.bsteps.length}</code> 个反向步骤：伴随按拓扑逆序传播，图上蓝色虚线是当前贡献边。</li>
          <li>同一个中间结果被多条边使用时，伴随在该节点 <b>逐条累加</b>，右侧「伴随表」可看最终 ∂L/∂每个节点。</li>
          <li>播放中随时可以改数值、连线或权重：旧带子会在暂停处失效并保留对照，新版自动重算。</li>
        </ul>
        ${tieNote}
        ${errNote}
      </div>
    </div>`;
}

function renderForward(step, run) {
  const slotRows = step.slots.length
    ? step.slots.map((s) => `
        <div class="explain-line">输入端口 ${s.slot + 1} ← <b>${esc(s.fromTag)}</b>：
        <span class="formula" style="display:inline-block;padding:1px 8px;margin:0;font-size:12.5px">v = ${fmt(s.value)}</span></div>`).join('')
    : `<div class="explain-line">这是 <b>标量输入叶子</b>，数值由左侧属性面板设置；前向传播从它开始。</div>`;

  const tieBox = step.tie ? `
    <div class="warn-box nondiff">
      ⚠ <b>不可导点</b>：max 节点「${esc(step.tag)}」的两个输入相等，${fmt(step.tie.a)} = ${fmt(step.tie.b)}。
      max(a,b) 在 a=b 处是折线尖点，左右导数不一致。反向步骤会同时列出左右分支结果，<b>不把某一种导数当作唯一答案</b>。
    </div>` : '';
  const errBox = step.domainError ? `<div class="warn-box domain">⚠ ${esc(step.domainError)}</div>` : '';

  return `
    <div class="step-card">
      <div class="sc-head forward">
        <span class="sc-phase">前向 ${step.i + 1}/${run.fsteps.length}</span>
        <span class="sc-title">${esc(step.tag)} · ${esc(step.typeName)}</span>
      </div>
      <div class="sc-body">
        <div class="formula">${esc(step.formula)}</div>
        ${slotRows}
        ${tieBox}
        ${errBox}
        <div class="explain-line" style="color:var(--ink-3)">图上高亮该节点与其全部输入边；绿色脉冲节点为当前步骤。</div>
      </div>
    </div>`;
}

function renderContributionGroup(group, stepTag) {
  const rows = group.contributions.map((c) => `
    <div class="contrib-row">
      <span class="arrow">●</span> 边 ${esc(c.fromTag)} → ${esc(stepTag)}（端口 ${c.slot + 1}）
    </div>
    <div class="contrib-row" style="padding-left:14px">局部偏导 ∂${esc(stepTag)}/∂${esc(c.fromTag)} = ${esc(c.localExpr)}</div>
    <div class="contrib-row" style="padding-left:14px">
      该边贡献 = 上游伴随 ${fmt(c.upstream)} × 局部导 ${fmt(c.localGrad)} = <b style="color:var(--brand)">${fmt(c.add)}</b>
    </div>`).join('');

  const last = group.contributions[group.contributions.length - 1];
  const beforeGroup = group.contributions[0].priorAccumulated ?? 0;
  const sharedCallout = group.count > 1 ? `
    <div class="warn-box nondiff" style="background:var(--amber-soft);border-color:#fcd34d;color:var(--amber);margin-top:8px">
      🔗 <b>共享节点累加</b>：「${esc(group.fromTag)}」经 <b>${group.count}</b> 条边同时汇入本节点，
      每份贡献都必须 <b>+= 累加</b>（${group.contributions.map((c) => fmt(c.add)).join(' + ')} = ${fmt(group.sum)}），
      不能只保留最后收到的梯度。
    </div>` : '';

  const accLine = `<div class="acc-line">∂L/∂${esc(group.fromTag)} 此刻累计 = ${fmt(last.accumulated)}
    （本步加入 ${fmt(group.sum)}${beforeGroup !== 0 ? `；此前已有其他下游节点汇入 ${fmt(beforeGroup)}` : ''}）</div>`;

  return `
    <div class="contrib-card ${group.count > 1 ? 'shared' : ''}">
      <div class="contrib-title">发往 ${esc(group.fromTag)} 的伴随贡献${group.count > 1 ? `（${group.count} 条边）` : ''}</div>
      ${rows}
      ${sharedCallout}
      ${accLine}
    </div>`;
}

function renderTieBlock(tie, run) {
  const policy = policyName(tie.policy);
  const branchCard = (b, cls, title) => `
    <div class="branch-card ${cls}">
      <b>${title}</b>
      局部导数 (∂m/∂a, ∂m/∂b) = (${b.grads.map((x) => fmt(x)).join(', ')})
      ${b.contributions.map((c) => `<div>∂L/∂${esc(c.fromTag)} 贡献 = g×${fmt(c.localGrad)} = <b>${fmt(c.add)}</b></div>`).join('')}
    </div>`;
  return `
    <div class="warn-box nondiff">
      ⚠ <b>最大值两输入相等：${fmt(tie.a)} = ${fmt(tie.b)}，该点不可导。</b>
      左右两个分支给出不同的导数，引擎同时保留两者，不暗中选一种当唯一答案。
      <div class="branch-grid">
        ${branchCard(tie.left, 'left', '左分支：max 取第一个输入 a')}
        ${branchCard(tie.right, 'right', '右分支：max 取第二个输入 b')}
      </div>
      <div class="branch-card policy" style="margin-top:8px">
        <b>当前主传播策略：${esc(policy)}</b>
        主带采用梯度 (${tie.policyGrads.map((x) => fmt(x)).join(', ')})，对应贡献
        ${tie.policyContributions.map((c) => `${esc(c.fromTag)}=${fmt(c.add)}`).join('，')}。
        折点的完整次梯度集合为 {(α, 1−α) | 0 ≤ α ≤ 1}；可在左侧切换策略重算，中心差分在该点自动跳过。
      </div>
    </div>`;
}

function renderBackward(step, run) {
  const seedLine = step.isOutput
    ? `<div class="explain-line">🎯 该节点是<b>输出</b>，反传种子权重 w = ${step.seeds.map((s) => fmt(s.weight)).join(', ')} 已注入：∂L/∂${esc(step.tag)} 初始 += w。</div>`
    : '';
  const inactive = step.inactive
    ? `<div class="warn-box domain">该节点不在任何权重非零输出的依赖路径上（到达伴随 g = 0），本步不向输入传播贡献。</div>`
    : '';
  const groups = step.sameFromGroups.map((g) => renderContributionGroup(g, step.tag)).join('');
  const tie = step.tie ? renderTieBlock(step.tie, run) : '';
  const domain = step.domainError ? `<div class="warn-box domain">⚠ ${esc(step.domainError)}</div>` : '';

  return `
    <div class="step-card">
      <div class="sc-head backward">
        <span class="sc-phase">反向 ${step.i + 1}/${run.bsteps.length}</span>
        <span class="sc-title">${esc(step.tag)} · ${esc(step.typeName)}</span>
      </div>
      <div class="sc-body">
        <div class="formula back">到达伴随 g = ∂L/∂${esc(step.tag)} = ${fmt(step.upstream)}</div>
        ${seedLine}
        ${inactive}
        ${groups}
        ${tie}
        ${domain}
        <div class="explain-line" style="color:var(--ink-3)">蓝色虚线为本次传播的边；所有加法节点的多份贡献都在目标节点上累加。</div>
      </div>
    </div>`;
}

export function renderExplain(run, cursor) {
  if (!run) return '<div class="empty">暂无运行</div>';
  const cur = currentStep(run, cursor);
  if (!cur) return renderIntro(run);
  if (cur.phase === 'forward') return renderForward(cur.step, run);
  return renderBackward(cur.step, run);
}

// 伴随表 HTML。currentNodeId 用于高亮当前步骤所在行。
export function renderAdjTable(run, currentNodeId) {
  if (!run) return '';
  const outputWeight = new Map(run.graph.outputs.map((o) => [o.id, o.weight]));
  const tieNodes = new Set(run.tieEvents.map((t) => t.nodeId));
  const rows = run.order.map((id) => {
    const n = run.graph.nodes.find((x) => x.id === id);
    if (!n) return '';
    const isOut = outputWeight.has(id);
    const isTie = tieNodes.has(id);
    const cur = id === currentNodeId ? ' class="cur"' : '';
    const badges = [
      isOut ? `<span class="badge out">输出 w=${fmt(outputWeight.get(id))}</span>` : '',
      isTie ? '<span class="badge tie">max 折点·不可导</span>' : '',
      n.type === 'input' && n.constant ? '<span class="badge const">常数</span>' : '',
    ].join(' ');
    return `<tr${cur}>
      <td class="tag-cell">${esc(n.label || id)}</td>
      <td style="color:var(--ink-2);font-family:inherit">${esc(NODE_NAME[n.type] ?? n.type)}</td>
      <td>${fmt(run.values[id])}</td>
      <td style="color:var(--brand);font-weight:700">${fmt(run.adjoints[id] ?? 0)}</td>
      <td>${badges}</td>
    </tr>`;
  }).join('');
  return `
    ${objectiveCard(run)}
    <p class="hint" style="margin:0 0 8px">伴随是该运行版本在当前等值策略（${esc(policyName(run.tiePolicy))}）下的完整 VJP；折点行另见讲解中的左右分支。</p>
    <table class="data-table">
      <thead><tr><th>节点</th><th>类型</th><th>前向值 v</th><th>伴随 ∂L/∂</th><th>标记</th></tr></thead>
      <tbody>${rows}</tbody>
    </table>`;
}

const NODE_NAME = {
  input: '标量输入', add: '加法', sub: '减法', mul: '乘法', div: '除法',
  square: '平方', exp: '指数', max: '最大值',
};
