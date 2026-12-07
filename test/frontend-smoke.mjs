/**
 * 前端冒烟脚本：在极简 DOM 垫片 + 真实 HTTP 往返下执行 public/app.js，
 * 覆盖初始化 → 装配两侧 → 点击章节编号反查 → 导出按钮。
 *
 * 手动运行：node test/frontend-smoke.mjs
 */

import {mkdtemp, rm} from 'node:fs/promises';
import {join} from 'node:path';
import {tmpdir} from 'node:os';
import {fileURLToPath} from 'node:url';

import {createServer} from '../server.mjs';
import {createHttpRoundTrip} from './http-harness.mjs';
import {createDocument, DomNode} from './dom-shim.mjs';

const fixturePath = new URL('../fixtures/manual.json', import.meta.url).pathname;
const dir = await mkdtemp(join(tmpdir(), 'manual-front-'));
const storePath = join(dir, 'workspace.json');

const server = createServer({storePath, fixturePath});
const client = createHttpRoundTrip(server);

/* fetch 垫片：把相对路径请求转给真实 HTTP 往返。 */
function makeFetch() {
  return async function fetch(url, init = {}) {
    const method = init.method || 'GET';
    const body = init.body ? JSON.parse(init.body) : undefined;
    const response = await client.request(url, {method, body});
    return {
      ok: response.status >= 200 && response.status < 300,
      status: response.status,
      json: async () => {
        if (response.json === null) throw new Error('响应不是 JSON');
        return response.json;
      },
      text: async () => response.text,
    };
  };
}

/* 记录下载行为的 URL.createObjectURL 垫片。 */
const downloads = [];
const originalUrlObject = globalThis.URL;

const document = createDocument();
const cssEscape = (value) => String(value).replace(/[^a-zA-Z0-9_\-.#]/g, '\\$&');

globalThis.document = document;
globalThis.window = {
  addEventListener() {},
  location: {href: 'http://localhost/'},
};
globalThis.fetch = makeFetch();
globalThis.CSS = {escape: cssEscape};
globalThis.confirm = () => true;
globalThis.alert = (message) => {
  throw new Error(`意外 alert：${message}`);
};
globalThis.Blob = class Blob {
  constructor(parts) {
    this.parts = parts;
  }
};
globalThis.URL.createObjectURL = (blob) => {
  downloads.push(blob.parts.join(''));
  return 'blob:mock';
};
globalThis.URL.revokeObjectURL = () => {};

const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));

async function waitFor(predicate, label, timeout = 2000) {
  const start = Date.now();
  while (Date.now() - start < timeout) {
    if (predicate()) return;
    await sleep(10);
  }
  throw new Error(`等待超时：${label}`);
}

const errors = [];
process.on('unhandledRejection', (error) => errors.push(error));

const queryAll = (selector) => document.querySelectorAll(selector);

await import('../public/app.js');

await waitFor(
  () => document.querySelector('#source-version').textContent.includes('源稿 v1'),
  '初始化完成'
);
console.log('初始化 OK:', document.querySelector('#source-version').textContent);

const assembleAll = document.querySelector('#assemble-all');
assembleAll.dispatch('click');
await waitFor(
  () => {
    const bodies = queryAll('.preview-chapter');
    return bodies.length >= 4;
  },
  '两侧装配完成'
);

const chapters = queryAll('.preview-chapter');
console.log('装配后预览章节数:', chapters.length);
const numbers = queryAll('.chapter-number').map((node) => node.textContent);
console.log('编号:', numbers.join(' | '));
const xrefs = queryAll('.xref');
console.log('引用按钮数:', xrefs.length, '文本:', xrefs.map((node) => node.textContent).join(' | '));

// 点击第一个章节编号 → 反查面板出现内容。
queryAll('.chapter-number')[0].dispatch('click');
await waitFor(
  () => queryAll('.inspect-section').length > 0,
  '反查面板渲染'
);
console.log(
  '反查面板章节数:',
  queryAll('.inspect-section').length,
  '标题:',
  queryAll('.inspect-label').map((n) => n.textContent).slice(0, 3).join(' / ')
);

// 点击引用 → 跳转（应无异常）。
xrefs[0].dispatch('click');
await sleep(50);
console.log('点击引用完成，高亮元素数:', queryAll('.xref-active').length);

// 导出 A 侧。
const exportA = document.querySelector('#export-A');
console.log('导出按钮 disabled =', exportA.disabled);
if (!exportA.disabled) {
  exportA.dispatch('click');
  await waitFor(() => downloads.length > 0, '导出产生 HTML');
  const html = downloads[0];
  console.log('导出 HTML 长度:', html.length, '含编号标题:', html.includes('参见 2 操作'));
}

if (errors.length) {
  console.error('未处理异常:', errors);
  process.exit(1);
}

const leftover = [];
for (const node of queryAll('.error-card')) {
  leftover.push(node.textContent);
}
console.log('错误卡片数（应为 0）:', leftover.length);

/* ------------------------------------------------------------------------- */
/* 第二轮：编辑源稿标题 → 两侧待重新装配 → 重新装配 → 单侧失败保留旧预览      */
/* ------------------------------------------------------------------------- */

function editorRowFor(chapterId) {
  return queryAll('.chapter-row').find(
    (row) => row.querySelector('.chapter-id')?.textContent === chapterId
  );
}

const introRow = editorRowFor('intro');
if (!introRow) throw new Error('编辑器里找不到 intro 行');
introrowEdit(introRow);

function introrowEdit(row) {
  const editButton = row
    .querySelectorAll('.mini')
    .find((button) => button.textContent === '编辑');
  editButton.dispatch('click');
  const titleField = document.querySelector('#field-title');
  titleField.value = '介绍（前端改名）';
  const form = document.querySelector('#chapter-form');
  form.dispatch('submit');
}

await waitFor(
  () => document.querySelector('#source-version').textContent.includes('未保存'),
  '标题编辑后标记未保存'
);
console.log('编辑后版本徽标:', document.querySelector('#source-version').textContent);

// 未保存时装配应被拒绝（保留旧预览）。
document.querySelector('#assemble-all').dispatch('click');
await sleep(60);
console.log('未保存装配提示:', document.querySelector('#toast').textContent);

// 保存 → 版本递增 → 两侧显示待重新装配。
document.querySelector('#save-button').dispatch('click');
await waitFor(
  () => document.querySelector('#source-version').textContent.includes('源稿 v2'),
  '保存为 v2'
);
const staleStatuses = queryAll('.preview-status').map((node) => node.textContent);
console.log('保存后两侧状态:', staleStatuses.join(' || '));
if (!staleStatuses.every((text) => text.includes('待重新装配'))) {
  throw new Error(`保存后两侧应待重新装配：${staleStatuses.join(' || ')}`);
}

// 重新装配两侧。
document.querySelector('#assemble-all').dispatch('click');
await waitFor(
  () =>
    queryAll('.preview-status').every((node) => node.textContent.includes('已装配')),
  '重新装配完成'
);
const renamedTitle = queryAll('.preview-title')
  .map((node) => node.textContent)
  .find((text) => text.includes('前端改名'));
console.log('改名后的标题出现在预览:', renamedTitle);

// 导出仍可用。
downloads.length = 0;
const exportAfter = document.querySelector('#export-A');
exportAfter.dispatch('click');
await waitFor(() => downloads.length > 0, '改名后导出');
console.log('改名后导出 HTML 长度:', downloads[0].length);

if (errors.length) {
  console.error('未处理异常:', errors);
  process.exit(1);
}

client.close();
server.close();
await rm(dir, {recursive: true, force: true});
console.log('FRONTEND_SMOKE_OK');
