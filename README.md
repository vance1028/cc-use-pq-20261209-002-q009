# 地表形变重建与验收

本工具用规则格网上的雷达重访观测估计视线位移。调查资料须已采用同一参考期与位移单位。每次运行读取本地 CSV，并为该次调查生成一个新的成果包。

## 构建与运行

使用 C++17、Clang 14 和 CMake 3.25，无需外部库。

```sh
cmake -S . -B build-release -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_BUILD_TYPE=Release
cmake --build build-release
ctest --test-dir build-release --output-on-failure
build-release/terrain plan examples/plateau
build-release/terrain reconstruct examples/plateau plateau-result
build-release/terrain verify examples/plateau plateau-result
```

使用 AddressSanitizer 时另建构建目录，在配置时指定 `-DTERRAIN_ASAN=ON -DCMAKE_BUILD_TYPE=Debug`，随后从该构建目录运行 CTest。测试覆盖边界条件、收敛、业务规模格网、异常输入和端到端交付。随附调查数据为合成示例。

## 调查输入

准备四个常规 CSV 文件。列由逗号分隔，字段无需引号，标识符使用 ASCII 字符。保持以下文件名、列名和列顺序。坐标为从零开始的格网索引，指向像元中心，纵坐标向北递增。

| 文件 | 数据契约 |
| --- | --- |
| `survey.csv` | 表头 `key,value`。设定 `format,1`、`name`、`width`、`height`、`hx`、`hy`、`iterations`、`relative`、`absolute`、`min_checks`、`max_rmse`、`max_error`。尺寸与迭代上限为正，格距的单位为米，验收限值逐连通区适用。 |
| `terrain.csv` | 表头 `x,y,surface,kx,ky`。每个像元声明一次。活动像元 `active` 须填写正的东西、南北导通系数。掩膜像元 `masked` 的导通系数留空。单图最多 500,000 个像元。 |
| `boundaries.csv` | 表头 `x,y,face,kind,value`。面向可选 `west`、`east`、`south`、`north`。对于活动像元的外侧面，`fixed` 指定面上的位移，`flux` 指定导通系数乘位移梯度后沿外法线的分量。未指定的外侧面及所有掩膜分界面为零通量。 |
| `observations.csv` | 表头 `id,x,y,role,value,weight`。拟合 `fit` 使用正权重，留验 `check` 的权重留空。标识符唯一，独立拟合观测可以位于同一像元，拟合与留验不能同处一个像元。最多 1,000,000 条观测记录。 |

标识符由字母、数字、连字符或下划线组成，长度不超过 64 字符。每行最多 512 字节。数值必须有限。格距取值为 0.001 至 100,000，导通系数和拟合权重为 0.000001 至 1,000,000，位移和通量的绝对值不超过 1,000,000。迭代数上限为 100,000，绝对与相对容差取值为 1e-14 至 0.01。

## 数值重建与验收

程序求解带拟合约束的扩散方程。相邻活动像元之间采用统一面通量以处理属性变化。每个四邻接活动区至少需要一个拟合观测或一个定值边界来确定绝对位移。只有通量约束的区域标记为待定，区域表同时呈现其外侧通量总量。该区域的留验行仍会列出原观测，预测栏留空。

数值停止条件逐锚定区应用。真实欧氏残差必须不超过绝对容差与相对容差乘右端范数两者中的较大值。数值失败时不会生成成果包。求解对格网像元和观测数量使用线性空间。

每个活动区均已锚定并满足独立留验数、均方根误差和最大绝对误差限制时，整体成果为 `accepted`。缺失估计不参与误差统计。成功计算后若需要质量复核，成果标记为 `review`。若业务允许有估计但无独立留验的区域通过，可将 `min_checks` 设为零。

## 成果包

- `field.csv` 列出像元覆盖和估计值。覆盖类别为有估计 `estimated`、掩膜 `outside` 和待定 `unresolved`。
- `regions.csv` 列出连通区大小、锚点和留验数量、外侧总通量、误差统计、数值残差和区域判定。区号从零开始，按区域首个活动像元的行优先顺序编号。
- `checks.csv` 按观测标识列出观测值、预测值与有符号误差。
- `manifest.csv` 保存调查来源指纹、覆盖总数和整图结论。

请将四份原始输入与成果包共同留存。复查会核对输入文件的精确字节，用原始方程验证已保存解，并重新计算留验和判定，再逐字节对照各成果文件。指纹可检测普通的数据变更。有来源真实性要求的交付应使用带访问控制的存储。

在已有可写父目录下指定新的成果路径。所有文件写完后，程序会将同级暂存目录整体安装到成果路径。如果进程中断，检查 `.pending` 并确认原写入进程已经结束，再清除暂存目录或另选输出路径。输出地点应由操作员管理。

要对比两个已核验成果，运行 `terrain compare OLD_SURVEY OLD_SNAPSHOT NEW_SURVEY NEW_SNAPSHOT`。两次调查的名称和格网登记必须一致。比较报告列出覆盖变化、活动连通区的拆分和合并，以及双方均有估计像元的差异。位移变化按新值减旧值记。
