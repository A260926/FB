固定源码来自 Shopify/draggable，来源见题包元数据。src 原样保留，README.md 为原上游说明。

离线现有功能检查：`node support/dom-baseline.mjs`。依赖 Node >=20；happy-dom 20.0.11 及依赖、TypeScript 5.6.3 已随 vendor 提供，不需要 npm install。DOM 基线通过原始 Sensor.trigger 进入 Draggable/Sortable 生产链，验证克隆、实际 DOM 移动、原节点监听与候选取消；它不验证布局、鼠标命中或真实浏览器焦点。

真实浏览器入口：`node support/run.mjs`，需要已安装的 Chrome/Chromium，可通过 CHROME_BIN 指定。`node support/run.mjs --serve` 在 127.0.0.1:4173 提供演示页。页面源码在 support/index.html、demo.js，生产源码在每次运行时离线转译，不读网络。
