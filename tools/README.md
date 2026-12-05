# Parson 借用指针检查器（borrow-check）

离线的、基于 Clang JSON AST 的静态检查器，用来发现 **Parson 调用方代码** 中的
借用指针误用：

- 调用方把值交给容器（`json_object_set_value` / `json_array_append_value` /
  `json_array_replace_value`）之后，仍沿旧别名操作已被**替换、删除或 clear**
  的子树；
- 对仍属于某个容器（尚有 parent）的值直接调用 `json_value_free`。

这些是调用方的所有权误用，不是 Parson 库本身的漏洞；检查器也**不修改**
Parson 的所有权规则，只按 `parson.c` 中公开 API 的实际语义建立抽象模型。

## 用法

```sh
node tools/borrow-check.mjs path/to/input.c
```

检查器内部调用系统 Clang：

```sh
clang -std=c11 -I<repo 根目录> -I<input 所在目录> \
      -Xclang -ast-dump=json -fsyntax-only input.c
```

- 只分析输入文件中**定义了函数体**的函数（头文件里的 Parson 声明不分析）；
- 不编译、不执行输入代码（Clang 仅做语法/AST 解析）；
- 节点位置一律取输入文件的**物理行列**（1-based，按 Clang 字节偏移映射），
  不依赖变量名、注释标记或预置答案。

### 退出码与输出

| 退出码 | 含义 | stdout |
| --- | --- | --- |
| `0` | 干净，没有可达误用 | `{"diagnostics":[]}` |
| `1` | 发现诊断 | `{"diagnostics":[ ... ]}` |
| `2` | 编译失败，或输入包含无法建模的构造 | `{"fatal":{"kind":"compile-error"|"unsupported", ...}}` |

诊断按 `use` 的行列、再按 `code` 排序；同一条静态误用在多条路径上被到达时
只输出一条（按完整字段去重）。每条诊断：

```json
{
  "function": "stale",
  "code": "use-after-release",
  "use":        { "line": 10, "column": 5 },
  "origin":     { "line": 8,  "column": 17 },
  "invalidate": { "line": 9,  "column": 5 }
}
```

字段约定：

- `code`：
  - `use-after-release`：使用了已经随替换/删除/clear/释放而失效的任一
    `JSON_Value *` / `JSON_Object *` / `JSON_Array *` 别名；
  - `attached-free`：直接 `json_value_free` 一个在模型中仍有 parent 的值。
- `use`：执行误用操作的**调用表达式**在输入文件中的位置（被调用函数名的
  起始 token；宏参数内的调用取其在输入文件中的拼写位置）。
- `origin`：被报告别名**最近一次绑定**的位置——声明时取变量标识符
  （`VarDecl.loc`），重新赋值时取赋值左侧标识符。
- `invalidate`：造成释放的调用位置（替换/`remove`/`clear`/`free` 的调用名
  位置）；`attached-free` 的 `invalidate` 就是当前 `json_value_free` 调用。

fatal 输出示例：

```json
{ "fatal": { "kind": "unsupported",
  "findings": [ { "function": "loop_case", "reason": "loops involving ...",
                  "line": 14, "column": 5 } ] } }
```

## 模块划分

| 文件 | 职责 |
| --- | --- |
| `tools/borrow-ast.mjs` | 调用系统 Clang 生成 JSON AST、解析与遍历、物理行列映射、字面量提取、Clang 错误解析、`BorrowFatal` |
| `tools/borrow-api.mjs` | Parson API 语义：建模调用清单、身份/拥有边变更、插入失败、删除/平移/替换/clear/深拷贝/释放规则、只读访问 |
| `tools/borrow-flow.mjs` | 路径敏感状态传播：抽象堆与别名环境、if/else 分叉、符号条件与 DNF 可满足性、条件关联、unsupported 预扫描、诊断去重排序、`analyzeAst` |
| `tools/borrow-check.mjs` | CLI 入口、`checkFile()` 编程接口、退出码与 JSON 输出 |

仅使用 Node 标准库（`node:child_process`、`node:fs`、`node:path`、
`node:url` 等），没有第三方依赖。

## 建模的 API 与身份模型

每个 `json_value_init_*` 与 `json_value_deep_copy` 的返回值都是一个**新的
Value 身份**；`json_value_get_object/array` 与
`json_object/json_array_get_wrapping_value` 返回的是同一身份的 Object/Array
视图（Parson 内部 `JSON_Object/JSON_Array` 的 `wrapping_value` 指回该
Value）。容器节点维护对象成员名→子身份的映射或数组有序子身份列表；子值的
`parent` 指向其直接容器的 Value 身份。

精确遵循 `parson.c` 的行为：

- `json_object_set_value` / `json_array_append_value` /
  `json_array_replace_value`：若待插入值已有 `parent`（已归属）则**失败且
  两边都不变**；键已存在时 `set_value`/`replace_value` 先释放旧子树再装新值；
- `json_object_remove`：释放被删成员的整棵子树；对象内部槽位搬移
  （`values[item_ix] = values[last]`）不改变任何其他成员身份；删除不存在的
  键是空操作；
- `json_array_remove`：释放被删下标节点，后续元素 `memmove` 平移——**被平移
  的节点仍然存活**，只是下标变化；越界是空操作；
- `json_object_clear` / `json_array_clear`：释放全部成员/元素；
- `json_value_free`：释放该值及其整棵子树；对仍有 parent 的值直接 free 报
  `attached-free`；
- `json_value_deep_copy`：生成与原树完全独立的新身份树，原树之后的删除/释放
  不影响副本，反之亦然；
- 创建值与深拷贝假定分配成功；未附着值的有效插入/替换假定成功；不探索 OOM。

成员名只接受**字符串字面量**，数组下标只接受**非负整数字面量**；对象与数组
可任意嵌套。建模的读取包括 `json_value_get_number/get_type/get_string/
get_string_len/get_boolean`、`json_object_get_count/get_number/get_string*`、
`json_array_get_count/get_number/get_string*` 以及短名 `json_number/json_type/
json_string/json_string_len/json_boolean`。借用 getter 不增加引用计数。

## 支持的 C 子集与条件关联

- C11 局部指针声明、赋值与别名（含 `JSON_Value *` / `JSON_Object *` /
  `JSON_Array *`）、复合语句（含嵌套块）、`return`；
- 由整数参数或局部标量控制的 `if`/`else`，条件支持 `!`、`&&`、`||`、
  `==`、`!=` 以及裸标量真值判断；
- 条件被规范化为带**变量版本号**的符号原子（`name@version`），每条路径携带
  路径条件公式；进入分支时合取 `cond` / `¬cond`，用 DNF + 标量等式/不等式
  约束做可满足性裁剪。因此：
  - 同一个未被赋值的条件在多个位置（如两个 `if (flag)`、两个
    `if (a && b)`）保持关联，第一次分支学到的事实会约束后续分支；
  - `if (flag){remove();}` 与 `if (!flag){use();}` 这种不可能同时成立的
    组合不会被拼成警告；
  - 指针变量重新赋值后绑定到新身份，旧身份失效不影响新值；
- 普通 `assert(...)` 的断言机制（`__assert_rtn`/`__builtin_expect` 等）
  忽略，但**表达式内部的 Parson 调用照常分析**；不涉及 JSON 类型的标量计算、
  `printf`/`puts` 等可忽略。

## 明确不支持（退出 2）

以下构造只要涉及 `JSON_Value`/`JSON_Object`/`JSON_Array`，就报告
`fatal.kind="unsupported"` 并退出 2，绝不静默按安全处理：

- 循环（`for`/`while`/`do`，用户书写且子树涉及 JSON 类型或 `json_*` 调用）；
- JSON 指针上的指针算术/自增自减/解引用/下标；
- 间接调用（通过函数指针等，调用签名涉及 JSON 类型）；
- 未建模的外部函数（包括未列入上面清单的 Parson API，如
  `json_parse_string`、`json_object_has_value`、`json_serialize_to_string`、
  `json_object_get_object` 等，以及输入文件内定义但未做过程间分析的辅助函数）；
- 图变更类调用使用非常量成员名或非非负整数字面量下标。

Clang 编译失败（语法/类型错误、找不到头文件等）输出
`fatal.kind="compile-error"`，`findings` 中带 Clang 给出的文件、行列与原因。

## 测试

```sh
# 完整任务链路（编译正常 C 对照、Clang 探针、运行本目录测试、固定夹具探针）
node task_support/run.mjs target

# 只跑新增测试文件（注册到 task_support/check.mjs 的 graph/flow/diagnostics
# 三组 caseOf 用例，直接运行时会逐个执行并汇总断言数）
node tests/borrow-check.test.mjs

# 基线（生产路径 + Clang 探针）
node task_support/run.mjs baseline
```

测试夹具位于 `tests/borrow-check/fixtures/`：

- `control_normal.c`：可编译运行的正常 C 对照，用
  `cc -std=c11 -Wall -Wextra -Werror -I. parson.c
   tests/borrow-check/fixtures/control_normal.c` 与随目录提供的 `parson.c`
  链接，运行打印 `BORROW_CONTROL_OK`；
- `nested.c`、`shift.c`、`attached_insert.c`、`deep_copy.c`、`rebind.c`、
  `correlate_repeat.c`、`correlate_impossible.c`、`assert_expr.c`：分别覆盖
  嵌套后代、数组平移、已归属值插入失败、深拷贝、别名重绑定、条件关联与
  assert 内调用；
- `unsupported_loop.c`、`unsupported_unmodeled.c`、`unsupported_indirect.c`、
  `compile_error.c`：退出码 2 的各类输入。

测试与检查器核心只使用 JavaScript/Node 标准库；C 对照只链接仓库自带的
`parson.c`，不增加任何包依赖。
