// A launcher for future regressions, with no feature implementation or test cases.
const root = new URL('../', import.meta.url);
Deno.chdir(root);
const target = 'tests/unit_tests/vomnibar_handoff_test.js';
try {
  if (!(await Deno.stat(target)).isFile) throw new Error('not a file');
} catch {
  console.error('Missing target regression file: ' + target);
  Deno.exit(1);
}

async function runFiles(files, label) {
  const code = files.map(file => `await import(${JSON.stringify('./' + file)});`).join('\n') + `
    const shoulda = await import('./tests/vendor/shoulda.js');
    const ok = await shoulda.run();
    const stats = shoulda.getStats();
    if (!ok || stats.run === 0 || stats.failed !== 0) Deno.exit(1);
    console.log(${JSON.stringify(label)} + ' ' + stats.run);
  `;
  const result = await new Deno.Command(Deno.execPath(), {
    args: ['eval', code], stdout: 'inherit', stderr: 'inherit',
  }).output();
  if (!result.success) Deno.exit(result.code || 1);
}

// Separate processes prevent existing tests from hiding an empty new test file.
await runFiles([target], 'HANDOFF_TESTS_OK');
await runFiles([
  'tests/unit_tests/vomnibar_page_test.js',
  'tests/unit_tests/ui_component_test.js',
], 'UPSTREAM_TESTS_OK');
