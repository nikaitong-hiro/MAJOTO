# MAJOTO R11 · 车体深度采样与空气阻力对照

本地开发预览，复用《魔女岛》现有 T-64BV。界面中的“实测外形”指从游戏模型三角面采样得到的离散外形。所有力和流速均来自计算，没有使用实车风洞测量值。

## 启动与对照

- 用 `MAJOTO-Flow-R11-Drive.lnk` 直接进入松岭试驾。W 前进，D 右转，空格制动，B 显示风洞。风洞打开时按 M 切换两种外形，R 复位并保留外形选择。M 会启用加密网格。用相同分辨率比较能避免把网格数变化误读为形状变化。
- 试驾中的 G 将当前离散姿态送入独立三维气流窗口。Shift + G 打开原有二维实验。车辆低速风洞与三维气体求解器有各自的时钟，三维实验结果不会回写到正在驾驶的车辆。
- `MAJOTO-Flow-R11-Side.lnk` 与 `MAJOTO-Flow-R11-Plan.lnk` 分别打开侧风与正面来流。姿态 36 对应方位 0°、俯仰 +0.75°。三维窗口按 V 启动 240 ms 长测，K 更换外形并重新计算，A 查看载荷，M 切换重构算法。切换几何会从初始场重新开始。直接采样的细网格与原粗网格没有严格嵌套关系，切回投影外形后才能降采样。窗口内 G 是网格操作键。
- `MAJOTO-Flow-R11-Review.html` 是独立的离线回放，用新版 Edge 或 Chrome 打开。拖动车体可旋转，方位与俯仰选择实际求解姿态。第二页用两个同步探针检查同一位置，第三页用相同输入下的轮载、车速、路程和履带反馈检查驾驶影响。切片图按 8 ms 保存，载荷曲线按 1 ms 记录，驾驶数据按 30 Hz 记录。仅驾驶试验有 120 Hz 的车辆更新。
- `MAJOTO-Flow-R11-Drive.mp4` 是两次实际渲染的 1920×1080 驾驶回放，每段 5 秒，30 FPS，静音。前段为原轮廓细分，后段为深度采样。物理外形只用于风场，屏幕上绘制的车辆模型保持原样。

## 测量方法

1. 引擎的 `Engine/Physics/DepthHull.hpp` 从三个正交方向记录每条射线的最近和最远三角面交点。每个面取 6×6 个子样本。将每条线段截入对应格，再取三个方向平均覆盖率的最小值，阈值为 0.25。重复面或双面三角形不会重复累加体积。
2. 车身、回转组件、俯仰细长件分别采样后合并。细长件可沿主轴逐截面保留采样支撑最强的一格，条件是截面累计覆盖至少 0.125 且没有其他格达标。空白截面不会补线。合并后从侧面和顶部按六邻域搜索外界空气，封闭内腔不参与外流。地面按封闭边界处理。
3. 预处理 36 个方位和 3 个俯仰角，按纵列压缩保存占据位。原 40×14×48 粗轮廓仍可细分为 80×28×96，直接测量的 80×28×96 外形采用相同的 18.75 cm 单元。车辆换姿态时重标记固体，更新活动履带边界并重新投影风场。粗格、细分格、深度格使用互不重叠的壁面编号，编译期检查两个交界。
4. 三维实验以 112×40×80 网格、相同预处理来流与内部面修正算法作对照。每个外形独立生成适配本身的起始场。车体索引 (x,y,z) 映射到流场 (z+8,y,79−x)。切片高度为 0.46875、1.21875、1.59375 m。顺流力由压力和黏性力沿来流方向投影得到，用冲量差除以实际窗口长度。前 40 ms 使用已有的时间长度。
5. `Geometry.csv` 的 axis 0、1、2 依次为侧视、俯视和正视。独立从原始三角面以 64 像素/米光栅化作为参考，比较轮廓交并比。6×6 与 10×10 子采样的差异只衡量离散外形的敏感性。它不能替代气动力的网格收敛检验。

## 限制和依据

三轴深度包络会填平被遮挡的细凹槽。窄缝和薄片可能只保留一格，姿态在离散档位间变化。大气边界层、远尾流发展及精细湍流仍需更长时段和多级网格验证。固定车体的 240 ms 结果属于瞬态试验，无法据此给出实车阻力系数，也不能推断所有载具的改善幅度。

现有资产为 `Content/NativeData/T64.wi`，SHA-256 为 `A88EA1FE0C482056459BA4D8A69DF6B7BE5C00F1AC4CE5B1DE697709534DBBD9`。外形核查参考 [基辅 T-64BV 环拍](https://www.military-references.com/walkaround-t-64bv-kyiv/) 和 [库宾卡博物馆 T-64BV 照片](https://commons.wikimedia.org/wiki/File%3AT-64BV_-_Patriot_Museum%2C_Kubinka_%2826695965049%29.jpg)。计算基于项目模型。照片仅供辨认车辆与部件，包内未附照片、原始模型和音频。

## 从验证包复现

解压 `MAJOTO-Flow-R11-Source-Tests.zip`，在解压目录运行以下命令。页面重建仅需 Python 3.11 或更高版本的标准库。独立目标使用 C++20。以下构建示例适用于本机的 Visual Studio 生成器。

```powershell
python -B Game/Tools/ShapeReview.py Evidence Review.html
python -B Game/Tools/TestShapeReview.py Evidence
cmake -S Standalone -B build -A x64
cmake --build build --config Release --parallel 4
ctest --test-dir build -C Release --output-on-failure
build/Release/FlowShape.exe Recomputed
```

最后一行可选，输出目录应当尚未存在。它使用预计算的 `Generated/T64Projection.inl` 重算四组固定车体实验。独立包同时提供本次改动的前后源文件、生成表和试验记录。运行完整游戏、重新烘焙外形及重录驾驶需要本机原始工程和资产。原生实验导出可使用以下命令，后面的导出目录也应当尚未存在。

```powershell
MAJOTOWitchIsland.exe --gas-depth-side 36 SideExport
MAJOTOWitchIsland.exe --gas-depth-front 36 FrontExport
MAJOTOWitchIsland.exe --content E:/WitchIsland-Standalone/MAJOTO/Content --shape-review DriveExport
MeasureVehicle.exe E:/WitchIsland-Standalone/MAJOTO/Content/NativeData/T64.wi --depth-check > Geometry.csv
```

`hulls.dat` 以姿态、外形、z、x 为序，逐列保存小端 uint32 的低 28 位。每个 `.bin` 以时间、高度、z、x 为序，逐格保存小端 float32 的空气标志、相对压力 Pa、水平速度分量 X 与 Z（m/s）。各组 31 帧。原始切片与表格都在 `Evidence/shape`。对照脚本检查每一格、积分窗口、动量与能量残差、原生导出点、历史记录和驾驶输入。
