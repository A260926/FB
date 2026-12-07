// Shared interactive directory scenario for examples/index.html and for the
// fixed harness (tools/worker.mjs, test_support/runner.js). Only production
// modules are imported here. runExample drives real DOM events and data
// updates and asserts the three requested demos: deep expansion, sibling
// reversal, and deleting a branch that owns a pending refresh.
import { mountDirectory } from '../app/tree.js';

// A deeper tree than the unit fixture: root/docs/draft/notes is four levels,
// and scratch/tmp is a removable branch with a child of its own.
export function demoFixture() {
  return {
    id: 'root', label: 'Workspace',
    children: [
      {
        id: 'docs', label: 'Documents',
        children: [{
          id: 'draft', label: 'Draft',
          children: [{ id: 'notes', label: 'Notes', children: [] }],
        }],
      },
      { id: 'assets', label: 'Assets', children: [] },
      {
        id: 'scratch', label: 'Scratch',
        children: [{ id: 'tmp', label: 'Temp', children: [] }],
      },
    ],
  };
}

const countOf = (host, id) => Number(host.querySelector('[data-count="' + id + '"]').textContent);
const nodeIdsIn = (host, containerId) =>
  Array.from(host.querySelector('[data-children="' + containerId + '"]').children)
    .map((el) => el.getAttribute('data-node'));

// Driven by the test/browser harness. The directory stays mounted on `host`
// when this resolves so the harness's own "renders actual directory" check
// can inspect it.
export async function runExample(host, check) {
  const data = demoFixture();
  const directory = mountDirectory(host, data);
  await directory.flush();

  check(typeof directory.update === 'function' && typeof directory.flush === 'function'
    && typeof directory.unmount === 'function', 'example: mountDirectory handle exposes update/flush/unmount');
  check(host.querySelectorAll('[data-node]').length === 5,
    'example: initial visible nodes are root/docs/draft/assets/scratch (got '
      + host.querySelectorAll('[data-node]').length + ')');
  check(host.querySelector('[data-node="notes"]') === null, 'example: deep leaf notes starts collapsed');
  check(host.querySelector('[data-node="tmp"]') === null, 'example: scratch child tmp starts collapsed');
  check(countOf(host, 'root') === 1 && countOf(host, 'docs') === 1
    && countOf(host, 'draft') === 1 && countOf(host, 'assets') === 1
    && countOf(host, 'scratch') === 1, 'example: every mounted node shows render count 1');

  // --- Demo 1: deep expansion (root > docs > draft > notes) ---------------
  const rootCountBeforeDeep = countOf(host, 'root');
  const docsCountBeforeDeep = countOf(host, 'docs');
  const draftCountBeforeDeep = countOf(host, 'draft');
  host.querySelector('[data-toggle="draft"]').click();
  await directory.flush();
  check(host.querySelector('[data-node="notes"]') !== null, 'example: clicking Draft reveals the deep Notes node');
  check(countOf(host, 'draft') === draftCountBeforeDeep + 1, 'example: deep toggle increments only Draft count');
  check(countOf(host, 'root') === rootCountBeforeDeep, 'example: deep expansion does not re-render root');
  check(countOf(host, 'docs') === docsCountBeforeDeep, 'example: deep expansion does not re-render docs');
  check(countOf(host, 'notes') === 1, 'example: newly mounted deep node renders once');

  // Expand the removable branch so its child is live for the deletion demo.
  host.querySelector('[data-toggle="scratch"]').click();
  await directory.flush();
  check(host.querySelector('[data-node="tmp"]') !== null, 'example: Scratch expands to show Temp');
  check(countOf(host, 'scratch') === 2, 'example: scratch render count increments on its toggle');

  // --- Demo 2: sibling reversal ------------------------------------------------
  const docsNodeBeforeReverse = host.querySelector('[data-node="docs"]');
  const draftNodeBeforeReverse = host.querySelector('[data-node="draft"]');
  data.children.reverse(); // [scratch, assets, docs]
  directory.update(data);
  await directory.flush();
  check(JSON.stringify(nodeIdsIn(host, 'root')) === JSON.stringify(['scratch', 'assets', 'docs']),
    'example: root siblings reverse to scratch,assets,docs (got ' + nodeIdsIn(host, 'root').join(',') + ')');
  check(host.querySelector('[data-node="docs"]') === docsNodeBeforeReverse,
    'example: reversal keeps the docs DOM node and its component state');
  check(host.querySelector('[data-node="draft"]') === draftNodeBeforeReverse,
    'example: reversal keeps the deep draft DOM node');
  check(host.querySelector('[data-node="notes"]') !== null,
    'example: deep expansion survives the sibling reversal update');

  // --- Demo 3: delete a branch containing a pending-refresh child --------------
  // Queue a refresh on tmp with a real click; the microtask drain has not run
  // yet when we replace the data and delete the whole scratch branch.
  host.querySelector('[data-toggle="tmp"]').click();
  data.children = data.children.filter((node) => node.id !== 'scratch');
  directory.update(data);
  await directory.flush();
  check(host.querySelector('[data-node="scratch"]') === null, 'example: deleted scratch branch is removed');
  check(host.querySelector('[data-node="tmp"]') === null, 'example: pending child tmp is removed with its branch');
  check(host.querySelectorAll('[data-node]').length === 5,
    'example: surviving tree is root/docs/draft/notes/assets (got '
      + host.querySelectorAll('[data-node]').length + ')');
  check(host.querySelector('[data-node="notes"]') !== null
    && host.querySelector('[data-node="assets"]') !== null, 'example: deep path and sibling survive branch deletion');
  await directory.flush();
  check(host.querySelector('[data-node="scratch"]') === null && host.querySelector('[data-node="tmp"]') === null,
    'example: the pending refresh cannot resurrect the deleted branch');

  // The remaining directory stays fully interactive after the surgery.
  host.querySelector('[data-toggle="docs"]').click();
  await directory.flush();
  check(host.querySelector('[data-node="draft"]') === null && host.querySelector('[data-node="notes"]') === null,
    'example: docs still collapses after branch deletion');
  host.querySelector('[data-toggle="docs"]').click();
  await directory.flush();
  check(host.querySelector('[data-node="draft"]') !== null && host.querySelector('[data-node="notes"]') !== null,
    'example: docs re-expands and the deep path returns');

  return directory;
}

// ---------------------------------------------------------------------------
// Browser page wiring for examples/index.html. Not used by the harness.
// ---------------------------------------------------------------------------
export function startPage(treeHost, controls) {
  let data = demoFixture();
  let directory = mountDirectory(treeHost, data);

  const flush = () => directory.flush();
  const byId = (id) => treeHost.querySelector('[data-toggle="' + id + '"]');

  function remount() {
    directory.unmount();
    treeHost.innerHTML = '';
    data = demoFixture();
    directory = mountDirectory(treeHost, data);
    return flush();
  }

  if (controls) {
    const deep = controls.querySelector('#btn-deep');
    const reverse = controls.querySelector('#btn-reverse');
    const remove = controls.querySelector('#btn-delete');
    const reset = controls.querySelector('#btn-reset');

    deep?.addEventListener('click', async () => {
      // Walk the deep path open, one toggle per collapsed level.
      if (!treeHost.querySelector('[data-node="draft"]')) {
        byId('docs')?.click();
        await flush();
      }
      if (treeHost.querySelector('[data-node="draft"]') && !treeHost.querySelector('[data-node="notes"]')) {
        byId('draft')?.click();
        await flush();
      }
      if (treeHost.querySelector('[data-node="scratch"]') && !treeHost.querySelector('[data-node="tmp"]')) {
        byId('scratch')?.click();
        await flush();
      }
    });

    reverse?.addEventListener('click', async () => {
      data.children.reverse();
      directory.update(data);
      await flush();
    });

    remove?.addEventListener('click', async () => {
      // Make sure the removable branch and its child are mounted, then arm a
      // pending child refresh and delete the branch in the same synchronous
      // turn — the component scheduler must cancel the stale child work.
      if (!treeHost.querySelector('[data-node="scratch"]')) return;
      if (!treeHost.querySelector('[data-node="tmp"]')) {
        byId('scratch')?.click();
        await flush();
      }
      byId('tmp')?.click();
      data.children = data.children.filter((node) => node.id !== 'scratch');
      directory.update(data);
      await flush();
    });

    reset?.addEventListener('click', () => { remount(); });
  }

  return { directory, remount };
}
