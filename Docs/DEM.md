# 优胜美地谷裸地高程

## 来源与坐标基准

Source: U.S. Geological Survey, 3D Elevation Program, 1/3 arc-second seamless DEM, tile n38w120, publication 2025-05-15. 2026-12-28 UTC 通过 HTTP 字节范围读取所需子区，原始 COG 文件未整幅下载。USGS 3DEP 数据为美国公有领域。 [USGS 3DEP 数据目录](https://data.usgs.gov/datacatalog/data/USGS%3A3a81321b-c153-416f-98b7-cc8e5f0e17c3) · [USGS 授权与署名](https://www.usgs.gov/information-policies-and-instructions/copyrights-and-credits) · [源 COG](https://prd-tnm.s3.amazonaws.com/StagedProducts/Elevation/13/TIFF/current/n38w120/USGS_13_n38w120.tif) · [瓦片元数据 XML](https://prd-tnm.s3.amazonaws.com/StagedProducts/Elevation/13/TIFF/current/n38w120/USGS_13_n38w120.xml)

源栅格的横向坐标为 NAD83（EPSG:4269），高程为 NAVD88 正高，单位米。保留源像元中心、步长和米值，仅将行序翻转为从南往北，将米量化到最近的 0.1 米。没有重采样、截平、填洞或边界混合。0.1 米是存储量化步长，测量精度仍由源 DEM 决定。引擎若需要 WGS84 椭球高，需另外应用合适的基准和大地水准面转换。 [USGS 坐标系和基准说明](https://www.usgs.gov/faqs/what-projection-horizontal-datum-vertical-datum-and-resolution-a-usgs-digital-elevation-model)

## 文件接口

- 南 37.602453703615°，北 37.839490740907°，西 −119.737175926480°，东 −119.452731481730°。边界是首末样本中心，约覆盖 25.1 × 26.3 公里。
- 源步长经度 9.25925926922017e−05 度，纬度 9.25925926921964e−05 度，均约 1/3 角秒。中心附近约 8.16 × 10.28 米。
- Yosemite.mjt 的 64 字节文件头为小端 Python struct 格式 &lt;4sIII4dIIII，依次存 MJT1、24、20、128、南、西、经度步长、纬度步长、96、0、0、0。每块有一个 uint32 CRC32，紧接 129 × 129 个小端有符号 int16 分米样本。瓦片和瓦片内样本均由南向北逐行向东。相邻边复用相同的量化样本。
- Yosemite.low 无文件头，每 8 个原始采样间隔抽取一个同样的有符号分米值，含四边，尺寸 385 × 321，行列方向同上。
- 原建议中心的裁切覆盖 Mount Hoffmann，实测峰值 3305.579 米，超出 int16 分米的 3276.7 米上限。中心向南调整约 0.024°，保留谷地及范围大小，范围内实测 789.9–3086.8 米。两文件都无空值。

## 地名抽样

坐标为纬度、经度，读数为在裸地 DEM 上双线性采样的 NAVD88 米值。地区地名和高度可参照 NPS。 [NPS 地形统计](https://www.nps.gov/yose/learn/nature/natural-resource-statistics.htm)

| 位置 | 纬度 | 经度 | 高程（米） |
| --- | ---: | ---: | ---: |
| El Capitan 山顶附近 | 37.7339000 | −119.6377000 | 2306.3 |
| Half Dome 山顶附近 | 37.7459000 | −119.5332000 | 2691.4 |
| Glacier Point | 37.7281500 | −119.5732000 | 2194.8 |
| Tunnel View | 37.7156500 | −119.6766500 | 1327.5 |
| Yosemite Village | 37.7485000 | −119.5880000 | 1217.6 |
| Cook's Meadow | 37.7454600 | −119.5914000 | 1207.8 |

## 谷底行走检查点

以下供游戏地表测试。路径沿 NPS Yosemite NP Trails 图层的 OBJECTID 910、896、1017、1016、903。折线长度 2,086.6 米，源折点样本 1207.0–1217.2 米，起终高差约 1.8 米。按下表连线约 1,909.5 米，是游戏用途的简化检查点。裸地栅格无法确认木栈道、桥面高度、临时封闭和当前通行情况。 [NPS Yosemite NP Trails 图层](https://services.arcgis.com/0ZRg6WRC7mxSLyKX/arcgis/rest/services/Yosemite_NP/FeatureServer/5) · [NPS Cook's Meadow 线路](https://www.nps.gov/yose/planyourvisit/cooksmeadowtrail.htm)

| 源线路累计米 | 纬度 | 经度 | 高程（米） |
| ---: | ---: | ---: | ---: |
| 0 | 37.7407481 | −119.6007934 | 1208.4 |
| 175 | 37.7415376 | −119.5992841 | 1208.5 |
| 350 | 37.7423824 | −119.5977870 | 1208.4 |
| 525 | 37.7436476 | −119.5970733 | 1208.7 |
| 700 | 37.7451714 | −119.5970750 | 1212.5 |
| 875 | 37.7457251 | −119.5958244 | 1209.6 |
| 1050 | 37.7454868 | −119.5940248 | 1208.7 |
| 1225 | 37.7463400 | −119.5923662 | 1209.4 |
| 1400 | 37.7470867 | −119.5907312 | 1211.2 |
| 1575 | 37.7477396 | −119.5890343 | 1213.7 |
| 1750 | 37.7479878 | −119.5870976 | 1217.0 |
| 1925 | 37.7472474 | −119.5857858 | 1214.4 |
| 2086.6 | 37.7458840 | −119.5852563 | 1210.2 |

## 重建和检验

在 F:/GameEngine 根目录使用 Python 3.13。解析依赖隔离到 out/sol-dem/pylib。首次读取 COG 需要联网，后续可从本机原始高程子区缓存离线重建。构建器核对 S3 ETag、原生裁切样本哈希以及范围，独立验证器只用标准库。

    python -m pip --disable-pip-version-check install --only-binary=:all: --no-cache-dir --target out/sol-dem/pylib rasterio==1.5.2 numpy==2.5.5
    python Tools/Terrain/build_yosemite.py
    python Tools/Terrain/verify_yosemite.py
    python Tools/Terrain/build_yosemite.py --offline --output out/sol-dem/rebuilt
    python Tools/Terrain/verify_yosemite.py --input out/sol-dem/rebuilt

正式文件和离线重建均通过 480 个瓦片的 CRC、所有共享边、全部 385 × 321 个粗网格样本以及文件哈希校验。

| 对象 | 字节数 | SHA-256 |
| --- | ---: | --- |
| Yosemite.mjt | 15,977,344 | cf1c456d3a4a41f9e0f510254f9bac0f0fb2cac4fe454519e89363fc4430a5f3 |
| Yosemite.low | 247,170 | cb076c25c74b5355cae3723d712c418509d4d4e8930554e0183eea9f9bec3d63 |
| 裁切原始 float32，南向北 | 31,479,812 | a1e2d8eb38555965543d7a42bea86c5f56886ad25d1ecf9f9765929f52d81862 |
