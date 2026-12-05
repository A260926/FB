# 线性规划课堂的两阶段枢轴台

运筹学课程用的**可交互单纯形教学台**：限定 8 个决策变量、12 条约束，学生在结构化表单中输入有理数系数的线性目标与混合方向（`<=` / `>=` / `=`）约束，在精确分数单纯形表上选择合法枢轴逐步计算；页面完整呈现标准化（含负右端方向反转）、第一阶段人工变量、零值人工基行的冗余/换基判定、第二阶段目标恢复，并支持回退与从任意历史表重新分叉。

- 纯 JavaScript（ES modules）+ `BigInt` 整数分数运算，**不引入任何优化库或运行时依赖**。
- 核心算法模块同时被浏览器页面与 Node 测试复用；`npm test` 运行 34 个测试，对每张历史表校验等式关系与原问题映射。

## 运行

```sh
npm test                 # node --test test/：分数、标准化、案例全路径、历史分叉、UI 桩 DOM 冒烟
npm run check-materials  # 材料检查（tools/check-materials.mjs）
npm run serve            # 启动静态预览 http://127.0.0.1:8080 （PORT 可改）
```

也可以直接用任意静态服务器托管本目录（模块脚本需经 http 加载），例如 `npx serve .`。

## 目录

```
index.html              应用页面骨架（枢轴台 / 教学材料 / 算法约定三个页签）
styles.css              界面样式
src/
  fraction.mjs          精确分数 F（BigInt 分子分母、约分、解析整数/分数/小数）
  model.mjs             输入解析与标准化：负右端整行变号+方向反转、松弛/剩余/人工列、事件日志
  tableau.mjs           表数学层：枢轴旋转、比值检验、Bland 选元、枢轴合法性评估、射线
  solver.mjs            会话与历史树、第一阶段收尾二分判定、第二阶段目标恢复、
                        最优解/不可行证书/无界射线构造
  verify.mjs            每步等式关系、来源组合恒等式、枢轴边重算、原问题映射校验
  cases.mjs             9 个内置教学案例 + 四类专题材料索引
  ui/app.mjs            DOM 渲染与交互控制器
test/                   node:test 测试（含 helpers/dom-stub.mjs 桩 DOM 冒烟）
docs/教学材料.md         退化/冗余/不可行/无界专题讲义与算例推导
fixtures/sample.json    公开最小输入（x≥2 与 x≤1，期望 infeasible）
tools/
  check-materials.mjs   输入材料检查（保持原约定）
  preview.mjs           静态服务器（同时保留 /sample.json、/request.txt 材料路由）
```

## 教学口径要点

1. **负右端标准化**：`b<0` 时整行乘 −1，系数与右端变号、方向同时反转；每行保留原约束序号与 `flipped` 标记，解与证书一律按原始方向代回。
2. **第一阶段收尾**：`w*=0` 后零值人工变量仍在基内时，检查其行的非人工系数——全零 => 线性相关冗余行，凭 λ 组合证书删行；有非零元 => 零右端行换基驱逐（负枢轴也合法）。不直接删行。
3. **退化与 Bland**：自动演示严格使用 Bland（最小改善列下标；比值并列取基变量列号最小行）；手动枢轴只接受旋转后右端全非负的合法格，并保留 `basis[r]` 基身份与行来源。
4. **终止三分**：最优（解代回原始约束 + `c·x=z` 核对）；不可行（第一阶段 `w*>0` 的 λ 组合矛盾证书，可映射回每条原约束）；无界（改善列无正系数 => 射线 `x(t)=x⁰+t·d` 与目标变化率，逐条代回原始约束验证）。

## 材料

`docs/教学材料.md` 与应用内「教学材料」页签包含退化（`degenerate_bland`）、冗余约束（`redundant_equal` / `zero_art_exchange`）、不可行（`infeasible_pair` / `flip_infeasible` / `fixtures/sample.json`）、无界（`unbounded_ray`）以及负右端反转（`flip_feasible`）和完整两阶段（`phase1_ge`、生产计划 `prod_plan`）案例。输入材料许可 CC0-1.0。
