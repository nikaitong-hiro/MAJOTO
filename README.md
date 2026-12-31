# MAJOTO 0.9.9 · 3D 游戏引擎

**简体中文** · [English](README.en.md)

[下载 Windows 版本](https://github.com/nikaitong-hiro/MAJOTO/releases) · [MIT 许可证](LICENSE) · [数据来源](NOTICE.md) · [版本发布](Docs/Releases.md)

本仓库只包含 MAJOTO 引擎、工具、测试和示例数据。可使用 PowerShell 7 在仓库根目录执行 `./Tools/Verify.ps1 -Configuration release` 来构建并测试。环境要求见下文。

## 撰稿人

| 参与者 | 工作内容 |
| --- | --- |
| [nikaitong-hiro](https://github.com/nikaitong-hiro) | 项目发起者与维护者,确定引擎设计方向 |
| **GPT-6.3Astra** | 参与编写和修改引擎代码、编写测试及整理技术文档 |

## 技术演示与开发记录

**0.9.9 · 跨版本选项存档**　[VariantKeys](Engine/Core/VariantKeys.hpp) 在稳定名称与紧凑选项之间转换。菜单重排后按名称恢复选择。遇到已删除的选项或同组重名时，调用方可以保留原存档并提示用户。[测试](Tests/VariantKeysTest.cpp) 覆盖重排、空位与失效记录。

**0.9.8 · 循环槽位**　[SlotRing](Engine/Core/SlotRing.hpp) 支持 1 至 32 个槽位。按游标查找下一个可用位置，换容量时优先保留已有编号，把越界占用移入空位。[测试](Tests/SlotRingTest.cpp) 对照逐位搜索，检查满载、空集、回绕和缩容。

**0.9.7 · 组合选项**　[VariantSet](Engine/Core/VariantSet.hpp) 让同一套设备配置供界面、联机房主和回放使用。一个字节可记录四组选项。隐藏某个条目不会改变其他条目的编号。无效组合与多余位会被拒绝，协议版本由应用维护。[测试](Tests/VariantSetTest.cpp) 检查稀疏选项、切换与回绕。

**0.9.6 · 语音混音**　[VoiceBus](Engine/Core/VoiceBus.hpp) 将单声道录音按采样率转换到 48 kHz 双声道。支持声像、优先级、短交叉淡化和背景音量自动恢复。录音由应用持有，音频线程不分配内存。运行 Audio.VoiceBus 检查分块一致性和打断行为。

**0.9.5 · 多部件刚体**　[FreeAssembly](Docs/FreeAssembly.md) 从同一局部坐标系的网格提取接触点，让组合物件在离开支架后保持连接并自由翻转。支持重力、偏心冲量、摩擦、碰撞、静止与唤醒。可独立构建或从项目中裁剪。

**水流与空间音效**　[WaterJet](Engine/Physics/WaterJet.hpp) 用 120 Hz 的流量历史计算关阀后的落水延迟、撞击和湿润程度。[SurfaceMixer](Engine/Physics/SurfaceSound.hpp) 按听者位置混合至多八处小型出水设备的水声。模型假设竖直初速度固定、重力均匀、落点在水平面上，最长飞行时间为一秒。运行 `Physics.WaterJet` 检查脉冲、关水、恢复和左右声道。

**0.9.4 · 履带动力与能量收支**　左右履带独立制动，新增简化自由涡轮动力源。可选的 [trackenergy 模块](Docs/TrackEnergy.md) 按模拟时间统计驱动、环境、滑移、滚阻和制动做功。支持独立构建与裁剪。同时更新了[两种固定翼的翼面联动](Docs/FixedWing.md)。

**0.9.3 · 光效混合**　主画面和 HDR 场景可叠加光晕等加色效果。墙体能遮住后方的光效，重叠的光效可累加亮度，同时保留深度和目标透明度。详见[图形资源约定](Docs/Contracts.md#图形资源)。

**0.9.2 · 实例化绘制**　Direct3D 12 支持在一次调用中绘制同一网格的多个实例。每个实例有独立的变换和颜色。开发者可以从同一缓冲区选择连续的实例范围，跳过视野外的区域。GPU 测试将结果与逐个绘制的画面进行像素对照。原来的单网格调用继续使用默认参数。更新 RHI 后需要重新编译 C++ 调用方。

**0.9.1 · 压缩纹理**　Direct3D 12 后端可以直接上传 BC1 纹理及其多级缩小图。GPU 测试对照 BC1 和 RGBA8 的渲染结果，也检查非方形纹理的 12 级数据与错误长度。参见[图形资源约定](Docs/Contracts.md#图形资源)。

[GPU 压力求解与逐帧性能对照 R19](Docs/PressureCompute.md)

[车体局部加密风洞与侧风对照 R18](Docs/FlowPatch.md)

[逐轮气动载荷与悬挂反馈 R17](Docs/WheelLoads.md)

[独立悬挂、轮组与履带气流边界 R16](Docs/RunningBoundary.md)

[移动壁面的压力场传递与锁定轨迹实验 R15](Docs/PressureTransfer.md)

[车辆试驾移动壁面与远边界侧风实验 R14](Docs/MovingBoundary.md)

## R13 开发预览 · 侧风长测与车体随动

三维载具窗口按 Y 查看 192 ms 和 960 ms 统计。Z 以不同网格重算 1,920 ms 试验。松岭试驾风洞中按 Z 将升沉和转动加入表面摩擦计算。详见[对照方法与复现指南](Docs/GridStudy.md)。

## R12 开发预览 · 尾流与边界敏感性

三维载具窗口按 W 开始 960 毫秒试验，X 切换风洞范围，E 续算。试驾风洞按 Del 查看水平风载功率。详见 [模型、观察条件和复现命令](Docs/VolumeWake.md)。

## R11 开发预览 · 按车体模型重建风洞外形

独立的深度采样组件接入 T-64BV 试驾与三维气流实验。试驾风洞按 M 切换外形，三维载具实验按 K 对照。详见 [测量方法、快捷键和独立复现](Docs/DepthHull.md)。

## R10 开发预览 · 低马赫数修正

在三维气体实验中按 M 切换求解方式，按 A 查看同一时间窗的载荷。载具试验按 V 启动 240 毫秒长测。详见 [原生界面、离线回放与独立验证](Docs/LoadStudy.md)。

## R9 开发预览 · 运动表面的风载

《魔女岛》现有的 T-64BV 已接入随车体风洞计算的表面摩擦和左右履带载荷。试驾开风洞后按 Page Down 对比运动履带、固定表面及纯压力。三维车辆实验用 L 切换计算时长，P 改变初始速度场。详见 [壁面摩擦与同输入回放](Docs/WallStress.md) 和 [三维气流实验](Docs/GasVolume.md)。

## R7 开发预览 · 可压缩气流实验

从编辑器的「3D 流」或 `MAJOTOEditor.exe --volume-lab` 进入三维可压缩气流实验。可裁剪的 gasvolume 支持压力和黏性载荷、热壁、三切面联动、两级网格与独立体场回放。完整说明见 [三维气流实验](Docs/GasVolume.md)。

从编辑器的「2D 流」（关闭三维时为「气流实验」）或 `MAJOTOEditor.exe --gas-lab` 进入。独立模块 gasflow 提供二维无黏气体网格、静止物体受力与激波管对照，支持暂停切换两个网格等级。参见 [使用说明与验证范围](Docs/GasFlow.md)。

## 0.9.0　航空动力、设备热状态和声音

- 固定翼空中积分使用 Physics/BodyLoads.hpp 的 SI 受力接口。平移力采用世界坐标，力矩及惯量采用机体主轴，角速度为 rad/s。力臂从当前重心指向施力点。接地支撑、轮胎和飞行包线限制仍由飞机处理。
- 设备采样在提交模拟步时执行。线路和设备各有一个瞬态热容，来源分别为交直流线损和设备耗散功率。三叉戟演练、降温和存档说明见 [飞行系统](Docs/FlightSystems.md)。
- 在 Release 测试目录运行 BodyLoadsTest.exe 和 FlightCouplingTest.exe。给后者传一个尚不存在的目录名，可输出五架飞机各台发动机独立关断、恢复的 CSV 和 48 kHz 立体声 WAV。每条记录 9 秒，第 1 秒关断，第 4 秒恢复。对应秒数为模拟时刻，听感还受音频设备缓存影响。

## 0.8.36　机场编辑器

主窗口选择「东屿机场编辑器」，或启动 `MAJOTOEditor.exe --airport`。引擎显示平面图，《魔女岛》WI.48 的 `--airport-editor` 使用同一套对象、属性和数值图在三维场景中预览。默认源文件在 `%LOCALAPPDATA%/MAJOTO/Projects/East36.mja`。使用 `--airport-source 路径.mja` 可指定独立工程。

- 1、2 选择边灯，3 选择总闸，4 选择三叉戟雷达。左右键修改当前值。亮度用百分比，−1 表示继承。雷达用上下键调角度，PageUp、PageDown 改量程。E 控制启用，I 恢复灯光继承。
- F 只测试总闸。Space 运行或暂停，英文句点单步，G 切换节点和曲线，F8 输出最近 600 帧的对象编号、修订号、步号、帧间隔和功率。F5 保存源文件，F9 读取，F7 生成并读回校验同名 MJB 场景。Ctrl Z 和 Ctrl Y 撤销与重做。退出前请保存。
- A 演练建议，Y 确认，N 拒绝，D 断开。可用 `--airport-source 路径.mja --models 路径` 加载已有模型路由配置，只有按 M 才请求服务。灯组使用 material 路由，开关和雷达使用 scene 路由。数据类别为 setting，路径为 Airport/3601、Airport/3602、Airport/3600、Airport/1256。灯组还需读取总闸。请求缺少任一白名单项就被拒绝。模型只可提出所选属性和关联总闸的有限整数修改。
- Editor.Airport 与 Editor.AirportUI 覆盖损坏包、身份与依赖、分级事务、离线模拟授权、单步与原生控件。运行 `MAJOTOEditor.exe --airport-check 新建测试目录` 可生成示例工程、运行包和三张截图。
- 机场格式只服务东屿 36 号跑道的首批四个对象。MJB 存放变化后的设置，运行需要对应的《魔女岛》程序和场景素材。

## 0.8.35　世界时间与状态交接

- `World/StepClock.hpp` 接收单调时间差（纳秒）。现实时间、倍率缩放后的目标、120 Hz 已提交步和步内余数分别保存。暂停只增加现实时间。每次 `settle` 在上限内提交，失败的步留待重试，回调负责在返回成功前原子提交状态和事件。
- `World/StepPolicy.hpp` 的 Budget 默认每帧最多 9 步。持续 6 帧满额且欠时没有下降，后续目标降 0.1 倍，最低 0.4。连续 30 帧有余量恢复 0.05，最多 1 倍。开发者可更改。离场、离线分别沿用 WorldTime 的策略，暂停不触发补算。
- 每个子系统独立维护 Cursor。质量策略按项目、场景、区域、对象和设备取最近的完整约束，然后检查锁定、依赖、节点最低档和支持位。L0 关闭、L1 近似、L2 实时、L3 高精度。切换回调拒绝则保留旧配置。显示负载只影响显示任务。全局模式在暂停时独立选择。
- `World.Settlement` 验证 200 毫秒欠时、倍率、精度冲突、离线策略与拒绝重试。气象预警可独立调用 `avionics::forecast`，调用方检查供电和发射开关。各专业求解器须自行提供精度档和对照误差。

在编辑器中选择“可视化节点 → 数值图”，可以切换求解器输入、单步、保存和恢复快照、模拟矩阵故障。河谷溃坝试验显示桥位累计、当前与最长连续超阈时间。[数值图与验证](Docs/PhysicsLab.md#数值图与验证) 说明单位、时钟、误差与扩展边界。

0.8.33为 15 项现有物理模块统一登记依赖与版本。支持五级配置、飞行预设、显式禁用和依赖链诊断。完整引擎的世界模块仍固定编入。先看 [配置与裁剪](Docs/FlightSystems.md)，项目预设可用 `radar`、`drill`、`full` 或 `custom`。Windows 包的 Modules 目录包含此次构建的真实清单。

0.8.32 的 [15 个可选模块](Docs/FlightSystems.md)包括交流、射频及[裂变、聚变和粒子运动演示](Docs/Nuclear.md)。进入编辑器的核物理实验，或运行 `bin/MAJOTOLab.exe --nuclear --view transport`。参考值与游戏设定分别记录。

0.8.31 支持按项目编译物理模块。先看[模块及依赖](Docs/FlightSystems.md)。气象雷达、直流供电、热计算和发动机音效也可在完整项目中分别取舍。

0.8.30 从逐机资料表和网格生成发动机数据。五机分别使用自己的额定推力或等效功率，发动机偏航采用转子几何位置。图-95M 每组对转桨按一个桨盘求解。查阅[配置选择、单台额定值、公开出处和限制](Docs/FixedWing.md)。

0.8.29 加入分层大气、超声速皮托管、CAS 与 EAS、按翼段后掠修正的波阻，以及两架战斗机的单发加力、额外油耗和热保护。运行 `bin/MAJOTOFlightTrace.exe --type mig25 --case air-wet > wet.csv`，把 air-wet 换成 air-dry 或 air-cut 作对照。`--check` 运行 71 组。详见[试验条件、公开资料、游戏假设和 FW8](Docs/FixedWing.md)。

0.8.28 按五个独立网格的活动翼面、翼段和尾翼数据计算局部增升与滚转。查阅[方法与数据](Docs/FixedWing.md)。运行 `bin/MAJOTOFlightTrace.exe --type su27 --case section-combo > right.csv`，把 su27 换成 a320、trident、mig25 或 tu95 可比较同一输入下的 16 段升力和三轴力矩。独立引擎直接使用生成的几何表。游戏构建另从原始模型逐项核验。

0.8.26 接入双区乘客、货舱与分油箱供油。试运行 `bin/MAJOTOFlightTrace.exe --type a320 --case forward > forward.csv`，将 forward 换为 aft 比较同重不同重心的滑跑和抬轮。standard、light、full 给出重量对照，transfer 和 reserve 分别演示换箱与耗尽。说明见[配载与动力学](Docs/FixedWing.md)。

0.8.25 加入独立油门、单发失效、恢复、风车阻力和偏航力矩。运行 `bin/MAJOTOFlightTrace.exe --type a320 --case left-out` 导出左发失效轨迹。另有 right-out、split、restore、corrected 和三叉戟专用的 centre-out。参数、快照和实验见 [客机动力学](Docs/FixedWing.md)。

本版保留[客机三轴转动、气流坐标和独立方向舵](Docs/FixedWing.md)。在 Windows 终端运行 `bin/MAJOTOFlightTrace.exe --check` 可检查五种机型。用 `bin/MAJOTOFlightTrace.exe --type trident --case pedal > trident.csv` 导出 120 Hz 轨迹。可选机型为 `a320` 与 `trident`，场景为 `pedal`、`bank`、`combined`、`crosswind`。无需游戏素材。飞行辅助、舵效和惯量均为游戏调校，不能用作真实驾驶数据。

本版还收录[人像材质](Docs/Softbox.md)和[景别采样](Docs/Lens.md)的更新。

0.8.23 增加[按 MSAA 采样位置重建人像](Docs/Lens.md)的 D3D12 接口。分层景深可保留 HDR 子像素位置，减少发片、睫毛细线随镜头移动时的跳动。棚灯加入下颌反射、领口衰减与染色发梢响应。

0.8.22 新增[表情混合、反射光与发束描边](Docs/Softbox.md)。支持蒙皮前组合多组顶点表情，近景渲染使用角色局部坐标和光源方向，沿发束裁切轮廓绘制细线。

0.8.21 新增[分层人像景深](Docs/Lens.md)。背景独立绘制并预滤。光圈、取景与对焦距离决定后景的虚化程度，主体按像素覆盖率合成。

0.8.20 提供[双层透光](Docs/Transmission.md)。在同一帧内按深度剥离出最靠近光源的两张薄片，按接收点位置累乘 RGB 透光率，并为发束逆光计算受遮挡的边缘亮度。旧单层路径仍可用。

0.8.19 新增[四格局部阴影图集与角色受光](Docs/ShadowAtlas.md)。近景演员各自投影，画面中的刘海、眼睛、面颊与服装响应当前帧的变形和灯位。图集、手部和太阳深度图可以同帧独立使用。

0.8.18 在自研 RHI 和 DirectX 12 后端加入[局部阴影贴图与透明裁切](Docs/LocalShadow.md)，可用当前动画网格计算灯光穿过手指缝隙、服装镂空后落到脸部和发丝上的影子。

0.8.17 新增[双段手臂求解与近距软遮挡](Docs/ArmReach.md)。角色抬手时可以用手掌和袖口随姿态遮挡侧光，保持原模型与贴图。

0.8.16 增加随骨骼运动的局部网格变形，按变形梯度同步更新法线。适用范围、坐标系和测试见[局部姿态修正](Docs/LocalPose.md)。

0.8.15 新增近景角色的脸颊暖色、浅色发片补光与背景反射光。见[角色补光](Docs/Fill.md)。

0.8.14 新增可供后处理采样的双倍宽高 HDR 场景缓冲。人像重建保留前景焦点，支持在同一设备切回原始分辨率。接口、开销和测试见[人像采样](Docs/Portrait.md)。

0.8.13 新增变形后发片的切向计算和基于头部坐标的脸颊阴影。引擎提供 C++ 网格接口与 HLSL 着色函数。用法和适用范围见[发片与脸颊](Docs/Fibre.md)。

0.8.12 增加基于视线形变的虹膜网格识别、双眼反光、随头部转动的面部阴影和发丝反光。接入与验证见 [角色眼睛与发丝光照](Docs/Iris.md)。

0.8.11 加入可重放的水平阵风、低空风切变和连续慢帧计时。飞行中更新风速时保持地速连续。接口、实验和适用范围见 [飞行天气](Docs/FlightWeather.md)。

0.8.10 加入可选的空间超采样。世界几何以两倍宽高绘制，重建到窗口大小后再画仪表与文字。使用方法、深度约束和显存开销见 [空间超采样](Docs/Supersampling.md)。

0.8.9 增加连续帧回跳统计与海天线覆盖率函数，供游戏和图形测试复用。接口、阈值和限制见 [连续帧与海天线](Docs/Temporal.md)。

0.8.8 增加可复用的卡通光照函数。亮部压缩、色阶过渡和轮廓覆盖率的输入范围及实机验证见 [卡通光照](Docs/Toon.md)。

Windows x64 自研 C++20 引擎原型。运行包内含中文编辑器、三个独立实验程序和行星观测预览。解压到可写目录，保留 bin/Content 和 bin/Shaders。双击程序后按空格开始。使用旧版工程时请保留项目源文件和存档。

| 程序 | 内容 |
|---|---|
| bin/MAJOTOEditor.exe | 原生中文场景编辑器、可视化节点、开发助手和试验面板 |
| bin/MAJOTOFlood.exe | 水坝溃决、桥梁破坏、泥沙与侧渠对照 |
| bin/MAJOTOGame.exe | 滚石跨区、断桥、封路与角色行走 |
| bin/MAJOTOLab.exe | 自由落体、单摆、布料和一维水池。加 --nuclear 进入核物理 |
| bin/MAJOTOAtlas.exe | 真实地球底图、城市与主要道路、太阳系天体观测 |
| bin/MAJOTOTerrain.exe | 优胜美地谷区域地形、方向预取、步行和存读档 |

## 0.8.7 贴图批量上传与遮光缓存

新增支持工作线程的 RHI 贴图批量上传，以及预计算遮光数据的存取与失效检查。可用于换装、角色切换和相邻资源预取。接口、生命周期与测试见 [局部遮光](Docs/Visibility.md)。角色预取的使用示例在《魔女岛》WI.14 的 Source/Cast.cpp 中。

## 0.8.6 局部遮光

EngineRenderer 加入 [局部遮光计算](Docs/Visibility.md)。可以在载入模型时为指定顶点计算不同来光方向的遮挡程度。支持带透明孔洞的双面网格。《魔女岛》WI.13 将其用于额发、脸颊与发束。独立地形程序和编辑器未附带游戏角色。

## 0.8.5 斜坡行走与地表接触

EngineWorld 新增局部地表快照、双腿逆向运动学与衣物地形约束。EngineSurface 可以接收两只鞋的中心与离地高度，以补充方向光阴影。独立地形程序仍是第一人称地表试走。带骨骼的示例见《魔女岛》WI.12，在考察场景按 5、F3 查看。接口及误差范围见 [接触与验证](Docs/Terrain.md)。

## 0.8.4 区域地形与游戏接入

游戏可以直接链接 EngineSurface，在人物所在的帧中绘制优胜美地地形，复用相机、反向深度、局部阴影和地平线遮蔽。第三人称镜头会在地表截短。草丛与野花按固定地格生成，约 15 米外淡出。独立程序按 3 在谷底步行。详见 [接入与验证](Docs/Terrain.md)。

## 0.8.3 多重采样

地形试走默认请求 4× MSAA。使用 `MAJOTOTerrain.exe --samples 1` 查看原始边缘，或用 `--samples 2` 降低显存用量。程序启动时报告显卡实际使用的采样数。通用接口和验证见 [RHI 约定](Docs/Contracts.md)。编辑器里的河谷使用原有后处理抗锯齿，地形试走与《魔女岛》采用同一套新接口。

## 0.8.2 地表近景

在编辑器左下角点击「地形试走」或直接启动 MAJOTOTerrain，按 1、2、3 切换山谷俯瞰、冰川点附近和谷底步行。按住鼠标拖动转向，滚轮升降，WASD 移动，空格跳跃，F5 保存脚下的位置，F9 以地表视角恢复。按 H 隐藏界面。与行星观测程序共享世界模块，暂时通过独立程序进入。见 [地形流送与验证](Docs/Terrain.md)。

## 0.8.1 快速体验

启动编辑器进入“核物理实验”，点击“+8 秒”，切换探测、电站和微观标签。关闭热源后继续快进，可观察余热和发电衰减。三项实验使用虚构游戏参数，详见[核物理操作与验收](Docs/Nuclear.md)。

单独启动 MAJOTOAtlas，拖动旋转，滚轮缩放。按 B 查看北京区域，Tab 切换聚落，按 3 返回全球，6 观察土星，9 观察月球。地球和简化太阳系使用米制坐标。最低观测高度 40 公里，目前在轨道视图浏览。详见[行星观测与数据说明](Docs/Atlas.md)。

## 河谷溃坝试验

从编辑器左栏进入“河谷溃坝试验”，点击运行。洪水从水库经闸门流出，两侧坝段破坏后，洪水流向下游桥梁。编辑器使用当前桥梁的断裂冲量阈值和节点规则，试验状态与作者场景独立。暂停后可切换精度、单步、开挖或关闭侧渠并重置、保存和读取试验。面板进度保存在场景旁的 dam-trial.fld。编辑器和独立程序可以读取相同格式的试验存档。

独立程序的按键如下。

| 按键 | 操作 |
|---|---|
| 空格、Enter | 播放或暂停、重置 |
| M、N | 暂停时切换精度、单步 |
| T | 暂停后切换侧渠并重置 |
| 1、2、3、4 | 全景、闸门、桥梁、俯视 |
| R、B、H、F11 | 复位视角、切换光照、开关阴影、切换全屏 |
| F5、F9 | 在程序旁保存或恢复 dam.save |

自动切换演示用 --mixed 启动，空格开始。第 240 步暂停切至高精度，桥断后第 12 步暂停切回实时，两次切换均自动继续。进度保留自动切换安排。手动切换将退出自动计划，重置时沿用当前试验的手动精度或自动计划。切换失败会暂停并保留原模式，可继续运行或存档。完整输入、误差标准和模型边界见 [溃坝规程](Docs/Flood.md)。

~~~powershell
.\bin\MAJOTOFlood.exe --mixed
.\bin\MAJOTOFlood.exe --divert --precision --view 3
.\bin\MAJOTOFlood.exe --ticks 600 --capture impact.png --1440p --save bridge.fld
.\bin\MAJOTOFlood.exe --load bridge.fld --ticks 180 --capture downstream.png --1440p
.\bin\MAJOTOFlood.exe --project .\bin\Workspace\ValleyBridge.gpk --load .\bin\Workspace\dam-trial.fld
.\bin\MAJOTOFlood.exe --report --trace samples.csv > trials.csv
~~~

命令行 --view 的编号为 0 至 3，对应窗口按键 1 至 4。--ticks 为额外提交步数，每一轮最多 1,440 步。每个报告选定 2 种地形 × 3 种求解流程，含初态共 8,646 行逐步采样。加载自定义进度时应指定相同桥梁阈值和节点图的运行包。若尚未修改和发布场景，可省略 --project 参数。

## 试一次断桥，再做对照

1. 按空格播放。第 71 个物理步滚石跨入东区，第 72 步撞击桥面。红白路障出现，中段 12 块木板落下。按空格可暂停。
2. 按 V 进入沿桥行走视角，按住 W 前进，S 后退。桥断后会在路障前停下。再按 V 返回自由相机。自由相机可穿过场景。
3. 按 F5 保存。按 L 离开，远处只显示地貌。再按 L 返回，桥仍然断开。重启程序按 F9，恢复断桥且不重复发出断裂事件。存档在程序旁的 valley.save，需有写入权限。
4. 按 T 重置并切换至 18,000 N·s 的对照桥，按空格重新播放。相同滚石冲量低于该阈值，桥保持完整。再按 T 切回 8,500 N·s。F9 需匹配存档使用的阈值。

| 操作 | 快捷键 |
|---|---|
| 播放、暂停及重置本次实验 | 空格、Enter |
| 环绕、平移、缩放 | 拖动鼠标左键、拖动右键、滚轮 |
| 自由移动及相机复位 | WASD、Q/E、R |
| 碰撞线框、阴影 | C、H |
| 切换日间、逆光、雨后 | B |
| 行走视角、离开或返回 | V、L |
| 存档、读档、全屏、关闭 | F5、F9、F11、Esc |

保留 bin/Content 与 bin/Shaders。程序需要支持 Direct3D 12 功能级别 12_0 的硬件。仅 --debug-gpu 和 GPU 自动测试需要 Windows 图形工具调试层。

## 场景编辑器

1. 打开 bin/MAJOTOEditor.exe。左边选中“西岸桥墩”，在右侧位置 X 输入 -3.75，按 Enter 提交。点击“定位”可将相机对准所选对象，点击“复位”恢复机位。拖动视口可以环绕观察。
2. 选中“悬索桥”，将冲量阈值调到 18000。数值输入时按 Esc 可取消。撤销和重做对应 Ctrl+Z、Ctrl+Y。球体三个尺寸联动以保持球形碰撞体。
3. 点击“试玩”。试运行从独立世界开始，不写入玩家存档。点击“暂停”与“继续”控制时间。“重置”退出试玩并返回作者文档。
4. 点击“保存”或按 Ctrl+S 将源场景写入 bin/Workspace/ValleyBridge.ge。下次编辑器默认加载该文件。点击“生成运行包”将当前修改输出到同目录 ValleyBridge.gpk。原始示例包仍保留。自定义 --source 路径会保存到该源文件并在其目录生成 ValleyBridge.gpk。
5. 从解压目录用下面的命令运行编辑后的关卡。可在试玩和游戏里分别观察移动后的桥墩及撞击后的完好桥面。

~~~powershell
.\bin\MAJOTOGame.exe --project .\bin\Workspace\ValleyBridge.gpk
~~~

本版提供固定示例的层级选择、材质编辑、数值变换、刚体属性、节点图、开发助手与试玩。桥墩可独立移动，尚未参与结构承重。任意场景对象的增删和三轴拖拽尚未开放。编辑器需可写目录，建议至少 1280 × 800 的桌面空间。

### 体验开发助手

1. 编辑模式下进入“AI 开发助手”，点击左下角“离线演练 / 换桥”。演练用固定建议测试权限，完全不联网。
2. 光照已独立切换到雨后。核对桥梁、材质、断裂阈值和 C++ 声明，确认整组后返回场景。试玩时金属桥面和交叉支撑仍然完整。
3. 重置试玩后按 Ctrl+Z 撤销换桥和 C++ 声明，第二次撤销恢复原光照。也可以在确认后保存、发布，再用上面的命令启动独立游戏。
4. 默认不连接任何模型。项目白名单、单次授权、两种协议、四条任务路由、C++ 导出和使用边界见 [开发助手指南](Docs/Assistant.md)。

### 编辑节点图

1. 点击左侧“可视化节点”。从“桥体断裂”开始，默认图依次读取实际冲量至 V0、判断数值、封路、检查玩家在场、触发一次警报。下方显示执行顺序、变量和输出。
2. 点“预演事件”用 14,355 N·s 的输入验证走线。这次预演不改变世界、不播放声音。“实际试玩”使用物理接触触发。可暂停查看路径。点击“重置”后恢复编辑。
3. 单击绿色或橙色输出端口，再单击目标蓝色输入端口。右击输出端口断开连接。橙色为条件不满足时的分支。拖动卡片改变布局。左侧可添加节点，右侧可删除节点、调整变量与阈值、配置事件策略。修改支持撤销和重做。
4. 试将“读取冲量”直接接到“触发警报”。撞击后会报警且不生成路障。缺失桥面仍会阻止沿桥行走。编辑器中的“保存”写入源场景。返回主视口后点“生成运行包”，即可在独立游戏中运行自定义节点逻辑。

交互窗口收到本地警报时播放一次 0.55 秒的合成警示音。预演、隐藏截图、读档、离线以及远处更新不会播放声音。离线默认关闭，--offline-ticks 为明确开启离线推进的复现实验入口。

### 材质、角色和渲染任务

选中桥梁或滚石，点击上方“材质预览”。粗糙度范围为 0.08 至 1，金属度范围为 0 至 1。修改影响共享该材质的对象。材质球旁红色指向 +X，蓝色指向 +Z。点击“GPU 计时”可查看上一已完成帧的任务耗时和显存数据。点击“日间”可切换环境。

独立游戏按 V 切到第三人称过桥，W/S 前进或后退。C 显示胶囊和场景碰撞体。角色有 15 个关节，使用四元数插值、加权线性蒙皮和双连杆腿部解算。仅限桥面路线，当前断桥时把角色约束在附近可通行的一侧。非通用地形角色控制器。

~~~powershell
.\bin\MAJOTOGame.exe --1440p --light day --capture day.png
.\bin\MAJOTOGame.exe --1440p --light backlight --capture sun.png
.\bin\MAJOTOGame.exe --1440p --light wet --capture wet.png
.\bin\MAJOTOGame.exe --material 12 --capture cedar.png
.\bin\MAJOTOGame.exe --walk 6.32 --save pose.save --capture pose.png
.\bin\MAJOTOGame.exe --character --load pose.save --capture restored.png
.\bin\MAJOTOGame.exe --1440p --light wet --profile wet.csv
~~~

--profile 串行预热 30 帧后测量 120 帧，每个任务输出 GPU 时间戳差和资源用量。--profile 和 --capture 分开运行。采样无垂直同步且主动等待每帧完成，不能代替互动帧率、显示延迟或最终 60 FPS 验收。--size 1280x720 可指定捕获尺寸。--exposure 控制曝光倍数，--no-aa、--no-water 和 --no-shadows 可做对照。

## 物理实验室

打开 bin/MAJOTOLab.exe，或在编辑器左栏选择“物理实验室”。每轮 240 个提交步，对应 2 秒模拟时间。面向固定实验的独立场景使用内置数据，编辑器中的源场景修改不会改变基准。左侧为自由落体与单摆，中间为冲量断裂试件，右侧为布料，前方为一维浅水池。各试件分开缩放展示，读数以米制求解状态为准。

在编辑器内点击“运行”“暂停”“单步”“切至高精度”和“切至实时”。运行中不能切换。独立程序中按空格运行或暂停，暂停时按 M 切换精度，按 N 单步，Enter 重置，R 恢复相机。两种模式均从同一初态开始，使用 1/120 s 或 1/480 s 的子步长，浅水池分别为 32 格或 64 格。实时与高精度的转换目前仅用于实验室。

~~~powershell
.\bin\MAJOTOLab.exe --precision
.\bin\MAJOTOLab.exe --report
.\bin\MAJOTOLab.exe --capture sample.png --precision --ticks 61
~~~

报告的耗时包含数值模拟与测量，排除窗口和图形渲染。误差标准和局限见 [物理实验规程](Docs/PhysicsLab.md)。实验室的网格与动态几何上传仍以正确性验证为目标。没有将实验室的水体耦合至河谷，也没有进行开放世界性能验收。

## 复现记录

在解压后的目录运行。截图使用隐藏的真实交换链，固定步数控制物理时间。120 步为一秒。--offline-ticks 显式允许指定步数的离线推进，无后台服务。

~~~powershell
.\bin\MAJOTOGame.exe --check
.\bin\MAJOTOGame.exe --capture before.png --ticks 71 --save before.save
.\bin\MAJOTOGame.exe --capture impact.png --load before.save --ticks 53 --save after.save
.\bin\MAJOTOGame.exe --capture restore.png --load after.save
.\bin\MAJOTOGame.exe --capture offline.png --offline-ticks 124
.\bin\MAJOTOGame.exe --capture control.png --strong --ticks 124
.\bin\MAJOTOGame.exe --capture bounds.png --collision --1440p
~~~

--adapter 可指定显卡名称子串。--no-shadows 禁用阴影，--yaw 设置相机弧度。默认捕获为 1600 × 900。--check 只检查核心库、着色器容器和场景包。各命令失败返回非零退出码。

## 从源码构建

需要 Windows x64、Visual Studio 2026 的 MSVC C++ 工具、Windows SDK 含 x64 DXC、CMake 4.2 或更高版本。已用 CMake 4.5.2、Windows SDK 10.0.26100.0 验证。无第三方游戏引擎或物理库。进入含 CMakePresets.json 的源码根目录。

~~~powershell
.\Tools\Verify.ps1 -Configuration all
~~~

该脚本验证 Debug、RelWithDebInfo、Release 三种配置，并将 Release 安装到 out/MAJOTO。也可以只执行下面的步骤。

~~~powershell
cmake --preset win64
cmake --build --preset release --parallel 8
ctest --preset release
cmake --install out/build/win64 --config Release
.\out\MAJOTO\bin\MAJOTOGame.exe
~~~

没有显卡的构建机可以使用 ctest --preset release -LE GPU 运行纯 CPU 子集。程序、测试和导入器在 out/build/win64/bin/Release 下。自定义场景可先编辑 Content/ValleyBridge.ge 的副本，再用以下命令预览和打包。

~~~powershell
.\out\build\win64\bin\Release\MAJOTOEditor.exe --source Content\ValleyBridge.ge
.\out\build\win64\bin\Release\MAJOTOCook.exe Content\ValleyBridge.ge custom.gpk
~~~

## 实现边界

山谷断桥沿用简化的滚石冲量和着色器水面。溃坝试验另用二维浅水网格、冲刷沉积和碎块水平反作用。河床与碎块发生接触，但碎块之间暂未互撞。两个下游分区共享边界通量，仍全部驻留内存。尚未实现任意形状刚体互撞、绳索受力与多层破碎浪。节点执行命令由 C++ 限定。大型世界、实际模型联调与最终帧率验收待完成。

几何和渲染在 Engine/Renderer，硬件接口在 Engine/RHI 与 Engine/Backends/D3D12。场景、资源、刚体和持久化在 Engine/Scene、Engine/Assets、Engine/Physics、Engine/World。启动和输入在 Apps，测试在 Tests。参见 [模块约定](Docs/Contracts.md)。
