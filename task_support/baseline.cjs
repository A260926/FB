const assert = require('node:assert/strict');
const React = require('react');
const { renderToStaticMarkup } = require('react-dom/server');
const { Collapse, UnmountClosed } = require('../lib');
let checks = 0;
function equal(actual, expected) { assert.deepEqual(actual, expected); checks++; }
const events = [];
const c = new Collapse({
  ...Collapse.defaultProps, isOpened: false, children: 'panel', checkTimeout: 1000,
  onWork: value => events.push(['work', value]),
  onRest: value => events.push(['rest', value])
});
c.container = { style: { height: '0px', overflow: 'hidden' }, clientHeight: 0 };
c.content = { clientHeight: 180 };
c.onResize();
equal(events[0][1].isFullyClosed, true);
c.props = { ...c.props, isOpened: true };
c.onResize();
equal(c.container.style.height, '180px');
equal(events.at(-1)[0], 'work');
equal(events.at(-1)[1].contentHeight, 180);
c.container.clientHeight = 180;
c.onResize();
equal(c.container.style.height, 'auto');
equal(c.container.style.overflow, 'initial');
equal(events.at(-1)[1].isFullyOpened, true);
c.props = { ...c.props, isOpened: false };
c.getSnapshotBeforeUpdate();
equal(c.container.style.height, '180px');
c.onResize();
equal(c.container.style.height, '0px');
equal(events.at(-1)[0], 'work');
c.container.clientHeight = 0;
c.onResize();
equal(events.at(-1)[1].isFullyClosed, true);
const eventCount = events.length;
c.onResize();
// Upstream onRest repeats for repeated closed-state samples (Collapse.js:118-127).
equal(events.length, eventCount + 1);
equal(events.at(-1)[1].isFullyClosed, true);
c.componentWillUnmount();
equal(renderToStaticMarkup(React.createElement(UnmountClosed, { isOpened: false }, 'heavy')), '');
const markup = renderToStaticMarkup(React.createElement(UnmountClosed, { isOpened: true }, 'heavy'));
equal(markup.includes('height:auto'), true);
equal(markup.includes('heavy'), true);
console.log(`COLLAPSE_BASELINE assertions=${checks} measured=180 work=180px rest=auto close=0px lazy=unmounted`);
