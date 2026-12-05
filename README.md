# 机器人教学的示教点坐标切换（离线示教点管理应用）

不连接机器人的示教点管理与路径预览应用：学员在三维视图中移动虚拟工具，把**笛卡尔位姿**保存到工件坐标系，再切换到基座/工具坐标查看同一位姿。应用不做机械臂逆运动学。

- 后端：Go 标准库（`net/http`、`encoding/json`、`os`），无第三方依赖。
- 前端：原生 JavaScript + 原生 WebGL（无框架、无 npm 依赖）。
- 所有距离内部统一存毫米；单位字段只影响显示与录入。

## 目录结构

```
cmd/genexample/        生成样例工程（偏心工具 + 倾斜工件 + 近半周旋转）
cmd/teachpoint/        HTTP 服务与 JSON API（标准库 net/http）
internal/transform/    向量、四元数、刚体变换、最短旋转 slerp
internal/project/      工程模型、坐标往返、重标定两语义、法兰/刀尖轨迹、存取
web/                   前端页面、原生 WebGL 渲染器、与 Go 对齐的 JS 数学库
tests/                 Node 数值测试（node --test）
examples/              生成的样例工程 JSON
fixtures/sample.json   公开参考值（重标定两语义的期望数值）
```

## 运行

```bash
go run ./cmd/genexample           # 生成 examples/eccentric-tilted.json（已附带）
go run ./cmd/teachpoint           # 默认 127.0.0.1:8080，浏览器打开该地址
# 可选参数：-addr 127.0.0.1:9000 -project path/to/project.json
```

## 测试（可重复运行）

```bash
go test ./...            # Go 数值测试 + HTTP handler 端到端测试（httptest，不绑端口）
go vet ./...
gofmt -l .               # 无输出即格式正确
node --test tests/       # 前端数学库数值测试，与 Go 用例对齐
node tools/check-materials.mjs
```

## 领域规则与实现位置

### 1. 点保存在哪个坐标系

示教点（`internal/project.Point`）保存的是**刀尖相对工件坐标系的局部位姿**，从不直接存世界坐标。
切换查看坐标系只是同一位姿的不同表达：

- 基座坐标：`frameBase ∘ localPose`（`TipWorldPose`）
- 工件坐标：`frameBase⁻¹ ∘ worldPose`（`PoseInFrame`）
- 工具坐标：以工具自身朝向构成的坐标基表达该位姿
- 往返无损由 `TestCoordinateRoundTrip`（Go）与 `coordinate round trip`（Node）覆盖。

### 2. 重新标定的两个明确动作（不能混为一种保存）

`RecalibrateKeepWorld` 与 `RecalibrateMoveWithFrame` 是两个独立方法，HTTP API 必须显式传
`mode: "keep_world" | "move_with_frame"`，其他值返回 400，不存在隐式默认。

| 模式 | 局部坐标 | 空间（世界）位姿 | 公式 |
|---|---|---|---|
| ① 保持空间位姿不变 | 被重新解释 | 不变 | `newBase⁻¹ ∘ oldBase ∘ pose` |
| ② 路径随工件移动 | 原样保留 | 随框平移/旋转 | 局部坐标不动 |

`fixtures/sample.json` 的公开参考值（框 100→120、局部点 10）：模式①得局部 `-10`、世界仍为 `110`；
模式②局部仍为 `10`、世界变为 `130`。由 `TestRecalibrationMatchesFixture` 与 Node 对应用例断言。

### 3. 姿态插值：最短旋转与四元数符号

`internal/transform/slerp.go`：点积为负时翻转第二个四元数的符号，保证走大圆弧最短路径（角度 ≤ π），
相反符号 `q` 与 `-q` 插值结果完全一致。样例包含 178°（接近半周）的点对，测试断言角度单调、
不超过 π、中点约 89°；另含完全反向（π）的安全用例，避免除零。

### 4. 工具偏置：法兰轨迹与刀尖轨迹同时显示

- 刀尖世界位姿：`frameBase ∘ localPose`
- 法兰世界位姿：`tipWorld ∘ tipOffset⁻¹`

工具偏置（位置或朝向）改变后，已教刀尖位姿不变、法兰轨迹在位置和朝向上同时变化。
`ResolvePath` 对每个采样点同时输出 `tip` 与 `flange`，三维视图用青色/橙色两条折线显示，
并有紫色连线表示当前工具矢量，防止“只改位置漏改朝向”。`TestToolOffsetShowsFlangeAndTip`
断言任意采样点满足 `flange ∘ tipOffset == tip`，且改偏置后法兰位置与朝向都发生变化。

### 5. 切换长度单位不重复缩放旧点

存储单位恒为毫米；`SwitchUnits` 只改 `units` 标签，不触碰任何坐标。
录入用 `ToMillimeters` 转换、显示用 `FromMillimeters` 转换。`TestUnitSwitchDoesNotRescale`
断言 mm→in→mm 来回切换后旧点数值逐位不变。

### 6. 工程保存

`project.Save` 用标准库 `encoding/json` 序列化，先写同目录临时文件再原子 rename；
`Load` 时执行 `Validate`（四元数归一、引用完整性、单位与 schema 校验）。

## 前端操作

- 左侧编辑虚拟工具位姿（数字输入、10 mm 微调、局部轴旋转），“新增点”保存到工件坐标系。
- “同一位姿，切换坐标系查看”下拉在基座/工件/工具坐标间切换读数。
- “重新标定工件坐标”区提供两个独立按钮，结果区回显所选模式与受影响点数。
- 工具偏置修改后双轨迹立即重算；单位下拉切换只改显示。
- 三维视图：左键旋转、右键平移、滚轮缩放；底部滑块/播放按钮沿插值路径运动，
  同步显示运动中的刀尖三轴、法兰三轴与工具连线。

## 输入材料

`REQUEST.md`、`fixtures/sample.json`、`materials.json` 为 CC0-1.0 的开发输入；
`tools/preview.mjs` 仍可用于查阅原始输入材料，与本应用相互独立。
