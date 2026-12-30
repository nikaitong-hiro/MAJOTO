# 地球坐标与太阳系目录

## 1∶1 地球

`ge::world::space` 使用 WGS84 椭球，长半轴 6,378,137 米，扁率倒数 298.257223563。大地纬度、经度用双精度度数，椭球高用米。高度沿椭球法线量取。海拔地形或平均海平面应由上层地形和高程数据接入。 [NGA WGS84 参数](https://earth-info.nga.mil/?action=wgs84&dir=wgs84) · [ESA 大地坐标与 ECEF](https://gssc.esa.int/navipedia/index.php?title=Ellipsoidal_and_Cartesian_Coordinates_Conversion)

ECEF 的 +X 指向赤道本初子午线，+Y 指向东经 90° 赤道，+Z 指向北极。纬度接受闭区间 [−90°, 90°]，有限经度按 360° 周期归一，逆转换返回 [−180°, 180°)。正位于极轴上的点将经度定为零。支持椭球以下至 −1,000,000 米，并拒绝更深处的逆转换。 [ESA ECEF 坐标轴定义](https://gssc.esa.int/navipedia/index.php?title=Ellipsoidal_and_Cartesian_Coordinates_Conversion)

`SurfaceFrame` 给每个地理锚点建立东、上、南右手坐标，分别对应 MAJOTO 的 +X、+Y、+Z。极点局部基由输入子午线确定。`world_position` 把地理锚和局部偏移分别写入 `WorldPosition`。`Catalog::surface_position` 对锚点和局部偏移分别旋转和分区累加。用 `relative_to(camera)` 后再提交渲染数据，可避免先合成天文绝对浮点坐标时丢失毫米位移。 [ESA ECEF 与局部切平面](https://gssc.esa.int/navipedia/index.php/Transformations_between_ECEF_and_ENU_coordinates)

## 太阳系与时间

`solar_system()` 创建太阳、八大行星和月球。`Catalog::add` 接受包含父天体 ID、展示半径、圆轨道半径和周期、自转周期、相位及倾角的记录。先加唯一根天体，然后添加引用已有父级的子天体。名称按大小写精确匹配并要求唯一。天体中心可按模拟秒随机访问，无需逐步累计。参考半径来自天体物理参数表，地球用 WGS84 赤道长半轴。 [NASA JPL 行星物理参数](https://ssd.jpl.nasa.gov/planets/phys_par.html) · [NASA JPL 行星轨道要素](https://ssd.jpl.nasa.gov/planets/approx_pos.html) · [NASA JPL 月球参考半径](https://ssd.jpl.nasa.gov/sats/phys_par/) · [NASA 月球轨道周期与自转](https://science.nasa.gov/moon/facts/)

全局惯性坐标以太阳为根，+Z 为基准轨道北，天体体固定坐标先绕自身 +Z 自转，再以 +X 为固定轴施加自转轴倾角。模拟零秒使用游戏定义的相位和方向，周期为负号时为逆行，周期为零时体固定方向保持初始值。地球自转周期为 86,164.0905 模拟秒。使用周期余数计算相位，负时间和长期时间查询遵循同一规则。 [NASA 参考系统与恒星日](https://science.nasa.gov/learn/basics-of-space-flight/chapter2-1/)

轨道是以参考半长轴为半径的匀速圆，轨道面倾斜绕 +X，父子轨道都在这一共同惯性基准中描述。圆轨道约化和游戏相位适合探索，对实际历元的天体位置不设精度保证。仅忽略偏心率 `e` 带来的径向差就可达 `e×a`，其中 `a` 为半长轴。地形高程、卫星影像、精密星历和多体引力属于各自独立的数据或求解层。 [NASA JPL 轨道要素和适用范围](https://ssd.jpl.nasa.gov/planets/approx_pos.html)

## 回归容差

`celestial` 用例包括两极、日期变更线、−1,000 公里至 1 万亿米椭球高、常规与逆行自转，以及从地球到海王星子天体的相机交接。WGS84 正逆转换的 ECEF 距离容差在近地为 50 纳米，在 1 万亿米高度为 1 毫米。把相机和物体放在同一目标附近时，将 1 毫米相对偏移的分区坐标误差限制在 10⁻¹² 米。绝对轨道中心的双精度误差取决于计算尺度，这一相对精度条件用于目标近旁的局部坐标。
