# MAJOTO 0.8.33　为项目选择物理模块

## 查看构建与运行结果

同一份 `Engine/Physics/Modules.def` 为 CMake 和 C++20 提供稳定标识、模块修订号、必需项、可选项、已有计算档位、状态结构版本、验证入口和编译源。L0 停用不参与计算，表内的 1、2、3 分别代表近似、实时和精细路径。它们用于登记已接入的路径，未提供统一的动态调档或精度担保。状态版本 0 表示此接口无独立持久状态。flight 使用 FW8。weather 与 flight、electric 共用 FlightSystems.cpp，只有实际编入 weather 才包含扫描代码。

独立库在构建目录写 `<目标名>.modules`，完整引擎生成 `EngineFlight.modules`。游戏构建目录另有 `WitchIsland.modules`。逐项检查 requested 主动选择、automatic 自动加入、excluded 硬排除和 compiled 最终编入。运行时通过 `ge::modules::resolve` 返回第五项 enabled。via 列出所有必需路径，包括多个使用者共享的模块。host_fixed 是当前完整引擎独立列出的固定世界目标，不计入 4、5、7 个飞行模块。静态库的编译范围与链接器最后保留的函数数量不同。

| 飞行预设 | 主动选择 | 编入的飞行功能 |
| --- | --- | --- |
| radar | weather | weather、flight、electric、rf |
| drill | weather、ac | 基础雷达加交流断电演练 |
| full | weather、ac、thermal、sound | 演练加线路温升和发动机声效 |
| custom | MAJOTO_FLIGHT_EXTRAS | 由开发者提供根项，宿主始终需要 flight |

用新的构建目录或明确指定缓存选项。只切换预设不会清掉开发者的自定义选择或禁止项。恢复被禁止的项目需显式清空该项。
 
```powershell
cmake -S . -B out/radar -DMAJOTO_FLIGHT_PRESET=radar
cmake --build out/radar --config Release
Get-Content out/radar/EngineFlight.modules
cmake -S . -B out/drill -DMAJOTO_FLIGHT_PRESET=drill -DMAJOTO_PHYSICS_EXCLUDE=ac
```

末行用于验证冲突，应报 ac-outage → ac。禁止 rf 时雷达报告 weather → rf。只撤掉主动选择会重新计算依赖，保留 sound 仍会引入 flight。若要阻止任何引用，使用 MAJOTO_PHYSICS_EXCLUDE。完整宿主试图禁用固定的世界模块时会拒绝配置。

### 逐级设置

```cpp
#include "Physics/Modules.hpp"
using namespace ge::modules;
Settings s;
s.set(Level::scene, "thermal", Choice::off);
s.set(Level::region, "ac", Choice::off);
s.set(Level::object, "ac", Choice::on);
s.set(Level::device, "thermal", Choice::on);
auto pack = package();
auto radar = resolve(pack, s, {"flight"});
auto report = radar.report(pack);
s.set(Level::device, "thermal", Choice::inherit);
auto next = resolve(pack, s, {"flight"});
```

示例使用 full。项目、场景、区域、对象、设备依次合并，单项 inherit 撤销本级设置。off 取消本级的请求，被别的模块依赖时通过 via 说明保留原因。显式排除和没有编入的功能均不能由局部配置强行恢复。有效配置变化时再解析，渲染与模拟按已解析的开关运行。配置只控制计算可用性，断电、停射、静音仍由各设备自己的状态控制。

## 只编译所需的求解器

在引擎源码根目录运行下列 PowerShell 命令。需要 CMake 4.2 和 C++20。此入口在创建编辑器、渲染器、D3D12 和场景演示之前返回。每个组合用自己的构建目录。单独的库只包含选中的实现、依赖和必要的公共数学或场景代码。

```powershell
cmake -S . -B out/my-flight -DMAJOTO_PHYSICS_ONLY=ON "-DMAJOTO_PHYSICS_MODULES=flight" "-DMAJOTO_PHYSICS_EXCLUDE=electric;ac;rf;thermal;weather;sound"
cmake --build out/my-flight --config Release
ctest --test-dir out/my-flight -C Release --output-on-failure
```

项目也可以直接包含 CMake 文件。在使用方自己的 CMakeLists.txt 中配置，不需要把引擎作为子目录加入。

```cmake
include("${MAJOTO_ROOT}/cmake/PhysicsModules.cmake")
majoto_add_physics(DrivingPhysics MODULES rigid shallow thermal EXCLUDE flight)
target_link_libraries(MyGame PRIVATE DrivingPhysics)
get_target_property(chosen DrivingPhysics MAJOTO_MODULES)
message(STATUS "Selected physics = ${chosen}")
```

同一个最终程序链接一套选项。不同可执行程序可选不同组合。使用方能以 `#if MAJOTO_HAS_THERMAL` 等宏裁掉调用。模块名大写即宏的后缀。未知名字、空选择或排除必需依赖都会报错。静态库没有按帧自动遍历的注册表。游戏决定哪些实体需要模拟及何时更新。传入空列表不会自动打开全部模块。

|选择名|提供的计算|额外依赖|
|---|---|---|
|rigid|弹道、接触与桥板破坏示例|场景快照、基础数学|
|lab|实时与精细实验、布料和水槽对照|rigid|
|shallow|浅水及沉积物输运|无|
|nuclear|虚构衰变链、探测与游戏能量平衡|无|
|fission|单次裂变的虚构游戏事件与参考能量|无|
|fusion|恒星氢聚变的虚构游戏事件与参考能量|无|
|transport|独立运动标记和挡板、接收面求交|无|
|ac|单相或平衡三相 RLC 相量、线损与功率|无|
|rf|射频载波、双程延时和复包络|无|
|space|地球椭球、参考系和天体轨道|基础数学|
|flight|五机型气动、飞行控制和动力|基础数学|
|electric|最多四路并联电源的稳态直流负载|无|
|thermal|单个集中热容的温度与热量收支|无|
|weather|机载气象雷达与预警|flight、electric、rf|
|sound|逐台发动机声源与双声道混合|flight|

只选 electric 可给车辆、灯具或任意设备供电。加入 flight 时额外提供发电机适配。单独使用 thermal 只需热源、环境与材料热容。sound 提供 PCM 数据，输出设备由宿主选择。

## 完整引擎和《魔女岛》

完整编辑器、世界演示和游戏有固定的世界依赖。此时用 `MAJOTO_FLIGHT_EXTRAS` 控制六个可选飞行系统，custom 新建缓存默认 `weather;ac;thermal;sound`。三叉戟航电演示用默认组合。只保留声效可选 `sound`。清空后保留飞行、翼面、座舱和现有世界演示。在游戏源码目录运行以下命令。

```powershell
cmake -S . -B out/no-avionics "-DMAJOTO_FLIGHT_EXTRAS="
cmake --build out/no-avionics --config Release --target WitchIsland
```

修改编译选择需要重新配置并构建。游戏可对已编入功能做五级覆盖。可视化项目配置面板仍待接入。

## 交流供电、直流控制与射频收发

启用 weather 将引入飞行、直流和射频。ac 可独立使用。加入 ac 后，直流负责控制，交流供电掉线会使屏幕停机。保留供电而关闭发射时，交流负荷下降，扫描框仍可显示，回波和预警清空。只选直流时使用已有的简化电源接口。

- `ac::solve` 用有效值和复阻抗处理稳态单相、平衡星形三相串联 RLC。返回相电压、线电压、相电流、有功、无功、视在功率、负载功率因数及线损。电容量为 0 表示跳过电容元件。调节器、导线、负载和保护阈值采用游戏设定。115 V 相电压、400 Hz 属于通用示例。三相线电压由相电压乘 √3 得出。参考 [FAA 航空电源示例](https://www.faa.gov/air_traffic/flight_info/aeronav/iac/media/IAC8/IAC-8-20JUL2026-complete.pdf#page=78) 和 [OpenStax 交流电路](https://openstax.org/books/university-physics-volume-2/pages/15-key-terms)。
- `radio::propagate` 在天线端处理射频。发射机把交变信号送入天线，辐射后以电磁波传播。载波选 9.4 GHz，波长约 31.9 mm。传播延时决定相位，I 和 Q 是最强单元的同相、正交分量，显示幅度取二者平方和的平方根。用复包络避免逐周期积分。屏幕相位只对应单个理想反射单元，强度仍由简化雨场决定。参考 [NWS 发射机定义](https://forecast.weather.gov/glossary.php?word=TRANSMITTER) 与 [Garmin 的 X 波段机载天气设备示例](https://www8.garmin.com/aviation/brochures/Helicopter%20Solutions%20Brochure_0224.pdf#page=11)。本例无三叉戟具体设备型号、电路或射频参数的原厂依据。
- 另见 [六项核物理实验](Nuclear.md)，其中三项新游戏过程与核衰变库存、能量收支解耦。

## 物理量与验证边界

- `electric::solve` 接收伏特、欧姆、安培和负载电导 S。带限流与反灌保护的支路按节点电流平衡求解。控制支路按 28 V 等效直流源近似，阻值、限流、22 V 工作门槛和负载为游戏参数。线损为支路电流平方乘电阻之和。没有电池、母联网络或电磁场网格。
- `thermal::advance` 使用 K、J/K、W、W/K 和秒，按常值边界解析积分，返回储热及与环境交换的热量。座舱分别显示线路和设备瞬时温度，曲线页另外显示合计线损的稳态温升，散热系数按空速近似。它不写入发动机热保护，不代表实测绕组温度。
- `avionics::scan` 在局部东、上、南米制坐标采样，可传入自定义降雨体。65 个方位、36 个距离门、左右各 60°。用双程传播时间、雨区衰减和俯仰高度窗估算回波。显示每次读取整个扇面，扫线为时间指示。天气训练沿用原工程 Squall.h 的三个移动雨区。35 秒预警按相对运动预测，独立于显示增益与俯仰。没有模拟相干波形、真实气象台数据、地杂波、军用搜索或火控。
- `audio::listen` 读取各台发动机的转速比例、加力、风车状态及横向位置。混音器输出 48 kHz 双声道 16 位，机内用低通和较窄声像。合成音色按五型区分。它不是声场传播求解器。
- `Physics.Selection` 验证选择后的可链接性。全功能版 `Physics.FlightSystems` 检验电路、热平衡、120 与 480 Hz、方向和距离、衰减、失电及声音。集成项目另测录音可用性和 Windows 音频输出。

## 0.9.0　热状态和验证

每 1/120 秒对两个常系数热平衡方程分别推进一次。各自按功率、环境温度、热容和散热系数求解析解。线路从外界温度开始，热容 44 J/K，散热系数 1.6 + 0.008 × 真空速（m/s）W/K。设备从 293.15 K 开始，热容 180 J/K，散热系数 4.5 W/K。发射或停发射期间，设备内热源取供给它的有功功率的 72%。详细模式只取交流负载，简化模式取直流负载。无供电或关闭时设备热源归零，线路仍可有其他用电损耗。所有参数是游戏估计。没有模拟内部结构、材料温度场或真实设备失效阈值。

- 输入使用非负有限功率、空速及时间，热状态使用 0～2000 K 范围内的正数，双零表示尚未初始化。负时间、无效边界、任一温度越界均不提交。零秒不变。关闭温度模块的预设无需链接热学实现。
- BodyLoadsTest 检查两个输入方向、力臂偏航、对称抵消、二阶自由转动、20 秒单步与 2400 小步温度（差值小于 1e-9 K）、储热加散热与输入能量（差值小于 1e-9 J），再断开设备，独立验证余热。
- FlightCouplingTest 检查五机左右机翼镜像、分离面积趋势，每个发动机依次关断与恢复。每步比较音频快照与对应发动机并合成 400 帧 PCM。使用程序合成音色，不读个人音库。只验证模拟与混音输入同步，未测扬声器延迟。
- 《魔女岛》WI.50 的 --page 7 --aircraft 1 --wx-cycle 启动预置航段。FS2 保存两路温度和设备归属，旧 FS1 在首个模拟步按环境初始化。切换视角或暂停不重置温度。

## 后续模块的接入约定

为每门学科提供独立实现和小型输入输出类型，注明量纲、坐标系、有效范围及步长。用适配器传递实际的场量或能量，例如发电机线损 W 进入热学。不要让纯求解器依赖渲染、设备或某个游戏存档。注册编译源和依赖，加入单选、组合、关闭和误差测试。对需要长期演化的模块再分配世界单元、近远精度、存档版本及离线推进规则。三维流体、材料力学、光学传播、完整电磁场及通用多体动力学仍待开发。
