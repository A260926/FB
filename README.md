# 条目详情工作台

直接用 Chrome 打开 index.html 可查看现有场景。运行 `node tools/baseline.mjs` 检查真实生产 inspector 与原始 Floating UI 在固定测量平台下的定位和关闭；不证明浏览器布局。`node tools/check.mjs baseline` 启动独立 headless Chrome，检查实际布局、观察滚动及详情关闭。Node >=22（原生 WebSocket），Chrome 默认位于 macOS /Applications，也可用 CHROME_BIN 指向本机浏览器。

新增功能接口在 docs/reveal-contract.md。`node tools/check.mjs target` 会清除旧结果并检查必需文件，再执行固定消费者、你的测试及可看示例。结果写入 out/target.json。seed 中尚无新增显露实现、测试或示例。上游 MIT 运行库位于 vendor，应用代码为独立编写的生产场景；来源见 SOURCES.md。无需网络或 npm install。
