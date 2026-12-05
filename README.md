# Savi 形态分析练习

面向语言学课堂的合成语言（Savi）形态分析练习页。全部逻辑在浏览器本地 JavaScript 中运行，只读取本目录内的词库文件，不调用大模型、在线词典或任何外部服务。

## 运行

```sh
npm test            # 引擎 / 编辑器 / 预览服务器测试（node:test，无第三方依赖）
node tools/check-ui.mjs   # 静态检查：无外链、模块导入、页面元素 id
node tools/preview.mjs    # 本地预览 http://127.0.0.1:8080（PORT 可改）
```

`tools/check-materials.mjs` 仍保留，用于确认公开输入材料可读。

## 目录

| 路径 | 作用 |
| --- | --- |
| `data/savi.json` | 词库、有序音变规则、课堂练习材料（跨边界、删除音、同形异析） |
| `src/engine.js` | 双向引擎：词素 → 表层（生成）、表层 → 全部分析、来源映射、锁定剪枝 |
| `src/editor.js` | 词素编辑器顺序与上限逻辑（前缀 → 词根 → 后缀，最多 3 个词缀） |
| `ui.js` | 页面交互：词典点选、词素串互转、规则单步、分析卡片、词根锁定 |
| `index.html` / `styles.css` | 页面与样式 |
| `test/` | 引擎、编辑器、预览服务器测试 |
| `fixtures/sample.json` | 公开最小输入（pan + ba → pamba），测试直接读取 |

## 规则语义

词素按“前缀（按选择顺序）+ 词根 + 后缀（按选择顺序）”拼接，然后按 `rules` 数组顺序各应用一遍（每遍从左到右、匹配不重叠，后一条规则作用于前一条的输出）。

规则串用 `+` 表示零宽词素边界，例如 `n+b` → `m+b`：只在 `n` 与 `b` 真正分属两个词素时命中。没有 `+` 的模式也可以命中词素内部。

每个字符带稳定来源信息：

- `morphemeId`：来自哪个词典词素；
- `charIndex`：在该词素形式中的原始字符下标；
- `sourceId`：上一阶段的字符 id；`origin`：`lexeme` / `preserved` / `changed` / `inserted`。

删除音只移除被删字符，保留下来的字符（包括它后面的字符）的 `charIndex` 不会重排。替换按字符对齐：等长替换若字符多重集相同则按字符匹配（换位时字符保持身份），否则按位置对齐（同化 `n → m` 保留 `n` 的身份）；不等长替换用最长公共子序列对齐，插入字符标记为 `inserted`，其 `charIndex` 为 `null`。

## 分析

`analyze(data, surface)` 枚举有限空间：每个词典词根 × 至多三个有序前缀/后缀组合（总词缀 ≤ 3），逐个用同一 `generate` 引擎生成并只保留表层完全相等的分析。分析从不读取生成结果缓存，同一表层词的所有分析全部保留。`DEFAULT_SEARCH_LIMIT` 只作为超大空间的保护上限（当前词库 8120 个候选，远低于上限）。

锁定词根是纯剪枝：`filterAnalysesByRoot` 只在已有候选里按 `root.entryId` 过滤，不重新生成、不改写规则。锁定后保留该词根的全部兼容词素组合（含更长切分）。

## 练习材料

`data/savi.json` 的 `practice` 字段包含：

- 跨边界音变：`pan+ba → pamba`、`tas+ba → tazba`、`ka+pan+ba → kapamba`；
- 删除音与索引：`mera+a+ni → merani`、`ma+asa → masa`；
- 同形异析：`pamba`（4 条）、`merani`（2 条）、`kapan`（2 条）、`tasa`（4 条）、`pampe`（2 条）。

测试会独立从这些表层串重新分析，并核对候选集合、来源映射、锁定后的候选变化。

## 在线演示限制

本环境禁止本地端口绑定（`listen` 返回 `EPERM`），因此 `tools/preview.mjs` 只能在你自己的机器上运行；`test/preview.test.js` 在该环境下会自动跳过，其余测试与静态检查均通过。
