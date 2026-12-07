// ICU 子集消息的解析、分析与渲染。仅使用 Node 内置能力，绝不用 eval 解释消息。
//
// 语法（与 INPUTS.md 固定规则一致）：
//   文本 | {name} | {name, select, key {...} other {...}}
//        | {n, plural, offset:1 =0 {...} one {...} other {...}}
//        | <slot>...</slot>          —— 命名富文本槽，不允许属性
//   ''           —— 字面单引号
//   '...'        —— 单引号包围的内容按字面文本，未闭合报错
//   #            —— 仅在最近一层 plural 分支内表示 n-offset，否则为字面文本

const PLURAL_CATEGORIES = new Set(['zero', 'one', 'two', 'few', 'many', 'other']);
const NAME_START = /[A-Za-z_]/;
const NAME_CHAR = /[A-Za-z0-9_]/;

const isNameStart = (ch) => ch !== undefined && NAME_START.test(ch);
const isNameChar = (ch) => ch !== undefined && NAME_CHAR.test(ch);

/**
 * 解析消息为 AST。
 * 返回 { ast, errors }；errors 项为 { message, start, end }（字符偏移，可定位）。
 */
export function parseMessage(message) {
  if (typeof message !== 'string') {
    return { ast: [], errors: [{ message: 'Message must be a string', start: 0, end: 0 }] };
  }
  const errors = [];
  const len = message.length;
  let pos = 0;

  const fail = (text, start, end) => {
    errors.push({ message: text, start, end: Math.max(end, start) });
  };
  const skipWs = () => {
    while (pos < len && /\s/.test(message[pos])) pos++;
  };

  // 解析一段内容。ctx.closesBrace：遇到未嵌套的 '}' 结束（不消费）；
  // ctx.tagName：遇到任意 '</' 结束（不消费），由 parseTag 校验闭合名。
  function parseContent(ctx) {
    const nodes = [];
    let buf = '';
    const flush = () => {
      if (buf) {
        nodes.push({ type: 'text', text: buf });
        buf = '';
      }
    };

    while (pos < len) {
      const c = message[pos];
      if (c === '}' && ctx.closesBrace) {
        flush();
        return { nodes, closer: '}' };
      }
      if (c === '<' && ctx.tagName && message.startsWith('</', pos)) {
        flush();
        return { nodes, closer: 'tag' };
      }
      if (c === '{') {
        flush();
        nodes.push(parseArg(ctx));
        continue;
      }
      if (c === '<') {
        const open = /^<([A-Za-z][A-Za-z0-9_-]*)>/.exec(message.slice(pos));
        if (open) {
          flush();
          nodes.push(parseTag(open[1], ctx));
          continue;
        }
        const withAttrs = /^<([A-Za-z][A-Za-z0-9_-]*)((?:\s[^<>]*)?)\s*>/.exec(message.slice(pos));
        if (withAttrs) {
          fail(`Tag <${withAttrs[1]}> must not carry attributes`, pos, pos + withAttrs[0].length);
          pos += withAttrs[0].length;
          continue;
        }
        if (message.startsWith('</', pos)) {
          const close = /^<\/([A-Za-z][A-Za-z0-9_-]*)\s*>/.exec(message.slice(pos));
          const end = close ? pos + close[0].length : pos + 2;
          fail(`Unmatched closing tag`, pos, end);
          pos = end;
          continue;
        }
        buf += c;
        pos++;
        continue;
      }
      if (c === '}') {
        fail(`Unmatched '}'`, pos, pos + 1);
        buf += c;
        pos++;
        continue;
      }
      if (c === '#') {
        if (ctx.inPlural) {
          flush();
          nodes.push({ type: 'pound', start: pos, end: pos + 1 });
          pos++;
          continue;
        }
        buf += c; // 不在 plural 作用域内：井号是字面文本
        pos++;
        continue;
      }
      if (c === "'") {
        if (message[pos + 1] === "'") {
          buf += "'";
          pos += 2;
          continue;
        }
        const quoteStart = pos;
        pos++;
        let literal = '';
        let closed = false;
        while (pos < len) {
          if (message[pos] === "'") {
            if (message[pos + 1] === "'") {
              literal += "'";
              pos += 2;
              continue;
            }
            pos++;
            closed = true;
            break;
          }
          literal += message[pos];
          pos++;
        }
        if (!closed) fail(`Unclosed quote`, quoteStart, quoteStart + 1);
        buf += literal;
        continue;
      }
      buf += c;
      pos++;
    }
    flush();
    return { nodes, closer: null };
  }

  function parseArg(ctx) {
    const start = pos;
    pos++; // 消费 '{'
    skipWs();
    if (!isNameStart(message[pos])) {
      fail(`Expected a variable name after '{'`, pos, pos + 1);
      while (pos < len && message[pos] !== '}') pos++;
      if (pos < len) pos++;
      return { type: 'text', text: '' };
    }
    const nameStart = pos;
    while (pos < len && isNameChar(message[pos])) pos++;
    const name = message.slice(nameStart, pos);
    skipWs();
    if (message[pos] === '}') {
      pos++;
      return { type: 'arg', name, start, end: pos };
    }
    if (message[pos] !== ',') {
      fail(`Expected ',' or '}' after variable '${name}'`, pos, pos + 1);
      while (pos < len && message[pos] !== '}') pos++;
      if (pos < len) pos++;
      return { type: 'arg', name, start, end: pos };
    }
    pos++;
    skipWs();
    const kwStart = pos;
    while (pos < len && /[a-z]/.test(message[pos])) pos++;
    const kw = message.slice(kwStart, pos);
    if (kw !== 'plural' && kw !== 'select') {
      fail(`Unknown argument type '${kw}' (expected 'plural' or 'select')`, kwStart, pos);
      while (pos < len && message[pos] !== '}') pos++;
      if (pos < len) pos++;
      return { type: 'arg', name, start, end: pos };
    }
    skipWs();
    if (message[pos] !== ',') {
      fail(`Expected ',' after '${kw}'`, pos, pos + 1);
      while (pos < len && message[pos] !== '}') pos++;
      if (pos < len) pos++;
      return { type: 'arg', name, start, end: pos };
    }
    pos++;
    let offset = 0;
    if (kw === 'plural') {
      skipWs();
      if (message.startsWith('offset:', pos)) {
        const offStart = pos;
        pos += 7;
        skipWs();
        const num = /^\d+/.exec(message.slice(pos));
        if (!num) fail(`Invalid offset value`, offStart, pos + 1);
        else {
          offset = Number(num[0]);
          pos += num[0].length;
        }
      }
    }
    const cases = [];
    const seen = new Set();
    for (;;) {
      skipWs();
      if (pos >= len) {
        fail(`Unclosed ${kw} for '${name}': missing '}'`, start, start + 1);
        break;
      }
      if (message[pos] === '}') {
        pos++;
        break;
      }
      const selStart = pos;
      let selector;
      let exact;
      if (kw === 'plural' && message[pos] === '=') {
        pos++;
        const num = /^-?\d+(\.\d+)?/.exec(message.slice(pos));
        if (!num) {
          fail(`Expected a number after '='`, selStart, pos + 1);
          selector = '=';
        } else {
          exact = Number(num[0]);
          selector = `=${num[0]}`;
          pos += num[0].length;
        }
      } else {
        const word = /^[A-Za-z]+/.exec(message.slice(pos));
        if (!word) {
          fail(`Expected a selector`, pos, pos + 1);
          pos++; // 丢弃一个字符保证推进
          continue;
        }
        selector = word[0];
        pos += word[0].length;
        if (kw === 'plural' && !PLURAL_CATEGORIES.has(selector)) {
          fail(`Unknown plural category '${selector}'`, selStart, pos);
        }
      }
      const selEnd = pos;
      if (seen.has(selector)) fail(`Duplicate selector '${selector}'`, selStart, selEnd);
      seen.add(selector);
      skipWs();
      if (message[pos] !== '{') {
        fail(`Expected '{' to start the branch for '${selector}'`, pos, pos + 1);
        while (pos < len && message[pos] !== '{' && message[pos] !== '}') pos++;
        if (pos >= len) {
          fail(`Unclosed ${kw} for '${name}': missing '}'`, start, start + 1);
          break;
        }
        if (message[pos] === '}') {
          pos++;
          break;
        }
      }
      pos++; // 消费分支的 '{'
      const sub = parseContent({
        closesBrace: true,
        tagName: null,
        inPlural: kw === 'plural' ? true : ctx.inPlural,
      });
      if (sub.closer === '}') pos++;
      else {
        fail(`Unclosed branch for '${selector}' in ${kw} '${name}'`, start, start + 1);
        break;
      }
      cases.push({ selector, exact, nodes: sub.nodes, start: selStart, end: selEnd });
    }
    if (!seen.has('other')) {
      fail(`Missing required 'other' branch in ${kw} for '${name}'`, start, pos);
    }
    return { type: kw, name, offset, cases, start, end: pos };
  }

  function parseTag(name, ctx) {
    const start = pos;
    pos += name.length + 2; // 消费 '<name>'
    const sub = parseContent({ closesBrace: false, tagName: name, inPlural: ctx.inPlural });
    let end = pos;
    if (sub.closer === 'tag') {
      const closeStart = pos;
      pos += 2; // 消费 '</'
      const nameMatch = /^[A-Za-z][A-Za-z0-9_-]*/.exec(message.slice(pos));
      const closeName = nameMatch ? nameMatch[0] : '';
      if (nameMatch) pos += nameMatch[0].length;
      skipWs();
      if (message[pos] === '>') pos++;
      else fail(`Expected '>' to close </${closeName}>`, pos, pos + 1);
      end = pos;
      if (closeName !== name) {
        fail(`Mismatched closing tag </${closeName}> for <${name}>`, closeStart, end);
      }
    } else {
      fail(`Unclosed tag <${name}>`, start, start + name.length + 2);
    }
    return { type: 'tag', name, children: sub.nodes, start, end };
  }

  const { nodes } = parseContent({ closesBrace: false, tagName: null, inPlural: false });
  return { ast: nodes, errors };
}

/** 把渲染节点树拼成纯文本。 */
export function nodesToText(nodes) {
  let out = '';
  for (const n of nodes) out += n.type === 'text' ? n.text : nodesToText(n.children);
  return out;
}

/**
 * 渲染消息。
 * renderMessage({ message, locale, values, slots })
 *   → { nodes, text, errors }
 * nodes 由 { type:'text', text } 与 { type:'tag', name, children } 组成；
 * text 是纯文本拼接；errors 项带 { message, start, end } 可定位。
 */
export function renderMessage({ message, locale = 'en', values = {}, slots = {} } = {}) {
  const { ast, errors } = parseMessage(message);
  if (errors.length > 0) return { nodes: [], text: '', errors };

  const rtErrors = [];
  const pluralStack = []; // 最近一层 plural 的 { value, offset }，'#' 取栈顶
  let numberFormat = null;
  let pluralRules = null;
  const nf = () => (numberFormat ??= new Intl.NumberFormat(locale));
  const pr = () => (pluralRules ??= new Intl.PluralRules(locale));

  const appendNodes = (out, sub) => {
    for (const n of sub) {
      const last = out[out.length - 1];
      if (n.type === 'text' && last && last.type === 'text') last.text += n.text;
      else out.push(n);
    }
  };

  const renderNodes = (nodes) => {
    const out = [];
    const pushText = (t) => {
      const last = out[out.length - 1];
      if (last && last.type === 'text') last.text += t;
      else out.push({ type: 'text', text: t });
    };
    for (const node of nodes) {
      switch (node.type) {
        case 'text':
          pushText(node.text);
          break;
        case 'pound': {
          const scope = pluralStack[pluralStack.length - 1];
          pushText(nf().format(scope.value - scope.offset));
          break;
        }
        case 'arg': {
          const v = values ? values[node.name] : undefined;
          if (v === undefined) {
            rtErrors.push({ message: `Unknown variable '${node.name}'`, start: node.start, end: node.end });
            pushText(`{${node.name}}`);
          } else if (typeof v === 'number') {
            pushText(Number.isFinite(v) ? nf().format(v) : String(v));
          } else if (typeof v === 'string') {
            pushText(v);
          } else if (typeof v === 'boolean') {
            pushText(String(v));
          } else {
            rtErrors.push({
              message: `Unsupported value type for variable '${node.name}'`,
              start: node.start,
              end: node.end,
            });
          }
          break;
        }
        case 'select': {
          const v = values ? values[node.name] : undefined;
          if (v === undefined || v === null || typeof v === 'object') {
            rtErrors.push({
              message: `Select variable '${node.name}' needs a string value`,
              start: node.start,
              end: node.end,
            });
            break;
          }
          const key = String(v);
          const branch =
            node.cases.find((c) => c.selector === key) ?? node.cases.find((c) => c.selector === 'other');
          appendNodes(out, renderNodes(branch.nodes));
          break;
        }
        case 'plural': {
          const v = values ? values[node.name] : undefined;
          if (typeof v !== 'number' || !Number.isFinite(v)) {
            rtErrors.push({
              message: `Plural variable '${node.name}' must be a finite number`,
              start: node.start,
              end: node.end,
            });
            break;
          }
          // 显式 =n 用原始 n 匹配且优先；否则按 n-offset 取 Intl.PluralRules 类别
          let branch = node.cases.find((c) => c.exact !== undefined && c.exact === v);
          if (!branch) {
            const category = pr().select(v - node.offset);
            branch =
              node.cases.find((c) => c.selector === category) ??
              node.cases.find((c) => c.selector === 'other');
          }
          pluralStack.push({ value: v, offset: node.offset });
          appendNodes(out, renderNodes(branch.nodes));
          pluralStack.pop();
          break;
        }
        case 'tag': {
          const children = renderNodes(node.children);
          if (!slots || !(node.name in slots)) {
            rtErrors.push({
              message: `Unknown rich-text slot '<${node.name}>'`,
              start: node.start,
              end: node.end,
            });
            appendNodes(out, children); // 未声明的槽不生成标签节点，子内容按文本保留
          } else {
            out.push({ type: 'tag', name: node.name, children });
          }
          break;
        }
        default:
          break;
      }
    }
    return out;
  };

  const nodes = renderNodes(ast);
  return { nodes, text: nodesToText(nodes), errors: rtErrors };
}

/**
 * 分析消息用到的变量与富文本槽（带可定位范围）。
 * 返回 { errors, variables: { name: { kinds, uses:[{start,end,kind}] } }, tags: { name: [{start,end}] } }
 */
export function analyzeMessage(message) {
  const { ast, errors } = parseMessage(message);
  const variables = new Map();
  const tags = new Map();
  const addVar = (name, kind, start, end) => {
    if (!variables.has(name)) variables.set(name, { kinds: new Set(), uses: [] });
    const info = variables.get(name);
    info.kinds.add(kind);
    info.uses.push({ start, end, kind });
  };
  const walk = (nodes) => {
    for (const n of nodes) {
      if (n.type === 'arg') addVar(n.name, 'value', n.start, n.end);
      else if (n.type === 'plural' || n.type === 'select') {
        addVar(n.name, n.type, n.start, n.end);
        for (const c of n.cases) walk(c.nodes);
      } else if (n.type === 'tag') {
        if (!tags.has(n.name)) tags.set(n.name, []);
        tags.get(n.name).push({ start: n.start, end: n.end });
        walk(n.children);
      }
    }
  };
  walk(ast);
  return {
    errors,
    variables: Object.fromEntries(
      [...variables].map(([k, v]) => [k, { kinds: [...v.kinds], uses: v.uses }]),
    ),
    tags: Object.fromEntries(tags),
  };
}

/**
 * 校验翻译是否符合源消息的变量类型契约。
 * 变量可出现在不同分支，但用法类别必须与源消息/声明类型一致，
 * 且不能把变量名当成富文本槽使用。返回带定位范围的错误数组。
 */
export function checkTranslation({ source, translation, variableTypes = {} } = {}) {
  const errors = [];
  const src = analyzeMessage(source);
  const dst = analyzeMessage(translation);
  if (src.errors.length > 0 || dst.errors.length > 0) return errors; // 语法错误由 renderMessage 报告

  for (const [name, info] of Object.entries(dst.variables)) {
    const srcInfo = src.variables[name];
    if (!srcInfo) {
      const use = info.uses[0] ?? { start: 0, end: 0 };
      errors.push({
        message: `Variable '${name}' is not part of the source message contract`,
        start: use.start,
        end: use.end,
      });
      continue;
    }
    const declared = variableTypes[name];
    const effectiveType =
      declared ??
      (srcInfo.kinds.includes('plural') ? 'number' : srcInfo.kinds.includes('select') ? 'string' : undefined);
    for (const u of info.uses) {
      if (effectiveType === 'number' && u.kind === 'select') {
        errors.push({
          message: `Variable '${name}' is numeric in the source and cannot drive a select`,
          start: u.start,
          end: u.end,
        });
      }
      if (effectiveType === 'string' && u.kind === 'plural') {
        errors.push({
          message: `Variable '${name}' is a string in the source and cannot drive a plural`,
          start: u.start,
          end: u.end,
        });
      }
    }
  }
  for (const [name, ranges] of Object.entries(dst.tags)) {
    if (src.variables[name] || variableTypes[name]) {
      for (const r of ranges) {
        errors.push({
          message: `<${name}> reuses the variable '${name}' as a rich-text slot`,
          start: r.start,
          end: r.end,
        });
      }
    }
  }
  return errors;
}
