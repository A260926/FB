使用 Node.js 22+ 和本机 Chrome/Chromium。设置 CHROME_BIN 为浏览器可执行文件，`node support/run.mjs baseline` 会用随包 TypeScript 的 transpileModule 编译生产源码、启动本地HTTP服务，在真实浏览器中运行已有控件检查，不使用DOM模拟器。`node support/run.mjs serve` 提供交互页面。

新增 `test/default-layers.browser.js`，导出 `async function run(check)`；check 接收真实布尔条件和唯一字符串标签，不满足即失败。标签以 layers/、revisions/、reset-plan/、ownership/、submission/ 分组，至少20个不同断言覆盖题面要求，不提供跳过或仅筛选部分测试的入口。通过相对路径从 .build/src 导入生产组件及 utilities/form，不能测试一份复制实现。运行 `node support/run.mjs target` 明确执行此文件，缺失、空白或未执行断言会失败。

src是固定真实上游依赖闭包，未实现createFormDefaultLayer。编译保留上游experimentalDecorators与useDefineForClassFields=false；__SHOELACE_VERSION__使用上游版本的普通构建常量，不替换生产函数。vendor/npm保留6份固定依赖；TypeScript仅携带单文件编译器运行时与其许可证，其他包保留发布源码。没有npm安装步骤或网络下载。浏览器属于运行环境，不随包携带。
