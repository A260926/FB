# testsuite/abi-fuzz — 按值聚合 ABI 模糊测试与缩减工具

本目录实现一套 C11 的 libffi ABI 模糊测试工具，针对本机 `FFI_DEFAULT_ABI`
下**非变参**函数的按值聚合传参、聚合返回复制与 `ffi_prep_closure_loc`
closure 回传，重点排查：

- 系统 C 编译器布局（`sizeof` / `_Alignof` / `offsetof`）与 libffi 计算布局的差异；
- `ffi_call` 方向与“原生调用者 → 可执行 closure”方向的参数/返回叶差异；
- 调用者持有的参数/返回缓冲越界写（哨兵损坏）、子进程信号与超时。

所有编译与执行都在独立子进程中完成；每个 case 都落盘为完整的文本 case
文件，重放只解析该文件并确定性地重新生成代码，**不重新抽取随机数**。

## 1. 构建与运行

唯一规定入口（仓库根目录）：

```sh
bash task_support/run.sh target
```

该脚本依次：

1. `bash task_support/build.sh`：用仓内 libffi（`task_support/install.sh`
   运行随附 configure + make）构建 `task_support/baseline` 与上游
   `testsuite/libffi.closures/nested_struct13.c` 对照；
2. `bash task_support/build_target.sh`：把本目录除 `contract.c` 外的
   每个 `.c` 编译为对象，链接出 `.task-build/abi-fuzz`（CLI），并把
   `task_support/driver.c` + `contract.c` + 其余 helper 对象 + 仓内
   `libffi.a` 链接为 `.task-build/target`（契约测试）；
3. 运行 `.task-build/target`，要求输出三个组标记
   `GROUP abi_oracle|abi_replay|abi_reduce cases=N checks=M COMPLETE`
   与 `TARGET_COMPLETE cases=N`；
4. 运行验收 campaign：
   `.task-build/abi-fuzz --seed 3016 --cases 32 --out .task-build/abi-campaign`；
5. 再跑两个原有聚合回归二进制。

只构建工具（libffi 已构建过）：

```sh
bash task_support/build_target.sh
.task-build/abi-fuzz --seed 3016 --cases 32 --out /tmp/abi-campaign
```

构建只使用系统 C 编译器（`$CC`，默认 `cc`）、make、POSIX shell 与仓内
libffi 静态库；不调用 Python、不下载依赖。编译器警告只写入
`compile.log`，**不会被当作漏洞**；只有编译进程失败/超时才归类为
`compile`/`timeout`。

## 2. CLI

```
abi-fuzz --seed N --cases N --out DIR      # 生成并运行 campaign
abi-fuzz --replay CASE                     # 重放 case.abi 或其所在目录
abi-fuzz --reduce CASE --out DIR           # 缩减失败见证
abi-fuzz --help
```

`--seed=3016` 与 `--seed 3016` 两种写法都支持。

- campaign：先生成 9 个**固定原型**（占前 `min(N,9)` 个槽位），其余为
  该 seed 流上的确定性随机 case；`--cases` 范围 1..2000，默认 16。
  每个 case 一个目录 `DIR/cases/NNN-<caseid>/`，内含全部源文件、
  `case.abi`、`worker`、`compile.log`、`run.log`（AF 报告）、
  `meta.txt`、`verdict.txt`。任何非 OK 判定都会在
  `DIR/findings/NNN-<caseid>-<direction>-<category>/` 留下失败包。
  campaign 正常跑完即返回 0（发现的问题以失败包形式落盘并计数在
  `summary.txt`）。
- `--replay CASE`：`CASE` 可以是 `case.abi` 文件，也可以是含
  `case.abi` 的目录（失败包目录、campaign case 目录均可）。它在
  `<case 所在目录>/replay-work/` 重新生成、编译、运行并打印完整报告；
  退出码：0=验证通过，1=复现了失败类别，2=用法/读取/工具链错误。
- `--reduce CASE --out DIR`：先对种子真实重放建立基线判定，再按第 6 节
  缩减；产物为 `DIR/case.abi`（缩减后 case）、`DIR/REDUCTION.txt`
  （每步接受/拒绝、实际重放次数、最终判定）以及 `DIR/witness/`
  （最终 case 的完整失败包，含可移动 `replay.sh`）。若基线已是 OK，
  输出 `REDUCE_NO_FAILURE` 且不写缩减 case。

## 3. Case 文件格式（`case.abi`）

行式文本，UTF-8、无空格的 token；由 `model.c` 的读写器保证往返一致。

```
ABI-FUZZ-CASE 1
DIRECTION both
seed 3016
caseid fixed-00-base-b
archetype base-b-nested-float        # 随机 case 为 random-bucketK
host arm64-Darwin
NODE PX LEAF float                   # 标量叶节点
NODE BA1 LEAF float
NODE BA2 LEAF float
NODE BA STRUCT 2 BA1 BA2             # 结构体：id + 成员 id 列表
NODE BB STRUCT 2 BX BA
PARAM P0 PX                          # 参数：参数 id + 顶层类型节点 id
PARAM P1 BB
NODE RBX LEAF float                  # 返回类型是独立的一棵同形树
...
NODE RBB STRUCT 2 RBX RBA
RET RBB
RULE RBX ADD2 PX BX 0 0000000000000000
RULE RBA1 ADD2 PX BA1 0 0000000000000000
VAL PX 0000000041420000              # 输入叶的原始位表示（hex）
VAL BX 0000000041c60000
```

规则行：

```
RULE <返回叶身份> <操作> <源1身份|-> <源2身份|-> <imm> <常量位hex>
```

操作：

- `COPY`：返回叶 = `(返回类型)(源叶)`；
- `ADD_IMM`：返回叶 = `(返回类型)(源叶 + imm)`（`imm` 为小整数）；
- `ADD2`：返回叶 = `(返回类型)(源1 + 源2)`；
- `CONST`：无参数 case 使用，返回叶直接取 `const_bits`。

### 身份模型（缩减后仍保留）

- 每个类型节点有稳定 id（如 `BX`、`BA`、`A4`、`P0`），序列化在文件中；
  缩减只删除节点，**幸存节点 id 不变**。
- 标量叶出现的稳定身份 `ident` = 叶节点 id 外加沿路径的数组下标，
  例如结构体内定长数组元素 `iMAE[0]`、嵌套数组 `L12[2][0]`。
  `VAL` 与 `RULE` 全部按 `ident` 关联；因此删除无关字段/参数、把嵌套
  结构体摊平（flatten）后，幸存叶的值与规则仍能对应。
- 报告里同时给出完整路径键 `key`，形如
  `P1/BB/BA/BA1`、`P1/BB/A4[2]/L5`、`RET/RBB/RBA/RBA2`，用于“首个
  差异路径”的人类可读定位。

## 4. 类型范围与生成约束

生成器只产出以下范围（契约测试与固定原型同样遵守）：

- 本机 `FFI_DEFAULT_ABI`、非变参函数；参数 0..12 个；
- 标量叶仅 `int8_t`、`uint16_t`、`int32_t`、`uint64_t`、`float`、
  `double`；
- 聚合仅为**非空嵌套结构体**与**结构体内定长数组**（数组元素可以是
  上述标量或结构体）；
- 结构体嵌套最多 3 层；每个顶层类型（每个参数类型、返回类型）的标量
  叶出现次数 ≤ 24；
- 不使用指针、联合体、位域、`_Alignas`/打包结构；顶层参数/返回只能是
  标量或结构体（裸数组会退化为指针，故只允许作为结构体成员）。

浮点值全部来自“有限且在自身类型中可精确表示”的策展集合（小整数、
简单二进制分数以及 `12.125/24.75/31.625/32.25` 等原型值）；参与算术
规则的源叶取更小的安全值集合，保证生成表达式有界、确定。所有浮点
比较都经 `memcpy` 按位观察，不做容差比较。

除随机生成外，9 个固定原型保证关键 ABI 形态必现：

| index | caseid | 覆盖点 |
|---|---|---|
| 0 | `fixed-00-base-b` | 与 `task_support/baseline.c`、上游 `nested_struct13.c` 同形的三层浮点嵌套聚合（B=12B align4） |
| 1 | `fixed-01-hfa-float4` | 同质 4×float HFA（S4，16B，向量寄存器） |
| 2 | `fixed-02-hfa-double2` | 同质 2×double HFA（D2，16B align8）+ 整数标量参数 |
| 3 | `fixed-03-class-split` | 同 size(8)/align(4) 但 `FF2{float,float}`（HFA，两个 s 寄存器）与 `II2{int32,int32}`（一个 X 寄存器裸打包）分类不同；返回混合 `{float,int32}` |
| 4 | `fixed-04-mixed-nested` | 整数/浮点/64 位混合、嵌套结构、对齐空洞、定长数组与尾部（48B，同时覆盖 >32B 返回） |
| 5 | `fixed-05-tail-padding` | 嵌套 `{uint64}` 造成的 7 字节内部空洞与 7 字节尾部填充（TAIL=24B align8） |
| 6 | `fixed-06-register-exhaust-12` | 12 参数：8 个标量占满 x0–x7，8B 整数复合与 >16B 复合（按引用）溢出到栈，两个 HFA 占用向量寄存器 |
| 7 | `fixed-07-big-return` | 96B 混合返回（>32B，隐藏 sret/x8 路径） |
| 8 | `fixed-08-zero-param-scalar` | 0 参数 + `int32_t` 常量返回，覆盖小标量返回的 `ffi_arg` 8 字节槽约定 |

随机 case 的返回桶在标量 / ≤32B 小聚合 / >32B 大聚合之间按 seed 选择；
固定原型已确定性地覆盖全部三种返回规模。

## 5. 生成代码与双向 oracle

`af_gen_sources()` 为每个 case 生成三个文件（内容只依赖 case）：

- `af_types.h`：与 case 树一一对应的 C typedef（子节点先于父节点输出），
  以及 `af_arg_<pid>_t`、`af_R_t` 顶层别名；
- `af_native.c`：
  - `af_native_fn(<case 签名>)`：真正的系统编译器可编译原生函数，
    按 `RULE` 文本计算返回叶；入口把每个按值参数复制到导出全局
    `af_obs_<pid>`（记录原生函数实际收到的内容）；
  - `af_native_dump_layout(FILE*)`：**只**使用 `sizeof`、
    `_Alignof`、`offsetof` 输出 `NL/NO` 布局事实；
- `af_worker.c`：
  - 与模型对应的静态 `ffi_type` 树（数组按 C 布局展开为重复元素条目）；
  - 调用 `ffi_get_struct_offsets` 输出 `FL/FO`（libffi 侧布局）；
  - `af_expected()`：用与原生函数**相同的规则表达式文本**生成的规则
    参考值；
  - `af_direct_adapter()`：直接 C 调用原生函数的适配器；
  - `af_closure_cb()`：closure 回调，按 `args[i]` `memcpy` 解包后调用
    直接适配器；
  - `af_closure_adapter(void *code, ...)`：把 closure 可执行地址cast
    成 case 精确函数指针类型并以原生调用者身份调用；
  - `main()`：完成两个方向的全部核对并打印 AF 报告。

两个方向是不同的调用链，且返回值都随输入叶变化：

1. **call 方向**：`ffi_prep_cif(FFI_DEFAULT_ABI, ...)` 后
   `ffi_call(&cif, FFI_FN(af_native_fn), rvalue, vals)` 到原生函数。
   - 标量整数返回给 `ffi_arg`（`unsigned long`，8 字节）槽：aarch64
     后端对小整数返回执行 64 位 `str x0,[rvalue]`，必须提供
     ≥`sizeof(ffi_arg)` 的缓冲，再按叶宽度取低位位模式；
   - float/double 用 8 字节槽容纳 `str s/d`；
   - 结构体返回使用带哨兵的类型化成员 `af_R_t v`（≤16B 时 libffi
     内部拷贝 `rtype_size`，>16B 时直接以 x8 sret 写入）。
2. **closure 方向**：`ffi_closure_alloc` +
   `ffi_prep_closure_loc(cl, &cif, af_closure_cb, NULL, code)`，
   worker 通过 `af_closure_adapter(code, ...)` 以普通原生 C 调用进入
   可执行 trampoline；回调解包 → 直接适配器 → 原生函数。

核对项（逐叶、按位；不比较 padding；不做跨类型指针解引用）：

- 布局：oracle（`oracle.c`）用模型树把 `NL/NO`（编译器事实）与
  `FL/FO`（libffi 事实）按展开顺序递归配对，含嵌套结构与数组重复槽；
- 参数接收：`af_obs_<pid>` 每个叶 vs 调用者持有缓冲的期望值 → `arg`；
- 输入保留：调用后参数缓冲 vs 独立 pristine 副本逐叶一致 → `arg`；
- 返回值：两个方向的实际返回叶 vs `af_expected`，以及 call/closure/
  direct 三者交叉一致 → `ret`；
- 哨兵：每个参数包装 `{uint64 g0; T v; uint64 g1;}` 与返回包装的
  两个 guard 字，魔数由 guard 身份字符串的 FNV 哈希确定性生成，
  损坏 → `sentinel`；
- 进程级：编译失败 `compile`、worker 异常退出/无法启动 `tool`、
  信号死亡 `signal`（保留具体 `WTERMSIG`）、超时 `timeout`
  （编译 180s、worker 45s）。

AF 报告关键行：

```
AFREPORT 1
AFCASE <caseid>
NL <struct-id> <sizeof> <align>
NO <leaf-key> <offsetof>
FL <struct-id> <size> <align>
FO <struct-id> <entry-index> <offset>
AFDIFF category=<layout|arg|ret|sentinel|tool> dir=<call|closure|direct|both> \
     id=<stable-identity> path=<full-path> want=<hex> got=<hex>
AFOKDIR dir=call checks=<n>
AFOKDIR dir=closure checks=<n>
AFDONE checks=<n>
```

分类优先级：超时/信号（进程级）→ 布局核对（模型序首个不一致）→
报告中第一条 `AFDIFF` → 非零退出/无报告 → `ok`。

## 6. 确定性缩减（`reduce.c`）

`--reduce` 与契约测试共用 `af_reduce_case()`，候选执行器是回调：
默认回调走完整 `af_oracle_run()`（每个候选都重新生成合法 C、
ffi_type 与规则并真实编译/运行）；契约用“测试专用对端”回调注入
字段错误/信号。

每轮按固定顺序枚举邻域移动，贪心接受第一个可接受候选并重新扫描：

1. **删参数**：按参数存储顺序逐个删除（被删参数引用的规则会被
   重指向到首个幸存输入；无参数时转为 `CONST`）；
2. **删结构体字段**：结构按根顺序 DFS、成员按序；非空结构体至少保留
   一个成员；删除返回叶时同步删除其规则；
3. **删数组元素**：定长数组长度减一（确定性删尾槽，幸存下标路径不变）；
4. **降低嵌套**：把直接嵌套的结构体成员摊平进父结构（叶 id 与数组
   下标身份不变）；
5. **简化叶值**：把输入叶位模式改为规范零。

候选接受条件（`af_verdict_matches`）：

- 同一失败类别；同一方向（种子方向为 `both` 时不约束）；
- `signal` 必须是**同一个具体信号号**；
- `arg`/`ret` 必须保留**同一个叶身份**，且该身份在候选 case 中仍存在；
- `sentinel` 必须保留同一个 guard 槽身份（`arg:<pid>:<dir>:g0/g1`、
  `ret:<dir>:g0/g1`）且对应参数/返回仍在；
- `compile`/`timeout`/`tool` 永远不能匹配原来的数值/信号类别。

有限性：默认最多 64 轮、512 次真实重放；一轮完整扫描没有任何可接受
移动即 `NEIGHBORHOOD_EXHAUSTED` 停止，并在 `REDUCTION.txt` 记录
`steps` 与实际 `replays` 数（含基线重放与所有被拒候选）。

## 7. 失败包与目录迁移

campaign 发现非 OK 判定、或 `--reduce` 完成后，`af_write_finding_package()`
写出的失败包包含：

- `case.abi`（完整类型树/值/规则/方向）；
- `af_types.h`、`af_native.c`、`af_worker.c`（失败时的源文件）；
- `compile.log`、`report.log`（worker 完整 AF 输出）、
  `meta.txt`（平台、`cc --version`/`-dumpmachine`、libffi 版本、
  `FFI_DEFAULT_ABI` 数值、头文件/库路径、仓库根、时间）；
- `first_diff.txt`（类别、方向、信号号、身份、首个差异路径、
  want/got、细节）；
- `replay.sh`：使用脚本自身目录 `$(dirname "$0")` 定位 `case.abi`，
  并烘焙生成时的绝对 `.task-build/abi-fuzz` 路径；优先
  `exec <tool> --replay "$HERE/case.abi"`；工具不存在时回退为用烘焙的
  `CC`/libffi 路径直接编译包内源码并运行、按 `AFDIFF` 判定退出码。

因此把整个失败包目录移动到任意其他目录后 `./replay.sh` 仍可运行
（它只依赖包内文件与生成时记录的仓库/工具绝对路径；契约
`replay_finding_package_survives_move` 对此有端到端断言）。

## 8. 契约测试 `contract.c`

`contract.c` 不定义 `main`，由 `task_support/driver.c` 驱动，注册
14 个 `task_case`，分三组（输出标记正是 `run.sh`  grep 的对象）：

- `abi_oracle`（6 例，121 个 TASK_CHECK）：
  9 个固定原型逐一真实双向核对并校验基线布局数值（`NL BB 12 4`、
  `NO P1/BB/BA/BA1 4` 等）；10-case seed campaign 全 OK；
  同 seed 两次 campaign 的 `cases/*/case.abi` 逐字节一致；把 case
  文件复制到新目录后 CLI `--replay` 成功且生成 `replay-work/worker`；
  CLI campaign 正常 case 不产生 findings；运行
  `.task-build/baseline` 与 `.task-build/upstream-nested` 原有聚合对照。
- `abi_replay`（4 例，48 检查）：case 保存/加载字段一致；同一 case
  两次生成的 `af_native.c/af_worker.c/case.abi` 字节一致；CLI
  `--replay` 文件/目录/缺失路径/`--help`；合成 RET 失败包的内容、
  `sh -n`、原地与**迁移后** `replay.sh` 端到端运行（该例 25 个检查）。
- `abi_reduce`（4 例，56 检查）：测试专用对端
  （运行时编译的小 C 程序，经 `AF_FAULT_MODE=field|signal` 注入
  字段差异或 `raise(SIGSEGV/SIGABRT)`）证明：字段错误见证被留下、
  缩减时删除目标叶的候选被拒、无关部分被删、最终保留原身份的最小
  case 与可迁移的 `replay-peer.sh`；信号见证保持 `SIGSEGV` 并缩减到
  0 参数单叶；匹配器对 compile/timeout/异信号/异身份/异方向全部
  拒绝；真实 oracle 上的正常 case 缩减结果是 `NO_FAILURE` 且只重放
  1 次；CLI `--reduce` 正常 case 返回 0 并写出 `stopped=2` 日志。

## 9. 平台与可移植性说明

开发与验收环境为 Darwin/arm64（Apple clang 21、macOS 27、
`arm64-apple-darwin27.0.0`），仓内 libffi 3.8.1 以
`--disable-shared` 构建，`FFI_DEFAULT_ABI` 在该目标为
`FFI_SYSV`（aarch64 后端含 `__APPLE__` 处理，closure 使用
trampoline table）。工具本身使用 POSIX `fork/exec`、`waitpid`、
`realpath` 与 Apple 的 `_NSGetExecutablePath` 定位仓库根
（向上查找含 `task_support/run.sh` 的目录；也可用 `AF_REPO_ROOT`
覆盖；`AF_FFI_INCLUDE`/`AF_FFI_LIB` 可覆盖 libffi 路径；`CC` 可
覆盖编译器）。在其他 POSIX 平台上生成的代码同样按该平台
`FFI_DEFAULT_ABI` 与系统编译器 ABI 对照。

本工具是测试基础设施：它不修改 libffi 源码，也不把编译器警告当作
漏洞；在当前固定 libffi 提交上，seed 3016 的 32-case campaign
（9 固定 + 23 随机）全部判定 `ok`。
