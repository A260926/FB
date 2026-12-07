const fs = require('node:fs');
const path = require('node:path');
const { execute } = require('./check.cjs');
async function main() {
  require(path.resolve(process.argv[2]));
  const result = await execute(JSON.parse(process.env.TASK_GROUPS));
  fs.writeFileSync(process.env.TASK_REPORT, JSON.stringify(result));
}
main().catch(error => { console.error(error); process.exitCode = 1; });
