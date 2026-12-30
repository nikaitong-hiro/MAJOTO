# 地球模式城市与道路数据

MAJOTO 的城市、道路层采用 WGS 84 经纬度（十进制度，先经度后纬度）。坐标保留来源的地理位置。来源为 1:10,000,000 制图数据，道路形状和城市点已经概化，适合全球或区域背景，无法用于街道导航、通行状态判定或精确还原街区。

## 来源和授权

数据采集日期为 2026-12-28（UTC）。**Made with Natural Earth.** Natural Earth 将站点发布的矢量、栅格数据放入公有领域，允许修改及再分发。此处仅下载三份向量 Shapefile 压缩包。 [Natural Earth 使用条款](https://www.naturalearthdata.com/about/terms-of-use/)

- 城市坐标与人口取自 Natural Earth 10m Populated Places Simple **5.1.2**。简表省略了多语言字段，构建脚本用同版完整版补充英文、中文名，按 NE_ID 一对一关联。城市选取兼顾区域重要性。POP_MAX 是 Natural Earth 的标签用都会区人口估计，基于 LandScan 并结合联合国对大型都会区的估计，可能与当代市辖区人口不同。 [城市数据说明](https://www.naturalearthdata.com/downloads/10m-cultural-vectors/10m-populated-places/) · [简表 ZIP](https://naturalearth.s3.amazonaws.com/10m_cultural/ne_10m_populated_places_simple.zip) · [完整版 ZIP](https://naturalearth.s3.amazonaws.com/10m_cultural/ne_10m_populated_places.zip)
- 道路取自 Natural Earth 10m Roads **5.0.0** 全球图层。入口网页保留了早期北美数据的历史说明，项目更新日志记录了后续全球扩展。本次下载文件的 continent 属性包含六大洲及单列的 North America x-fade 接合区。保留 featurecla 为 Road 的记录，并排除带有 Ferry 的 type 和 Track，包括少量归类成 Road 的渡轮记录。保留粗分类的 Road 和 Unknown，以维持缺少细分等级地区的公路覆盖。道路密度、年代和细分等级因地而异。 [道路数据说明](https://www.naturalearthdata.com/downloads/10m-cultural-vectors/roads/) · [Natural Earth 更新日志](https://github.com/nvkelso/natural-earth-vector/blob/master/CHANGELOG) · [道路 ZIP](https://naturalearth.s3.amazonaws.com/10m_cultural/ne_10m_roads.zip)

## 文件接口

| 文件 | 布局 | 当前产物 |
| --- | --- | --- |
| Content/Earth/Cities.tsv | UTF-8、无 BOM、LF 行尾、无标题。每行经度、纬度、人口整数、英文名、中文名，用制表符分隔。人口降序，同值按英文字段大小写折叠排序，再按要素 ID 稳定排序。 | 7,342 行，370,110 字节，225 个 ADM0_A3 源标识。 |
| Content/Earth/Roads.bin | 4 字节 ASCII MJR1，随后为小端 uint32 折线数。每条折线先写小端 uint32 点数，再写每个点的小端 float32 经度及纬度。独立折线之间无连接。 | 56,247 个源要素，56,290 条折线，703,013 个点，5,849,272 字节，约 5.58 MiB。 |

英文名优先用 NAME_EN，缺失时依次使用 NAMEASCII 和 NAME。中文名使用 NAME_ZH，缺失时沿用英文字段。此次所有城市均匹配到非空的中文源字段。缺失或负数人口按 0 写入。城市坐标保留七位十进制小数。

道路保留来源多段折线的每一部分和中间拐点，仅移除相邻重复点。经度跨度超过 180° 的连续点在经线边界处拆段，交点纬度线性插值，在经线两侧分别插入相同纬度。本次最大相邻经度差为 2.363°，源数据中没有需要拆段的公路。

道路源要素数量为亚洲 25,470、欧洲 9,673、北美 9,115（另有 North America x-fade 187）、非洲 6,761、南美 4,199、大洋洲 842。道路坐标范围为西经 158.120° 至东经 178.419°、南纬 55.112° 至北纬 71.178°。

## 重建与校验

从仓库根目录运行，要求 Python 3.10 或更新版本，仅使用标准库。构建器将缺失的档案下载到 out/sol-earth，核对固定 SHA-256 与 ZIP 中的版本文件，再直接读取 .shp 和 .dbf。--offline 模式强制只读现有缓存，--output 可指定其他构建目录。

    python Tools/Earth/build_vectors.py
    python Tools/Earth/verify_vectors.py
    python Tools/Earth/build_vectors.py --offline --output out/sol-earth/rebuilt
    python Tools/Earth/verify_vectors.py --input out/sol-earth/rebuilt

验证脚本独立读取最终格式，检查城市编码、列、排序、代表性双语名称，检查道路魔数、边界、点数、反经线和文件尾，并核对固定输出哈希。发布目录与从缓存重建的文件通过了同一套检查。构建器的拆段逻辑也用东西向穿过反经线和沿 180° 线的合成折线检验。

| 文件 | SHA-256 |
| --- | --- |
| ne_10m_populated_places_simple.zip | 2963ee08f7743f13f37d5243acd77a2f7a510e26a36c7e04b920f1b381f2b251 |
| ne_10m_populated_places.zip | cd149186f03d2603e0410da399b980a4357d0ac32d3a2305a49ed3dffcc41d7b |
| ne_10m_roads.zip | 880b235383a1e1ccf33f4ea6f82b6755a2ffbce07e3974e412b43e88fe954ae9 |
| Cities.tsv | 9c7cd6bab11ca8e55bd41e79d40a8e84fcebf4be759e0eb1503c21c8ca0d039e |
| Roads.bin | c0bbd8c4fe53be62199040371794ff0d00f8b1fab8fe66a647640e72687023b2 |
