# 履带接地与能量收支

MAJOTO 0.9.4 新增可选模块 `trackenergy`。输入是左右履带的有符号驱动力、转动惯量折算出的等效质量、各接地块的载荷与材质，以及环境对车体和履带的作用力。模块提供读数，不替车辆选挡，也不反推发动机额定功率。求解器的单位为米、秒、千克、牛顿、焦耳。

## 独立构建

```powershell
cmake -S . -B out/tracks -DMAJOTO_PHYSICS_ONLY=ON -DMAJOTO_PHYSICS_MODULES=trackenergy -DBUILD_TESTING=ON
cmake --build out/tracks --config Release
ctest --test-dir out/tracks -C Release --output-on-failure
```

完整构建默认启用。可用 `-DMAJOTO_TRACK_ENERGY=OFF` 关闭统计，普通履带接地和独立制动仍可使用。消费方通过 `MAJOTO_HAS_TRACKENERGY` 判断是否已编入。运行时沿用项目、场景、区域、对象和设备的配置层级。模块不依赖飞行、D3D12 或游戏数据。精度等级 2，状态仅为当前显示窗口和本次累计量，不写入世界存档。

## 接入

```cpp
// 各力均使用与履带求解器相同的有符号约定。meter 由当前车辆持有。
const auto drive = command.motor;
for(int i=0;i<2;++i) command.motor[i]+=wind[i];
ge::physics::TrackWork work;
auto out = Contact::advance(spec,patches,motion,command,external,dt,&work);
meter.record(ge::physics::TrackEnergy::measure(work,drive,wind),dt);
```

`TrackContact<N>` 有 2N 个接地块。前 N 个在左侧，后 N 个在右侧。独立制动与公共制动在每侧叠加，制动冲量以带速降为零为上限。配置无动力的一侧不会被制动器反向驱动。`FreeTurbine` 提供可选的简化动力源，校验归一化转速、负载、额定功率、效率与时间常数，再按正向做功需求限制两侧驱动力。低速力上限与响应曲线属于游戏参数。

## 读数如何核对

每个子步先统计接地冲量，再统计驱动与外力冲量，最后分别扣除滚阻和制动。保持原有运动积分次序。接地点滑移力与步初相对速度的积分保留在 `Result::heat`。离散滑移耗散 `slipJ` 还要减去接地冲量在车体平移、偏航及两条履带上引起的二次动能项。二者不能重复累计。作用在相同步骤的驱动与带面空气力用同一段中点位移分摊做功，车体外力与外力矩也用各自的中点速度。速度转到新的车身坐标系不改变平面动能。

`residual()` 为左右驱动功与外力功之和，减去滑移、滚阻、两侧制动、强制停车造成的能量损失和本步动能变化。停车及边界钳制移除的能量需由调用方单独传入。统计范围只含车体平面平移、偏航与两侧履带，不含悬架垂向、发动机内部、热场或其他装置。

`TrackMeter::window()` 保留最近完成的 0.2 秒模拟时间的能量。除以 200 得到该时段平均千瓦值。跨窗口样本按时间比例分摊，停车时也要提交零样本。使用 `ready()` 区分等待首个完整窗口和实际静止。每台车单独记录，重置或切车清空。测试覆盖正倒车、非对称接地、单侧制动、脱地、截停、时间窗口和不同步频，比较开关统计时的运动结果。
