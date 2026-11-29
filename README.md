# View-local LOD source bundle

Use Node.js 22 or newer. No npm install, canvas, browser, GPU, service or download is needed.
`node task_support/run.mjs baseline` executes the unmodified production LOD and WebGL render-list collection.
`node task_support/run.mjs target` exercises future production APIs, new tests and a fresh example output.
The adapter reads the current WebGLRenderer.projectObject body, supplies its normal CPU dependencies, and only replaces the final geometry-upload bridge. It does not simulate GPU pixels or claim driver correctness.
See task_support/lod-contract.md. The original MIT license is in LICENSE.
