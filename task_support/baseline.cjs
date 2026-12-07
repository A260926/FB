'use strict';
const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const ejs = require('../lib/ejs');

test('production renderFile: nested paths, locals, escaping, cache and async', async () => {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'ejs-baseline-'));
  const write = (name, text) => {
    const filename = path.join(dir, name);
    fs.mkdirSync(path.dirname(filename), {recursive:true});
    fs.writeFileSync(filename, text);
    return filename;
  };
  try {
    const main = write('main.ejs', '<header><%= name %></header><%- include("parts/card", {name: "card&"}) %>');
    write('parts/card.ejs', '<b><%= name %></b><%- include("footer") %>');
    write('parts/footer.ejs', '<i>nested</i>');
    assert.equal(await ejs.renderFile(main, {name:'A&'}, {cache:true}), '<header>A&amp;</header><b>card&amp;</b><i>nested</i>');
    assert.equal(await ejs.renderFile(main, {name:'B<'}, {cache:true}), '<header>B&lt;</header><b>card&amp;</b><i>nested</i>');
    const asyncMain = write('async.ejs', '<%= await value %><%- await include("parts/async") %>');
    write('parts/async.ejs', '<%= await value %>');
    assert.deepEqual(await Promise.all(['X&','Y<'].map(v => ejs.renderFile(asyncMain, {value:Promise.resolve(v)}, {async:true,cache:true}))), ['X&amp;X&amp;', 'Y&lt;Y&lt;']);
    const retry = write('retry.ejs', '<%- include("later") %>');
    await assert.rejects(ejs.renderFile(retry, {}, {cache:true}), error => error.message.includes('later') && error.message.includes('retry.ejs'));
    write('later.ejs', 'recovered');
    assert.equal(await ejs.renderFile(retry, {}, {cache:true}), 'recovered');
    console.log('BASELINE_OK nested-relative-include escaping cached-locals async-overlap missing-include-retry');
  } finally {
    ejs.clearCache();
    fs.rmSync(dir, {recursive:true,force:true});
  }
});
