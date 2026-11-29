---
title: 温度、气候与角色
description: 温度体积、柯本气候与角色的天气状态。
---

<a id="temperature-and-climate"></a>

## 温度与气候

`ADreamTemperatureVolume`（或 `UDreamTemperatureVolumeComponent`）：一个带有自身温度的球体或盒体，在 `Falloff` 范围内逐渐衰减——**Offset**（篝火：+20 °C）或 **Replace**（供暖的房间、洞穴；`Weight` 是其隔热值，它以被查询那一刻的空气为基准来度量自身）。它是一种天气影响，因此每次查询都能感知到它（`GetTemperatureAt`、火边由雪转雨、角色的天气状态）。

<a id="climates"></a>

## 气候

*Climate* 选择器（`UDreamWeatherSelector_Climate`）接受一个柯本类型（共 25 种，`Af` … `EF`，每种都是一张代表性季节表：平均最高与最低气温、降水量、云量、是否扬尘；`FDreamClimate::Koppen`）或你自己的 `UDreamClimatePreset`，并据此抽取天气——晴、多云、阴、雨、暴风雨、雪、雾、沙尘，按各季节的概率（湿润季节下雨，寒冷季节下雪，温暖湿润季节起风暴）——并用它取代项目设置，作为温度模型的年均值与波动幅度。

<a id="weather-status"></a>

## 天气状态

天气状态组件（`UDreamWeatherStatusComponent`，模块 `DreamWeatherFX`）挂在玩家身上。它每秒查询数次，看看有什么作用到该 actor 上——经过天气的遮蔽物以及对其上方屋顶的射线检测后的雨和雪、该处的风场速度、沙尘、带温度体积的温度——并记录 `GetStatus()`：当前的暴露量，以及已经累积的量（`Wetness`、`SnowCover`、`Dustiness`、`Chill`；实时速率：在满强度雨中 `WetSeconds` 就会湿透，在温暖多风的空气中干得更快，气温高于冰点时积雪融化成潮湿，雨水冲掉沙尘）和它 `FeelsLike` 有多冷（风与湿衣服）。`OnExposureChanged(Exposure, bStarted)` 会以滞回方式对雨、雪、风、沙尘、寒冷、炎热、湿透和冰冻触发。使用 `bWriteMaterialParameters` 时，它会在该 actor 的每个网格体上设置 `DreamWet` / `DreamSnow` / `DreamDust` / `DreamWind`（动态材质实例）；使用 `bFreezingBreath` 时，当它感觉比 `BreathTemperature` 更冷，就会在 `BreathSocket` 处呼出雾气（`NS_DreamFreezingBreath`）。
