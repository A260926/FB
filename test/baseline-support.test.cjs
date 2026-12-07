'use strict';
const test = require('node:test');
const assert = require('node:assert/strict');
const {load, browser} = require('./browser-fixture.cjs');
for (const entry of ['index.js', 'page.js', 'page.mjs']) {
  test(`${entry}: base parameters and application history state`, async () => {
    const {page, window} = await load(entry);
    page.base('/app'); let seen;
    page('/user/:id', ctx => {seen = ctx;});
    page.show('/app/user/42', {draft: 'kept'});
    assert.equal(seen.params.id, '42');
    assert.equal(page.current, '/user/42');
    assert.equal(window.history.state.draft, 'kept');
    assert.equal(window.location.pathname, '/app/user/42');
    page.replace('/app/user/43', {draft: 'replacement'});
    assert.equal(window.history.length, 2);
    assert.equal(seen.params.id, '43');
  });
  test(`${entry}: delayed exit precedes enter but history changes immediately`, async () => {
    const {page, window} = await load(entry); let release; const calls = [];
    page('/from', () => {}); page('/to', () => calls.push('enter'));
    page.exit('/from', (ctx, next) => {calls.push('exit'); release = next;});
    page.show('/from'); page.show('/to');
    assert.deepEqual(calls, ['exit']);
    assert.equal(window.location.pathname, '/to');
    assert.equal(page.current, '/to');
    release(); assert.deepEqual(calls, ['exit', 'enter']);
  });
  test(`${entry}: same-path return permits an earlier callback to continue`, async () => {
    const {page} = await load(entry); const held = []; const completed = [];
    page('/a', (ctx, next) => {held.push({ctx, next});}, ctx => completed.push(ctx));
    page('/b', () => {});
    page.show('/a'); page.show('/b'); page.show('/a');
    assert.equal(held.length, 2); assert.notEqual(held[0].ctx, held[1].ctx);
    held[0].next();
    assert.equal(completed.length, 1); assert.equal(completed[0], held[0].ctx);
    console.log(`BASELINE_SAME_PATH_OLD_NEXT=${entry}:continued`);
  });
  test(`${entry}: registration during traversal is visible in the same traversal`, async () => {
    const {page} = await load(entry); const calls = [];
    page('/x', (ctx, next) => {page('/x', () => calls.push('late')); next();});
    page.show('/x'); assert.deepEqual(calls, ['late']);
  });
  test(`${entry}: popstate and stop use instance-local browser handlers`, async () => {
    const {page, window} = await load(entry); const calls = [];
    page('/', () => calls.push('/')); page('/one', () => calls.push('/one')); page('/two', () => calls.push('/two'));
    page.start({window, click: false}); page.show('/one'); page.show('/two');
    window.history.back();
    assert.equal(page.current, '/one'); assert.equal(calls.at(-1), '/one');
    const other = browser('/other'); const second = page.create(); let count = 0;
    second('/other', () => count++); second.start({window: other.window, click: false});
    page.stop(); const previous = calls.length; window.history.go(1);
    assert.equal(page.current, ''); assert.equal(calls.length, previous);
    second.show('/other'); assert.equal(count, 2);
  });
}
