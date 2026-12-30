# MAJOTO R8 · 三维可压缩气流实验

这是《魔女岛》本机开发预览，包含引擎的可裁剪 gasvolume 模块、独立 Windows 实验窗口、载具姿态桥接与离线数据回放。R7 二维工具和原有低速驾驶风洞保留。车辆动力、飞行、射击、练习计分和存档继续使用原逻辑。

## 打开方式

- 从 MAJOTO-Flow-R8-Drive.lnk 进入试驾风洞，按 G 打开当前车体姿态的三维实验。Shift+G 打开 R7 的二维俯视投影。普通试驾或练习中先按 B 进入风洞。游戏进入暂停菜单，关闭独立窗口后回游戏按 Esc 恢复。实验只带入启动时的几何姿态，使用统一实验来流。
- MAJOTO-Flow-R8-Plan.lnk 与 MAJOTO-Flow-R8-Side.lnk 分别直接载入正迎风和侧迎风。MAJOTO-Flow-R8-Lab.lnk 打开球体和方体实验。编辑器左侧的「3D 流」和「2D 流」也可进入。快捷方式依赖本机 F 盘构建，试驾还需 E 盘内容。
- 在支持 DecompressionStream 的桌面浏览器打开 MAJOTO-Flow-R8-Review.html。数据嵌在单个文件内，打开后不需服务器。拖动三维图旋转，滚轮缩放，选择切面后移动深度滑块，点击平面图移动探针。薄荷色箭头表示来流。点击力曲线查看时间。标准网格有 0 至 10 ms 的 11 个体场，加密网格有 11 个载荷记录和 10 ms 的末帧体场。初始帧的力尚未采样。图表选用沿实际来流方向的合力投影。
- 回放中「正迎风」与「炮塔转 90°」的主来流都沿 +X，只有部件姿态不同。「侧迎风」和「正迎风」使用同一几何，主来流改为 +Z。选择「横向 +12 m/s」会在另一条水平轴叠加分量。侧向力为合力在水平面上垂直于来流方向的分量，正方向取 (−Vz, 0, Vx) 归一化。车身 +X 由车头指向车尾，+Y 向上，+Z 横穿车体。

## 原生窗口

| 操作 | 行为 |
| --- | --- |
| 1 / 2 / 3 | Ma 2 球体、Ma 0.45 方体、Ma 0.10 载具。载具仅在游戏传入几何时出现 |
| 空格或 Enter，Esc | 暂停或继续，到末尾后重播。Esc 只暂停。关闭窗口退出 |
| N，R | 单步并保持暂停，从初值重算 |
| 暂停后 G | 以相同物理时刻切换 44,800 格与 358,400 格。若要从头独立计算，切换后按 R |
| D | 载具正面和侧面来流互换，炮塔姿态保持不变 |
| 左右方向键 | 横向分量每档 4 m/s，范围 ±24 m/s |
| I，H | 切换黏性和无黏，切换绝热壁与 330 K 固定温度壁。开启热壁自动开启黏性，关闭黏性回到绝热 |
| F1 至 F4 | 表压、马赫数、密度、温度。原生探针的 kPa 读数为绝对静压，回放探针显示表压 |
| 单击切面，C | 三个正交切面联动，C 回到几何附近的初始中心。灰色固体内部无气体读数 |

改变场景、来流或输运条件会从初始状态重算。窗口使用 Win32 GDI，游戏保持 D3D12。回放通过浏览器绘制三维数据，单元和载荷均来自原生求解器。色标以参考来流为中心，使用非线性映射。原生和回放的对比度独立设置，应按读数比较。

## 数值范围

气体为定比热理想气体，γ 为 1.4，R 为 287.05287 J/(kg·K)。实验初始密度 1.225 kg/m³，绝对静压 101325 Pa。用 SI 单位在笛卡尔有限体积网格上推进质量、三分量动量与总能量。黏性工况采用常数 μ = 1.81×10⁻⁵ Pa·s 和导热系数 0.026 W/(m·K)，计算速度梯度、牛顿黏性应力及其做功与傅里叶热流。设置属于演示工况，330 K 也只是热边界试验值。连续方程与输运项参考 [NASA Glenn](https://www1.grc.nasa.gov/beginners-guide-to-aeronautics/navier-strokes-equation/)、[SU2 可压缩控制方程](https://su2code.github.io/docs_v7/Theory/)和 [NASA 黏性说明](https://www.grc.nasa.gov/www/k-12/airplane/viscosity.html)。

逐轴进行受限线性重构，气体界面用 HLLC，接触波状态无效时退回双波 HLL。时间推进采用两级 SSP RK2，声速、对流、扩散共同约束步长，检查两级正密度及正压，超限重试时缩短步长。每 1 ms 对齐采样钟，防止原生重播与导出累积误差。数值方法背景见 [Clawpack 的 Riemann 求解器说明](https://www.clawpack.org/sphinx-versioning/pyclaw/rp.html)，验证思路见 [NASA 激波管案例](https://www.grc.nasa.gov/www/wind/valid/stube/stube.html)。实现使用项目 C++20 代码。

运行时可选周期、密闭滑移、开放远场与带地面远场。载具所在下壁为滑移绝热地面。固体静止，无黏工况允许滑移，黏性工况在表面用零壁速差分。所有动量通量扣除同一参考压力，避免车体贴地时虚构恒定压力合力。迎风与背风壁面按法向压缩或膨胀计算界面压力。每个固体暴露面累计压力、黏性力、相对指定参考点的力矩及入壁热流。车辆力矩参考点为实验坐标 (10.5, 1.125, 7.5) m，未标定为实车重心。能量和动量核算包括远场、地面、固体冲量和壁面换热。静止固体不作机械功。

体素来自既有 T64Projection 的三向轮廓交集。36 档相对炮塔角与 3 档俯仰合计 108 个姿态。姿态 36 和 45 分别为同一俯仰档中的 0° 和 90°。网格保留已有的底盘空隙和履带接触，几何细节仍受初始 0.375 m 体素限制。加密到 0.1875 m 时用八个子格继承同一父格的守恒量密度，降采样做体积平均，拒绝跨越未对齐固体的合并。

**适用范围**  为均匀气流突然遇到固定障碍物后的前 10 ms。外边界会影响传播到边界的波。网格没有解析真实边界层，缺少湍流闭合、壁面修正、移动几何与实测标定。网格加密不会恢复原模型的细节。本次给出两级敏感性对比，不能据此宣称完整空气阻力、稳态阻力系数、全速域精度或实时性。

## 构建、导出和复核

完整引擎配置 MAJOTO_GAS_FLOW=ON、MAJOTO_GAS_VOLUME=ON，游戏驾驶入口还需要 MAJOTO_FLOW_BOX=ON。单独请求 gasvolume 会带上 gasflow。关闭 MAJOTO_GAS_VOLUME 可保留二维功能。使用全新构建目录进行配置。

```powershell
cmake -S F:/GameEngine -B F:/GameEngine/out/gas-only-r8 -DMAJOTO_PHYSICS_ONLY=ON -DMAJOTO_PHYSICS_MODULES=gasvolume
cmake --build F:/GameEngine/out/gas-only-r8 --config Release
ctest --test-dir F:/GameEngine/out/gas-only-r8 -C Release --output-on-failure
```

下列命令以完整构建的可执行文件目录已在 PATH 中为前提，场景输出目录须尚未创建。实验窗口可用 MAJOTOEditor.exe --volume-lab、MAJOTOWitchIsland.exe --gas-volume-car 36 或 --gas-volume-side 36 打开。

```powershell
MAJOTOEditor.exe --volume-check record/sphere
MAJOTOWitchIsland.exe --gas-volume-car 36 record/straight
MAJOTOWitchIsland.exe --gas-volume-car 45 record/turned
MAJOTOWitchIsland.exe --gas-volume-side 36 record/side
python -B F:/GameEngine/Tools/VolumeReview.py record Review.html --csv Readings.csv
python -B F:/GameEngine/Tools/TestVolumeReview.py record
```

压缩包是变更源码和证据集，未包含完整游戏、美术资产、Windows SDK 或模型原件。解压后在根目录可复建独立求解器和原始离线回放。验证环境使用 Python 3.13、NumPy 2.6 和 CMake。浏览器回归脚本额外需要本机 Edge 与支持全局 WebSocket 的 Node.js。

```powershell
cmake -S Standalone -B build
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
python -B Engine/Tools/VolumeReview.py Evidence/record Evidence/Review.html --csv Evidence/Readings.csv
python -B Engine/Tools/TestVolumeReview.py Evidence/record
node Evidence/browser.mjs
```

原始二进制按 Z、Y、X 遍历，X 最快。每格为 5 个小端 float32，依次为密度、三轴速度和绝对静压，全零表示固体。回放无损打包这些字节。CSV 采用原生双精度统计，px 至 pz 是压差力，vx 至 vz 是黏性力，tx 至 tz 是总力矩，ix 至 iz 是累计冲量。正 watts 和 joules 表示热量流入固体。air_x 和 air_z 是实际来流速度，wind 是附加横向分量。cpu_ms 记录推进计算累计墙钟时间，排除截图、文件写出及窗口绘制。合并表额外给出沿流力、侧力、升力和沿流冲量。
