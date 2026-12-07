// 粘贴核心：来源协商（fragment -> html -> plain）、受限 HTML 解析、结构保留与表格矩形粘贴。
// 纯 ESM、无外部依赖，浏览器与 Node 均可直接 import。

export const SUPPORTED_FRAGMENT_VERSION = 1;

// 仅允许 http/https/mailto 与相对链接；javascript:/data:/vbscript: 等一律判为危险 URL。
const SAFE_PROTOCOLS = new Set(['http:', 'https:', 'mailto:']);
const SKIP_SUBTREE = new Set(['script', 'style', 'noscript', 'template', 'head', 'meta', 'title', 'link']);
const RAW_TEXT_TAGS = new Set(['script', 'style', 'title', 'textarea']);
const VOID_TAGS = new Set(['br', 'img', 'hr', 'input', 'meta', 'link', 'col', 'area', 'base', 'source']);
const BLOCK_TAGS = new Set(['p', 'div', 'h1', 'h2', 'h3', 'h4', 'h5', 'h6', 'blockquote', 'section', 'article', 'header', 'footer', 'main', 'aside', 'figure', 'figcaption', 'address', 'pre']);
const INLINE_BOLD = new Set(['strong', 'b']);
const INLINE_ITALIC = new Set(['em', 'i']);
const INLINE_TRANSPARENT = new Set(['span', 'font', 'small', 'big', 'sub', 'sup', 'mark', 'abbr', 'cite', 'code', 'kbd', 'samp', 'var', 'time', 'label', 'bdi', 'bdo', 'q', 'del', 'ins', 's', 'strike']);

class HtmlParseError extends Error {
  constructor(code, message) {
    super(message);
    this.name = 'HtmlParseError';
    this.code = code;
  }
}

function makeText(text, marks = []) {
  return { type: 'text', text, marks: marks.map((m) => ({ ...m })) };
}

function makeParagraph(children = []) {
  return { type: 'paragraph', children };
}

function cloneNode(node) {
  return globalThis.structuredClone(node);
}

// ---------------------------------------------------------------------------
// HTML 实体解码：扫描原始字符串、非重叠替换，输出中的 & 不会被二次解码。
// ---------------------------------------------------------------------------
const NAMED_ENTITIES = {
  amp: '&', lt: '<', gt: '>', quot: '"', apos: "'", nbsp: ' ',
  copy: '©', reg: '®', trade: '™', hellip: '…', mdash: '—', ndash: '–',
  lsquo: '‘', rsquo: '’', ldquo: '“', rdquo: '”', times: '×', divide: '÷',
};

export function decodeEntities(input) {
  return input.replace(/&(#x[0-9a-f]+|#[0-9]+|[a-z][a-z0-9]*);/gi, (whole, code) => {
    if (code[0] === '#') {
      let cp;
      if (code[1] === 'x' || code[1] === 'X') {
        cp = parseInt(code.slice(2), 16);
      } else {
        cp = parseInt(code.slice(1), 10);
      }
      if (!Number.isFinite(cp) || cp < 0 || cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff)) {
        return whole; // 非法码位：保留原文
      }
      return String.fromCodePoint(cp);
    }
    const named = NAMED_ENTITIES[code.toLowerCase()];
    return named === undefined ? whole : named;
  });
}

function safeUrl(raw) {
  if (raw === undefined || raw === null) return null;
  // 先剥控制字符，防 java\tscript: 这类混淆；再判断协议。
  const s = String(raw).replace(/[\x00-\x1f]/g, '').trim();
  if (!s) return null;
  const m = /^([a-z][a-z0-9+.-]*):/i.exec(s);
  if (!m) return s; // 相对 URL、锚点、协议相对地址之外的本地路径
  const proto = m[1].toLowerCase() + ':';
  return SAFE_PROTOCOLS.has(proto) ? s : null;
}

// ---------------------------------------------------------------------------
// 受限词法分析：不执行任何脚本，只切出文本/标签/注释 token。
// ---------------------------------------------------------------------------
function parseAttrs(str) {
  const attrs = [];
  const re = /([a-zA-Z_:][-a-zA-Z0-9_:.]*)(\s*=\s*(?:"([^"]*)"|'([^']*)'|[^\s"'>]+))?/g;
  let m;
  while ((m = re.exec(str)) !== null) {
    // 属性值在词法层解码一次实体，后续不再解码。
    const raw = m[3] ?? m[4] ?? m[5] ?? '';
    attrs.push({ name: m[1].toLowerCase(), value: decodeEntities(raw) });
  }
  return attrs;
}

function tokenizeHtml(html) {
  const tokens = [];
  let i = 0;
  const pushText = (s) => {
    if (s) {
      const last = tokens[tokens.length - 1];
      if (last && last.type === 'text') last.value += s;
      else tokens.push({ type: 'text', value: s });
    }
  };
  while (i < html.length) {
    const lt = html.indexOf('<', i);
    if (lt === -1) { pushText(html.slice(i)); break; }
    if (lt > i) pushText(html.slice(i, lt));
    if (html.startsWith('<!--', lt)) {
      const end = html.indexOf('-->', lt + 4);
      i = end === -1 ? html.length : end + 3;
      continue; // 注释整体丢弃
    }
    if (html[lt + 1] === '!') {
      const gt = html.indexOf('>', lt); // <!doctype ...>
      i = gt === -1 ? html.length : gt + 1;
      continue;
    }
    const gt = html.indexOf('>', lt);
    if (gt === -1) { pushText(html.slice(lt)); break; }
    const raw = html.slice(lt + 1, gt);
    i = gt + 1;
    const closeMatch = /^\/\s*([a-zA-Z][a-zA-Z0-9-]*)/.exec(raw);
    if (closeMatch) {
      tokens.push({ type: 'close', tag: closeMatch[1].toLowerCase() });
      continue;
    }
    const openMatch = /^\s*([a-zA-Z][a-zA-Z0-9-]*)/.exec(raw);
    if (!openMatch) {
      // 游离的 '<' 只按单个文本字符处理，剩余内容（含后续闭合标签）继续正常词法分析。
      pushText('<');
      i = lt + 1;
      continue;
    }
    const tag = openMatch[1].toLowerCase();
    const attrs = parseAttrs(raw.slice(openMatch[0].length));
    const selfClosing = raw.trim().endsWith('/') || VOID_TAGS.has(tag);
    tokens.push({ type: 'open', tag, attrs, selfClosing });

    // raw-text 元素：内容按原始文本吞到对应闭合标签，内部任何标签/实体都不解析。
    if (!selfClosing && RAW_TEXT_TAGS.has(tag)) {
      const closeRe = new RegExp(`</\\s*${tag}\\s*>`, 'i');
      const rest = html.slice(i);
      const m = closeRe.exec(rest);
      tokens.push({ type: 'rawtext', tag, value: m ? rest.slice(0, m.index) : rest });
      i = m ? i + m.index + m[0].length : html.length;
    }
  }
  return tokens;
}

// 把 token 流整理成一棵简易 DOM（script/style/noscript 等子树不进入，事件属性在转换层剥离）。
function buildDom(tokens, warnings) {
  const root = { tag: '#root', attrs: [], children: [] };
  const stack = [root];
  const top = () => stack[stack.length - 1];

  const autoClose = { li: ['li'], tr: ['tr'], td: ['td', 'th'], th: ['td', 'th'], option: ['option'] };
  let skipDepth = 0;
  let skipTag = null;
  for (let t = 0; t < tokens.length; t++) {
    const tok = tokens[t];
    if (skipDepth > 0) {
      // 正在跳过的子树：rawtext token 已连同闭合标签一起被词法器消费，直接复位；
      // 同名嵌套开标签加深，匹配闭标签减深，其余 token 全部忽略。
      if (tok.type === 'rawtext' && tok.tag === skipTag) {
        skipDepth = 0;
        skipTag = null;
      } else if (tok.type === 'open' && !tok.selfClosing && tok.tag === skipTag) {
        skipDepth++;
      } else if (tok.type === 'close' && tok.tag === skipTag) {
        skipDepth--;
        if (skipDepth === 0) skipTag = null;
      }
      continue;
    }
    if (tok.type === 'text') {
      top().children.push({ type: 'text', value: tok.value });
      continue;
    }
    if (tok.type === 'rawtext') {
      // textarea 的原始文字保留；script/style/title 等内容整体丢弃。
      if (tok.tag === 'textarea') top().children.push({ type: 'text', value: tok.value });
      else warnings.push({ code: 'removed_unsafe_element', message: `已移除 <${tok.tag}> 及其全部内容（脚本/样式绝不进入文档）` });
      continue;
    }
    if (tok.type === 'close') {
      let idx = -1;
      for (let k = stack.length - 1; k >= 1; k--) {
        if (stack[k].tag === tok.tag) { idx = k; break; }
      }
      if (idx !== -1) stack.length = idx; // 容忍未闭合标签
      continue;
    }
    // open
    if (SKIP_SUBTREE.has(tok.tag)) {
      warnings.push({ code: 'removed_unsafe_element', message: `已移除 <${tok.tag}> 及其全部内容（脚本/样式绝不进入文档）` });
      if (!tok.selfClosing) { skipDepth = 1; skipTag = tok.tag; } // rawtext token 随后也一并跳过
      continue;
    }
    const rules = autoClose[tok.tag];
    if (rules && top().tag === rules[0]) stack.pop();
    const el = { type: 'element', tag: tok.tag, attrs: tok.attrs, children: [] };
    top().children.push(el);
    if (!tok.selfClosing) stack.push(el);
  }
  return root;
}

// ---------------------------------------------------------------------------
// DOM -> 文档块树。inlineMarks 沿递归传递，文本落盘时实体只解码这一次。
// ---------------------------------------------------------------------------
class Converter {
  constructor(warnings) {
    this.warnings = warnings;
    this.warned = new Set();
  }

  warn(code, message) {
    if (!this.warned.has(code)) {
      this.warned.add(code);
      this.warnings.push({ code, message });
    }
  }

  // 安全事件（危险 URL、事件属性）逐条记录，不去重。
  warnSecurity(code, message) {
    this.warnings.push({ code, message });
  }

  // 取安全属性；事件属性与 style/class 等不支持样式在此剥离并登记。
  cleanAttrs(el) {
    const out = {};
    for (const a of el.attrs) {
      if (/^on/i.test(a.name)) {
        this.warnSecurity('removed_event_attribute', `已剥离事件属性 ${a.name}，粘贴数据不执行脚本`);
        continue;
      }
      if (a.name === 'style' || a.name === 'class' || a.name === 'align' || a.name === 'color' || a.name === 'bgcolor') {
        this.warn('dropped_unsupported_style', `已丢弃不支持的样式属性 ${a.name}（文字保留）`);
        continue;
      }
      out[a.name] = a.value;
    }
    return out;
  }

  collectBlocks(nodes) {
    const blocks = [];
    let seg = []; // 当前隐式段落的文本片段
    const flush = () => {
      if (seg.length) {
        blocks.push(makeParagraph(this.segmentsToTextNodes(seg)));
        seg = [];
      }
    };
    const walkInline = (list, marks) => {
      for (const n of list) {
        if (n.type === 'text') {
          const decoded = decodeEntities(n.value);
          if (decoded) seg.push({ text: decoded, marks: marks.slice() });
          continue;
        }
        const tag = n.tag;
        if (SKIP_SUBTREE.has(tag)) continue; // buildDom 已吞掉，双保险
        const attrs = this.cleanAttrs(n);
        if (INLINE_BOLD.has(tag)) { walkInline(n.children, marks.concat([{ type: 'bold' }])); continue; }
        if (INLINE_ITALIC.has(tag)) { walkInline(n.children, marks.concat([{ type: 'italic' }])); continue; }
        if (tag === 'u' || tag === 'ins' || tag === 's' || tag === 'strike' || tag === 'del') {
          this.warn('dropped_text_decoration', `已丢弃 <${tag}> 文字装饰样式（文字保留）`);
          walkInline(n.children, marks);
          continue;
        }
        if (INLINE_TRANSPARENT.has(tag)) {
          if (tag === 'font') this.warn('dropped_unsupported_style', '已丢弃 font 字号/颜色（文字保留）');
          walkInline(n.children, marks);
          continue;
        }
        if (tag === 'a') {
          const url = safeUrl(attrs.href);
          if (url) {
            walkInline(n.children, marks.concat([{ type: 'link', href: url }]));
          } else {
            this.warnSecurity('removed_dangerous_url', `已移除危险或不允许的链接地址（${String(attrs.href ?? '').slice(0, 40)}），链接文字保留`);
            walkInline(n.children, marks);
          }
          continue;
        }
        if (tag === 'br') { flush(); continue; }
        if (VOID_TAGS.has(tag)) {
          this.warn('dropped_void_element', `已丢弃不支持的空元素 <${tag}>（无文字可保留）`);
          continue;
        }
        // 行内上下文里出现块级元素：先收尾当前段落，再按块处理。
        flush();
        blocks.push(...this.collectBlocks([n]));
      }
    };

    for (const n of nodes) {
      if (n.type === 'text') {
        const decoded = decodeEntities(n.value);
        if (decoded) seg.push({ text: decoded, marks: [] });
        continue;
      }
      const tag = n.tag;
      if (SKIP_SUBTREE.has(tag)) continue;
      this.cleanAttrs(n); // 顶层块属性同样清洗并登记

      if (INLINE_BOLD.has(tag) || INLINE_ITALIC.has(tag) || INLINE_TRANSPARENT.has(tag)
          || tag === 'a' || tag === 'br' || tag === 'u' || tag === 'ins' || tag === 's'
          || tag === 'strike' || tag === 'del' || VOID_TAGS.has(tag)) {
        walkInline([n], []);
        continue;
      }
      if (BLOCK_TAGS.has(tag)) {
        flush();
        if (/^h[1-6]$/.test(tag)) this.warn('dropped_heading_style', '标题级别无法表达，已转为普通段落（文字与粗体保留）');
        if (tag === 'pre') this.warn('dropped_pre_formatting', '预格式化样式丢弃，按段落与换行保留文字');
        const inner = this.collectBlocks(n.children);
        blocks.push(...(inner.length ? inner : [makeParagraph([])]));
        continue;
      }
      if (tag === 'ul' || tag === 'ol') {
        flush();
        blocks.push(this.buildList(n, tag === 'ol'));
        continue;
      }
      if (tag === 'table') {
        flush();
        blocks.push(this.buildTable(n));
        continue;
      }
      // 未知块标签：透明处理，保留其子结构。
      this.warn('dropped_unknown_tag', `未知标签 <${tag}> 已展开为其子内容`);
      flush();
      blocks.push(...this.collectBlocks(n.children));
    }
    flush();
    return blocks;
  }

  buildList(el, ordered) {
    const items = [];
    for (const child of el.children) {
      if (child.type !== 'element' || child.tag !== 'li') continue;
      this.cleanAttrs(child);
      const inner = this.collectBlocks(child.children);
      const ensured = inner.length ? inner : [makeParagraph([])];
      items.push({ type: 'listItem', children: ensured });
    }
    return { type: 'list', ordered, children: items };
  }

  buildTable(el) {
    // tbody/thead/tfoot 与 table 直接子节点统一摊平为 tr 序列。
    const collectRows = (nodes) => {
      const out = [];
      for (const n of nodes) {
        if (n.type !== 'element') continue;
        if (n.tag === 'tr') out.push(n);
        else if (n.tag === 'tbody' || n.tag === 'thead' || n.tag === 'tfoot') out.push(...collectRows(n.children));
      }
      return out;
    };
    const rows = [];
    let expected = null;
    for (const tr of collectRows(el.children)) {
      const cells = [];
      for (const cell of tr.children) {
        if (cell.type !== 'element' || (cell.tag !== 'td' && cell.tag !== 'th')) continue;
        const spanAttr = cell.attrs.find((a) => a.name === 'rowspan' || a.name === 'colspan');
        if (spanAttr && spanAttr.value !== '1') {
          // 第一版不支持合并单元格：明确报错，由上层退回纯文本，绝不悄悄重复填充。
          throw new HtmlParseError('merged_cells_unsupported',
            'HTML 含 rowspan/colspan 合并单元格，本版不支持；请显式改选纯文本来源');
        }
        this.cleanAttrs(cell);
        if (cell.tag === 'th') this.warn('dropped_heading_style', '表头单元格按普通单元格处理（文字保留）');
        const inner = this.collectBlocks(cell.children);
        cells.push({ type: 'cell', children: inner.length ? inner : [makeParagraph([])] });
      }
      if (!cells.length) continue;
      if (expected === null) expected = cells.length;
      if (cells.length !== expected) {
        throw new HtmlParseError('ragged_table', `表格行列数不齐（首行 ${expected} 列，当前 ${cells.length} 列），无法表达为规则矩阵`);
      }
      rows.push({ type: 'row', children: cells });
    }
    if (!rows.length) throw new HtmlParseError('empty_table', 'HTML 表格没有任何有效行列');
    return { type: 'table', children: rows };
  }

  segmentsToTextNodes(segments) {
    const nodes = [];
    for (const s of segments) {
      if (!s.text) continue;
      const key = JSON.stringify(s.marks);
      const last = nodes[nodes.length - 1];
      if (last && JSON.stringify(last.marks) === key) last.text += s.text;
      else nodes.push(makeText(s.text, s.marks));
    }
    return nodes;
  }
}

export function parseHtml(html, warnings = []) {
  if (typeof html !== 'string' || !html.trim()) {
    throw new HtmlParseError('empty_html', 'HTML 来源为空');
  }
  const tokens = tokenizeHtml(html);
  const dom = buildDom(tokens, warnings);
  const converter = new Converter(warnings);
  const blocks = converter.collectBlocks(dom.children);
  if (!blocks.length) throw new HtmlParseError('no_structure', 'HTML 未解析出任何可表达结构');
  return blocks;
}

// ---------------------------------------------------------------------------
// 纯文本：换行分行、tab 分列；含 tab 即生成表格，否则每行一个段落。
// ---------------------------------------------------------------------------
export function parsePlain(plain) {
  const text = String(plain).replace(/\r\n?/g, '\n');
  const lines = text.split('\n');
  const tabular = lines.some((l) => l.includes('\t'));
  if (!tabular) {
    return lines.map((l) => makeParagraph([makeText(l)]));
  }
  const matrix = lines.map((l) => l.split('\t'));
  const width = Math.max(...matrix.map((r) => r.length));
  const rows = matrix.map((cols) => ({
    type: 'row',
    children: Array.from({ length: width }, (_, c) => ({
      type: 'cell',
      children: [makeParagraph([makeText(cols[c] ?? '')])],
    })),
  }));
  return [{ type: 'table', children: rows }];
}

// ---------------------------------------------------------------------------
// 自有 fragment 的 schema 校验：版本与结构都兼容才允许采用。
// ---------------------------------------------------------------------------
const VALID_MARKS = new Set(['bold', 'italic', 'link']);

function validateNode(node, depth, pathLabel) {
  if (!node || typeof node !== 'object' || typeof node.type !== 'string') {
    return `${pathLabel} 不是合法节点`;
  }
  switch (node.type) {
    case 'text': {
      if (typeof node.text !== 'string') return `${pathLabel}.text 必须是字符串`;
      if (!Array.isArray(node.marks)) return `${pathLabel}.marks 必须是数组`;
      for (const m of node.marks) {
        if (!m || !VALID_MARKS.has(m.type)) return `${pathLabel} 含未知 mark 类型`;
        if (m.type === 'link' && (typeof m.href !== 'string' || !m.href)) return `${pathLabel} 链接缺少 href`;
      }
      return null;
    }
    case 'paragraph': {
      if (!Array.isArray(node.children)) return `${pathLabel}.children 必须是数组`;
      return node.children.map((c, i) => validateNode(c, depth + 1, `${pathLabel}.children[${i}]`)).find(Boolean) ?? null;
    }
    case 'list':
      if (typeof node.ordered !== 'boolean') return `${pathLabel}.ordered 必须是布尔值`;
      if (!Array.isArray(node.children) || !node.children.every((c) => c && c.type === 'listItem')) {
        return `${pathLabel} 只能包含 listItem`;
      }
      break;
    case 'listItem':
      if (!Array.isArray(node.children)) return `${pathLabel}.children 必须是数组`;
      break;
    case 'table':
      if (!Array.isArray(node.children) || !node.children.every((c) => c && c.type === 'row')) {
        return `${pathLabel} 只能包含 row`;
      }
      break;
    case 'row':
      if (!Array.isArray(node.children) || !node.children.every((c) => c && c.type === 'cell')) {
        return `${pathLabel} 只能包含 cell`;
      }
      break;
    case 'cell':
      if (!Array.isArray(node.children) || !node.children.every((c) => c && c.type === 'paragraph')) {
        return `${pathLabel} 只能包含 paragraph`;
      }
      break;
    default:
      return `${pathLabel} 含未知节点类型 ${node.type}`;
  }
  if (node.type !== 'text' && Array.isArray(node.children)) {
    for (let i = 0; i < node.children.length; i++) {
      const err = validateNode(node.children[i], depth + 1, `${pathLabel}.children[${i}]`);
      if (err) return err;
    }
  }
  return null;
}

export function validateFragment(fragment) {
  if (!fragment || typeof fragment !== 'object') return { ok: false, reason: 'fragment 不是对象' };
  if (fragment.version !== SUPPORTED_FRAGMENT_VERSION) {
    return { ok: false, reason: `fragment.version=${fragment.version}，本原型仅支持版本 ${SUPPORTED_FRAGMENT_VERSION}` };
  }
  if (!Array.isArray(fragment.nodes)) return { ok: false, reason: 'fragment.nodes 必须是数组' };
  for (let i = 0; i < fragment.nodes.length; i++) {
    const err = validateNode(fragment.nodes[i], 0, `nodes[${i}]`);
    if (err) return { ok: false, reason: err };
  }
  return { ok: true };
}

// ---------------------------------------------------------------------------
// 来源协商：fragment -> html -> plain，每次退回都带原因 warning。
// ---------------------------------------------------------------------------
function negotiate(clipboard) {
  const warnings = [];
  if (clipboard && clipboard.fragment) {
    const v = validateFragment(clipboard.fragment);
    if (v.ok) {
      return { source: 'fragment', nodes: clipboard.fragment.nodes.map(cloneNode), warnings };
    }
    warnings.push({ code: 'fragment_incompatible', message: `自有片段不可用，退回 HTML：${v.reason}` });
  } else {
    warnings.push({ code: 'fragment_missing', message: '剪贴板没有 application/x-local-fragment，退回 HTML' });
  }

  if (clipboard && typeof clipboard.html === 'string' && clipboard.html.trim()) {
    try {
      const nodes = parseHtml(clipboard.html, warnings);
      return { source: 'html', nodes, warnings };
    } catch (err) {
      const code = err instanceof HtmlParseError ? err.code : 'html_parse_failed';
      warnings.push({
        code: 'html_unusable',
        message: `HTML 来源不可用，退回纯文本：${err.message}`,
        detail: { reason: code },
      });
    }
  } else {
    warnings.push({ code: 'html_missing', message: '剪贴板没有 text/html，退回纯文本' });
  }

  if (clipboard && typeof clipboard.plain === 'string') {
    const nodes = parsePlain(clipboard.plain);
    warnings.push({ code: 'plain_fallback', message: '本次采用 text/plain，富文本样式已丢弃，仅保留文字、换行与制表分列' });
    return { source: 'plain', nodes, warnings };
  }
  return { source: null, nodes: null, warnings, fatal: { code: 'no_usable_source', message: '三种来源均不可用，粘贴被拒绝' } };
}

// ---------------------------------------------------------------------------
// 路径与选区工具
// ---------------------------------------------------------------------------
function resolvePath(root, path) {
  if (!Array.isArray(path) || !path.length) return { error: { code: 'bad_target', message: 'target.path 必须是非空索引路径' } };
  let node = root;
  for (const idx of path) {
    if (!node || !Array.isArray(node.children) || !Number.isInteger(idx) || idx < 0 || idx >= node.children.length) {
      return { error: { code: 'bad_target', message: `路径越界：${JSON.stringify(path)}` } };
    }
    node = node.children[idx];
  }
  return { node };
}

// Unicode 码点偏移 -> UTF-16 偏移（DOM/JS 字符串按 UTF-16 计长）。
function cpToUtf16(text, cpOffset) {
  let cp = 0;
  let utf16 = 0;
  for (const ch of text) {
    if (cp >= cpOffset) return utf16;
    cp += 1;
    utf16 += ch.length;
  }
  return utf16;
}

function flattenParagraph(paragraph) {
  const segs = [];
  for (const t of paragraph.children) {
    if (t.type !== 'text') continue;
    segs.push({ text: t.text, marks: t.marks.map((m) => ({ ...m })) });
  }
  return segs;
}

function segmentsToParagraph(segs) {
  const nodes = [];
  for (const s of segs) {
    if (!s.text) continue;
    const key = JSON.stringify(s.marks);
    const last = nodes[nodes.length - 1];
    if (last && JSON.stringify(last.marks) === key) last.text += s.text;
    else nodes.push(makeText(s.text, s.marks));
  }
  return makeParagraph(nodes);
}

// 段落目标：单段落片段走行内插入，多块片段拆分目标段落。
function applyToParagraph(doc, path, selection, incoming) {
  const resolved = resolvePath(doc, path);
  if (resolved.error) return { error: resolved.error };
  const paragraph = resolved.node;
  if (paragraph.type !== 'paragraph') {
    return { error: { code: 'bad_target', message: `路径指向 ${paragraph.type}，不是段落` } };
  }
  const start = selection?.start;
  const end = selection?.end;
  const fullText = flattenParagraph(paragraph).map((s) => s.text).join('');
  const cpLen = Array.from(fullText).length;
  if (!Number.isInteger(start) || !Number.isInteger(end) || start < 0 || end < start || end > cpLen) {
    return { error: { code: 'selection_out_of_range', message: `选区超出段落范围（0..${cpLen}）` } };
  }
  const u16Start = cpToUtf16(fullText, start);
  const u16End = cpToUtf16(fullText, end);

  // 把现有段落切成前/后两段（按 UTF-16 切，代理对保持完整因为边界来自码点偏移）。
  const before = [];
  const after = [];
  let cursor = 0;
  for (const seg of flattenParagraph(paragraph)) {
    const segStart = cursor;
    const segEnd = cursor + seg.text.length;
    if (segEnd <= u16Start) before.push({ ...seg, marks: seg.marks.map((m) => ({ ...m })) });
    else if (segStart >= u16End) after.push({ ...seg, marks: seg.marks.map((m) => ({ ...m })) });
    else {
      if (u16Start > segStart) before.push({ text: seg.text.slice(0, u16Start - segStart), marks: seg.marks.map((m) => ({ ...m })) });
      if (u16End < segEnd) after.push({ text: seg.text.slice(u16End - segStart), marks: seg.marks.map((m) => ({ ...m })) });
    }
    cursor = segEnd;
  }

  const parentPath = path.slice(0, -1);
  const index = path[path.length - 1];
  let parent = doc;
  for (const idx of parentPath) parent = parent.children[idx];

  const inlineInsert = incoming.length === 1 && incoming[0].type === 'paragraph'
    ? incoming[0].children.map(cloneNode)
    : null;

  if (inlineInsert) {
    const segs = [...before, ...inlineInsert.map((t) => ({ text: t.text, marks: t.marks.map((m) => ({ ...m })) })), ...after];
    parent.children[index] = segmentsToParagraph(segs);
    return { ok: true };
  }

  const replacement = [];
  if (before.some((s) => s.text)) replacement.push(segmentsToParagraph(before));
  replacement.push(...incoming.map(cloneNode));
  if (after.some((s) => s.text)) replacement.push(segmentsToParagraph(after));
  parent.children.splice(index, 1, ...replacement);
  return { ok: true };
}

// 把片段整理成矩阵：cell 内容必须是段落数组。
function toMatrix(nodes) {
  if (nodes.length === 1 && nodes[0].type === 'table') {
    return nodes[0].children.map((row) => row.children.map((cell) => cell.children.map(cloneNode)));
  }
  if (nodes.length === 1 && nodes[0].type === 'paragraph') {
    return [[[cloneNode(nodes[0])]]];
  }
  return null; // 列表/多块结构不能塞进单元格
}

function tableDims(table) {
  const rows = table.children.length;
  const cols = Math.max(0, ...table.children.map((r) => r.children.length));
  return { rows, cols };
}

// 表格目标：1x1 铺满；多格同形或折叠光标处扩展；不合规直接拒绝、文档不变。
function applyToTable(doc, path, selection, incoming) {
  const resolved = resolvePath(doc, path);
  if (resolved.error) return { error: resolved.error };
  const table = resolved.node;
  if (table.type !== 'table') {
    return { error: { code: 'bad_target', message: `路径指向 ${table.type}，不是表格` } };
  }
  const matrix = toMatrix(incoming);
  if (!matrix) {
    return { error: { code: 'cell_content_unsupported', message: '只有表格片段或单个段落能粘贴进表格；列表等结构请改选纯文本来源' } };
  }
  const m = matrix.length;
  const n = matrix[0].length;
  if (matrix.some((row) => row.length !== n)) {
    return { error: { code: 'fragment_not_rectangular', message: '片段表格行列不齐，无法作为矩形矩阵粘贴（文档未改动）' } };
  }
  if (!Array.isArray(selection?.start) || !Array.isArray(selection?.end)
      || selection.start.length !== 2 || selection.end.length !== 2) {
    return { error: { code: 'bad_target', message: '表格选区必须是 [row, col] 形式的 start/end' } };
  }
  const r1 = Math.min(selection.start[0], selection.end[0]);
  const r2 = Math.max(selection.start[0], selection.end[0]);
  const c1 = Math.min(selection.start[1], selection.end[1]);
  const c2 = Math.max(selection.start[1], selection.end[1]);
  const dims = tableDims(table);
  const collapsed = r1 === r2 && c1 === c2;
  if (r1 < 0 || c1 < 0 || r2 >= dims.rows || c2 >= dims.cols) {
    return { error: { code: 'selection_out_of_range', message: '表格选区越界' } };
  }
  const selRows = r2 - r1 + 1;
  const selCols = c2 - c1 + 1;

  if (!collapsed && !(m === 1 && n === 1) && (m !== selRows || n !== selCols)) {
    return {
      error: {
        code: 'shape_mismatch',
        message: `片段 ${m}x${n} 与选区 ${selRows}x${selCols} 不同形，已拒绝粘贴（文档未改动）`,
        detail: { fragment: [m, n], selection: [selRows, selCols] },
      },
    };
  }

  // 折叠光标：按需扩展行列，使片段放得下。
  if (collapsed) {
    const needRows = r1 + m;
    const needCols = c1 + n;
    while (table.children.length < needRows) {
      table.children.push({ type: 'row', children: Array.from({ length: Math.max(dims.cols, needCols) }, () => ({ type: 'cell', children: [makeParagraph([])] })) });
    }
    if (needCols > dims.cols) {
      for (const row of table.children) {
        while (row.children.length < needCols) row.children.push({ type: 'cell', children: [makeParagraph([])] });
      }
    }
  }

  // 折叠光标按片段尺寸落格；矩形选区按选区尺寸走，1x1 片段每格取 matrix[0][0] 铺满。
  const writeRows = collapsed ? m : selRows;
  const writeCols = collapsed ? n : selCols;
  for (let r = 0; r < writeRows; r++) {
    for (let c = 0; c < writeCols; c++) {
      const content = (m === 1 && n === 1) ? matrix[0][0] : matrix[r][c];
      const targetCell = table.children[r1 + r].children[c1 + c];
      targetCell.children = content.map(cloneNode);
    }
  }
  return { ok: true };
}

// ---------------------------------------------------------------------------
// 对外主入口
// ---------------------------------------------------------------------------
export function pasteDocument({ document, target, clipboard } = {}) {
  if (!document || document.type !== 'doc' || !Array.isArray(document.children)) {
    return { document, source: null, warnings: [], errors: [{ code: 'bad_document', message: 'document 必须是 doc 树根节点' }] };
  }
  if (!target || target.version !== document.version) {
    return {
      document,
      source: null,
      warnings: [],
      errors: [{ code: 'version_stale', message: '目标版本已改变，请刷新目标后重试（本次未插入任何内容）' }],
    };
  }

  const deal = negotiate(clipboard);
  if (deal.fatal) {
    return { document, source: null, warnings: deal.warnings, errors: [deal.fatal] };
  }

  // 先复制再改动：任何拒绝都返回原始文档，输入对象绝不被修改。
  const nextDoc = cloneNode(document);
  nextDoc.version = document.version + 1;
  const resolved = resolvePath(nextDoc, target.path);
  if (resolved.error) {
    return { document, source: deal.source, warnings: deal.warnings, errors: [resolved.error] };
  }
  const result = resolved.node.type === 'table'
    ? applyToTable(nextDoc, target.path, target.selection, deal.nodes)
    : applyToParagraph(nextDoc, target.path, target.selection, deal.nodes);
  if (result.error) {
    return { document, source: deal.source, warnings: deal.warnings, errors: [result.error] };
  }
  return { document: nextDoc, source: deal.source, warnings: deal.warnings, errors: [] };
}
