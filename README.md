TanStack Query query-core 的离线源码子集，源码保持原样，准确来源见 SOURCE.json，MIT 许可证见 LICENSE。upstream-tests 保留相关原有 Vitest 测试供阅读；它们不属于此包的执行入口。

Node.js 24 或更新版本，无需 npm install：

    node --import ./support/runtime.mjs --test test/*.test.mjs

support/runtime.mjs 只负责 extensionless TS 导入解析和转译。随目录提供 TypeScript 5.9.3 编译器及 Apache-2.0 许可证；useDefineForClassFields=false 对应上游仅作类型覆盖的 override 字段语义。test 中 queryFn 使用本地确定性数据，没有 HTTP 或浏览器依赖。新增测试放 test/*.test.mjs。
