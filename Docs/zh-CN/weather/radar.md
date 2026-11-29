---
title: 雷达与 HUD 控件
description: 天气雷达纹理，以及时钟与天气控件。
---

<a id="weather-radar"></a>

## 天气雷达

`UDreamWeatherRadar` 以视图为中心（或 `SetCenter` 所持有的中心）把天气图绘制成环绕视图的天气雷达，北向上：降水按雷达的颜色分级（默认较为柔和：灰绿、灰黄、土红和暗玫瑰，由弱到极强，各自从其阈值开始；当视图的降水为雪时，使用雪专用的灰蓝），云量是它下方的一层淡淡薄纱，还有距离环和中心的十字，绘制进任意 UI 都能显示的纹理（`GetRadarTexture`，每 `RefreshSeconds` 重绘一次），并配有 `UDreamWeatherRadarImage`，一个显示该纹理的 UMG 图像（*Dream Weather* 调色板），以及 `ADreamWeatherRadarDisplay`，一个在世界中显示它的屏幕（展示关卡在起点前方就有一个）。它的外观——覆盖范围、环、每一级的颜色与阈值、薄纱、背景、标记——由 `FDreamWeatherRadarLook` 决定（`SetLook`）。用于游戏的 UI 与玩法：`WorldToRadar` / `RadarToWorld` 把点放到图上并反向取回（标记），`SampleRadar` 说明某点上显示的内容及其等级，`FindNearestPrecipitation` 在覆盖范围内寻找最近的降雨（一场正在逼近的阵雨）。材质 `M_DreamWeatherRadar` 可以贴到任意表面上：`ApplyTo` 设置它的动态实例。

<a id="clock-and-weather-widgets"></a>

## 时钟与天气控件

*Dream Weather* 调色板中的两个 UMG 控件，由 Slate 绘制（不使用纹理），作为在 HUD 中读取世界的示例：**`UDreamClockWidget`** 显示世界时钟的时间——模拟表盘（白天为太阳、夜晚为月亮）、数字时间（24 或 12 小时制，`FormatTime`）或两者兼有——以及其下方的日历日期（`FormatDate`：所用日历的星期、日、月和年，自定义日历的名称也一样）；**`UDreamWeatherWidget`** 显示视图处的天气：一个图标（`IconFor`：冰雹、雨夹雪、雪和雨之前显示风暴，然后是雾、沙尘和云量；按小时显示太阳或月亮）、当前天气的名称（`GetWeatherShown`：强制天气优先，否则用日程的）以及摄氏或华氏温度。它们的颜色（`FDreamWorldWidgetColors`）默认较为柔和。**`UDreamWorldWidgetsExample`** 把两者与雷达一起排布在一张深色卡片上（用它 Create Widget，或把它的布局复制到控件蓝图中），**`ADreamWorldWidgetsDisplay`** 则把那张卡片显示在世界中的屏幕上，正如展示关卡在雷达旁所做的那样。
