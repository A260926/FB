FullCalendar source: https://github.com/fullcalendar/fullcalendar
Commit: 791e71059c597473d48d1d1aa2f72cbff670252c
MIT: LICENSE.txt. src and assets/fullcalendar.* are unchanged upstream. The supplied runtime archive is installed locally with tar -xzf vendor/runtime.tgz. No npm install needed.
Run node --test test/baseline.test.mjs. This compiles src/main.ts with the bundled TypeScript compiler API, executes it in Happy DOM with real jQuery/Moment, and checks current model behavior. It does not verify pointer geometry.
Run node support/build.mjs, then open demo.html in a browser. Published assets/fullcalendar.js is reference only; demo and tests use the build from src.
Dependency origins and licenses: dependency-manifest.json, vendor/package-lock.json, node_modules package licenses inside vendor/runtime.tgz. support/test are added deterministic support, not a target implementation.
