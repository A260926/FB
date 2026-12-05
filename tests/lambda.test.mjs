// 核心算法测试：α 等价、自由变量保持、捕获规避、影子绑定、发散暂停、来源定位、存档恢复。
// 运行：node --test tests/
import test from 'node:test';
import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import {
  parse, toString, freeVars, alphaEquiv, reduceAt, reduceOnce, reduceMany,
  findRedexes, pickRedex, getCounters, setCounters, ensureCounters,
} from '../src/lambda.js';

const examples = JSON.parse(
  await readFile(new URL('../fixtures/examples.json', import.meta.url), 'utf8'));

test('捕获反例：(λx.λy.x) y 一步规约与 λz.y α 等价，绝不等于 λy.y', () => {
  const ex = examples.capture;
  const term = parse(ex.expr);
  assert.deepEqual(freeVars(term), ['y']);

  const step = reduceOnce(term, 'normal', { step: 1 });
  assert.ok(step, '存在可规约位置');
  const result = step.term;

  assert.ok(alphaEquiv(result, parse(ex.expectAlpha)), '结果应与 λz.y α 等价');
  assert.ok(!alphaEquiv(result, parse(ex.forbidden)), '结果不能是被捕获的 λy.y');
  assert.deepEqual(freeVars(result), ['y'], '自由变量集合保持 {y}');
  // 结果形为 λ<新名>. y，且新名不是 y
  assert.equal(result.v, 'abs');
  assert.notEqual(result.param, 'y');
  assert.equal(result.body.v, 'var');
  assert.equal(result.body.bind, null, 'y 必须仍是自由变量');
});

test('重命名保留绑定身份：α 重命名后 binderKey 不变', () => {
  const term = parse(examples.capture.expr);
  const innerAbs = term.fun.body; // λy. x
  assert.equal(innerAbs.v, 'abs');
  assert.equal(innerAbs.param, 'y');

  const { term: result } = reduceOnce(term, 'normal', { step: 1 });
  assert.equal(result.key, innerAbs.key, '重命名后的绑定身份与原 λy 相同');
  assert.match(result.note, /α重命名/, '节点上应记录重命名说明');
});

test('来源定位：结果中的自由变量 y 可回溯到初始输入的 y 节点', () => {
  const term = parse(examples.capture.expr);
  const origY = term.arg; // 初始项中作为参数的自由变量 y
  assert.equal(origY.v, 'var');
  assert.equal(origY.name, 'y');

  const { term: result } = reduceOnce(term, 'normal', { step: 1 });
  const y = result.body;
  assert.equal(y.born, 1, '该节点生于第 1 步');
  assert.equal(y.from, origY.id, 'from 指向初始输入中的 y 节点');
});

test('影子绑定：内层 λx 遮蔽外层，(λx.λx.x) y → 恒等函数', () => {
  const ex = examples.shadow;
  const term = parse(ex.expr);
  // 解析时变量 x 应绑定到内层抽象
  const innerAbs = term.fun.body;
  const occ = innerAbs.body;
  assert.equal(occ.bind, innerAbs.key, 'x 绑定到内层 λx 而非外层');
  assert.notEqual(occ.bind, term.fun.key);

  const { term: result } = reduceOnce(term, 'normal', { step: 1 });
  assert.ok(alphaEquiv(result, parse(ex.expectAlpha)));
  assert.deepEqual(freeVars(result), [], '恒等函数没有自由变量');
});

test('发散项 Ω：每步 α 等价于自身，超限状态为 paused 而非 normal-form', () => {
  const ex = examples.omega;
  const term = parse(ex.expr);
  const once = reduceOnce(term, 'normal', { step: 1 });
  assert.ok(alphaEquiv(once.term, term), 'Ω 一步规约后仍是 Ω（α 等价）');

  const run = reduceMany(term, 'normal', 50);
  assert.equal(run.status, 'paused', '不终止时只能暂停');
  assert.notEqual(run.status, 'normal-form', '绝不能声称找到正规形');
  assert.equal(run.steps, 50);
});

test('嵌套捕获：(λx.λy. x y) y → λz. y z，自由变量保持 {y}', () => {
  const ex = examples.eta_like;
  const { term: result } = reduceOnce(parse(ex.expr), 'normal', { step: 1 });
  assert.ok(alphaEquiv(result, parse(ex.expectAlpha)));
  assert.deepEqual(freeVars(result), ['y']);
  // 形为 λ<新名>. (y <新名>)
  assert.equal(result.body.v, 'app');
  assert.equal(result.body.fun.bind, null);
  assert.equal(result.body.arg.bind, result.key);
});

test('α 等价：λx.x ≡ λy.y；λx.λy.x ≢ λx.λy.y；影子项 λx.λx.x ≡ λy.λz.z', () => {
  assert.ok(alphaEquiv(parse('lambda x. x'), parse('lambda y. y')));
  assert.ok(!alphaEquiv(parse('lambda x. lambda y. x'), parse('lambda x. lambda y. y')));
  assert.ok(alphaEquiv(parse('lambda x. lambda x. x'), parse('lambda y. lambda z. z')));
  assert.ok(!alphaEquiv(parse('x'), parse('y')), '不同的自由变量不等价');
});

test('策略分歧：正规序先约最外，应用序先约最内', () => {
  const term = parse('(lambda x. lambda y. x) ((lambda z. z) y)');
  const reds = findRedexes(term);
  assert.equal(reds.length, 2);

  const normal = pickRedex(term, 'normal');
  const applicative = pickRedex(term, 'applicative');
  assert.equal(normal.id, term.id, '正规序选最外层红色');
  assert.equal(applicative.id, term.arg.id, '应用序选参数内的最内层红色');

  // 两条路径最终殊途同归（α 等价）
  const byNormal = reduceMany(term, 'normal', 20);
  const byApplicative = reduceMany(term, 'applicative', 20);
  assert.equal(byNormal.status, 'normal-form');
  assert.equal(byApplicative.status, 'normal-form');
  assert.ok(alphaEquiv(byNormal.term, byApplicative.term));
});

test('多步规约到正规形：((λx.λy.x) y) z → y，全程自由变量不丢', () => {
  const term = parse('(lambda x. lambda y. x) y z');
  assert.deepEqual(freeVars(term), ['y', 'z']);
  const run = reduceMany(term, 'normal', 20);
  assert.equal(run.status, 'normal-form');
  assert.equal(toString(run.term), 'y');
  assert.deepEqual(freeVars(run.term), ['y']);
});

test('手动指定位置规约等价于对应策略选择', () => {
  const term = parse('(lambda x. lambda y. x) ((lambda z. z) y)');
  const inner = pickRedex(term, 'applicative');
  const manual = reduceAt(term, inner.id, { step: 1 });
  const auto = reduceOnce(term, 'applicative', { step: 1 });
  assert.ok(alphaEquiv(manual.term, auto.term));
  assert.equal(reduceAt(term, 'nope', { step: 1 }), null, '不存在的 id 返回 null');
});

test('存档往返：JSON 序列化恢复后 α 等价且可继续规约，id 不冲突', () => {
  const term = parse(examples.capture.expr);
  const { term: stepped } = reduceOnce(term, 'normal', { step: 1 });

  const saved = JSON.stringify({ terms: [term, stepped], counters: getCounters() });
  const loaded = JSON.parse(saved);
  setCounters(loaded.counters);
  ensureCounters(loaded.terms);

  assert.ok(alphaEquiv(loaded.terms[1], stepped));
  // 恢复后继续解析/规约，新节点 id 不得与已有节点冲突
  const ids = new Set();
  (function collect(t) {
    ids.add(t.id);
    if (t.v === 'abs') collect(t.body);
    else if (t.v === 'app') { collect(t.fun); collect(t.arg); }
  })(loaded.terms[1]);
  const fresh = parse('(lambda w. w) a');
  (function check(t) {
    assert.ok(!ids.has(t.id), `新节点 id ${t.id} 与恢复的旧节点冲突`);
    if (t.v === 'abs') check(t.body);
    else if (t.v === 'app') { check(t.fun); check(t.arg); }
  })(fresh);
});

test('解析器：语法糖 λx y. t、反斜杠与 lambda 关键字、错误输入', () => {
  assert.ok(alphaEquiv(parse('λx y. x y'), parse('lambda x. lambda y. x y')));
  assert.ok(alphaEquiv(parse('\\x. x'), parse('lambda x. x')));
  assert.throws(() => parse('(lambda x. x'), /期望/);
  assert.throws(() => parse('lambda . x'), /参数名/);
  assert.throws(() => parse('x )'), /多余/);
});
