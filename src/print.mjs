// src/print.mjs
// 打印 HTML 渲染器：消费 layoutLockedScript 返回的同一份 pages 布局对象，
// 逐页生成显式分页 HTML。行已经在 core.mjs 里定死，这里只做转义与排版，
// 绝不再用 CSS 自动回流/重新合段算第二套结果。
//
// 浏览器端 public/app.js 通过 /print.mjs 导入本模块；server.mjs 的
// GET /api/print 也使用本模块，因此“预览 / 打印 / HTTP 重开后打印”共享同一行序。

import { escapeHtml } from './core.mjs';

const ROW_CLASS = Object.freeze({
  action: 'pr-row pr-action',
  character: 'pr-row pr-character',
  dialogue: 'pr-row pr-dialogue',
  more: 'pr-row pr-more',
  omitted: 'pr-row pr-omitted',
});

function renderRow(row) {
  const cls = ROW_CLASS[row.kind] || 'pr-row';
  const attrs = [
    `data-kind="${escapeHtml(row.kind)}"`,
    `data-block-id="${escapeHtml(row.blockId == null ? '' : row.blockId)}"`,
  ];
  if (Number.isInteger(row.lineIndex)) attrs.push(`data-line-index="${row.lineIndex}"`);
  // 文本放在 <div> 中并保留空白（white-space: pre），空行也输出一个可见行盒。
  return `      <div class="${cls}" ${attrs.join(' ')}>${escapeHtml(row.text)}</div>`;
}

function renderPage(page) {
  const badges = [];
  if (page.continued) badges.push('continued');
  if (page.omitted) badges.push('omitted');
  const body = page.rows.map(renderRow).join('\n');
  return [
    `    <section class="pr-page"`,
    `             data-window-id="${escapeHtml(page.windowId)}"`,
    `             data-label="${escapeHtml(page.label)}"${page.continued ? ' data-continued="1"' : ''}${page.omitted ? ' data-omitted="1"' : ''}>`,
    `      <header class="pr-page-head">`,
    `        <span class="pr-label">${escapeHtml(page.label)}</span>`,
    `        <span class="pr-window">window ${escapeHtml(page.windowId)}${badges.length ? ` · ${badges.join(', ')}` : ''}</span>`,
    `      </header>`,
    `      <div class="pr-body">`,
    body,
    `      </div>`,
    `    </section>`,
  ].join('\n');
}

const PRINT_CSS = `
  @page { size: A4 portrait; margin: 16mm 18mm; }
  * { box-sizing: border-box; }
  html, body { margin: 0; padding: 0; background: #fff; color: #111; }
  body { font-family: ui-monospace, "SF Mono", SFMono-Regular, Menlo, Consolas, "Liberation Mono", "Courier New", monospace; }
  .pr-page {
    position: relative;
    width: 100%;
    min-height: 25.7cm; /* A4 可打印高度近似；仅纸张外观，不参与行界决定 */
    padding: 0 0 6mm 0;
    page-break-after: always;
    break-after: page;
  }
  .pr-page:last-child { page-break-after: auto; break-after: auto; }
  .pr-page-head {
    display: flex; justify-content: space-between; align-items: baseline;
    border-bottom: 1px solid #999; margin-bottom: 4mm; padding-bottom: 1.5mm;
    font-size: 11pt; color: #333;
  }
  .pr-label { font-weight: 700; font-size: 13pt; letter-spacing: 0.08em; }
  .pr-window { font-size: 9pt; color: #666; }
  .pr-body { font-size: 11.5pt; line-height: 1.5; }
  .pr-row { white-space: pre; min-height: 1.5em; }
  .pr-character { font-weight: 700; margin-top: 0.6em; }
  .pr-character:first-child { margin-top: 0; }
  .pr-more { font-weight: 700; text-align: right; }
  .pr-omitted { font-weight: 700; letter-spacing: 0.2em; color: #444; }
  @media screen {
    body { background: #e9e9ee; padding: 12px; }
    .pr-page { background: #fff; padding: 10mm 12mm; margin: 0 auto 14px; box-shadow: 0 1px 6px rgba(0,0,0,.25); max-width: 21cm; }
  }
`;

/**
 * 生成自包含的打印分页 HTML。
 * @param {{pages: Array}} layout layoutLockedScript 的成功结果（或直接传 pages 数组）
 * @param {{title?: string}} [options]
 */
export function renderPrintHtml(layout, options = {}) {
  const pages = Array.isArray(layout) ? layout : layout?.pages;
  if (!Array.isArray(pages)) {
    throw new TypeError('renderPrintHtml 需要 layoutLockedScript 的 {pages} 结果或 pages 数组');
  }
  const title = options.title || 'Locked Script';
  const sheets = pages.map(renderPage).join('\n');
  return `<!doctype html>
<html lang="zh-CN">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>${escapeHtml(title)}</title>
<style>${PRINT_CSS}</style>
</head>
<body>
${sheets}
</body>
</html>
`;
}

/**
 * 从生成的打印 HTML 中按页序提取所有正文行文本（测试与自检用）。
 * 与 core 的 pages 行序一一对应；HTML 转义在此还原。
 */
export function extractPrintRowTexts(html) {
  const texts = [];
  const rowRe = /<div class="pr-row[^"]*"[^>]*>([\s\S]*?)<\/div>/g;
  let match;
  while ((match = rowRe.exec(html)) !== null) {
    texts.push(unescapeHtml(match[1]));
  }
  return texts;
}

export function extractPrintLabels(html) {
  const labels = [];
  const re = /<span class="pr-label">([\s\S]*?)<\/span>/g;
  let m;
  while ((m = re.exec(html)) !== null) labels.push(unescapeHtml(m[1]));
  return labels;
}

function unescapeHtml(s) {
  return s
    .replaceAll('&lt;', '<')
    .replaceAll('&gt;', '>')
    .replaceAll('&quot;', '"')
    .replaceAll('&#39;', "'")
    .replaceAll('&amp;', '&'); // &amp; 最后还原，避免二次解码
}

export default renderPrintHtml;
