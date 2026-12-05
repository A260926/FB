import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import { fileURLToPath } from 'node:url';
import path from 'node:path';
import { CASES } from '../src/cases.mjs';
import { installDomStub, clickSelector, delegatedClick } from './helpers/dom-stub.mjs';

const here = path.dirname(fileURLToPath(import.meta.url));
const repoRoot = path.join(here, '..');

test('UI 静态接线：app.mjs 的导入导出与 index.html 的元素 id 全部对得上', async () => {
  const appSrc = await readFile(path.join(repoRoot, 'src/ui/app.mjs'), 'utf8');
  const html = await readFile(path.join(repoRoot, 'index.html'), 'utf8');

  // 1) 所有 $('#id') / $$('#id') 引用的静态 id 都在 index.html 中
  //    （renderAnalysis 等通过 innerHTML 动态创建的按钮 id 不在静态 HTML 中，属正常）
  const dynamicIds = new Set(['selectBlandBtn', 'blandStepBtn2', 'execPivotBtn', 'clearSelBtn', 'useBlandSel']);
  const ids = new Set([...html.matchAll(/id="([^"]+)"/g)].map((m) => m[1]));
  const idRefs = [...appSrc.matchAll(/\$\$?\('#([A-Za-z0-9_-]+)'\)/g)].map((m) => m[1]);
  for (const id of idRefs) {
    if (dynamicIds.has(id)) continue;
    assert.ok(ids.has(id), `app.mjs 引用了 index.html 中不存在的 #${id}`);
  }

  // 2) app.mjs 从各模块具名导入的符号必须真实导出
  const importBlocks = [...appSrc.matchAll(/import\s*\{([^}]+)\}\s*from\s*'(\.[^']+)'/g)];
  assert.ok(importBlocks.length >= 5);
  for (const block of importBlocks) {
    const names = block[1].split(',').map((s) => s.trim()).filter(Boolean).map((s) => s.split(/\s+as\s+/)[0].trim());
    const modPath = path.join(repoRoot, 'src/ui', block[2]);
    const mod = await import(modPath);
    for (const name of names) assert.ok(name in mod, `app.mjs 从 ${block[2]} 导入的 ${name} 不存在`);
  }

  // 3) 页面引用的样式与脚本文件存在
  assert.ok(html.includes('./styles.css'));
  assert.ok(html.includes('./src/ui/app.mjs'));
  assert.ok((await readFile(path.join(repoRoot, 'styles.css'), 'utf8')).length > 1000);
});

test('UI 桩 DOM 全流程：首屏渲染、案例切换、枢轴执行、收尾判定、三类终态与自检', async () => {
  const doc = installDomStub();
  await import('../src/ui/app.mjs'); // 导入即执行启动渲染（默认案例 phase1_ge）
  const htmlOf = (sel) => doc.registry.get(sel)._innerHTML;
  const textOf = (sel) => doc.registry.get(sel).textContent;

  // 首屏：默认案例含人工变量 a₁ 与 Bland 推荐
  assert.ok(htmlOf('#tableauTable').includes('a₁'), '首屏表应显示人工变量列');
  assert.ok(htmlOf('#analysisPanel').includes('Bland 推荐'));
  assert.ok(htmlOf('#standardEvents').includes('人工变量'));

  // 遍历全部案例：通过案例按钮委托载入，根表渲染不得抛错
  for (const c of CASES) {
    clickSelector('#caseButtons', delegatedClick('[data-case]', { dataset: { case: c.id } }));
    assert.ok(htmlOf('#tableauTable').length > 200, `${c.id} 表格未渲染`);
    assert.ok(htmlOf('#historyTree').includes(c.title.slice(0, 4)) || htmlOf('#historyTree').length > 100);
  }

  // ---- 不可行案例：一次 Bland 枢轴后结果面板给出矛盾证书 ----
  clickSelector('#caseButtons', delegatedClick('[data-case]', { dataset: { case: 'infeasible_pair' } }));
  clickSelector('#blandStepBtn', {});
  assert.ok(htmlOf('#resultPanel').includes('不可行 INFEASIBLE'));
  assert.ok(htmlOf('#resultPanel').includes('矛盾'));
  assert.ok(htmlOf('#resultPanel').includes('λ'));

  // ---- 冗余案例：Bland 后出现零值人工全零行 → 显式删行 → 恢复第二阶段 → 最优 z=2 ----
  clickSelector('#caseButtons', delegatedClick('[data-case]', { dataset: { case: 'redundant_equal' } }));
  clickSelector('#blandStepBtn', {});
  assert.ok(htmlOf('#guidancePanel').includes('零值人工基行'));
  assert.ok(htmlOf('#guidancePanel').includes('删除第 2 行（冗余）'));
  clickSelector('#guidancePanel', delegatedClick('[data-guidance]', { dataset: { guidance: 'remove-row', row: '1' } }));
  assert.ok(htmlOf('#historyTree').includes('删除冗余行'));
  assert.ok(htmlOf('#guidancePanel').includes('恢复原目标 z'));
  clickSelector('#guidancePanel', delegatedClick('[data-guidance]', { dataset: { guidance: 'restore-phase2' } }));
  assert.ok(htmlOf('#nodeTitle').includes('进入第二阶段'));
  assert.ok(htmlOf('#historyTree').includes('恢复原目标 z'));
  assert.ok(htmlOf('#guidancePanel').includes('原目标恢复'));
  assert.ok(htmlOf('#resultPanel').includes('最优解 OPTIMAL'));
  assert.ok(htmlOf('#resultPanel').includes('z* = 2'));
  assert.ok(htmlOf('#resultPanel').includes('✓ 满足'));

  // ---- 无界案例：恢复 → Bland 枢轴 → 再 Bland 检出无界射线 ----
  clickSelector('#caseButtons', delegatedClick('[data-case]', { dataset: { case: 'unbounded_ray' } }));
  assert.ok(htmlOf('#guidancePanel').includes('恢复原目标 z'));
  clickSelector('#guidancePanel', delegatedClick('[data-guidance]', { dataset: { guidance: 'restore-phase2' } }));
  clickSelector('#blandStepBtn', {}); // x1 入基
  clickSelector('#blandStepBtn', {}); // x2 列无正系数 → 无界
  assert.ok(htmlOf('#resultPanel').includes('无界 UNBOUNDED'));
  assert.ok(htmlOf('#resultPanel').includes('(1)·t'));
  assert.ok(htmlOf('#resultPanel').includes('相容'));

  // ---- 零值人工基行但结构系数非全零：引导换基（而非删行）→ 恢复 → 最优 z=1 ----
  clickSelector('#caseButtons', delegatedClick('[data-case]', { dataset: { case: 'zero_art_exchange' } }));
  clickSelector('#blandStepBtn', {}); // 首次并列选第 1 行，留下零值人工 a2 与 -x2
  assert.ok(htmlOf('#guidancePanel').includes('不能直接删行'));
  assert.ok(htmlOf('#guidancePanel').includes('最小下标非零元自动换基'));
  clickSelector('#guidancePanel', delegatedClick('[data-guidance]', { dataset: { guidance: 'expel-auto', row: '1' } }));
  assert.ok(htmlOf('#historyTree').includes('人工驱逐'));
  assert.ok(htmlOf('#guidancePanel').includes('恢复原目标 z'));
  clickSelector('#guidancePanel', delegatedClick('[data-guidance]', { dataset: { guidance: 'restore-phase2' } }));
  clickSelector('#blandStepBtn', {}); // 第二阶段若还有改善列则推进；该例恢复后已最优则为 no-op
  assert.ok(htmlOf('#resultPanel').includes('最优解 OPTIMAL'));
  assert.ok(htmlOf('#resultPanel').includes('z* = 1'));

  // ---- 手动选格 → 合法性分析 → 执行枢轴 → 历史树记录手动分支 ----
  clickSelector('#caseButtons', delegatedClick('[data-case]', { dataset: { case: 'prod_plan' } }));
  clickSelector('#guidancePanel', delegatedClick('[data-guidance]', { dataset: { guidance: 'restore-phase2' } }));
  clickSelector('#tableauTable', delegatedClick('button.cell', { dataset: { r: '1', k: '0' } }));
  assert.ok(htmlOf('#analysisPanel').includes('合法枢轴'));
  assert.ok(htmlOf('#analysisPanel').includes('θ='));
  clickSelector('#execPivotBtn', {});
  assert.ok(htmlOf('#historyTree').includes('手动'));
  assert.ok(htmlOf('#tableauTable').includes('last-pivot'));

  // 非法格（非最小比值）应显示非法且执行按钮禁用
  clickSelector('#tableauTable', delegatedClick('button.cell', { dataset: { r: '0', k: '0' } }));
  assert.ok(htmlOf('#analysisPanel').includes('非法枢轴'));

  // ---- 全历史自检按钮 ----
  clickSelector('#verifyBtn', {});
  const report = doc.registry.get('#verifyReport');
  assert.equal(report.hidden, false);
  assert.ok(textOf('#verifyReport').includes('0 错误'), textOf('#verifyReport').slice(0, 300));
});
