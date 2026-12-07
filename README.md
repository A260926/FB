Vue runtime-core 离线源码子集。packages/runtime-core、reactivity、shared、runtime-test 中的 src 保持上游原样，准确来源见 SOURCE.json，MIT许可证见LICENSE。upstream-tests 是原有Vitest测试阅读材料，不是此包运行入口。

需要Node.js 24+，无需npm install：

    node --import ./support/runtime.mjs --test test/*.test.mjs

runtime-test是Vue自己的custom renderer宿主，测试调用真实runtime-core createRenderer；不模拟浏览器DOM、CSS或布局。support/runtime.mjs仅设置编译期标志、包别名和TypeScript转译，vendor提供固定TypeScript 5.9.3编译器及许可证，没有实现组件保活或patch算法。新增生产改动放packages/runtime-core/src，测试放test/*.test.mjs。
