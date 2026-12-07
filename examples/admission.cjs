'use strict';

// Usage: node examples/admission.cjs URL OUTPUT
// Uploads the fixture parts to the upload route and writes the JSON response
// (the exact object returned by task_support/http.cjs post) to OUTPUT.

const fs = require('node:fs/promises');
const path = require('node:path');
const {post} = require('../task_support/http.cjs');
const {parts} = require('../fixtures/request.cjs');

async function main() {
  const [url, output] = process.argv.slice(2);
  if (!url || !output) {
    console.error('usage: node examples/admission.cjs URL OUTPUT');
    process.exit(2);
  }

  const result = await post(url, parts);
  await fs.mkdir(path.dirname(path.resolve(output)), {recursive: true});
  await fs.writeFile(output, JSON.stringify(result, null, 2));
  console.log('wrote ' + output + ' (status ' + result.status + ')');
}

main().catch((err) => {
  console.error(err);
  process.exit(1);
});
