const fs = require('node:fs');
const path = require('node:path');
const { JSDOM } = require('../vendor/dom/node_modules/jsdom');
async function tree(data, extra = {}) {
  const dom = new JSDOM('<!doctype html><html><body><div id="tree"></div></body></html>', {
    url: 'http://localhost/', runScripts: 'outside-only', pretendToBeVisual: true
  });
  const w = dom.window;
  w.eval(fs.readFileSync(path.join(__dirname, '../vendor/dom/node_modules/jquery/dist/jquery.js'), 'utf8'));
  for (const file of ['jstree.js', 'jstree.types.js', 'jstree.unique.js']) {
    w.eval(fs.readFileSync(path.join(__dirname, '../src', file), 'utf8'));
  }
  const $ = w.jQuery, el = $('#tree');
  await new Promise((resolve, reject) => {
    const timer = setTimeout(() => reject(new Error('tree ready timeout')), 2000);
    el.one('ready.jstree', () => { clearTimeout(timer); resolve(); });
    el.jstree({ plugins: ['types', 'unique'], ...extra,
      core: { data, check_callback: true, animation: 0, worker: false,
        themes: { url: false, dots: false, icons: false }, ...(extra.core || {}) } });
  });
  return { dom, w, $, el, instance: el.jstree(true), close: () => { el.jstree('destroy'); w.close(); } };
}
module.exports = { tree };
