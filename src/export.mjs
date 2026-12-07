/**
 * 独立 HTML 导出。无第三方依赖、无 PDF/办公库。
 *
 * 导出的章节编号与引用文字都直接取自同一次装配结果，不重新按标题匹配。
 */

function escapeHtml(value) {
  return String(value ?? '')
    .replaceAll('&', '&amp;')
    .replaceAll('<', '&lt;')
    .replaceAll('>', '&gt;')
    .replaceAll('"', '&quot;')
    .replaceAll("'", '&#39;');
}

function escapeAttribute(value) {
  return escapeHtml(value).replaceAll('\n', '&#10;');
}

function renderBodyNode(node) {
  if (node.type === 'paragraph') {
    return `      <p>${escapeHtml(node.text)}</p>\n`;
  }
  if (node.type === 'ref') {
    if (node.resolvedTarget) {
      return (
        `      <p class="ref-line"><a class="xref" href="#chapter-${escapeAttribute(node.resolvedTarget)}"` +
        ` data-target="${escapeAttribute(node.resolvedTarget)}">${escapeHtml(node.text)}</a></p>\n`
      );
    }
    return (
      `      <p class="ref-line unresolved" data-target="${escapeAttribute(node.target)}">` +
      `${escapeHtml(node.text)}</p>\n`
    );
  }
  return '';
}

function renderChapter(chapter) {
  const level = Math.min(chapter.depth + 1, 6);
  const tag = `h${level}`;
  const body = chapter.body.map(renderBodyNode).join('');
  return (
    `<section class="chapter" id="chapter-${escapeAttribute(chapter.id)}"` +
    ` data-chapter-id="${escapeAttribute(chapter.id)}" data-number="${escapeAttribute(chapter.number)}">\n` +
    `  <${tag}><span class="chapter-number">${escapeHtml(chapter.number)}</span> ` +
    `<span class="chapter-title">${escapeHtml(chapter.title)}</span></${tag}>\n` +
    (body ? `${body}` : '') +
    `</section>\n`
  );
}

export function renderArticleHtml({source, variant, result, sourceVersion}) {
  if (!result || !Array.isArray(result.chapters)) {
    throw new Error('renderArticleHtml 需要一份装配结果（result.chapters）');
  }
  const resolvedReferences = result.references.filter(
    (reference) => reference.resolvedTarget !== null
  );
  if (resolvedReferences.length !== result.references.length) {
    // 导出绝不允许带未解析引用；调用方应已有更具体的错误，这里是最后防线。
    throw new Error('装配结果包含未解析引用，拒绝导出');
  }
  const title = variant && variant.name ? variant.name : '产品变体';
  const optionsText = Object.entries((variant && variant.options) || {})
    .map(([name, value]) => `${name}=${value ? '开' : '关'}`)
    .join('、');
  const chaptersHtml = result.chapters.map(renderChapter).join('\n');

  return `<!doctype html>
<html lang="zh-CN">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>${escapeHtml(title)} · 技术手册</title>
<style>
:root { color-scheme: light; }
body { font-family: -apple-system, "Segoe UI", "PingFang SC", "Microsoft YaHei", sans-serif;
  max-width: 46rem; margin: 3rem auto; padding: 0 1.25rem 4rem; line-height: 1.7; color: #1d232b; }
header { border-bottom: 1px solid #d7dde4; padding-bottom: 1rem; margin-bottom: 2rem; }
header h1 { font-size: 1.6rem; margin: 0 0 .35rem; }
.meta { color: #5b6674; font-size: .82rem; }
section.chapter { margin: 0 0 2rem; }
h1,h2,h3,h4,h5,h6 { margin: 1.8rem 0 .6rem; line-height: 1.35; }
.chapter-number { color: #1f6feb; font-variant-numeric: tabular-nums; }
.chapter-title { font-weight: 650; }
p { margin: .5rem 0; }
a.xref { color: #1f6feb; text-decoration: none; border-bottom: 1px solid rgba(31,111,235,.4); }
a.xref:hover { border-bottom-color: #1f6feb; }
.ref-line.unresolved { color: #b42318; }
:target { background: #fff8c5; }
</style>
</head>
<body>
<header>
  <h1>${escapeHtml(title)}</h1>
  <div class="meta">源稿版本 v${escapeHtml(sourceVersion)} · 选项：${escapeHtml(optionsText || '无')} · 共 ${result.chapters.length} 章</div>
</header>
<main>
${chaptersHtml}</main>
</body>
</html>
`;
}

export default renderArticleHtml;
