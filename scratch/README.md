# SRAD 修复验证工具（上线前自检用，不属于产品代码）

本目录所有内容都是为验证修复而写，不参与 `make` 构建，不引入产品依赖。
在仓库根目录执行：

```sh
make
python3 -I scratch/verify.py scratch/results        # 小帧：恒等性、线程一致、精度
python3 -I scratch/verify_large.py                  # 大帧：9M 像素对拍、线程一致、resize
cc -O2 scratch/ref_srad.c     -lm -o scratch/ref_srad
cc -O2 scratch/precision_sweep.c -lm -o scratch/precision_sweep
cc -O2 scratch/memprobe.c     -o scratch/memprobe
```

## 各文件用途

| 文件 | 作用 |
|---|---|
| `verify.py` | 小帧测试。内置一个独立的双精度 Python 参考实现（同 Rodinia 模型），对拍产品二进制；同时检查 1–4 线程逐字节一致、零迭代恒等。 |
| `verify_large.py` | 大帧测试。生成 P5 测试帧（最大 3000×3000，覆盖普通/亮帧/暗帧长迭代/宽景），产品 vs 独立 C 双精度参考对拍；含单缓冲读入、resize 路径检查。 |
| `ref_srad.c` | 独立全 double 数组版参考实现，公式与产品同模型（含 Rodinia 系数约定、Neumann 边界、同顺序的串行归约），但不共享任何产品代码。 |
| `precision_sweep.c` | 每轮状态截断到不同尾数宽度的实验工具，用于确认 float32 状态存储在大帧上的精度余量。实验结论：23 位尾数（即 binary32）在 9M 像素帧上最多差 1 级、约 0.001% 像素。 |
| `f32full.c` | 全数组（非滚动）float32 状态版，用于证明滚动缓冲实现与全数组实现逐值相同。 |
| `memprobe.c` | 用 getrusage 测子进程峰值 RSS（macOS 单位为字节），替代沙箱内不可用的 `/usr/bin/time -l`。 |
| `debug_*.py` | 修复过程中定位问题用的脚本，保留供复查推理过程。 |
| `orig/`、`orig_srad` | 从 git 取的原始版本及编译产物，用于修复前后对比（原版大帧最大差 27–36 级、峰值 242 MiB）。 |

## 实测结果汇总（3000×3000，同帧同参）

| 检查项 | 要求 | 实测 |
|---|---|---|
| 零迭代恒等 | 逐像素等于输入 | 0/9,000,000 变化 |
| 精度（四场景） | 最大差 ≤1 且偏差 ≤0.1% | 最大差 1，偏差 0.00099–0.00189% |
| 1–4 线程 | 输出逐字节一致 | 全部一致 |
| 峰值 RSS | ≤ 220MB 的 28%（61.6MB） | **36.1 MiB（约 17.2%）** |
| 最坏情况（大源帧+异尺寸 resize） | — | 38.9 MiB |

## 关于参考实现布局的说明（踩坑记录）

PGM 数据是行主序，而模型按列主序工作。三个 C 验证工具（ref_srad、f32full、
precision_sweep）读入时必须先转置（`img[i+Nr*j] = f(raw[i*Nc+j])`），否则
等于在转置图上计算，会虚假地报出几十级误差。产品代码的转置发生在
`pgm.c` 的读入阶段（major=1 分支），无需改动。
