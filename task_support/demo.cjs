const blessed = require('../');
const { content, policies, widths } = require('../fixtures/width-policies.json');

const policyNames = [
  'default upstream widths',
  'custom overrides: ' + Object.keys(policies[1]).map(function(ch) {
    return ch + '=' + policies[1][ch];
  }).join(', ')
];

let policyIndex = 0;
let widthIndex = 0;

const screen = blessed.screen({
  fullUnicode: true,
  forceUnicode: true,
  terminal: 'xterm-256color',
  widthOverrides: policies[0]
});

const header = blessed.box({
  parent: screen,
  top: 0,
  height: 2,
  tags: true,
  content: ''
});

const text = blessed.textarea({
  parent: screen,
  top: 2,
  left: 0,
  width: '100%',
  height: '90%',
  border: 'line',
  padding: 1,
  keys: true,
  scrollbar: { ch: ' ' },
  value: content
});

function refreshHeader() {
  header.setContent(
    'Width policies: Ctrl-W toggles table, Ctrl-R cycles width ('
    + widths[widthIndex] + ' cols), Ctrl-Q exits\n'
    + 'Current policy [' + policyIndex + ']: {bold}'
    + policyNames[policyIndex] + '{/bold}'
  );
  screen.render();
}

screen.key('C-w', function() {
  policyIndex = (policyIndex + 1) % policies.length;
  screen.setWidthOverrides(policies[policyIndex]);
  refreshHeader();
});

screen.key('C-r', function() {
  widthIndex = (widthIndex + 1) % widths.length;
  screen.program.cols = widths[widthIndex];
  screen.program.rows = screen.program.rows || 10;
  screen.program.emit('resize');
  refreshHeader();
});

screen.key('C-q', function() {
  return screen.destroy();
});

text.focus();
refreshHeader();
text.readInput(function() {});
