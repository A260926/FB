/**
 * 条件技术手册装配核心。
 *
 * 规则摘要：
 * - 章节树用嵌套对象表达；id 稳定；隐藏父章连同整棵子树一起隐藏，子章不得上浮。
 * - 先按选项求可见树，再在可见树上按阅读顺序分层编号（同级从 1 递增，隐藏同级不占号）。
 * - 引用只按 id 解析，不按标题猜测；fallback 是本地有序候选 id 列表，不递归展开候选正文。
 * - 正文互指合法；章节树环只由 children 对象图产生。
 * - 所有配置问题都带源码路径，重复 id/环/未知选项均给出具体位置。
 */

const OPTION_NAME = /^[A-Za-z0-9_.\-一-鿿]+$/;

/** 结构错误：装配结果不可用（预览失败，需要保留上一次成功结果）。 */
const STRUCTURAL_CODES = new Set([
  'INVALID_SOURCE',
  'INVALID_OPTIONS',
  'INVALID_OPTION_NAME',
  'INVALID_OPTION_VALUE',
  'UNKNOWN_OPTION',
  'DUPLICATE_OPTION',
  'UNKNOWN_OPTION_IN_CONDITION',
  'INVALID_CONDITION',
  'CONDITION_SYNTAX',
  'INVALID_CHAPTER',
  'MISSING_CHAPTER_ID',
  'DUPLICATE_CHAPTER_ID',
  'CHAPTER_CYCLE',
  'INVALID_CHILDREN',
  'INVALID_BODY',
  'INVALID_BODY_NODE',
  'MISSING_REF_TARGET',
  'INVALID_REF_FALLBACK',
]);

/** 警告：可以继续装配，但要指出位置。 */
const WARNING_CODES = new Set([
  'INVALID_TITLE',
  'DUPLICATE_FALLBACK',
  'UNKNOWN_REF_TARGET',
  'UNKNOWN_FALLBACK_TARGET',
]);

function isObject(value) {
  return value !== null && typeof value === 'object' && !Array.isArray(value);
}

function createErrorSink(errors) {
  return function addError(code, path, message, extra = {}) {
    const severity =
      extra.severity ||
      (WARNING_CODES.has(code)
        ? 'warning'
        : STRUCTURAL_CODES.has(code) || code === 'UNRESOLVED_REFERENCE'
          ? 'error'
          : 'error');
    const entry = {code, severity, path, message, ...extra};
    errors.push(entry);
    return entry;
  };
}

export function isUnresolvedError(error) {
  return Boolean(error && error.code === 'UNRESOLVED_REFERENCE');
}

/**
 * 本次装配能否作为预览结果：结构错误 → 失败；未解析引用仍可预览，只阻止导出。
 */
export function canPreviewAssembly(result) {
  if (!result || !Array.isArray(result.errors)) return false;
  return !result.errors.some(
    (error) => error.severity === 'error' && !isUnresolvedError(error)
  );
}

/* -------------------------------------------------------------------------- */
/* 条件表达式：not > and > or，支持括号与 true/false                            */
/* -------------------------------------------------------------------------- */

function tokenizeCondition(input) {
  const tokens = [];
  let index = 0;
  while (index < input.length) {
    const char = input[index];
    if (/\s/.test(char)) {
      index += 1;
      continue;
    }
    if (char === '(' || char === ')' || char === '!' || char === '~') {
      tokens.push({
        kind: char === '!' || char === '~' ? 'not' : char,
        value: char,
        offset: index,
      });
      index += 1;
      continue;
    }
    if (char === '&' && input[index + 1] === '&') {
      tokens.push({kind: 'and', value: '&&', offset: index});
      index += 2;
      continue;
    }
    if (char === '|' && input[index + 1] === '|') {
      tokens.push({kind: 'or', value: '||', offset: index});
      index += 2;
      continue;
    }
    // 单字符 & / | 也按逻辑运算符接受，减少作者踩坑。
    if (char === '&' || char === '|') {
      tokens.push({kind: char === '&' ? 'and' : 'or', value: char, offset: index});
      index += 1;
      continue;
    }
    let end = index;
    while (
      end < input.length &&
      !/\s/.test(input[end]) &&
      input[end] !== '(' &&
      input[end] !== ')' &&
      input[end] !== '!' &&
      input[end] !== '~' &&
      input[end] !== '&' &&
      input[end] !== '|'
    ) {
      end += 1;
    }
    if (end === index) {
      // 不会发生（上面的单字符分支已处理），防御性前进避免死循环。
      tokens.push({kind: 'invalid', value: char, offset: index});
      index += 1;
      continue;
    }
    const word = input.slice(index, end);
    const lower = word.toLowerCase();
    if (lower === 'and') tokens.push({kind: 'and', value: word, offset: index});
    else if (lower === 'or') tokens.push({kind: 'or', value: word, offset: index});
    else if (lower === 'not') tokens.push({kind: 'not', value: word, offset: index});
    else if (lower === 'true' || lower === 'false')
      tokens.push({kind: 'literal', value: lower === 'true', offset: index, text: word});
    else if (OPTION_NAME.test(word))
      tokens.push({kind: 'identifier', value: word, offset: index});
    else tokens.push({kind: 'invalid', value: word, offset: index});
    index = end;
  }
  return tokens;
}

/**
 * 返回 {ast, identifiers, error}。error 含 message/offset。
 */
function parseCondition(input) {
  const tokens = tokenizeCondition(input);
  const identifiers = [];
  let cursor = 0;
  let syntaxError = null;

  function current() {
    return tokens[cursor] || null;
  }

  function expect(kind) {
    const token = current();
    if (!token || token.kind !== kind) {
      syntaxError ||= {
        message: token
          ? `期望 ${kind}，却遇到 “${token.value}”（位置 ${token.offset}）`
          : `表达式意外结束（期望 ${kind}）`,
        offset: token ? token.offset : input.length,
      };
      return false;
    }
    cursor += 1;
    return true;
  }

  function parseOr() {
    let left = parseAnd();
    while (current() && current().kind === 'or') {
      cursor += 1;
      const right = parseAnd();
      left = {type: 'or', left, right};
    }
    return left;
  }

  function parseAnd() {
    let left = parseUnary();
    while (current() && current().kind === 'and') {
      cursor += 1;
      const right = parseUnary();
      left = {type: 'and', left, right};
    }
    return left;
  }

  function parseUnary() {
    if (current() && current().kind === 'not') {
      cursor += 1;
      return {type: 'not', operand: parseUnary()};
    }
    return parsePrimary();
  }

  function parsePrimary() {
    const token = current();
    if (!token) {
      syntaxError ||= {message: '表达式意外结束', offset: input.length};
      return {type: 'literal', value: false};
    }
    if (token.kind === '(') {
      cursor += 1;
      const expression = parseOr();
      expect(')');
      return expression;
    }
    if (token.kind === 'identifier') {
      cursor += 1;
      identifiers.push(token.value);
      return {type: 'identifier', name: token.value};
    }
    if (token.kind === 'literal') {
      cursor += 1;
      return {type: 'literal', value: token.value};
    }
    syntaxError ||= {
      message: `无法解析的记号 “${token.value}”（位置 ${token.offset}）`,
      offset: token.offset,
    };
    cursor += 1;
    return {type: 'literal', value: false};
  }

  const ast = parseOr();
  if (!syntaxError && cursor < tokens.length) {
    const token = tokens[cursor];
    syntaxError = {
      message: `多余的内容 “${token.value}”（位置 ${token.offset}）`,
      offset: token.offset,
    };
  }
  return {ast, identifiers, error: syntaxError};
}

function evaluateCondition(ast, lookup) {
  switch (ast.type) {
    case 'literal':
      return ast.value;
    case 'identifier':
      return Boolean(lookup(ast.name));
    case 'not':
      return !evaluateCondition(ast.operand, lookup);
    case 'and':
      return evaluateCondition(ast.left, lookup) && evaluateCondition(ast.right, lookup);
    case 'or':
      return evaluateCondition(ast.left, lookup) || evaluateCondition(ast.right, lookup);
    default:
      return false;
  }
}

/* -------------------------------------------------------------------------- */
/* 选项                                                                        */
/* -------------------------------------------------------------------------- */

function normalizeDeclaredOptions(source, addError) {
  const declared = new Map();
  if (source.options === undefined || source.options === null) return declared;
  if (!Array.isArray(source.options)) {
    addError('INVALID_SOURCE', 'source.options', 'source.options 必须是选项名数组');
    return declared;
  }
  source.options.forEach((entry, index) => {
    const path = `source.options[${index}]`;
    const name =
      typeof entry === 'string'
        ? entry
        : isObject(entry) && typeof entry.name === 'string'
          ? entry.name
          : null;
    if (!name || !OPTION_NAME.test(name)) {
      addError('INVALID_OPTION_NAME', path, `无效的选项名：${JSON.stringify(entry)}`);
      return;
    }
    if (declared.has(name)) {
      addError('DUPLICATE_OPTION', path, `选项 “${name}” 重复声明`, {
        option: name,
        firstPath: declared.get(name).path,
      });
      return;
    }
    declared.set(name, {name, path});
  });
  return declared;
}

function normalizeVariantOptions(options, declared, addError) {
  if (!isObject(options)) {
    addError('INVALID_OPTIONS', 'options', '产品变体选项必须是对象');
    return new Map();
  }
  const values = new Map();
  for (const [name, value] of Object.entries(options)) {
    const path = `options.${name}`;
    if (!declared.has(name)) {
      addError('UNKNOWN_OPTION', path, `配置中的选项 “${name}” 不在 source.options 中声明`, {
        option: name,
        declaredOptions: [...declared.keys()],
      });
    }
    if (typeof value !== 'boolean') {
      addError('INVALID_OPTION_VALUE', path, `选项 “${name}” 的值必须是布尔值`, {
        option: name,
        value,
      });
    }
    values.set(name, value === true);
  }
  for (const name of declared.keys()) {
    if (!values.has(name)) values.set(name, false);
  }
  return values;
}

/* -------------------------------------------------------------------------- */
/* 章节树                                                                      */
/* -------------------------------------------------------------------------- */

function analyzeChapterTree(source, declaredOptions, addError) {
  const roots = [];
  const allById = new Map();
  const idFirstPath = new Map();

  if (!Array.isArray(source.chapters)) {
    addError('INVALID_SOURCE', 'source.chapters', 'source.chapters 必须是章节数组');
    return {roots, allById};
  }

  const activeObjects = new Set();
  const activeIds = [];

  function visit(raw, path, parent, parentId) {
    if (!isObject(raw)) {
      addError('INVALID_CHAPTER', path, '章节节点必须是对象');
      return null;
    }
    if (activeObjects.has(raw)) {
      const revisitedId = typeof raw.id === 'string' ? raw.id : '<无 id>';
      addError(
        'CHAPTER_CYCLE',
        path,
        `章节树存在环：${parentId ? `“${parentId}” 的 children` : '顶层的 children'} 指回了祖先 ${[...activeIds, revisitedId].join(' → ')}`,
        {chapterId: parentId, cyclePath: [...activeIds, revisitedId]}
      );
      return null;
    }
    activeObjects.add(raw);
    activeIds.push(typeof raw.id === 'string' ? raw.id : '<无 id>');

    const id = typeof raw.id === 'string' && raw.id.length > 0 ? raw.id : null;
    if (!id) {
      addError('MISSING_CHAPTER_ID', path, '章节缺少稳定 id', {
        title: typeof raw.title === 'string' ? raw.title : undefined,
      });
    } else if (idFirstPath.has(id)) {
      addError('DUPLICATE_CHAPTER_ID', path, `章节 id “${id}” 重复`, {
        chapterId: id,
        firstPath: idFirstPath.get(id),
      });
    } else {
      idFirstPath.set(id, path);
    }

    let title;
    if (typeof raw.title === 'string') title = raw.title;
    else {
      title = raw.title === undefined || raw.title === null ? '' : String(raw.title);
      addError('INVALID_TITLE', `${path}.title`, '章节标题缺失或不是字符串', {
        chapterId: id || undefined,
      });
    }

    let when = raw.when;
    let condition = {ast: null, text: null, identifiers: [], ok: true};
    if (when !== undefined && when !== null) {
      if (typeof when !== 'string') {
        addError('INVALID_CONDITION', `${path}.when`, 'when 必须是条件字符串');
        condition = {ast: null, text: String(when), identifiers: [], ok: false};
      } else {
        const parsed = parseCondition(when);
        condition = {
          ast: parsed.ast,
          text: when,
          identifiers: parsed.identifiers,
          ok: !parsed.error,
        };
        if (parsed.error) {
          addError('CONDITION_SYNTAX', `${path}.when`, `条件表达式无法解析：${parsed.error.message}`, {
            condition: when,
            offset: parsed.error.offset,
          });
        }
        for (const name of new Set(parsed.identifiers)) {
          if (!declaredOptions.has(name)) {
            addError(
              'UNKNOWN_OPTION_IN_CONDITION',
              `${path}.when`,
              `条件引用了未声明选项 “${name}”`,
              {option: name, condition: when}
            );
          }
        }
      }
    }

    let childRaw = raw.children;
    if (childRaw === undefined || childRaw === null) childRaw = [];
    if (!Array.isArray(childRaw)) {
      addError('INVALID_CHILDREN', `${path}.children`, 'children 必须是章节数组');
      childRaw = [];
    }

    const node = {
      raw,
      id: id || '',
      title,
      path,
      parent,
      parentId: parentId || null,
      when: condition,
      children: [],
      ownVisible: true,
      visible: true,
      hiddenAncestor: null,
      number: null,
      depth: 0,
      body: [],
    };
    if (id && !allById.has(id)) allById.set(id, node);

    node.children = childRaw
      .map((child, index) => visit(child, `${path}.children[${index}]`, node, id))
      .filter(Boolean);

    activeObjects.delete(raw);
    activeIds.pop();
    return node;
  }

  source.chapters.forEach((raw, index) => {
    const node = visit(raw, `source.chapters[${index}]`, null, null);
    if (node) roots.push(node);
  });

  return {roots, allById};
}

/**
 * 求可见性。hiddenAncestor 记录“最近的一个条件为假的祖先”，用于解释引用为何不可见。
 */
function resolveVisibility(node, parentVisible, inheritedHiddenAncestor, values) {
  const ownVisible = node.when.ok
    ? node.when.ast
      ? evaluateCondition(node.when.ast, (name) => values.get(name))
      : true
    : false;

  node.ownVisible = ownVisible;
  node.visible = parentVisible && ownVisible;
  // hiddenAncestor 只在“自身条件成立、但上层不可见”时有值，避免与自身条件重复归因。
  node.hiddenAncestor = ownVisible && !parentVisible ? inheritedHiddenAncestor : null;

  const childHiddenAncestor = ownVisible
    ? inheritedHiddenAncestor
    : {
        id: node.id,
        condition: node.when.text,
        path: node.when.text === null ? null : `${node.path}.when`,
        reason: node.when.ok ? 'condition-false' : 'condition-invalid',
      };

  for (const child of node.children) {
    resolveVisibility(child, node.visible, childHiddenAncestor, values);
  }
}

function flattenVisibleTree(roots) {
  const flat = [];
  const visibleById = new Map();

  function place(node, index, parentNumber, depth) {
    node.number = parentNumber === null ? String(index) : `${parentNumber}.${index}`;
    node.depth = depth;
    flat.push(node);
    if (!visibleById.has(node.id)) visibleById.set(node.id, node);

    let childIndex = 0;
    for (const child of node.children) {
      if (!child.visible) continue;
      childIndex += 1;
      place(child, childIndex, node.number, depth + 1);
    }
  }

  let rootIndex = 0;
  for (const root of roots) {
    if (!root.visible) continue;
    rootIndex += 1;
    place(root, rootIndex, null, 0);
  }
  return {flat, visibleById};
}

/* -------------------------------------------------------------------------- */
/* 正文                                                                        */
/* -------------------------------------------------------------------------- */

function normalizeBody(rawBody, chapterPath, addError) {
  if (rawBody === undefined || rawBody === null) return [];
  if (typeof rawBody === 'string') {
    return [{type: 'paragraph', text: rawBody, path: `${chapterPath}.body`}];
  }
  if (!Array.isArray(rawBody)) {
    addError('INVALID_BODY', `${chapterPath}.body`, 'body 必须是段落/引用节点数组');
    return [];
  }

  const nodes = [];
  rawBody.forEach((raw, index) => {
    const nodePath = `${chapterPath}.body[${index}]`;
    if (typeof raw === 'string') {
      nodes.push({type: 'paragraph', text: raw, path: nodePath});
      return;
    }
    if (!isObject(raw)) {
      addError('INVALID_BODY_NODE', nodePath, '正文节点必须是字符串或对象');
      return;
    }

    const nodeType = typeof raw.type === 'string' ? raw.type : null;
    const looksLikeRef =
      nodeType === 'ref' ||
      (raw.target !== undefined && raw.target !== null) ||
      (nodeType === null && Array.isArray(raw.fallback));

    if (looksLikeRef) {
      const target = raw.target;
      if (typeof target !== 'string' || target.length === 0) {
        addError('MISSING_REF_TARGET', nodePath, 'ref 节点缺少字符串 target');
      }
      let fallback = raw.fallback;
      if (fallback === undefined || fallback === null) fallback = [];
      if (!Array.isArray(fallback)) {
        addError('INVALID_REF_FALLBACK', `${nodePath}.fallback`, 'ref.fallback 必须是候选 id 数组');
        fallback = [];
      }
      fallback = fallback.filter((candidate, candidateIndex) => {
        if (typeof candidate === 'string' && candidate.length > 0) return true;
        addError(
          'INVALID_REF_FALLBACK',
          `${nodePath}.fallback[${candidateIndex}]`,
          'fallback 候选必须是字符串章节 id',
          {candidate}
        );
        return false;
      });
      nodes.push({
        type: 'ref',
        target: typeof target === 'string' ? target : '',
        fallback: [...fallback],
        path: nodePath,
      });
      return;
    }

    const text =
      typeof raw.text === 'string'
        ? raw.text
        : typeof raw.content === 'string'
          ? raw.content
          : null;
    if (text !== null) {
      nodes.push({type: 'paragraph', text, path: nodePath});
      return;
    }
    addError(
      'INVALID_BODY_NODE',
      nodePath,
      `无法识别的正文节点类型 ${nodeType ? `“${nodeType}”` : '(缺少 type)'}`,
      {bodyNodeType: nodeType}
    );
  });
  return nodes;
}

function collectDuplicateFallbacks(refNode, addError) {
  const first = new Map();
  const duplicates = [];
  refNode.fallback.forEach((candidate, index) => {
    if (!first.has(candidate)) {
      first.set(candidate, index);
      return;
    }
    const duplicate = {
      candidate,
      index,
      firstIndex: first.get(candidate),
      path: `${refNode.path}.fallback[${index}]`,
      firstPath: `${refNode.path}.fallback[${first.get(candidate)}]`,
    };
    duplicates.push(duplicate);
    addError(
      'DUPLICATE_FALLBACK',
      duplicate.path,
      `fallback 候选 “${candidate}” 重复：位置 ${index}，首次出现在位置 ${duplicate.firstIndex}`,
      duplicate
    );
  });
  return duplicates;
}

function candidateExplanation(node, candidateId, declaredAt) {
  if (!node) {
    return {
      id: candidateId,
      declaredAt,
      exists: false,
      reason: 'unknown-id',
      condition: null,
      path: null,
      hiddenBy: [],
    };
  }
  const hiddenBy = [];
  if (!node.visible) {
    if (!node.ownVisible) {
      hiddenBy.push({
        kind: node.when.ok ? 'condition-false' : 'condition-invalid',
        chapterId: node.id,
        condition: node.when.text,
        path: node.when.text === null ? null : `${node.path}.when`,
      });
    }
    if (node.hiddenAncestor) {
      hiddenBy.push({
        kind: 'ancestor-hidden',
        chapterId: node.hiddenAncestor.id,
        condition: node.hiddenAncestor.condition,
        path: node.hiddenAncestor.path,
      });
    }
  }
  return {
    id: candidateId,
    declaredAt,
    exists: true,
    reason: hiddenBy.length ? hiddenBy[0].kind : 'visible',
    visible: node.visible,
    condition: hiddenBy.length ? hiddenBy[0].condition : null,
    path: node.path,
    hiddenBy,
  };
}

function explainHiddenCandidate(candidate) {
  if (!candidate.exists) return `候选 “${candidate.id}” 不存在`;
  if (candidate.visible) return `候选 “${candidate.id}” 实际可见`;
  return candidate.hiddenBy
    .map((note) => {
      if (note.kind === 'ancestor-hidden') {
        const cond = note.condition ? `条件 “${note.condition}” 为假` : '条件不成立';
        return `候选 “${candidate.id}” 因祖先章节 “${note.chapterId}” 的${cond}而被隐藏`;
      }
      const cond = note.condition ? `条件 “${note.condition}” 为假` : '条件不成立';
      return `候选 “${candidate.id}” 被自身${cond}隐藏`;
    })
    .join('；');
}

function resolveReferences(flat, visibleById, allById, addError) {
  const references = [];

  for (const chapter of flat) {
    chapter.body = normalizeBody(chapter.raw.body, chapter.path, addError);

    for (const bodyNode of chapter.body) {
      if (bodyNode.type !== 'ref') continue;
      const from = chapter.id;
      const duplicateFallbacks = collectDuplicateFallbacks(bodyNode, addError);
      const targetExists = allById.has(bodyNode.target);
      if (!targetExists) {
        addError(
          'UNKNOWN_REF_TARGET',
          `${bodyNode.path}.target`,
          `引用的目标 “${bodyNode.target}” 不存在于章节树中`,
          {from, target: bodyNode.target}
        );
      }

      const directNode = visibleById.get(bodyNode.target) || null;
      let resolvedNode = directNode;
      let fallbackIndex = null;
      for (let index = 0; !resolvedNode && index < bodyNode.fallback.length; index += 1) {
        const candidate = bodyNode.fallback[index];
        const candidateNode = visibleById.get(candidate) || null;
        if (candidateNode) {
          resolvedNode = candidateNode;
          fallbackIndex = index;
          continue;
        }
        if (!allById.has(candidate)) {
          addError(
            'UNKNOWN_FALLBACK_TARGET',
            `${bodyNode.path}.fallback[${index}]`,
            `fallback 候选 “${candidate}” 不存在于章节树中`,
            {from, candidate}
          );
        }
      }

      let hiddenCandidates = [];
      let unresolvedError = null;
      if (!resolvedNode) {
        const seen = new Set();
        const candidates = [
          candidateExplanation(allById.get(bodyNode.target), bodyNode.target, 'target'),
          ...bodyNode.fallback.map((candidate, index) =>
            candidateExplanation(allById.get(candidate), candidate, `fallback[${index}]`)
          ),
        ];
        hiddenCandidates = [];
        for (const candidate of candidates) {
          if (seen.has(candidate.id)) continue;
          seen.add(candidate.id);
          hiddenCandidates.push(candidate);
        }
        const explanation = hiddenCandidates.map(explainHiddenCandidate).join('；');
        unresolvedError = addError(
          'UNRESOLVED_REFERENCE',
          bodyNode.path,
          `引用 ${from} → “${bodyNode.target}” 无法解析：${explanation}`,
          {
            from,
            target: bodyNode.target,
            fallback: [...bodyNode.fallback],
            hiddenCandidates,
          }
        );
      }

      const reference = {
        index: references.length,
        from,
        fromPath: chapter.path,
        refPath: bodyNode.path,
        target: bodyNode.target,
        fallback: [...bodyNode.fallback],
        resolvedTarget: resolvedNode ? resolvedNode.id : null,
        resolvedNumber: resolvedNode ? resolvedNode.number : null,
        resolvedTitle: resolvedNode ? resolvedNode.title : null,
        viaFallback: Boolean(resolvedNode && !directNode),
        fallbackIndex,
        state: resolvedNode ? (directNode ? 'direct' : 'fallback') : 'unresolved',
        text: resolvedNode
          ? `参见 ${resolvedNode.number} ${resolvedNode.title}`
          : `参见 [未解析：${bodyNode.target}]`,
        hiddenCandidates,
        duplicateFallbacks,
        unresolvedError,
      };
      references.push(reference);

      Object.assign(bodyNode, {
        resolvedTarget: reference.resolvedTarget,
        resolvedNumber: reference.resolvedNumber,
        resolvedTitle: reference.resolvedTitle,
        viaFallback: reference.viaFallback,
        fallbackIndex: reference.fallbackIndex,
        state: reference.state,
        text: reference.text,
        hiddenCandidates: reference.hiddenCandidates,
        duplicateFallbacks: reference.duplicateFallbacks,
        referenceIndex: reference.index,
        unresolved: !resolvedNode,
      });
    }
  }

  return references;
}

/* -------------------------------------------------------------------------- */
/* 主装配                                                                      */
/* -------------------------------------------------------------------------- */

/**
 * assembleManual(source, variantOptions)
 * → {chapters, references, errors}
 *
 * chapters 按最终阅读顺序：{id, number, title, ...}
 * references：{from, target, resolvedTarget, text, ...}
 * errors：结构错误会令预览失败；未解析引用仍可预览但阻止导出。
 */
export function assembleManual(source, options = {}) {
  const errors = [];
  const addError = createErrorSink(errors);

  if (!isObject(source)) {
    addError('INVALID_SOURCE', 'source', 'source 必须是对象');
    return {chapters: [], references: [], errors};
  }

  const declared = normalizeDeclaredOptions(source, addError);
  const values = normalizeVariantOptions(options, declared, addError);
  const {roots, allById} = analyzeChapterTree(source, declared, addError);

  for (const root of roots) resolveVisibility(root, true, null, values);
  const {flat, visibleById} = flattenVisibleTree(roots);
  const references = resolveReferences(flat, visibleById, allById, addError);

  // 未解析引用在正文里是展示内容；导出前由调用方按 errors 检查并阻止。
  const chapters = flat.map((node) => ({
    id: node.id,
    number: node.number,
    title: node.title,
    depth: node.depth,
    parentId: node.parentId,
    sourcePath: node.path,
    when: node.when.text,
    body: node.body.map((bodyNode) => ({...bodyNode})),
  }));

  return {chapters, references, errors};
}

export default assembleManual;
