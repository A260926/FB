# 锁页修订客户端（Locked-Page Script Editor）

拍摄用剧本的基准页号已锁定。本项目实现一个锁页修订客户端：左侧按**已锁定的基准页窗口**
编辑动作段与人物台词，右侧用同一份布局对象渲染真正排好的逐页纸张；溢出只在**所属窗口**
后插入 `1A`、`1B` 这样的字母续页，删空的基准页保留一行 `OMITTED`，原页号永远不因为
前面增加字母页而变化，也不会把整个剧本重新编号。

只使用 Node 内置模块、HTML/CSS 与原生浏览器 ES Module，不安装编辑器、排版或 PDF 库，
不做剧本 CMS、音视频播放或文件管理。

## 运行

```sh
node server.mjs                 # 默认 http://127.0.0.1:8787
PORT=9000 node server.mjs       # 改端口
LOCKED_SCRIPT_DATA_DIR=/path/to/data node server.mjs  # 结构化版本存储目录
```

首次启动若数据目录没有 `script.json`，会用 `fixtures/locked-script.json` 播种（修订号 1）。
保存采用临时文件 + 原子 rename，文档形状为 `{revision, input, savedAt}`；服务保存的是
原始窗口/块与当前修订号，页面布局始终是该版本的派生结果。

> 若在受限沙箱中启动遇到 `listen EPERM`，是本地端口绑定被沙箱关闭；
> 在普通终端运行上述命令，或在沙箱设置中允许 `sandbox.network.allowLocalBinding` 后即可。

## 校验

```sh
sh taskcheck.sh                 # 固定 consumer + node:test 全套（TAP 汇总断言）
node contract-consumer.mjs      # 固定公开样例消费者
node --test test/task.test.mjs  # 30 项任务测试
```

`taskcheck.sh` 显式使用 `--test-reporter=tap`，以便在 Node 22（默认 TAP）与 Node 26
（默认 spec）下都满足 `# pass N / # fail 0 / # skipped 0` 断言。

## 目录

| 路径 | 职责 |
| --- | --- |
| `src/core.mjs` | `layoutLockedScript(input)` → `{status,pages,errors}`；完整输入校验、Unicode 标量硬折、窗口锁页与台词分片 |
| `src/print.mjs` | `renderPrintHtml(layout)`：预览、浏览器打印与 `GET /api/print` 共用的显式分页 HTML；`extractPrintRowTexts/Labels` 供测试核对行序 |
| `src/editor.mjs` | 与 DOM 无关的编辑状态：整稿快照撤销/重做、增删块、动作逐行拆分、`diffScripts` 未保存稿 vs 已保存稿 |
| `server.mjs` | 内置 HTTP 服务：静态页面/模块路由、`GET/PUT /api/script`、`GET /api/layout`、`GET /api/print`；`createRequestHandler(store)` 可在无端口环境下直接测试 |
| `public/index.html` `styles.css` `app.js` | 双栏客户端：窗口标签、块编辑、逐页纸张、点击行定位段落、对比弹窗、撤销/重做、保存/重开、同序打印 |
| `test/task.test.mjs` | 覆盖标记挤占容量、禁止单行尾片、整段移页、前窗增删不影响后窗、OMITTED/续页消失、硬折、空行、无效输入后编辑、撤销恢复、HTTP 保存重开与打印行序一致 |
| `fixtures/locked-script.json` | 公开样例（pageRows=5：`1 / 1A / 2 / 3(OMITTED)`） |

## 排版模型（与 INPUTS.md 一致）

- 输入 `{columns(16..40), pageRows(5..20), windows(1..8)}`；window `{id,number(1..999 唯一且递增),blocks(≤16)}`，
  block id 全剧唯一；全部 `text` 标量总数 ≤ 4096。
- 每个 Unicode 标量算一格：`text.split('\n')` 后按标量序列以 `columns` 硬折，
  不按 UTF-16 单元、不按词、不折叠空格；空逻辑行与末尾 LF 保留空行。
- 每个 window 独立从原号基准页开始；基准页 label=`String(number)`，续页为同号 + `A..Z`
  （最多 26 张，第 27 张返回 `status:'limit'`、`pages:[]`，不发布半套页）。
- 动作行逐行贪心填满；同页相邻块不自动加空行（空动作文本本身占一空行）。
- 台词分片先扣标记预算：首片人物行 `speaker`，后续片 `speaker (CONT'D)`；
  本片之后仍有正文时末尾占一行 `(MORE)`。先尝试人物行+全部剩余正文完整放入余量；
  放不下才选最长合法前缀 `k`（`k ≤ 余量-2`、`k ≥ 2`、`剩余-k ≥ 2`）；
  没有合法片时余量留白、完整剩余台词移到本窗下一张空页——绝不先放孤立人物行，
  也不允许 2 行 + 1 行单行尾片。
- 窗内无块时基准页 `omitted:true`，仅一行 `{kind:'omitted',blockId:null,text:'OMITTED'}`。
- 页面行对象即编辑预览与打印使用的同一份布局对象：
  `{windowId,label,continued,omitted,rows}`，行 `{kind,blockId,text,lineIndex?}`；
  打印只把这些行逐页写成显式分页 HTML，不再用 CSS 自动回流计算另一套结果。

## HTTP API

- `GET /api/script` → `{ok,revision,input}`（当前已保存结构化版本）
- `PUT /api/script`，body `{input}` → 校验通过则 `{ok,revision,input}` 且修订号 +1；
  无效返回 `422 {ok:false,status:'invalid',errors:[{path,message}]}`，不覆盖当前版本
- `GET /api/layout` → `{revision,layout}`（core 派生布局）
- `GET /api/print` → 已保存版本的自包含分页 HTML（行序与 `/api/layout` 一致）
- 静态：`/`、`/app.js`、`/styles.css`、`/core.mjs`、`/editor.mjs`、`/print.mjs`、`/fixture.json`
