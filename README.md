# Blessed independent width policies

`lib/`, `usr/` and `vendor/tng.js` are unchanged production files from the fixed Blessed source. The widget entry eagerly loads ansiimage, so its upstream tng dependency is included even though the demonstration does not display images.

Use Node 22+; no npm installation is required.
Existing behavior: `node task_support/run.cjs baseline`.
Terminal demonstration: `node task_support/demo.cjs`.
After implementation and adding the required tests: `node task_support/run.cjs target`.
The demonstration currently displays the original default policy; policy switching is part of the requested work.
`task_support/screen.cjs` creates real Screen/Program/Textarea on Node streams and sends keyboard and resize events through Program.
