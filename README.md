# 富文本粘贴原型：来源协商与结构保留

支持从另一份文档（自有片段）和表格软件（HTML/纯文本）粘贴内容到段落、列表、表格三类目标，
演示来源选择、结构变化与格式丢弃。仅使用 Node 与浏览器原生能力，无第三方依赖。

## 运行

```sh
node server.mjs            # 默认 http://127.0.0.1:8080/，PORT 可改
sh taskcheck.sh            # 契约检查 + node --test 全套测试
node --test test/task.test.mjs
```

> 受限沙箱若禁止本地端口绑定（EPERM），可在允许绑定的环境运行 `node server.mjs`。
> 自动化测试不依赖内核 socket：用内存双工流驱动真实 `http.Server` 的解析/路由/序列化管线，
> 覆盖完整 HTTP 保存、重载、拒绝与撤销。

## 目录

- `src/core.mjs`：纯 ESM 核心，浏览器与 Node 共用。导出
  `pasteDocument({document,target,clipboard}) -> {document,source,warnings,errors}`，
  另有 `parseHtml` / `parsePlain` / `decodeEntities` / `validateFragment`。
- `server.mjs`：`createServer({dataDir})` 工厂 + 直接运行入口。文档与粘贴历史落盘到
  `data/store.json`（原子写）；不做截图标注或文件管理。
- `public/`：`index.html` / `app.css` / `app.js`，浏览器原生 ESM 直接 import 同一份核心。
- `test/task.test.mjs`：34 个 `node:test` 用例。
- `fixtures/paste.json`：同一次粘贴的 fragment/html/plain 三来源样例。

## 文档 JSON 树

`doc` 含 `paragraph` / `list` / `table`；`paragraph` 含带 `bold` / `italic` / `link`
marks 的 `text`；`list` 含 `listItem`（可嵌套列表）；`table` 含 `row` 与 `cell`，
`cell` 内含段落。`target.path` 为 children 索引路径，段落 selection 为 Unicode 码点偏移，
表格 selection 为 `[row,col]` 矩形；`target.version` 必须等于 `document.version`。

## 来源协商（每次退回都在 warnings 给出原因）

1. `application/x-local-fragment`：仅 `version === 1` 且 schema 校验通过才采用；
   版本或结构不兼容 → 退回 HTML。
2. `text/html`：受限自研解析器（无 DOM 解析包）。解析失败或结构无法表达
   （如 `rowspan`/`colspan` 合并单元格、行列不齐）→ 退回纯文本，合并单元格场景明确要求用户
   显式改选 plain，绝不悄悄重复填充。
3. `text/plain`：换行分行、tab 分列（含 tab 生成表格，短行补空格）；无 tab 时每行一段落。

## 结构与安全规则

- HTML 不是 strip 后塞单段落：保留嵌套列表层级、段落/`<br>` 边界、表格行列与单元格内多段落。
- 不支持的样式（style/class、标题级别、下划线等）丢弃但**文字保留**，并逐条登记 warning。
- `script`/`style`/`noscript` 等子树整体不进入文档；`on*` 事件属性剥离；
  `javascript:`/`data:`/`vbscript:` 等危险 URL 剔除（含控制字符混淆），链接文字保留；
  仅允许 http/https/mailto 与相对 URL。粘贴数据不执行脚本。
- 实体（命名/十进制/十六进制）在文本与属性值上各解码一次，输出中的 `&` 不会二次解码。

## 表格矩形粘贴

- 1×1 片段可铺满任意多格选区；
- 多格片段必须与选区**同形**，或在折叠光标处按需扩展行列；
- 尺寸不合返回 `shape_mismatch` 错误，文档完全不变；
- 合并单元格第一版不支持。

## 版本与撤销

- 选择来源前保存目标快照；异步 `navigator.clipboard.read()` 结束后若 `document.version`
  已改变，提示重试而不插入新位置；服务端同样以 `version_stale`（HTTP 409）拒绝。
- 一次成功粘贴是一个撤销单位：服务端为每次粘贴保存 before/after 完整快照，
  `POST /api/documents/:id/undo` 一次还原整份文档，不存在逐单元格撤销。

## HTTP 接口

| 方法 | 路径 | 说明 |
| --- | --- | --- |
| GET/PUT | `/api/documents/:id` | 读取 / 覆盖文档（PUT 清空历史） |
| POST | `/api/documents/:id/paste` | 执行粘贴；成功 200 落盘，拒绝 409 且文档不变 |
| POST | `/api/documents/:id/undo` | 撤销最近一次粘贴 |
| GET | `/` `/app.js` `/app.css` `/src/core.mjs` `/fixtures/paste.json` | 白名单静态资源 |
