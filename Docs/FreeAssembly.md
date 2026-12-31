# FreeAssembly · 多部件刚体

可选的 C++20 模块让若干共用局部坐标的零件在释放后一起运动。以道具箱为例，箱体包围盒决定简化惯量，外伸把手和脚垫也参与接触采样。

## Build and test

```sh
cmake -S . -B out/assembly -DMAJOTO_PHYSICS_ONLY=ON -DMAJOTO_PHYSICS_MODULES=freeassembly
cmake --build out/assembly --config Release
ctest --test-dir out/assembly -C Release --output-on-failure
```

The full build exposes `MAJOTO_FREE_ASSEMBLY` and honours `MAJOTO_PHYSICS_EXCLUDE=freeassembly`. The standalone library does not need a graphics device. [Physics.FreeAssembly](../Tests/FreeAssemblyTest.cpp) exercises the trajectory at two time steps, rotation, support, friction, sleep and wake-up.

## Integration

1. Call `FreeAssembly::fit` once with rest-space points, the core box and positive mass. The centre of the box serves as the centre of mass. All points contribute to the sampled support function.
2. Initialise `Motion::position` at the desired world centre. The frame uses right-handed unit axes with Y up. Give `impulse` the world impulse and a world-space offset from the centre.
3. Step at a fixed rate, typically 120 Hz. Keep the accumulator separate from the display frame rate. A step must be positive and at most 1/60 s. Each report records contacts and the summed normal impulse.
4. Draw each vertex as `position + frame.rotate(vertex - body.centre)`. Keep the original material and mesh binding. Apply a fresh impulse to wake a sleeping object.

## Limits · 适用范围

接触模型以有限个支撑点近似外形。底面可设坡度，另可叠加一个水平矩形支承面。没有侧壁、连续碰撞检测或物体间碰撞。质量分布采用均匀长方体近似。调用方提供有效正交坐标系，自行保留回放状态。

Contact samples approximate the convex envelope. The solver supports a plane and an optional horizontal rectangular top surface. It omits vertical faces, continuous collision detection and body-to-body contact. The core uses uniform box inertia. The caller supplies an orthonormal frame and owns replay storage.
