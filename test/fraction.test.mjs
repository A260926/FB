import { test } from 'node:test';
import assert from 'node:assert/strict';
import { F, fmt, fmtTerm } from '../src/fraction.mjs';

test('分数构造自动约分与分母符号规范化', () => {
  assert.equal(new F(4, 6).toString(), '2/3');
  assert.equal(new F(-4, -6).toString(), '2/3');
  assert.equal(new F(0, 5).toString(), '0');
  assert.equal(new F(7, 1).toString(), '7');
  assert.throws(() => new F(1, 0), /分母不能为 0/);
});

test('整数分数四则运算精确', () => {
  const a = new F(1, 3);
  const b = new F(1, 6);
  assert.equal(a.add(b).toString(), '1/2');
  assert.equal(a.sub(b).toString(), '1/6');
  assert.equal(a.mul(b).toString(), '1/18');
  assert.equal(a.div(b).toString(), '2');
  assert.equal(new F(-2, 5).neg().toString(), '2/5');
  assert.equal(new F(-2, 5).abs().toString(), '2/5');
});

test('比较与符号', () => {
  assert.ok(new F(1, 2).gt(new F(1, 3)));
  assert.ok(new F(-1, 2).lt(F.ZERO));
  assert.ok(F.ONE.eq(new F(2, 2)));
  assert.equal(new F(-3, 4).sign(), -1);
  assert.equal(F.ZERO.sign(), 0);
});

test('parse 支持整数、分数、带空白分数与有限小数', () => {
  assert.equal(F.parse('12').toString(), '12');
  assert.equal(F.parse('-3').toString(), '-3');
  assert.equal(F.parse('1/2').toString(), '1/2');
  assert.equal(F.parse(' -1/4 ').toString(), '-1/4');
  assert.equal(F.parse('2 / 3').toString(), '2/3');
  assert.equal(F.parse('0.5').toString(), '1/2');
  assert.equal(F.parse('-0.25').toString(), '-1/4');
  assert.equal(F.parse('1.0').toString(), '1');
  assert.equal(F.parse('0.125').toString(), '1/8');
  assert.equal(F.from(F.parse('2/3')).toString(), '2/3');
  assert.throws(() => F.parse('abc'), /合法有理数/);
  assert.throws(() => F.parse('1/0'), /分母不能为 0/);
});

test('fmt 使用排版负号且项格式化正确', () => {
  assert.equal(fmt(new F(-1, 2)), '−1/2');
  assert.equal(fmt(F.ZERO), '0');
  assert.equal(fmtTerm(F.ONE, 'x₁', true), 'x₁');
  assert.equal(fmtTerm(new F(-1), 'x₁', true), '−x₁');
  assert.equal(fmtTerm(new F(2, 3), 'x₂', false), ' + 2/3·x₂');
  assert.equal(fmtTerm(F.ZERO, 'x₃', false), '');
});

test('大数分数不丢精度（BigInt）', () => {
  const a = new F(1n, 3n);
  const b = new F(1n, 7n);
  assert.equal(a.add(b).toString(), '10/21');
  const big = new F(10n ** 30n, 1n);
  assert.equal(big.mul(big).n.toString(), (10n ** 60n).toString());
});
