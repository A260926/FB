import { defineConfig } from 'vitest/config';
import { resolve } from 'path';

// Sandbox-friendly verification config: runs the same review-delete spec
// in jsdom (no browser server / local port binding). The canonical run is
// `npm run test:unit` (Playwright Chromium) via vitest.config.ts.
export default defineConfig({
  resolve: {
    extensions: ['.ts', '.js'],
  },
  test: {
    environment: 'jsdom',
    include: [resolve(__dirname, 'modules/review-delete.spec.ts')],
    setupFiles: [
      resolve(__dirname, '__helpers__/expect.ts'),
      resolve(__dirname, '__helpers__/cleanup.ts'),
    ],
  },
});
