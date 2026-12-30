# MAJOTO 0.8.11 · 飞行天气

## 采样与接入

`ge::physics::FlightWeather` 位于 Engine/Physics/FlightWeather.hpp。场景提供近地平均风、高层平均风、两轴阵风幅度和风层顶相对高度。距离用米，时间用秒，速度用米每秒。世界坐标的正 X 向东，负 Z 向北，正 Y 向上。输入高度相对于选定基准面，由调用方计算。

```cpp
using namespace ge::physics;
const FlightWeather layer{{4,0,1},{8,0,2},{3.8,0,1.7},170.};
FixedWing plane;
plane.reset(0,{0.,100.,0.},0.,80.);
unsigned tick=0;
auto initial=layer.sample(plane.position.y,tick);
plane.set_wind(initial.x,-initial.z);
plane.heading=plane.heading_for_track(0.);
for(int i=0;i<120;++i){
    plane.step({},1./FlightWeather::rate,0.,true);
    tick=(tick+1)%FlightWeather::cycle;
    auto next=layer.sample(plane.position.y,tick);
    plane.update_wind(next.x,-next.z);
}
```

在生成飞机时调用 set_wind 保留初始空速。模拟开始后调用 update_wind，先读出原世界速度，再减去新风矢量得到相对气流，重新计算水平空速和侧滑角。保持位置、机头姿态、垂直速度和对地速度连续。下一步由飞行模型重新计算动压、迎角、升力、阻力和转弯。地面轮速仍由轮胎接触约束，碰撞冻结后不恢复运动。相同风值直接返回以防漂移。

水平风速上限为 30 m/s。积分后水平空速上限仍为 360 m/s。两股反向极限风之间瞬时换算可能达到 420 m/s，低速逆转时侧滑角可能接近 180°。FW2 允许写回这些中间态。旧 FW1 保留原范围。存档还要另存场景风型和时钟，与飞机快照在同一步保存。暂停时停止推进时钟。跨平台浮点三角函数的逐位一致性未验证。

## 适用范围与验证

地面至层顶以三次平滑曲线混合，层外取端点。两个水平分量各叠加三条确定性谐波，每 14,400 个 120 Hz 步长重复。适用于可复现实验。未建模垂直下击暴流、三维湍流、天气雷达或空间风场。

CTest 的 Physics.FlightWeather 检查两种机型、完整周期、惯性速度误差、相位复现、逆流、超限输入、冻结和地面停稳。Core/FrameBudget.hpp 的 FrameBudget::measure 接收按发生顺序排列的毫秒样本，记录超过 1000/60 和 1000/30 毫秒的帧数与连续超过 60 Hz 预算的最长总时长。应在排序前调用。帧时间取决于调用方的计时区间，无法推断显示器的实际呈现节奏。
