# 浏览器 Git 部分暂存工作面（三基底 · 块级 stage/unstage）

把一个文件里混在一起的两件改动拆开：界面左右并列展示 **HEAD → index 的已暂存差异** 与
**index → worktree 的未暂存差异**，按精确行 token 的 LCS 变更块选择执行 stage / unstage，
每次操作后从新 index 重算两侧。真正的写入全部经过 Git 索引（真实 `index.lock` 保护 +
临时候选索引 + 原子替换），**不提交、不改分支、不写工作树、不跑 hooks、不调外部 diff/filters、
不 stage 额外路径**。零 npm 依赖，唯一的本机外部工具是 `git`。

## 环境前提

- **Git ≥ 2.13**（用到 `git rev-parse --absolute-git-dir`、`update-index --index-info`
  的 mode 0 删除、`hash-object --no-filters`）。开发与测试在
  **Apple Git 2.54.0 (git version 2.54.0 (Apple Git-157))** 上验证通过。
  检查：`git --version`。
- **Node.js ≥ 20**（使用 ESM、`node:test`、`TextDecoder` fatal、`Buffer base64url`；
  开发验证版本 Node v26.13.1）。检查：`node --version`。
- 不需要 `npm install`，不需要网络。

## 夹具仓位置

演示小仓由 `fixtures/staging.json` 构造，固定目标路径 **`sample.txt`**、模式 **100644**：

| 基底 | 内容 |
| --- | --- |
| HEAD | `alpha\nstable\nbeta\ngamma\ndelta\n` |
| index（已部分暂存） | `ALPHA\nstable\nbeta\ngamma\ndelta\n`（`alpha→ALPHA` 已暂存） |
| worktree（磁盘） | `ALPHA\nstable\nbeta edited\ngamma\ndelta extra\n`（另有 `beta→beta edited`、`delta→delta extra` 两个未暂存块） |

- **夹具仓目录：`runtime/fixture-repo/`**（在项目根下；`server.mjs` 首次启动时自动创建）。
- 也可以手动重建：`node scripts/init-fixture.mjs`（或 `npm run fixture:init`），
  传入目录参数可构造到别处：`node scripts/init-fixture.mjs /path/to/demo-repo`。
- 仓内用 `-c core.hooksPath=/dev/null -c core.autocrlf=false` 与
  `GIT_CONFIG_GLOBAL=/dev/null GIT_CONFIG_NOSYSTEM=1` 构造，CRLF/字节不被配置改写。

> `fixture-check.mjs` 是任务自带的输入见证：它在临时目录真实建仓并读回三版本
> （`node fixture-check.mjs`）；`contract-consumer.mjs` 是固定的最小接口消费者。

## 启动

```sh
node server.mjs            # 或 npm start
# 打开 http://127.0.0.1:8787/
```

可选环境变量：

- `PORT`（默认 `8787`）、`HOST`（默认 `127.0.0.1`）
- `STAGING_REPO`：要操作的 Git 仓目录（默认 `<项目根>/runtime/fixture-repo`）
- `STAGING_PATH`：同一路径（默认取 `fixtures/staging.json` 的 `path`，即 `sample.txt`）

页面是纯静态资源 + JSON API；`public/app.js` 直接 import 同源的 `/core.mjs`
（即 `src/core.mjs`），勾选块时的即时预览与服务端用的是同一个计划器。

> 沙箱提示：在本任务的 macOS Seatbelt 沙箱里，绑定本地 TCP 端口会返回 EPERM；
> 在普通终端里 `node server.mjs` 可正常监听。测试不监听端口，而是用真实
> req/res 流对象直接驱动 `createApp()` 的 handler。

## 页面演示剧本（对应验收三点）

1. **已有部分暂存，再选一个未暂存块**：初始左栏有 1 个已暂存块（`alpha→ALPHA`），
   右栏有 2 个未暂存块（`beta→beta edited` 为 `#0`、`delta→delta extra` 为 `#1`，
   `stable`/`gamma` 是分隔上下文）。在右栏勾选 `#0`（或点卡片上的“暂存此块 #0”），
   点“暂存所选块”。右栏立即按新 index 重算：只剩 `delta extra` 且重新编号为 `#0`；
   用 `git show :sample.txt` 可见索引为
   `ALPHA\nstable\nbeta edited\ngamma\ndelta\n`，磁盘原字节仍是 worktree。
2. **撤回一个已暂存块**：在左栏勾选 `alpha→ALPHA` 块并“撤回所选块”（unstage `[0]`）。
   索引变为 `alpha\nstable\nbeta edited\ngamma\ndelta\n`，其余已暂存的
   `beta edited` 保留；HEAD 与工作树均不变。
3. **另一进程改变 index 后旧选择被拒绝**：先勾选一个块（页面持有绑定三基底的快照），
   点“演示：另一进程修改 index”（服务端用独立 `git add sample.txt` 子进程真实改索引，
   页面刻意不刷新快照），再执行刚才的选择 → 服务端重验快照失败，返回
   **409 `STALE_SNAPSHOT`**，索引保持不变；banner 里可一键加载最新状态。
   另有“持有 index.lock”按钮可演示 **409 `INDEX_LOCK_BUSY`**：工具只尝试
   `O_EXCL` 创建 `index.lock`，已存在就拒绝，绝不删除/强抢他人的锁。
   “重置夹具仓”可随时把演示仓恢复到 `staging.json` 状态。

页面底部还展示 HEAD/index/worktree 三基底原文，并显式区分 `null`（文件不存在）与
`""`（存在但为空文件）；CRLF token 与末行无换行有标记。

## 检查与测试

```sh
sh taskcheck.sh            # 运行固定消费者 contract-consumer.mjs + 完整 node:test 套件
node --test test/task.test.mjs
```

`test/task.test.mjs` 会在 `$TMPDIR` 下创建**独立的真实小 Git 仓**，覆盖：

- LCS 精确行 token、平局优先旧侧删除、相邻替换合并为一块、重复行确定性对齐；
- 固定夹具的 stage/unstage 链式契约与“操作后重算、旧编号不延续”；
- CRLF、末行无换行、空字符串 vs null（新增/删除/空文件）、200 行上限；
- 真实仓中核对 `git show HEAD:path`、`git show :path`、磁盘原始字节与
  `100644/100755` 模式；
- 过期三基底（HEAD 提交 / index blob / worktree 摘要任一变化 → 409 且索引不变）；
- 真实 `.git/index.lock` 竞争（他人持锁 → `INDEX_LOCK_BUSY`，锁文件保留、索引不变，
  释放后可成功）；
- binary、非法 UTF-8、symlink（索引 120000 与工作树符号链接）、gitlink（160000）、
  未合并索引（merge 冲突 stage 1/2/3）、rename（`git mv` 新旧路径）明确拒绝；
- HTTP handler 的状态/应用/409/400/静态资源/demo 端点。

> 说明：`taskcheck.sh` 按 TAP 摘要 grep `^# pass N$` / `^# fail 0$` / `^# skipped 0$`。
> Node 26 默认 spec reporter 不输出 `#` 摘要行，因此 `test/task.test.mjs` 自带一个
> 如实计数的薄包装，在根 `after` 打印等价摘要；用 Node 22 的 TAP 默认输出时会出现
> 重复摘要行，不影响门禁。

## 核心契约（`src/core.mjs`）

`makeStagePlan({ head, index, worktree, direction, selectedBlocks })` →
`{ index, staged, remaining, errors }`：

- 三个文本为 UTF-8 `string` 或 `null`；`null`=不存在，`""`=存在但为空。
- 行 token 按 `\n` 切分且保留终止符（`"a\r\n"` 是一个 token，末行无 `\n` 整体成 token）。
- 前缀 LCS DP + 回溯：匹配优先；同分时**先消费旧侧删除、再处理新侧插入**。
- 最大连续非 equal 操作 = 一个 block；按旧侧顺序从 0 编号；equal 上下文不进块、不可选。
- `direction:'stage'` 的编辑基底是 **index→worktree**：选中块取 worktree 侧重建新 index；
  `direction:'unstage'` 的基底是 **HEAD→index**：选中块撤回为 HEAD 侧，未选中的暂存保留。
- 重复编号、越界编号、负数/非整数、非法 direction/快照、超 200 行 → `errors` 非空且
  返回 `index:null` 与空块，不产生计划。
- 成功后 `staged = computeBlocks(head, newIndex)`、
  `remaining = computeBlocks(newIndex, worktree)`，全部重新编号。

## 服务端与索引安全（`src/git-store.mjs`、`server.mjs`）

- `GET /api/state`：读取并校验三基底，返回块列表与 `snapshot` token
  （base64url JSON 指纹：HEAD 提交 SHA 与路径 blob/模式、index 条目 blob/模式/sha256、
  worktree 字节 sha256/git blob、gitdir、路径）。
- `POST /api/apply`：`{ snapshot, direction, selectedBlocks }`
  1. 无锁重读三基底并比对快照 → 不符返回 **409 `STALE_SNAPSHOT`**（附带最新 state）；
  2. 调 `makeStagePlan`，编号非法 → **400 `INVALID_PLAN`**；
  3. `open(.git/index.lock, 'wx')` 取真实锁；已存在 → **409 `INDEX_LOCK_BUSY`**，
     不删不抢；
  4. 锁内再次重验快照；
  5. 复制真实 index 到临时候选 `index.stage-<pid>-<rand>`，以 `GIT_INDEX_FILE` 指向它，
     用 `git hash-object -w --no-filters --stdin` 写 blob、
     `git update-index --index-info` 写/删**仅此一路径**条目（模式保持
     `100644/100755`，新文件按磁盘执行位、撤回暂存删除按 HEAD 模式）；
  6. `rename(候选, index)` 同目录原子替换，随后释放自己创建的 `index.lock`；
  7. 重新读回 state 返回，页面据此重算两侧。
- 所有 git 子进程使用硬化环境：`GIT_CONFIG_GLOBAL=/dev/null`、
  `GIT_CONFIG_NOSYSTEM=1`、`core.hooksPath=/dev/null`、`core.autocrlf=false`、
  `core.fsmonitor=false`、`GIT_OPTIONAL_LOCKS=0`；不调用 `git diff` 等外部 diff，
  不经过 filters，不触碰 HEAD 与工作树。
- 演示端点 `/api/demo/external-change|reset|hold-lock|release-lock` 仅用于本地演示。

## 文件清单

```
server.mjs              HTTP 服务 + 路由 + 静态资源（导出 createApp 供测试）
src/core.mjs            纯 LCS 分块与 makeStagePlan（浏览器与服务端共用）
src/git-store.mjs       Git 三基底读取、快照指纹、锁保护原子应用、夹具构建/演示辅助
public/index.html       工作面页面骨架
public/app.js           交互、勾选、即时预览、API 调用与 409/锁冲突展示
public/styles.css       样式
test/task.test.mjs      25 个测试（核心契约 + 真实 Git 仓 + HTTP handler）
scripts/init-fixture.mjs  夹具仓构造脚本
fixtures/staging.json   公开合成夹具（三基底 + path + mode）
contract-consumer.mjs   固定最小接口消费者（taskcheck 第一步）
fixture-check.mjs       夹具真实建仓读回见证
taskcheck.sh            固定门禁：消费者 + 完整测试与摘要断言
```
