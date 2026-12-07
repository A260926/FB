import assert from 'node:assert/strict';
import { mkdtemp, mkdir, writeFile, rm } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import ejs from '../lib/esm/ejs.js';
const dir = await mkdtemp(join(tmpdir(), 'ejs-doc-'));
const loader = ejs.fileLoader;
try {
  await mkdir(join(dir, 'parts'));
  await writeFile(join(dir, 'page.ejs'), '<header><%= locals.title %></header><%- await include("./parts/card", {value: "child<&"}) %><footer>end</footer>');
  await writeFile(join(dir, 'parts/card.ejs'), '<p><%= locals.value %>:<%= locals.title %></p>');
  let loads = 0;
  ejs.fileLoader = path => { loads++; return loader(path); };
  const opts = { async: true, _with: false, cache: true };
  const root = join(dir, 'page.ejs');
  assert.equal(await ejs.renderFile(root, { title: '<Board>' }, opts), '<header>&lt;Board&gt;</header><p>child&lt;&amp;:&lt;Board&gt;</p><footer>end</footer>');
  assert.equal(loads, 2);
  console.log('BASELINE async_include_and_escape OK');
  const [a, b] = await Promise.all([
    ejs.renderFile(root, { title: 'A' }, opts),
    ejs.renderFile(root, { title: 'B' }, opts)
  ]);
  assert.ok(a.includes('<p>child&lt;&amp;:A</p>'));
  assert.ok(b.includes('<p>child&lt;&amp;:B</p>'));
  assert.equal(loads, 2);
  console.log('BASELINE compiled_cache_independent_locals OK');
  assert.throws(() => ejs.render('line1\n<% throw new Error("baseline-fault") %>', {}, { filename: join(dir, 'fault.ejs') }), error => error.message.includes('fault.ejs:2') && error.message.includes('baseline-fault'));
  console.log('BASELINE runtime_error_line OK');
  assert.equal(typeof ejs.renderDocumentFile, 'undefined');
  console.log('GAP document_output_nodes_and_dependency_graph absent');
} finally {
  ejs.fileLoader = loader;
  ejs.clearCache();
  await rm(dir, { recursive: true, force: true });
}
