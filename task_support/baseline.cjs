const assert = require('node:assert/strict');
const React = require('react');
const { renderToStaticMarkup } = require('react-dom/server');
const Height = require('../dist/cjs/index.cjs').default;
let checks = 0;
function check(value, pattern) { assert.match(value, pattern); checks++; }
function render(height, props = {}) {
  return renderToStaticMarkup(React.createElement(Height, { height, ...props }, 'sidebar text'));
}
check(render(120), /height:120px;overflow:hidden/);
check(render(-8), /height:0;overflow:hidden/);
check(render('auto'), /height:auto;overflow:visible/);
check(render('50%'), /height:50%;overflow:hidden/);
check(render(0), /aria-hidden="true"/);
check(render(120), /aria-hidden="false"/);
check(render(0, { animateOpacity: true }), /opacity:0/);
check(render(0, { 'aria-hidden': false }), /aria-hidden="false"/);
check(render('auto', { contentClassName: 'contents' }), /class="contents"/);
console.log(`HEIGHT_BASELINE assertions=${checks} numeric=120 negative=0 auto=visible percentage=50% aria=preserved`);
