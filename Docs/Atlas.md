# MAJOTO Atlas · P9b 行星坐标与地理数据预览

从运行包启动 bin/MAJOTOAtlas.exe。默认显示亚洲上空。鼠标拖动或 WASD 改变中心，滚轮或 Z / X 调整高度。坐标以米为内部单位，界面以公里显示高度，按 H 可隐藏界面。

| 按键 | 功能 |
|---|---|
| 0、1、2、3、4 | 太阳、水星、金星、地球、火星 |
| 5、6、7、8、9 | 木星、土星、天王星、海王星、月球 |
| B、Tab、Shift + Tab、F | 北京、下一聚落、上一聚落、切到地球上距当前经纬度最近的聚落 |
| V、G、C、L | 道路与聚落、经纬网、程序化云层、由天体目录计算的日照 |
| 空格、R、F11、Esc | 随时间转动或暂停、复位、全屏、退出 |

按空格后每秒推进 900 模拟秒，观测经度按天体自转周期跟进。L 在观察补光与模拟太阳方向之间切换。圆轨道相位为游戏设定。列表内可直接切换观测对象，当前没有载具飞行、着陆或无缝地面漫游。

## 真实数据覆盖到哪里

1. 地球采用 WGS84 椭球，赤道长半轴 6,378,137 米。每个地理锚点可创建本地物理坐标系。自转、父天体、轨道距离与分区精度见 [天体坐标](Celestial.md)。请通过 `Catalog::surface` 为指定天体建立坐标系。地球使用椭球，其余内置天体使用各自的参考球面。接口拒绝形状不匹配的局部坐标系。天体可通过 C++ 目录扩展，当前图形程序为 10 个内置对象提供外观与快捷键。
2. 陆地与海底高度来自 [NOAA ETOPO5 的数值资料](https://www.ngdc.noaa.gov/mgg/global/relief/ETOPO5/TOPO/ETOPO5/ETOPO5.txt)。5 角分网格，跨经度循环，4,320 × 2,160 个有符号 16 位高程。首行北极、首列东经零度，缺失南极采样按随附说明补 2,810 米。[NOAA 数据目录](https://www.ngdc.noaa.gov/mgg/global/relief/ETOPO5/TOPO/ETOPO5/) 提供原始 DOS 小端文件。该历史资料的部分区域源分辨率可粗至 1 度，地形细节远低于街景需求。水平尺寸 1∶1。垂直方向把海面参考高度近似作椭球高，未作大地水准面修正。
3. 陆海分类由 [Natural Earth 1∶5,000 万陆地](https://www.naturalearthdata.com/downloads/50m-physical-vectors/50m-land/) 与 [湖泊](https://www.naturalearthdata.com/downloads/50m-physical-vectors/50m-lakes/) 多边形相交计算。每个高程节点配一位标志，共 3,063,975 个陆地点。低于海平面的陆地保留其负高程。水面显示在零高，海底高程用于水色。粗网格导致部分滨水城市和道路顶点落在水面上。请勿将概化地图用于导航。
4. 道路与聚落按 [Natural Earth 数据说明](EarthData.md) 加载。地球观测高度不超过 1,400 公里时可显示区域图层。按折线包围范围剔除远处道路，再将长路段沿地理表面细分至约 4 公里，渲染为地图线条。屏内聚落点有中文标注，拥挤时按数据顺序避让。裸地名按数据排序取首个匹配项，同名聚落可通过 `--site` 加从 0 起的行号选中。城市是索引点，没有街区网格。路网是显示层，未生成碰撞或寻路拓扑。
5. GPU 用按半径归一化的视线与参考椭球相交，近地时用三次迭代修正高程。地面色彩、日照下的水面、夜间灯光、云和星空均为程序绘制。城市点用于灯光分布。其他天体目前使用程序材质。观测高度最低 40 公里，地表物理和近景流送需后续接入。

## 复现与后续工作

~~~powershell
.\bin\MAJOTOAtlas.exe --list
.\bin\MAJOTOAtlas.exe --city Beijing --altitude-km 315
.\bin\MAJOTOAtlas.exe --body Earth --latitude 28 --longitude 100 --altitude-km 14200 --sunlight --time 39000
.\bin\MAJOTOAtlas.exe --body Saturn --capture saturn.png --1440p
~~~

运行包中四份地理数据可以完全离线使用。源码包含已生成数据。需要复建时，在源码根目录运行 `python Tools/Relief.py` 获取并核对 NOAA 与 Natural Earth 的标高和海岸资料，矢量处理流程见 EarthData.md。脚本固定原始资料摘要，来源更新后须重新验证。Made with Natural Earth，详见 [公有领域条款](https://www.naturalearthdata.com/about/terms-of-use/)。

下一步将分层管理地表瓦片，以相机附近的局部坐标运行原河谷物理、交通和世界事件。在轨道与地表之间保持位置和状态连续。远处与离线采用独立的时间预算。首次综合验收仍需完整的本机 1440p 帧时间、内存、流送、恢复和存档验证。
