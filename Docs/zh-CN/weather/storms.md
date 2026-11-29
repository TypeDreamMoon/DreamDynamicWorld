---
title: 风暴与手绘云量
description: 移动的风暴、自行产生的风暴，以及手工绘制的云量。
---

<a id="moving-storms"></a>

## 移动的风暴

任何区域都可以移动：*Motion*（`FDreamWeatherZoneMotion`）为它提供漂移（km 每游戏小时）或一条路径（其 actor 的第一条 spline，位于 `PathSpeed`，可循环或不循环）、生命周期以及淡入淡出（游戏小时）。它所处的位置和强度完全是由 `StartSeconds` 起的世界时间决定的纯函数——在每台机器上、加载之后、回放中，以及对于表面所积分的过去某一时刻都一致（`ApplyWeatherInfluenceAt` 会按所查询的时间放置该区域）。运动没有开始时间的区域在 `StartMotion` 之前不产生任何效果。actor 本身仍留在放置的位置（`GetFootprintCenter` 说明其天气在哪里）；天气图，也就是天空的云，以及闪电（它击中闪电最强之处）会随之移动。`ADreamWeatherStorm` 是一个现成的区域：一个半径为 `WP_Storm` 15 km 的圆形区域，带有 `Path` spline；生成它并调用 `StartMotion`，给它一个开始时间，或 tick `bStartOnBeginPlay`。关闭 `bAffectsQueries` 会让区域只绘制到天气图中。

<a id="storms-that-come-by-themselves"></a>

## 自行产生的风暴

`ADreamWeatherStormSpawner` 将时间切分为时段（`SlotHours`）；每个时段是否有一场风暴由季节概率（`SeasonChance`）决定，仅由世界种子和该时段推导。风暴的种类由季节权重抽取（`Kinds`：一个带春–冬权重的预设），在其时段内的某处开始，持续 `LifetimeHours`，并沿一条从主导方向（± `DirectionVariation`）出发的直线穿过生成器 `PassRadius` 范围内的某一点——把它放在风暴应当经过的位置。生成器本身就是天气影响源：对任意时刻（现在或过去）的查询都会得到当时存活的风暴，因此表面的积分能看到早已消失的风暴。风暴存活期间，生成器为它保留一个 `ADreamWeatherStorm`，只将其绘制到天气图（天空）中。`GetStormsAt(WorldSeconds)` 列出任意时刻的风暴，用于预报。

<a id="painted-cloud-cover"></a>

## 手绘云量

云所在的位置可以手工绘制。**`UDreamCloudPainting`** 资产保存一个正方形网格（默认 256 x 256），其中有两个值：绘制出的云量（晴到阴），以及它把天气自身的云量拉向该值的程度。关卡中的 **`ADreamCloudPaint`**（其 `UDreamCloudPaintComponent`）会把它铺在世界的一个正方形区域内，以 actor 为中心、轴对齐、边长为 `Size`（默认 40 km）；`Strength` 对其进行缩放，`bEnabled` 将其关闭。天气图会绘制它（`DreamWeatherMap.usf`），天气的采样也会读取它（`SampleWeather`、`GetChannelAt`），双向使用相同的双线性查找，并在区域之后应用：在绘制之处，它对云量拥有最终决定权，而降水如同各处一样跟随云量——在风暴区域上绘制晴空会停止其降雨。同一时间只使用一幅绘制，即最后放置的那一幅（`UDreamWeatherSubsystem::GetActiveCloudPaint`）；`DreamWeather.CloudPaint 0` 会忽略它，以便对比。可在编辑器中绘制（Dream World > Paint Cloud Cover，参见[编辑器工具](../tools/editor.md#painting-the-cloud-cover)），也可通过代码绘制：`PaintAt`（朝某个云量值施加的柔和圆形笔刷，或擦除）、`Fill`、`Resize`。展示关卡沿其北侧地平线绘制了一片云（`CP_ShowcaseClouds`），只增加云，因此在该布景上展示的天气保持原样。
