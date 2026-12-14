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

## 雨滴、水花和雪片

近景雨丝由 `NS_DreamRain.Drops` 发射器使用独立材质 `M_DreamFallingRain` 绘制。雨丝有长有短、粗细各异。透过雨丝主要看到的是背景，景物沿雨丝宽度方向产生轻微折射。边缘只带一点环境光和主光的反光。靠近镜头或接触物体表面时，雨丝会柔和淡出。

`BendPixels` 控制横向偏移上限，默认 1.85 像素。`Transmission` 控制透过水滴的背景光比例，默认 0.84。`Brightness` 调整反光。雨滴小于一个像素时，折射会逐渐减弱。遇到前景轮廓时，偏移会收回。SM5 及以上会采样场景颜色副本，副本里可能没有其他半透明粒子。ES3.1 仅保留淡淡的反光。

雨夹雪和屋檐滴水仍使用 `M_DreamRainDrop`。雨丝材质不改变降雨量和落地水花。水花先弹出细小水珠，再散成水雾。初始尺寸决定水花的弧度和倾斜程度，无需额外生成粒子。远处的暴雨雨幕由[风雾](fog.md)单独控制。

`NS_DreamSnow` 让松散的雪团摆动和翻转，使用独立的 `M_DreamFallingSnow`。直径不超过 3 像素时画成柔和的小点，靠近后才逐步显示结团轮廓。冰雹和尘埃仍使用原材质。积雪交互见[脚印](../surfaces/interaction.md#footprints)。

<a id="rain-and-snow-against-the-light"></a>

## 逆光下的雨雪

在 `M_DreamFallingRain` 中，`ForwardScatterG`（默认 0.6）控制迎着主光看时雨丝的反光增强程度，`ForwardScatterCap`（默认 6）限制增强倍数。这两项只调节边缘的微弱反光，透过雨滴仍能看清背景。

雪花的 `M_DreamFallingSnow` 和冰雹的 `M_DreamSnowFlake` 使用 0.35，增强倍数上限为 4。可用 `WP_Sunshower` 预设或光学导览中的 *Sunshower* 机位，对比不同角度的受光效果。`DreamWeather.FX.ForwardScatter` 检查散射函数和材质默认值。

<a id="dust-and-debris"></a>

## 尘埃与碎屑

天气效果还有第三层下落路径，即**尘埃层**（*Dream Weather Effects ▸ Dust and Debris*）：几乎水平、顺风、在几米高处，终止于墙壁、屋顶和遮蔽物——只在扬起沙尘或风力强劲时才追踪。`NS_DreamDust` 沿这些路径流送微粒，让它们绕着自己的路径旋转，并用几团大而柔和的烟团表现近处的雾霭（其量由 Dust 通道决定；已经在飘的会在半秒内随尘埃一起淡出，因此尽管粒子存活 20 s，也不会有雾霭在风暴之后残留）。在强风下（`DebrisWindSpeed`），风中的碎屑——树叶和偶尔的小树枝——会沿同样的路径开始出现（`NS_DreamWindLeaves`，即其 Debris 发射器；`M_DreamWindDebris`），并由风场带动。碎屑的多少和颜色随季节变化（`DebrisSeasonAmount`、`DebrisSpring` … `DebrisWinter`：秋叶、光秃的冬季）。室内不会吹起任何东西。

<a id="a-dust-storms-sky"></a>

## 沙尘暴的天空

风格的 *Weather* 组：空气染上尘埃的色调（`DustColor`；雾、地平线与天顶、太阳光和环境光，物理天空与风格自带的渐变同样如此）并变得更浓（`DustFogScale`，且雾的 `FogMaxOpacity` 随尘埃升到 1，于是远处的陆地消失），穹顶和云退到尘埃之后（`DustSkyHaze`，按尘埃的平方根：在 `WP_Dust` 时云只是模糊的形状），太阳暗成苍白的圆盘（`DustSunDimming`）。夜里，黑暗中还是同样的尘埃：不会比夜晚更亮。
