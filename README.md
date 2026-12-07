# Lumino linked split handles source slice

Node 22+ and Chrome/Chromium are used. The fixed TypeScript 5.4.5 compiler is included under vendor/typescript with its license. All required Lumino production modules and CSS are included; no npm install is needed.

Build offline: `node task_support/build.cjs`. Open `demo.html` directly in a browser to see two ordinary upstream SplitPanels. Shared guide and collapse/restore controls are the requested change.
Existing constraint/messaging paths plus real DOM layout and ordinary pointer movement: `node task_support/run.cjs baseline`.
After adding the requested implementation and browser tests: `node task_support/run.cjs target`. Set `CHROME_BIN` if Chrome/Chromium is elsewhere. The target requires an actual browser and does not replace DOM geometry with fixed-value mocks.

Add the new production class at `packages/widgets/src/splithandlegroup.ts`; the builder exposes it as `L.SplitHandleGroup` if present. New imports within the included source packages are followed automatically. The source builder transpiles real TypeScript with a fixed compiler and resolves actual imports; it supplies no library stubs.

The driver uses a real headless browser in single-process mode, verifies the complete DOM result, then closes it. A completed result is required before controlled shutdown; timeouts without a complete result fail. Browser lifecycle and DOM output are recorded under `.task-build/`.
