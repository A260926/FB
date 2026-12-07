# 智能家居场景模拟器（本地模拟，不接真实设备）

纯 Node 内置模块实现，无 npm 依赖、无外部服务、不连接任何门锁/电机/真实家居；
所有“设备命令”只写入模拟命令日志。

## 运行

```sh
node server.mjs          # 正常环境监听 http://127.0.0.1:8080（PORT 可覆盖）
sh taskcheck.sh          # 契约检查 + 全量测试
node --test test/task.test.mjs
```

页面在 `public/index.html`：拖动传感值、切换场景、手动接管设备；右侧展示每条规则
命中/压制/unknown/冻结的解释（解释均绑定 `snapshot.revision` 与 `rulesVersion`）。

> 当前执行沙箱禁止 bind TCP/Unix socket（EPERM）。`server.mjs` 仍是标准
> `http.Server`，在普通环境直接 `node server.mjs` 即可；测试通过
> `attachToTransport()` 把同一个 server 挂到内存 socket 对上，走 Node 完整
> HTTP/1.1 解析与序列化，属于真实 HTTP 端到端核对，而非函数直调。

## 决议规则（src/core.mjs）

- 声明式 `all/any`（eq/ne/lt/lte/gt/gte）+ `priority` + `actions`，不执行 JavaScript。
- 每轮固定整组淘汰：各属性选最高 priority 候选；同级不同值则**冻结该属性**并淘汰
  全部写入者，低层不得接管。
- 互锁组在整个候选命令集上检查（即使写的是不同属性）：不同 priority 淘汰较低优先级
  整条规则；同级冻结整个互锁组；单规则内部互锁只淘汰该规则。
- 规则只能整组成立或整组退出，不发一半、不残留已退出规则的动作。
- 命令叠到 `current` 后再查互锁：旧状态未被明确关闭造成冲突时，淘汰对侧启用规则，
  不自动补发关闭命令；冻结属性不发命令并保留 current。
- 手动接管是最高优先级候选但不能绕过互锁；互锁的新接管请求返回 409 并保留原接管。
- 传感缺失/快照过期为 unknown，绝不按 false 关设备，保留状态并给出等待原因。
- 同 `(revision, rulesVersion)` 重复提交不重复发命令；规则版本变化即使 revision
  不变也重新计算。

## 主要接口

`GET /api/state|/api/rules|/api/timeline|/api/log`、
`POST /api/evaluate|/api/snapshot|/api/scene|/api/tick|/api/rules(写用 PUT)|/api/override|/api/manual|/api/reset`。

状态持久化在 `data/state.json`（已 gitignore），可用 `SIM_DATA_DIR` 改目录。
