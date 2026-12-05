使用 Node.js 18 或以上。无需 npm install。

`node tools/build.cjs` 会删除 .build 后重新转译生产源码，离线依赖随 vendor/ 附带。此入口做语法转译，不代替 TypeScript 类型检查。

`node tools/build.cjs && node tools/baseline.cjs` 运行既有行为示例。
