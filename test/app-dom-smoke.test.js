/**
 * 页面接线冒烟测试：通过 test/dom-harness.js 加载真实 index.html 与 js/app.js，
 * 在 Node 中脚本化走查首屏示例、两次加料、撤销、歧义约束、方向重分组与单位换算。
 * 领域算法由 chem-core.test.js 全面覆盖；本文件验证 DOM 接线与联动渲染。
 */
const test = require('node:test');
const assert = require('node:assert/strict');
const Chem = require('../js/chem-core.js');
const { boot, text } = require('./dom-harness.js');

test('首屏自动载入水合物示例：配平方程、守恒表与试剂卡联动渲染', () => {
  const { $, $$ } = boot();
  assert.equal($$('#exampleGrid .example-card').length, Chem.EXAMPLES.length + 1);
  assert.deepEqual($$('#reactRows .formula-input').map(i => i.value), ['Na2CO3', 'CaCl2·2H2O']);
  assert.deepEqual($$('#prodRows .formula-input').map(i => i.value), ['CaCO3', 'NaCl', 'H2O']);
  assert.ok(text($('#balanceStatus')).includes('配平成功'));
  const eq = text($('#equationView'));
  assert.ok(eq.includes('Na2CO3') && eq.includes('2NaCl'));
  assert.ok(text($('#balanceTableView')).includes('✓'));

  const cards = $$('#cardsGrid .reagent-card');
  assert.equal(cards.length, 2);
  const naCard = cards.find(c => text(c.querySelector('.card-formula')).includes('Na2CO3'));
  const caCard = cards.find(c => text(c.querySelector('.card-formula')).includes('CaCl'));
  assert.ok(text(naCard.querySelector('.rem-mol')).includes('0.002'));
  assert.ok(text(caCard.querySelector('.rem-mol')).startsWith('0 mol'));
  assert.ok(text(caCard.querySelector('.limit-badge')).includes('限量'));
  assert.equal(caCard.querySelector('.stock-fill').style.width, '0.00%');
  // 活台账：6 种元素 + 电荷 + 总质量 = 8 行，全部精确守恒
  assert.ok(text($('#liveTableView')).includes('全部维度'));
  assert.equal($$('#liveTableView .check-ok').length, 8);
  // 第 1 批已预填
  assert.equal(naCard.querySelector('.add-value').value, '0.005');
  assert.equal(caCard.querySelector('.add-value').value, '0.004');
});

test('两次加料按钮流程：限量切换、批次记录、撤销两级恢复', () => {
  const { $, $$, click } = boot();
  const cards = $$('#cardsGrid .reagent-card');
  const na = cards.find(c => text(c.querySelector('.card-formula')).includes('Na2CO3'));
  const ca = cards.find(c => text(c.querySelector('.card-formula')).includes('CaCl'));

  click($('#addBatchBtn'));
  assert.equal($$('#batchLog > li').length, 1);
  assert.ok(text(na.querySelector('.rem-mol')).includes('0.003'));
  assert.ok(text(ca.querySelector('.rem-mol')).startsWith('0 mol'));
  // 加料框已清空并预填第 2 批（仅 Ca 0.006）
  assert.equal(na.querySelector('.add-value').value, '');
  assert.equal(ca.querySelector('.add-value').value, '0.006');

  click($('#addBatchBtn'));
  assert.equal($$('#batchLog > li').length, 2);
  assert.ok(text(na.querySelector('.rem-mol')).startsWith('0 mol'));
  assert.ok(text(ca.querySelector('.rem-mol')).includes('0.003'));
  assert.ok(text($('#labMsg')).includes('第 2 批'));
  assert.ok(text($('#liveTableView')).includes('全部维度'));

  // 撤销第二次 → 第一批后
  click($('#undoBtn'));
  assert.equal($$('#batchLog > li').length, 1);
  assert.ok(text(na.querySelector('.rem-mol')).includes('0.003'));
  assert.ok(text(ca.querySelector('.rem-mol')).startsWith('0 mol'));
  assert.equal(ca.querySelector('.add-value').value, '0.006'); // 被撤销批回填
  assert.ok(text($('#liveTableView')).includes('全部维度'));

  // 再撤销第一次 → 初始载入后
  click($('#undoBtn'));
  assert.equal($('#undoBtn').disabled, true);
  assert.ok(text(na.querySelector('.rem-mol')).includes('0.002'));
  assert.ok(text($('#liveTableView')).includes('全部维度'));
});

test('一键演示两次加料与日志内撤销按钮可用', () => {
  const { $, $$, click } = boot();
  assert.ok(!$('#demoBatchesBtn').classList.contains('hidden'));
  click($('#demoBatchesBtn'));
  assert.equal($$('#batchLog > li').length, 2);
  const ca = $$('#cardsGrid .reagent-card').find(c => text(c.querySelector('.card-formula')).includes('CaCl'));
  assert.ok(text(ca.querySelector('.rem-mol')).includes('0.003'));
  const logUndo = $('#batchLog [data-log-undo]');
  assert.ok(logUndo);
  click(logUndo);
  assert.equal($$('#batchLog > li').length, 1);
  assert.ok(text($('#liveTableView')).includes('全部维度'));
});

test('歧义示例：显示基解与约束构建器，采用建议配比后得到唯一方程并开放试剂台', () => {
  const { $, $$, click } = boot();
  click($('[data-example="ambiguous"]'));
  assert.ok(text($('#balanceStatus')).includes('2 个独立守恒解'));
  assert.ok($('#constraintPanel').querySelector('.basis-table'));
  assert.ok($('#constraintPanel').querySelector('[data-quick-constraint]'));
  assert.ok($('#labPanel').classList.contains('hidden'));

  click($('#constraintPanel [data-quick-constraint]'));
  assert.ok(text($('#balanceStatus')).includes('配平成功'));
  const terms = $$('#equationView .eq-term').map(text);
  assert.deepEqual(terms, ['4C', '3O2', '2CO', '2CO2']);
  assert.ok(!$('#labPanel').classList.contains('hidden'));
  assert.equal($$('#cardsGrid .reagent-card').length, 2);
  assert.ok(text($('#equationView')).includes('CO : CO2 = 1 : 1'));
});

test('方向冲突示例：解释负系数分组，一键交换分组后配平为 2H2O → 2O2 + 2H2', () => {
  const { $, $$, click } = boot();
  click($('[data-example="direction"]'));
  assert.ok(text($('#balanceStatus')).includes('无法按当前左右方向全部取正系数'));
  assert.ok($('#conflictPanel [data-conflict-action="reorient"]'));
  click($('#conflictPanel [data-conflict-action="reorient"]'));
  assert.ok(text($('#balanceStatus')).includes('配平成功'));
  assert.deepEqual($$('#reactRows .formula-input').map(i => i.value), ['H2O']);
  assert.deepEqual($$('#prodRows .formula-input').map(i => i.value), ['O2', 'H2']);
  assert.deepEqual($$('#equationView .eq-term').map(text), ['2H2O', 'O2', '2H2']);
});

test('离子示例（克输入）：单位换算后 Ag+ 剩余 0.005 mol、质量 0.5393 g', () => {
  const { $, $$, click } = boot();
  click($('[data-example="ionic"]'));
  assert.ok(text($('#balanceStatus')).includes('配平成功'));
  const cards = $$('#cardsGrid .reagent-card');
  const ag = cards.find(c => text(c.querySelector('.card-formula')).includes('Ag'));
  const cl = cards.find(c => text(c.querySelector('.card-formula')).includes('Cl'));
  assert.ok(text(ag.querySelector('.rem-mol')).includes('0.005'));
  assert.ok(text(ag.querySelector('.rem-g')).includes('0.5393'));
  assert.ok(text(cl.querySelector('.rem-mol')).startsWith('0 mol'));
  assert.ok(text($('#liveTableView')).includes('精确守恒'));
});

test('约束构建器：类型切换、手工添加/应用/移除约束', () => {
  const { $, $$, click } = boot();
  click($('[data-example="ambiguous"]'));
  const panel = $('#constraintPanel');

  // 切换到固定系数类型：固定系数区域应显示（harness 验证 class 切换逻辑）
  const kind = $('#cKind');
  kind.value = 'fixed';
  kind.dispatchEvent({ type: 'change', bubbles: true });
  assert.ok(!$('#cFixedBox').classList.contains('hidden'));
  assert.ok($('#cRatioBox').classList.contains('hidden'));
  // 切回配比
  kind.value = 'ratio';
  kind.dispatchEvent({ type: 'change', bubbles: true });
  assert.ok($('#cFixedBox').classList.contains('hidden'));

  // 手工设置 CO:CO2 = 1:1（物种索引 2、3）
  $('#cI').value = '2';
  $('#cJ').value = '3';
  $('#cRa').value = '1';
  $('#cRb').value = '1';
  click(panel.querySelector('[data-constraint-action="add"]'));
  assert.equal(panel.querySelectorAll('.constraint-list li').length, 1);
  assert.ok(text(panel.querySelector('.constraint-list .c-desc')).includes('CO : CO2 = 1 : 1'));

  click(panel.querySelector('[data-constraint-action="apply"]'));
  assert.ok(text($('#balanceStatus')).includes('配平成功'));
  assert.deepEqual($$('#equationView .eq-term').map(text), ['4C', '3O2', '2CO', '2CO2']);

  // 移除约束 → 回到多解状态且试剂台隐藏
  click($('#constraintPanel [data-constraint-remove="0"]'));
  assert.ok(text($('#balanceStatus')).includes('2 个独立守恒解'));
  assert.ok($('#labPanel').classList.contains('hidden'));
});

test('空白台 + 手工配平按钮与添加行按钮接线正常', () => {
  const { $, $$, click } = boot();
  click($('[data-example="__blank"]'));
  assert.equal($$('#reactRows .formula-input').length, 2);
  click($('#balanceBtn'));
  assert.ok(text($('#balanceStatus')).includes('配平成功'));
  assert.deepEqual($$('#equationView .eq-term').map(text), ['2H2', 'O2', '2H2O']);
  const before = $$('#reactRows .formula-row').length;
  click($('[data-add="react"]'));
  assert.equal($$('#reactRows .formula-row').length, before + 1);
});
