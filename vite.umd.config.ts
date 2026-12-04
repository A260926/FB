import { defineConfig } from "vite";
import { resolve } from "path";
import { readFileSync } from "fs";
import terser from "@rollup/plugin-terser";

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

// UMD (CommonJS/AMD/browser global) and IIFE minified builds.
//
// The entry only has a default export: the callable hotkeys object created by
// src/index.ts, which already carries `createHotkeys` as an own property.
// Rollup therefore emits the historical wrapper shape where
// `module.exports` / `window.hotkeys` IS the callable function (not a
// `{ default, createHotkeys }` namespace), while consumers can still reach the
// new factory via `hotkeys.createHotkeys(document)`.
export default defineConfig({
  publicDir: false,
  esbuild: {
    legalComments: "inline",
  },
  build: {
    lib: {
      entry: resolve(__dirname, "src/umd-entry.ts"),
      name: "hotkeys",
    },
    rollupOptions: {
      output: [
        {
          format: "umd",
          banner,
          entryFileNames: "hotkeys-js.umd.cjs",
          name: "hotkeys",
          footer: `
// CommonJS compatibility
if (typeof module === "object" && module.exports) {
  module.exports.default = module.exports;
}
// AMD compatibility
if (typeof define === "function" && define.amd) {
  define([], function() { return hotkeys; });
}`,
        },
        {
          format: "iife",
          banner,
          entryFileNames: "hotkeys-js.min.js",
          name: "hotkeys",
          plugins: [
            terser({
              format: {
                comments: "some",
              },
            }),
          ], // 仅对 IIFE 格式进行压缩
        },
      ],
    },
    minify: false,
    sourcemap: true,
    target: "es2015",
    emptyOutDir: false,
  },
});
