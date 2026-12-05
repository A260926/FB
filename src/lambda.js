// Lambda 演算核心：解析、打印、自由变量、α 等价、捕获规避替换、β 规约、来源追踪。
// 本模块不依赖 DOM，可在 Node 中直接测试。
//
// 项的表示（全部为可 JSON 序列化的普通对象）：
//   变量  { v:'var', id, name, bind, born, from, note }
//         bind 为绑定者的 binderKey（'b3' 等），自由变量为 null。
//         绑定身份（bind/key）与显示名（name）分离：同名不同作用域的变量 key 不同。
//   抽象  { v:'abs', id, param, key, body, born, from, note }
//         key 是该绑定的唯一身份；α 重命名只改 param，key 不变。
//   应用  { v:'app', id, fun, arg, born, from, note }
// 来源追踪：born = 产生该节点的步数（0 表示初始输入），from = 它被复制/重命名自哪个节点 id。

let nodeCounter = 1;
let keyCounter = 1;

export function getCounters() {
  return { node: nodeCounter, key: keyCounter };
}

export function setCounters({ node, key }) {
  nodeCounter = node;
  keyCounter = key;
}

const newId = () => 'n' + nodeCounter++;
const newKey = () => 'b' + keyCounter++;

// 反序列化后调用：把计数器推到已有 id/key 之后，避免新节点与旧节点撞号。
export function ensureCounters(roots) {
  const visit = (t) => {
    if (!t) return;
    const m = /^n(\d+)$/.exec(t.id);
    if (m) nodeCounter = Math.max(nodeCounter, Number(m[1]) + 1);
    if (t.v === 'abs') {
      const k = /^b(\d+)$/.exec(t.key);
      if (k) keyCounter = Math.max(keyCounter, Number(k[1]) + 1);
      visit(t.body);
    } else if (t.v === 'app') {
      visit(t.fun);
      visit(t.arg);
    }
  };
  for (const r of roots) visit(r);
}

const SUBS = ['₀', '₁', '₂', '₃', '₄', '₅', '₆', '₇', '₈', '₉'];
export function subscript(n) {
  return String(n).split('').map((d) => SUBS[Number(d)]).join('');
}

// ---------- 解析（手写递归下降，不用解析库） ----------
// 语法：term := atom+ （应用左结合）
//       atom := 变量 | '(' term ')' | ('λ'|'\'|'lambda') 变量+ '.' term
// λx y. t 是 λx. λy. t 的语法糖。

function lex(src) {
  const toks = [];
  let i = 0;
  while (i < src.length) {
    const c = src[i];
    if (/\s/.test(c)) { i++; continue; }
    if (c === '(' || c === ')' || c === '.') { toks.push({ t: c }); i++; continue; }
    if (c === 'λ' || c === '\\') { toks.push({ t: 'lam' }); i++; continue; }
    if (/[A-Za-z_]/.test(c)) {
      let j = i;
      while (j < src.length && /[A-Za-z0-9_']/.test(src[j])) j++;
      const w = src.slice(i, j);
      toks.push(w === 'lambda' ? { t: 'lam' } : { t: 'var', name: w });
      i = j;
      continue;
    }
    throw new Error(`无法识别的字符 “${c}”（位置 ${i}）`);
  }
  return toks;
}

export function parse(src) {
  const toks = lex(src);
  let pos = 0;
  const scopes = []; // { name, key } 栈，内层同名绑定遮蔽外层（影子绑定）
  const peek = () => toks[pos];
  const eat = (t) => {
    if (!peek() || peek().t !== t) throw new Error(`第 ${pos} 个记号处期望 “${t}”`);
    return toks[pos++];
  };
  const startsAtom = (tok) => tok && (tok.t === '(' || tok.t === 'lam' || tok.t === 'var');
  const mk = (fields) => ({ born: 0, from: null, note: null, ...fields });

  function parseTerm() {
    let head = parseAtom();
    while (startsAtom(peek())) {
      head = mk({ v: 'app', id: newId(), fun: head, arg: parseAtom() });
    }
    return head;
  }

  function parseAtom() {
    const tok = peek();
    if (!tok) throw new Error('意外的输入结尾');
    if (tok.t === '(') {
      eat('(');
      const t = parseTerm();
      eat(')');
      return t;
    }
    if (tok.t === 'var') {
      pos++;
      for (let s = scopes.length - 1; s >= 0; s--) {
        if (scopes[s].name === tok.name) {
          return mk({ v: 'var', id: newId(), name: tok.name, bind: scopes[s].key });
        }
      }
      return mk({ v: 'var', id: newId(), name: tok.name, bind: null });
    }
    if (tok.t === 'lam') {
      pos++;
      const params = [];
      while (peek() && peek().t === 'var') { params.push(peek().name); pos++; }
      if (!params.length) throw new Error('λ 后需要至少一个参数名');
      eat('.');
      const pushed = params.map((name) => ({ name, key: newKey() }));
      scopes.push(...pushed);
      const body = parseTerm();
      scopes.length -= pushed.length;
      let t = body;
      for (let p = pushed.length - 1; p >= 0; p--) {
        t = mk({ v: 'abs', id: newId(), param: pushed[p].name, key: pushed[p].key, body: t });
      }
      return t;
    }
    throw new Error(`意外的记号：${tok.t === 'var' ? tok.name : tok.t}`);
  }

  const term = parseTerm();
  if (pos !== toks.length) throw new Error('输入末尾有多余内容');
  return term;
}

// ---------- 基本查询 ----------

export function freeVars(term) {
  const out = new Set();
  (function rec(t) {
    if (t.v === 'var') { if (t.bind === null) out.add(t.name); return; }
    if (t.v === 'abs') { rec(t.body); return; }
    rec(t.fun); rec(t.arg);
  })(term);
  return [...out].sort();
}

export function allNames(term) {
  const out = new Set();
  (function rec(t) {
    if (t.v === 'var') { out.add(t.name); return; }
    if (t.v === 'abs') { out.add(t.param); rec(t.body); return; }
    rec(t.fun); rec(t.arg);
  })(term);
  return out;
}

export function occursBind(term, key) {
  if (term.v === 'var') return term.bind === key;
  if (term.v === 'abs') return occursBind(term.body, key);
  return occursBind(term.fun, key) || occursBind(term.arg, key);
}

export function findNode(root, id) {
  if (root.id === id) return root;
  if (root.v === 'abs') return findNode(root.body, id);
  if (root.v === 'app') return findNode(root.fun, id) || findNode(root.arg, id);
  return null;
}

export function containsRedex(t) {
  if (t.v === 'app') {
    if (t.fun.v === 'abs') return true;
    return containsRedex(t.fun) || containsRedex(t.arg);
  }
  if (t.v === 'abs') return containsRedex(t.body);
  return false;
}

// 先序（最左最外优先）收集所有 β 可规约位置。
export function findRedexes(root) {
  const out = [];
  (function rec(t) {
    if (t.v === 'app') {
      if (t.fun.v === 'abs') out.push(t);
      rec(t.fun); rec(t.arg);
      return;
    }
    if (t.v === 'abs') rec(t.body);
  })(root);
  return out;
}

// 正规序：最左最外；应用序：最左最内（函数与参数内均无更内层可规约位置）。
export function pickRedex(root, strategy) {
  const reds = findRedexes(root);
  if (!reds.length) return null;
  if (strategy === 'applicative') {
    return reds.find((r) => !containsRedex(r.fun) && !containsRedex(r.arg));
  }
  return reds[0];
}

// ---------- α 等价 ----------

export function alphaEquiv(a, b) {
  const mapA = new Map(); // a 的 binderKey -> b 的 binderKey
  function rec(x, y) {
    if (x.v !== y.v) return false;
    if (x.v === 'var') {
      if (x.bind === null || y.bind === null) return x.bind === y.bind && x.name === y.name;
      return mapA.get(x.bind) === y.bind;
    }
    if (x.v === 'abs') {
      mapA.set(x.key, y.key);
      const r = rec(x.body, y.body);
      mapA.delete(x.key);
      return r;
    }
    return rec(x.fun, y.fun) && rec(x.arg, y.arg);
  }
  return rec(a, b);
}

// ---------- 捕获规避替换 ----------

function freshName(base, avoid) {
  if (!avoid.has(base)) return base;
  for (let n = 1; ; n++) {
    const cand = base + subscript(n);
    if (!avoid.has(cand)) return cand;
  }
}

// 深拷贝一个项：新节点 id、抽象获得全新绑定身份（复制产生新作用域实例），
// born 记为当前步，from 指向被复制的旧节点 id。
function copyTerm(t, ctx, keyMap = new Map()) {
  if (t.v === 'var') {
    return { v: 'var', id: newId(), name: t.name,
      bind: t.bind === null ? null : (keyMap.get(t.bind) || t.bind),
      born: ctx.step, from: t.id, note: null };
  }
  if (t.v === 'abs') {
    const k = newKey();
    keyMap.set(t.key, k);
    return { v: 'abs', id: newId(), param: t.param, key: k,
      body: copyTerm(t.body, ctx, keyMap), born: ctx.step, from: t.id, note: null };
  }
  return { v: 'app', id: newId(), fun: copyTerm(t.fun, ctx, keyMap),
    arg: copyTerm(t.arg, ctx, keyMap), born: ctx.step, from: t.id, note: null };
}

// α 重命名后刷新被该绑定约束的变量节点（key 不变，绑定身份保留）。
function refreshBound(t, key, ctx) {
  if (t.v === 'var') {
    return t.bind === key
      ? { ...t, id: newId(), born: ctx.step, from: t.id, note: 'α重命名' }
      : t;
  }
  if (t.v === 'abs') {
    const body = refreshBound(t.body, key, ctx);
    return body === t.body ? t : { ...t, body };
  }
  const fun = refreshBound(t.fun, key, ctx);
  const arg = refreshBound(t.arg, key, ctx);
  return fun === t.fun && arg === t.arg ? t : { ...t, fun, arg };
}

// t[key 约束的变量 := repl]，捕获规避：必要时先 α 重命名内层绑定。
function subst(t, key, repl, replFV, ctx) {
  if (t.v === 'var') {
    return t.bind === key ? copyTerm(repl, ctx) : t;
  }
  if (t.v === 'app') {
    const fun = subst(t.fun, key, repl, replFV, ctx);
    const arg = subst(t.arg, key, repl, replFV, ctx);
    return fun === t.fun && arg === t.arg ? t : { ...t, fun, arg };
  }
  let self = t;
  if (replFV.has(t.param) && occursBind(t.body, key)) {
    // 绑定名与代入项的自由变量冲突，且体内确有被替换变量 —— 必须重命名。
    const avoid = new Set([...allNames(repl), ...allNames(t.body)]);
    const fresh = freshName(t.param, avoid);
    self = { ...t, id: newId(), param: fresh,
      body: refreshBound(t.body, t.key, ctx),
      born: ctx.step, from: t.id,
      note: `α重命名 ${t.param}→${fresh}（避免捕获 ${t.param}）` };
    // key 不变：重命名保留绑定身份。
  }
  const body = subst(self.body, key, repl, replFV, ctx);
  return body === self.body && self === t ? t : { ...self, body };
}

// ---------- β 规约 ----------

// 在 id 指定的可规约位置规约一步；ctx.step 是结果步号。未找到返回 null。
export function reduceAt(root, redexId, ctx) {
  let found = null;
  function rec(node) {
    if (node.v === 'app') {
      if (node.id === redexId && node.fun.v === 'abs') {
        found = node;
        return subst(node.fun.body, node.fun.key, node.arg, new Set(freeVars(node.arg)), ctx);
      }
      const fun = rec(node.fun);
      const arg = rec(node.arg);
      return fun === node.fun && arg === node.arg ? node : { ...node, fun, arg };
    }
    if (node.v === 'abs') {
      const body = rec(node.body);
      return body === node.body ? node : { ...node, body };
    }
    return node;
  }
  const out = rec(root);
  return found ? { term: out, redex: found } : null;
}

// 按策略自动选一个可规约位置规约一步；无可规约位置返回 null。
export function reduceOnce(root, strategy, ctx) {
  const redex = pickRedex(root, strategy);
  if (!redex) return null;
  return reduceAt(root, redex.id, ctx);
}

// 连续规约，最多 limit 步。到达无 redex 才是正规形；超限只算暂停，绝不声称正规形。
export function reduceMany(root, strategy, limit, startStep = 0) {
  let term = root;
  let steps = 0;
  while (steps < limit) {
    const r = reduceOnce(term, strategy, { step: startStep + steps + 1 });
    if (!r) return { term, steps, status: 'normal-form' };
    term = r.term;
    steps++;
  }
  return { term, steps, status: 'paused' };
}

// ---------- 打印与显示 ----------

export function toString(t) {
  if (t.v === 'var') return t.name;
  if (t.v === 'abs') return `(λ${t.param}. ${toString(t.body)})`;
  return `(${toString(t.fun)} ${toString(t.arg)})`;
}

export function binderSuffix(key) {
  const m = /^b(\d+)$/.exec(key);
  return m ? subscript(Number(m[1])) : '';
}

// 受约束变量显示为 名字+绑定下标（区分同名不同作用域），自由变量只显示名字。
export function displayVar(node) {
  return node.bind === null ? node.name : node.name + binderSuffix(node.bind);
}

// 切成分词，供界面按节点 id 包 span（点击/悬停定位子式）。
export function tokens(t) {
  const out = [];
  const push = (text, id, role) => out.push({ text, id, role });
  (function rec(n) {
    if (n.v === 'var') { push(displayVar(n), n.id, 'var'); return; }
    if (n.v === 'abs') {
      push('(', n.id, 'paren');
      push('λ' + n.param + binderSuffix(n.key), n.id, 'binder');
      push('. ', n.id, 'dot');
      rec(n.body);
      push(')', n.id, 'paren');
      return;
    }
    push('(', n.id, 'paren');
    rec(n.fun);
    push(' ', n.id, 'space');
    rec(n.arg);
    push(')', n.id, 'paren');
  })(t);
  return out;
}
