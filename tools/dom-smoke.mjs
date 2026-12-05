// 临时/可选 DOM 冒烟脚本：用 jsdom 实际执行 app.js 启动与主要交互。
// 它不是 npm test 的一部分（核心测试零依赖，见 tests/）。
// 如需运行：npm install --no-save jsdom && node tools/dom-smoke.mjs
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

let JSDOM, VirtualConsole;
try {
  ({ JSDOM, VirtualConsole } = await import('jsdom'));
} catch {
  console.log('dom-smoke 需要可选依赖 jsdom：npm install --no-save jsdom 后重试。');
  process.exit(0);
}

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));
const html = fs.readFileSync(path.join(root, 'index.html'), 'utf8');

const errors = [];
const vc = new VirtualConsole();
vc.on('jsdomError', (e) => {
  const msg = e.message || String(e);
  if (/getContext|HTMLCanvasElement|Not implemented/.test(msg)) return; // 无 canvas 包时预期的 WebGL 降级
  errors.push('jsdomError: ' + msg);
});
const dom = new JSDOM(html, { url: 'http://127.0.0.1:8080/', pretendToBeVisual: true, virtualConsole: vc });
const { window } = dom;

const setGlobal = (name, value) => {
  try { globalThis[name] = value; }
  catch { Object.defineProperty(globalThis, name, { value, configurable: true, writable: true }); }
};
setGlobal('window', window);
setGlobal('document', window.document);
setGlobal('navigator', window.navigator);
setGlobal('HTMLElement', window.HTMLElement);
setGlobal('Node', window.Node);
setGlobal('Element', window.Element);
setGlobal('Event', window.Event);
setGlobal('CustomEvent', window.CustomEvent);
setGlobal('MouseEvent', window.MouseEvent);
setGlobal('Blob', window.Blob);
setGlobal('URL', window.URL);
setGlobal('localStorage', window.localStorage);
globalThis.requestAnimationFrame = (cb) => setTimeout(() => cb(Date.now()), 16);
globalThis.cancelAnimationFrame = (id) => clearTimeout(id);
globalThis.ResizeObserver = class { observe() {} unobserve() {} disconnect() {} };
window.URL.createObjectURL = () => 'blob:smoke';
window.URL.revokeObjectURL = () => {};
window.HTMLAnchorElement.prototype.click = function () {};
globalThis.fetch = async () => ({ ok: false, json: async () => null });

window.addEventListener('error', (e) => errors.push('window.error: ' + e.message));

await import(path.join(root, 'src', 'app.js'));
await new Promise((r) => setTimeout(r), 300);

const doc = window.document;
const $ = (id) => doc.getElementById(id);
const assert = (cond, msg) => { if (!cond) { errors.push('ASSERT FAIL: ' + msg); console.log('✗ ' + msg); } else console.log('✓ ' + msg); };
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

// 1. 启动：默认一般位置 C4 预设
assert($('generator-table').querySelectorAll('.gen-row').length === 1, '启动渲染 1 个生成元行');
assert($('error-banner').hidden === true, '启动无错误横幅');
assert($('closure-list').querySelectorAll('.closure-row').length === 4, '默认 C4 闭包 4 行');
assert($('orbit-table').querySelectorAll('.orbit-site').length === 4, '默认一般位置轨道 4 个位点');
assert($('canvas-hud').textContent.includes('轨道重数 4'), 'HUD 显示重数 4');
assert($('webgl-fallback').hidden === false, '无 WebGL 时显示降级提示');
assert($('btn-undo').disabled === true, '初始撤销按钮禁用');

// 2. 切到轴上样例预设
const presetBtns = [...doc.querySelectorAll('.preset-btn')];
const axisBtn = presetBtns.find((b) => b.textContent.includes('轴上位置'));
assert(!!axisBtn, '存在“轴上位置”预设按钮');
axisBtn.click();
await sleep(250);
assert($('orbit-table').querySelectorAll('.orbit-site').length === 1, '轴上 C2 预设轨道合并为 1');
assert($('orbit-table').textContent.includes('g1'), '轴上位点列出产生操作 g1');
assert($('transition-banner').textContent.includes('稳定子'), '过渡横幅显示稳定子信息');
assert($('btn-undo').disabled === false, '载入预设后可撤销');

// 3. 分数输入：x 改为 1/12 → 分裂为 2；先 focus 以记录撤销基线
const atomInputs = $('atom-editor').querySelectorAll('.atom-fields input.frac-input');
assert(atomInputs.length === 3, '原子坐标 3 个分数输入');
const xInput = atomInputs[0];
xInput.dispatchEvent(new window.Event('focus'));
xInput.value = '1/12';
xInput.dispatchEvent(new window.Event('input', { bubbles: true }));
xInput.dispatchEvent(new window.Event('change', { bubbles: true }));
await sleep(300);
assert($('orbit-table').querySelectorAll('.orbit-site').length === 2, '离开轴 (1/12,0,1/3) 分裂为 2');
assert($('transition-banner').textContent.includes('分裂'), '识别分裂过渡');

// 4. 撤销回到轴上
$('btn-undo').click();
await sleep(250);
assert($('orbit-table').querySelectorAll('.orbit-site').length === 1, '撤销后回到轴上轨道 1');
assert($('atom-editor').querySelectorAll('.atom-fields input.frac-input')[0].value === '0', '撤销恢复 x=0');
$('btn-redo').click();
await sleep(250);
assert($('orbit-table').querySelectorAll('.orbit-site').length === 2, '重做再次分裂为 2');
$('btn-undo').click();
await sleep(200);

// 5. 添加生成元（达到 2 行），再测试无效输入红框
$('btn-add-gen').click();
await sleep(200);
assert($('generator-table').querySelectorAll('.gen-row').length === 2, '添加生成元后 2 行');
const firstMatrixCell = $('generator-table').querySelector('.gen-row .matrix-grid input');
firstMatrixCell.dispatchEvent(new window.Event('focus'));
firstMatrixCell.value = '1/13';
firstMatrixCell.dispatchEvent(new window.Event('input', { bubbles: true }));
await sleep(300);
assert($('generator-table').querySelector('.gen-row').classList.contains('invalid'), '分母 13 行标记 invalid');
assert($('generator-table').textContent.includes('1/13') && $('generator-table').textContent.includes('超过允许上限'), '错误指出具体单元格与原因');
assert(!$('error-banner').hidden, '无效生成元显示顶部错误横幅');
// 恢复合法值
firstMatrixCell.value = '-1';
firstMatrixCell.dispatchEvent(new window.Event('input', { bubbles: true }));
firstMatrixCell.dispatchEvent(new window.Event('change', { bubbles: true }));
await sleep(300);
assert(!$('generator-table').querySelector('.gen-row').classList.contains('invalid'), '改回合法值后红框消失');

// 6. 占位确认模态
$('accounting-panel').querySelector('button').click();
await sleep(100);
const modal = doc.querySelector('.modal');
assert(!!modal, '占位确认模态打开');
const confirmBtn = [...modal.querySelectorAll('button')].find((b) => b.textContent.includes('确认此解释'));
assert(confirmBtn.disabled === true, '未勾选时确认按钮禁用');
modal.querySelector('.modal-check input').click();
await sleep(50);
assert(confirmBtn.disabled === false, '勾选后可确认');
confirmBtn.click();
await sleep(150);
assert(!doc.querySelector('.modal'), '确认后模态关闭');
assert($('accounting-panel').textContent.includes('已由你确认'), '面板显示已确认状态');

// 7. 核心自测模态
$('btn-selftest').click();
await sleep(1500);
const passRows = doc.querySelectorAll('.st-row.pass').length;
const failRows = doc.querySelectorAll('.st-row.fail').length;
console.log(`自测行：pass=${passRows} fail=${failRows}`);
assert(failRows === 0, '浏览器内核心自测全部通过');
assert(passRows >= 15, `自测断言组数充足（${passRows}）`);
doc.querySelector('.modal-actions button').click();
await sleep(100);

// 8. 保存工程不抛错（stub 了下载）
let saveThrew = null;
try { $('btn-save').click(); } catch (e) { saveThrew = e; }
assert(!saveThrew, '保存工程流程无异常' + (saveThrew ? ': ' + saveThrew.message : ''));

// 9. 闭包行点击送入复合实验室
const firstClosureRow = $('closure-list').querySelector('.closure-row');
firstClosureRow.click();
await sleep(100);
assert(!!$('compose-lab').querySelector('select'), '复合实验室下拉存在');
assert($('compose-lab').textContent.includes('逐项推导'), '复合推导渲染');

console.log('\n==== SMOKE ERRORS ====');
if (errors.length) { console.log(errors.join('\n')); process.exit(1); }
console.log('NO RUNTIME ERRORS');
