import { defineConfig } from "vite";
import { resolve } from "path";
import dts from "vite-plugin-dts";
import { readFileSync } from "fs";

const pkg = JSON.parse(readFileSync("./package.json", "utf-8"));

// Generate banner
const banner = `/*!
 * ${pkg.name} v${pkg.version}
 * ${pkg.description}
 *
 * @author ${pkg.author}
 * @license ${pkg.license}
 * @homepage ${pkg.homepage}
 */`;

// ESM entry + TypeScript declarations. The ESM build keeps the named
// `createHotkeys` export alongside the callable default export. The UMD/IIFE
// bundles are produced by vite.umd.config.ts from src/umd-entry.ts, whose
// only export is the callable default (with `createHotkeys` attached as a
// property), so window.hotkeys / module.exports stay callable exactly as before.
export default defineConfig({
  publicDir: false,
  // Vite defaults legalComments to "none", which strips the license banner.
  esbuild: {
    legalComments: "inline",
  },
  plugins: [dts({ bundleTypes: true, tsconfigPath: "./tsconfig.json" })],
  build: {
    lib: {
      entry: resolve(__dirname, "src/index.ts"),
      name: "hotkeys",
    },
    rollupOptions: {
      output: [
        {
          format: "es",
          banner,
          entryFileNames: "hotkeys-js.js",
        },
      ],
    },
    minify: false,
    sourcemap: true,
    target: "es2015",
    emptyOutDir: false, // Don't empty the output directory (UMD config writes the rest)
  },
});
