# MAJOTO Flow R23 · 松岭履带风场

本机《魔女岛》WI.52 开发预览，2026-12-30。双击 `MAJOTO-Flow-R23-Drive.lnk` 进入 T-64BV 试驾，使用本机 E 盘内容与 F 盘开发构建。原快捷方式 R22 可回退。普通驾驶与查看炮口效果可直接打开 `MAJOTO-Range-Practice.lnk`。本次没有替换正式发行包、车辆模型、存档或个人设置。

## 试驾

- 启动时为 1440p 局部加密，尝试使用 GPU+。连续驾驶建议按 **Ctrl + M** 切回原网格。局部加密适合慢速查看压力、履带和轮组。两者都保留悬挂反馈。
- 左上角 GPU+ 表示显卡输运，GPU 表示仅压力投影用显卡，CPU 表示主机求解。Ctrl + Shift + U 切换 GPU+，Ctrl + U 切换 GPU 压力。设备需要支持 D3D12 双精度计算，求解失败时保留 CPU 回退。
- W、S、A、D 控制前后与转向，空格制动。F2 看风场，Del 切换功率面板，O 换机位，R 复位，Esc 进入设置。
- 打开 `MAJOTO-Flow-R23-Review.html` 查看两档帧时间和开火对比，拖动分隔线核验地表。另有轮组风压页 FlowPatch.html 和网格页 Topology.html。Drive.mp4 是 10 秒的无声模拟时间回放，每档 5 秒，按 30 FPS 编码。它不能用来判断运行帧率。

## 计算与计时

固定测试使用同一车辆、同一驱动路线和同一物理步序。每轮预热 40 帧后记录 180 帧，每帧两个底盘步。真实时钟另测，每帧最多两个底盘步，达到硬件限制时允许模拟放慢。查看 Results.md 中的时钟对照。引擎的数值一致性结论限于本次低速风场与选定设备。

1. 每个底盘步预先确定壁面相邻速度槽。黏性壁面达到 512 面后分开处理反作用与统计。在支持向量化的主机上，达到 1800 面后并行计算滑移。共享速度槽仍按原顺序写回。
2. D3D12 提交后、等待栅栏前，主机利用已复制的采样值累加力矩和功率。一个子步只计一次。后端中断时不发布未完成的力和压力记录，主机从该步开始前的场重算。面板的受力反馈时序保持不变。
3. 履带方向先按位置筛选可能最近的线段，再按原顺序求最短距离，超过范围回到全段检查。面与零件归属直接读取网格索引。移动边界的空腔检测对适用的行使用位掩码，仍按六邻域连通，底面封闭。
4. 每个误差范数保留原求和顺序。显卡上传仅按位比较，保留正负零。批次内统计与显卡工作可重叠，不能把各个分项直接相加当作总帧时间。

## 独立复验

解压 Source-Tests.zip 后，在解压目录运行以下命令。独立工程包含物理内核和测试，游戏端收录相关源文件，完整试玩仍需本机授权内容。使用 CMake、Windows x64 C++20 编译器、Windows SDK 和 DXC。显卡调试层需安装 Windows 图形工具。Python 检查需要 NumPy。构建缓存建议放在 F 盘。

```powershell
cmake -S Standalone -B build -DMAJOTO_PRESSURE_D3D12=ON
cmake --build build --config Release --parallel 4
ctest --test-dir build -C Release --output-on-failure
& ./build/Release/PressureComputeTest.exe --debug
cmake -S Standalone -B cpu-build -DMAJOTO_PRESSURE_D3D12=OFF
cmake --build cpu-build --config Release --parallel 4
ctest --test-dir cpu-build -C Release --output-on-failure
python -B Game/Tools/CheckFlowPerformance.py Evidence
python -B Game/Tools/CheckPatch.py Evidence
python -B Game/Tools/CheckTopology.py Evidence
python -B Game/Tools/TestPatch.py Evidence
```

CheckFlowPerformance 对比 12 份 CPU 与 GPU+ 记录、开火截图、设备计数和帧序列。Evidence/Replays.csv 保存第二次回放和旧版指纹。大体积原始 RGBA 留在本机，独立包只校验它的指纹记录。Before 中的文件用于阅读改动，包含按本次日志字段反向还原的 Play.cpp，不能用来重建旧版本。完整旧版预览仍从 R22 入口运行。

---

## 历史记录

# MAJOTO R22 · 松岭试驾风洞

《魔女岛》本机开发预览。沿用 T-64BV 外形、底盘、碰撞、材质和声音。试验对象是原有低速不可压缩气流模型的执行方式。没有改动发行包、存档、游戏资产或训练弹计算。

## 选择入口

使用 `MAJOTO-Flow-R22-Drive.lnk` 进入 1440p 局部加密风洞，默认尝试 GPU+。E 盘提供游戏内容，F 盘提供开发构建。普通靶场 `MAJOTO-Range-Practice.lnk` 不启用实验风洞。自由驾驶优先选择普通靶场。查看加密网格的受力变化可打开离线页面 `MAJOTO-Flow-R22-FlowPatch.html`。

| 按键 | 风洞面板中的操作 |
|---|---|
| Ctrl + Shift + U | 从 CPU 或 GPU 切换至 GPU+，再次按下返回 CPU |
| Ctrl + U | CPU 切换到仅压力投影的 GPU 档。已有 GPU 后端时回到 CPU |
| U | 按键设置 |
| Ctrl + M | 切换原网格与局部加密，同时启用模型几何与逐轮反馈 |
| Ctrl + Shift + X | 开关逐轮反馈，关闭时暂停局部加密 |
| F2、Del、O | 风场、功率面板、机位 |
| W、S、A、D、空格 | 前进、倒车、转向、制动 |
| R、Esc、B | 保留选择复位、暂停与设置、开关风洞 |

观察面板左上角。GPU+ 表示已成功执行输运批次，GPU 表示仅压力求解启用显卡，CPU 表示主机求解，GPU > CPU 表示设备路径不可用后回到主机。GPU+ 需要支持双精度运算的 D3D12 设备。设备只支持原路径时仍可使用 GPU 压力档。严格录制要求每个底盘步都完成所选后端的计算，发现回退会报错。

游戏启动参数可在 `--drive-tunnel-suspension` 原网格和 `--drive-tunnel-patch` 局部加密之间选择。追加 `--wind-gpu` 使用 GPU+，追加 `--pressure-gpu` 保留原压力方案。两者都省略时使用 CPU。构建时可用 `-DMAJOTO_PRESSURE_D3D12=OFF` 移除整个后端。

## GPU+ 如何推进一次底盘步

1. 每秒推进 120 个底盘步。CPU 处理车体姿态和悬挂运动引起的边界变化、网格重映射和壁速采样。初始压力与移动边界临时投影沿用独立的压力求解通道，临时修正与物理压力历史分开存放。
2. 跨步沿用显存中的场之前，对照上一轮读回值和系数副本，按位比较各层的压力、三个速度分量和系数。改动少时只上传索引和值，超过每层该字段字数的 1/32 或检测到大范围变化时直接上传该字段。快速抽样只允许触发整段上传。布局变化或历史失效时重新初始化。
3. 在每个自适应子步前，显卡计算速度变化率，返回步长所需统计、壁面压力和切向速度采样。CPU 决定步长并计算壁面剪切反力。显卡继续推进交错网格输运、散度、红黑压力迭代、速度修正及两层网格的 2∶1 交界交换。交界的部分平均运算需要双精度。
4. 一个底盘步的最后一次同步读回压力、三个速度分量和投影前散度。主机沿用原顺序统计残差，积分载荷，向车身和悬挂反馈。子步间无需读回所有格点。每步仍有一次全场回读和多次壁面交互，增加传输与同步成本。批次失败时丢弃未提交结果，使用主机路径重算。

模型没有涵盖跨声速、激波或任意车辆的实车标定。CPU 与 GPU 逐字节一致只验证这两条试驾路线的计算一致性。

## 检查局部更新

打开同目录的 MAJOTO-Flow-R22-Topology.html，可在原网格和局部加密网格之间切换。橙色格子刚被车体占用，青色格子刚露出，紫色是需要更新连接的相邻格。图像沿视线投影，多个格子会重叠，计数来自三维网格。初始步建网，不计入后续重映射。每次切换网格默认显示重建格数最多的一步。

- 自动执行路径逐行比对占用掩码。当占用变化不超过该层总格数的 1/32 时，重算变化格和六个共面邻格的连接、边界面和插值来源。受影响的索引先排序去重，未变的段按原顺序合并。地面不产生越界邻居。超过阈值或需要串行参考时全量重建。全量掩码比较、未变段复制和全场压力求解仍有成本。
- 边界速度按新所属部件重新采样，所有速度通过检查后才提交拓扑和流场。只改变部件归属时可更新壁速而不重建网格。原有压力历史与临时修正分离。加密层边缘保留两格流体，局部更新不改粗细交界的系数。
- 仅压力投影路径提交 D3D12 命令后，主机按原顺序统计投影前的散度，再检查围栏。统计完成后即使 GPU 返回失败，CPU 重算也不会二次累加。分项计时中的等待仅含剩余等待。
- `CheckTopology.py` 取两次录制的 topology.csv 和 boundary.bits，核对占用差分、六邻域并集和求解次数，生成 Topology.html 和 topology.json。局部更新百分比只描述重建格数，不能用来推断整帧加速比。

## 计时与验证

打开 `MAJOTO-Flow-R22-PressureCompute.html`。两个网格分别比较 CPU、GPU、GPU+ 和同机复测的 R21 固定负载。每轮预热 40 帧，再统计 180 帧。固定工作量每帧推进两步。游戏时钟根据实耗推进，每帧最多两步。观察实际模拟时间比可区分低帧率与物理减速。分段计时按主机时钟统计，等待围栏包括排队、复制与计算。

```powershell
& ./MAJOTOWitchIsland.exe --content "游戏内容目录" --page 5 --model 5 --trial --drive-tunnel-patch --wind-gpu --1440p --bench 180 --tunnel-frames --tunnel-clock
```

去掉 `--tunnel-clock` 测量固定工作量。录制时用 `--content "游戏内容目录" --wind-gpu --patch-review "新目录"`，每次预留至少 3 GB。两段行程各 600 步，视频按 30 FPS 离线输出，播放速度与实测帧率分开记录。

| 证据 | 内容 |
|---|---|
| Wind.csv 对应 Evidence/run/wind.csv | 输运批次、子步、同步、调度、上传、回读、壁面采样与反力、完整场回读、历史复用检查和增量写入 |
| Dispatch.csv 对应 Evidence/run/gpu.csv | 仅初始压力和移动边界临时投影。计算总传输量时需与 Wind.csv 相加 |
| Evidence/R21.csv | 上一版在同一行程中计入全部压力投影的记录 |
| Evidence/CPU-GPU.csv | 两次独立计算的 11 份原始物理输出、字节数和 SHA-256。另比对网格拓扑 |
| Evidence/*-wind*.log | 两个累计快照与逐帧时间。取末尾与预热结束时快照之差 |

所有传输数字是显式缓冲区拷贝字节数，不含驱动内部流量或渲染开销，也不代表 PCIe 硬件计数器。复用减少的是相对于整段重传的输入，不能抵消所有新增读回。

## 解压后复验

解压后在项目根目录使用以下命令。独立工程需要 CMake、Windows x64 C++20 编译器、Windows SDK 和 DXC。CPU 单独构建可把 ON 改成 OFF。Python 校验需要 Python 3.10 以上版本和 NumPy。

```powershell
cmake -S Standalone -B build -DMAJOTO_PRESSURE_D3D12=ON
cmake --build build --config Release --parallel 4
ctest --test-dir build -C Release --output-on-failure
& ./build/Release/PressureComputeTest.exe --debug
python -B Game/Tools/CheckPatch.py Evidence
python -B Game/Tools/TestPatch.py Evidence
python -B Game/Tools/CheckTopology.py Evidence
python -B Game/Tools/CheckWindBatch.py Evidence
python -B Game/Tools/TestPressureCompute.py Evidence
python -B Game/Tools/TestWindBatch.py Evidence
```

- 调试层测试需要 Windows 图形工具。GPU 设备测试退出码 77 表示本机没有可用后端，应单独检查原因。R22 开发机实际使用了硬件，无跳过。
- CheckWindBatch.py 对照 1,200 个底盘步的传输分项、调度及 14 轮计时，重建 PressureCompute.html。TestPressureCompute.py 与 TestWindBatch.py 分别向压力和输运证据注入错误，验证检查器能拒绝损坏的数据。
- CheckPatch.py 复算载荷、悬挂做功、交界通量并重建切面页。Reference.csv 是固定车身横风对照。源包提供独立求解器和测试程序，完整游戏仍依赖本地工程与授权资源。
