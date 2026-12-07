const $ = (id) => document.getElementById(id);

async function request(url, options) {
  const response = await fetch(url, options);
  const value = await response.json();
  if (!response.ok) throw new Error(value.error || 'request failed');
  return value;
}

const state = {
  view: 'topDown',
  focusFrames: [],
  raw: null,
};

function frameTuple(frame) {
  return JSON.stringify([
    frame.functionName,
    frame.url,
    frame.lineNumber,
    frame.columnNumber,
  ]);
}

// Turn a top-down frame path (as clicked in the rendered tree) into the
// complete root-to-node ID path that analyze() expects.  The profile tree is
// walked by matching the four-tuple identity one level at a time.
function resolveFocusIdPath(frames) {
  const profile = state.raw;
  if (!profile) return [];
  const parentOf = new Map();
  const nodeById = new Map();
  for (const node of profile.nodes) {
    nodeById.set(node.id, node);
    for (const child of node.children || []) parentOf.set(child, node.id);
  }
  const root = profile.nodes.find((node) => !parentOf.has(node.id));
  if (!root) return [];
  const path = [root.id];
  let cursor = root;
  for (const frame of frames) {
    const wanted = frameTuple(frame);
    const next = (cursor.children || []).find(
      (id) => frameTuple(nodeById.get(id).callFrame) === wanted,
    );
    if (!next) return [];
    path.push(next);
    cursor = nodeById.get(next);
  }
  return path;
}

function query() {
  const focus =
    state.focusFrames.length > 0 ? resolveFocusIdPath(state.focusFrames) : [];
  return new URLSearchParams({
    id: $('profile').value,
    from: $('from').value,
    to: $('to').value,
    focus: JSON.stringify(focus),
  });
}

function renderFocus() {
  const frames = state.focusFrames;
  $('focus').textContent = frames.length
    ? frames.map((f) => f.functionName || '(anonymous)').join(' › ')
    : 'whole profile';
  $('focus').title = frames.map((f) => frameTuple(f)).join('\n');
}

async function refreshProfiles() {
  const items = await request('/api/profiles');
  const selected = $('profile').value;
  $('profile').replaceChildren(
    ...items.map((item) => {
      const option = document.createElement('option');
      option.value = item.id;
      option.textContent = `${item.id}: ${item.samples} samples / ${item.duration} μs`;
      return option;
    }),
  );
  if (selected && items.some((item) => item.id === selected)) {
    $('profile').value = selected;
  } else if (items.length > 0) {
    $('profile').value = items[0].id;
  }
}

async function loadRaw() {
  state.raw = await request('/api/raw?id=' + $('profile').value);
  // Keep the window inside the selected profile's clock; captured profiles
  // use monotonic timestamps, so 25/110 would be out of range for them.
  const profile = state.raw;
  const from = Number($('from').value);
  const to = Number($('to').value);
  if (
    !Number.isFinite(from) ||
    !Number.isFinite(to) ||
    from < profile.startTime ||
    to > profile.endTime ||
    from > to
  ) {
    $('from').value = profile.startTime;
    $('to').value = profile.endTime;
  }
}

async function analyze() {
  try {
    const report = await request('/api/analyze?' + query());
    const {renderAttribution} = await import('/app-view.mjs');
    renderAttribution($('trees'), report, {
      view: state.view,
      onFocus: chooseFocus,
    });
    $('status').textContent =
      `${report.total} μs selected · ${report.unattributed} μs unattributed`;
  } catch (error) {
    $('status').textContent = error.message;
  }
}

function chooseFocus(frames) {
  state.focusFrames = frames;
  renderFocus();
  analyze();
}

function selectView(view) {
  state.view = view;
  for (const button of document.querySelectorAll('.view-tab')) {
    button.classList.toggle('active', button.dataset.view === view);
  }
  // Re-rendering from the same report/query keeps window and focus intact.
  analyze();
}

function wire() {
  $('profile').onchange = async () => {
    state.focusFrames = [];
    renderFocus();
    await loadRaw();
    analyze();
  };
  for (const id of ['from', 'to']) {
    $(id).onchange = analyze;
  }
  $('clear-focus').onclick = () => {
    state.focusFrames = [];
    renderFocus();
    analyze();
  };
  $('capture').onclick = async () => {
    try {
      $('status').textContent = 'capturing…';
      const captured = await request('/api/capture', {method: 'POST'});
      await refreshProfiles();
      $('profile').value = captured.id;
      state.focusFrames = [];
      renderFocus();
      await loadRaw();
      await analyze();
    } catch (error) {
      $('status').textContent = error.message;
    }
  };
  $('export').onclick = () => {
    location.href = '/api/export?' + query();
  };
  for (const tab of document.querySelectorAll('.view-tab')) {
    tab.onclick = () => selectView(tab.dataset.view);
  }
}

renderFocus();
wire();
await refreshProfiles();
await loadRaw();
selectView('topDown');
