// Browser renderer for attribution reports produced by src/attribution.mjs.
//
// renderAttribution(container, report, {view, onFocus})
//   view    "topDown" | "bottomUp" (defaults to "topDown")
//   onFocus optional callback receiving the array of frames from the tree root
//           to the clicked node, so the application can turn an actual
//           top-down path into a focus selection.
//
// Both views expose expandable, labelled nodes with total and self times.
// Nothing here fetches data: switching views re-renders the same report, which
// is how the window and focus selection stay intact across a view change.

function label(frame) {
  if (!frame) return 'all samples';
  const name = frame.functionName || '(anonymous)';
  const where = frame.url || '<native>';
  const line = frame.lineNumber >= 0 ? ':' + frame.lineNumber : '';
  const column = frame.columnNumber >= 0 ? ':' + frame.columnNumber : '';
  return name + '  ' + where + line + column;
}

function nodeElement(node, frames, options, depth) {
  const {onFocus, allowFocus} = options;
  const details = document.createElement('details');
  details.open = depth < 2;

  const summary = document.createElement('summary');
  summary.className = 'node';
  const name = document.createElement('span');
  name.className = 'node-label';
  name.textContent = label(node.frame);
  const times = document.createElement('span');
  times.className = 'node-times';
  times.textContent = ' total ' + node.total + ' μs · self ' + node.self + ' μs';
  summary.append(name, times);
  details.append(summary);

  const pathToHere = node.frame ? frames.concat([node.frame]) : frames;
  const body = document.createElement('div');
  body.className = 'node-body';
  if (onFocus && allowFocus && node.frame) {
    const focus = document.createElement('button');
    focus.type = 'button';
    focus.className = 'focus-button';
    focus.textContent = 'Focus on this path';
    focus.onclick = () => onFocus(pathToHere.slice());
    body.append(focus);
  }
  for (const child of node.children) {
    body.append(nodeElement(child, pathToHere, options, depth + 1));
  }
  details.append(body);
  return details;
}

export function renderAttribution(container, report, options = {}) {
  const view = options.view === 'bottomUp' ? 'bottomUp' : 'topDown';
  const tree = report[view];
  container.replaceChildren();

  const summary = document.createElement('div');
  summary.className = 'attribution-summary';
  const viewName = view === 'bottomUp' ? 'Inverted caller tree' : 'Top-down tree';
  summary.textContent =
    viewName +
    ' — selected ' + report.total + ' μs · unattributed ' + report.unattributed + ' μs';
  container.append(summary);

  if (!tree || tree.children.length === 0) {
    const empty = document.createElement('p');
    empty.className = 'empty';
    empty.textContent = 'No samples in this window.';
    container.append(empty);
    return;
  }

  // Focus selection only makes sense for real top-down call paths; the
  // inverted view is still fully expandable and shows total/self times.
  const focusOptions = {...options, allowFocus: view === 'topDown'};
  for (const child of tree.children) {
    container.append(nodeElement(child, [], focusOptions, 0));
  }
}
