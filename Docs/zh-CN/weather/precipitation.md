---
title: 降水、尘埃与碎屑
description: 雨、冻雨、雪、雨夹雪与冰雹，尘埃层，以及沙尘暴的天空。
---

<a id="precipitation-types"></a>

## 降水类型

落下的东西是 Precipitation 通道按种类拆分的结果：先是 Hail 通道的份额（在任何温度下——夏季风暴也会下冰雹），然后是剩余部分中 Sleet 通道的份额，其余按雪比例分为雨和雪（接近冰点时下雪，无论天气如何；雨则是除 FreezingRain 通道的过冷份额之外的全部）。采样会携带每一种（`Rain`、`Snow`、`Hail`、`Sleet`，以及落到该点上的 `...Here`）和状态标签（`Dream.Weather.State.Hail`、`.Sleet`）；预设 `WP_Hail`、`WP_Sleet` 和 `WP_FreezingRain` 分别生成每一种。

| 类型 | 通道 | 粒子（`UDreamWeatherFXSettings`） | 下落速度 | `WindResponse` | 声音 |
|---|---|---|---|---|---|
| 雨 | Precipitation，其余部分 | `NS_DreamRain`：条纹、溅水 | 900 cm/s | 1 | 雨声：小雨、大雨、屋顶上、树叶上 |
| 冻雨 | FreezingRain（雨的一部分） | 同雨 | 同雨 | 1（同雨） | 同雨 |
| 雪 | SnowRatio（剩余部分） | `NS_DreamSnow`：摇曳的雪花 | 130 cm/s | 1 | 雪声 |
| 雨夹雪 | Sleet | `NS_DreamSleet`：短促的湿条纹、雪泥溅水 | 450 cm/s | 0.5 | 一半像雨、一半像雪 |
| 冰雹 | Hail | `NS_DreamHail`：明亮的冰粒，沿下落方向略微拉伸，偏离路径散布；从表面弹开 | 1800 cm/s | 0.05 | 自己的槽位（留空时：用屋顶上的雨声） |

每一层的 `WindResponse` 会传给它的效果（`User.WindResponse`）：其粒子承受风场逐粒子偏移的程度。在地表上，雨夹雪一半以雨、一半以雪的形式落下，冰雹则作为自己的一层堆积（[surfaces: hail](../surfaces/index.md#hail)）；落物的拆分是两者共用的同一个函数，即 `Shaders/Shared/DreamWeatherShared.h` 中的 `DWX_SplitPrecipitation`。

<a id="dust-and-debris"></a>

## 尘埃与碎屑

天气效果还有第三层下落路径，即**尘埃层**（*Dream Weather Effects ▸ Dust and Debris*）：几乎水平、顺风、在几米高处，终止于墙壁、屋顶和遮蔽物——只在扬起沙尘或风力强劲时才追踪。`NS_DreamDust` 沿这些路径流送微粒，让它们绕着自己的路径旋转，并用几团大而柔和的烟团表现近处的雾霭（其量由 Dust 通道决定；已经在飘的会在半秒内随尘埃一起淡出，因此尽管粒子存活 20 s，也不会有雾霭在风暴之后残留）。在强风下（`DebrisWindSpeed`），风中的碎屑——树叶和偶尔的小树枝——会沿同样的路径开始出现（`NS_DreamWindLeaves`，即其 Debris 发射器；`M_DreamWindDebris`），并由风场带动。碎屑的多少和颜色随季节变化（`DebrisSeasonAmount`、`DebrisSpring` … `DebrisWinter`：秋叶、光秃的冬季）。室内不会吹起任何东西。

<a id="a-dust-storms-sky"></a>

## 沙尘暴的天空

风格的 *Weather* 组：空气染上尘埃的色调（`DustColor`；雾、地平线与天顶、太阳光和环境光，物理天空与风格自带的渐变同样如此）并变得更浓（`DustFogScale`，且雾的 `FogMaxOpacity` 随尘埃升到 1，于是远处的陆地消失），穹顶和云退到尘埃之后（`DustSkyHaze`，按尘埃的平方根：在 `WP_Dust` 时云只是模糊的形状），太阳暗成苍白的圆盘（`DustSunDimming`）。夜里，黑暗中还是同样的尘埃：不会比夜晚更亮。
