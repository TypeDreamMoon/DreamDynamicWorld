---
title: 天空
description: 天空 Actor、其风格、天空光照以及关卡级覆盖设置。
---

模块 `DreamSky`。一个 Actor，`ADreamSky`，绘制天空并驱动场景中的光照；`UDreamSkySubsystem` 保存它计算出的光照以及天空修饰器。其云、夜空、光学效果和修饰器各有独立页面：[云](clouds.md)、[夜空](night.md)、[光照与光学](optics.md)、[修饰器与条件](modifiers.md)，以及构成它的空气，[大气](../atmosphere.md)。

<a id="the-sky-actor-and-its-style"></a>

## 天空 Actor 及其风格

该 Actor 拥有天空所驱动的光照——太阳（大气太阳，索引 0）与月亮、捕捉穹顶的天空光照、一个高度雾和用于曝光的无界后处理——以及由 `M_DreamSky` 绘制的穹顶（`DreamSource/Shader/Sky/M_DreamSky.dss`，在 `Shaders/Private/DreamSkyStylized.ush` 中绘制）：渐变、太阳与光晕、带相位的月亮（其亮面按月尘的明暗着色，满月时直到边缘都均匀明亮；晨昏线在 `MoonTerminatorSoftness` 上柔和过渡；暗面处于地照之中，新月附近为亮面的 `MoonEarthshine`，到满月时淡至无；其表面为 NASA 的月球地图（[月面](night.md#the-moons-face)），或者，只要风格的 `MoonFace` 低于 1，就是程序化月海 `MoonMaria`（0.45）比其高地更暗，`DDW_MoonLook`）、星星、高云和雨幡；积云由[天空云渲染器](clouds.md) 绘制。一个 `UDreamSkyStyle`（默认 `DS_DreamSkyStylized`）决定了一切的样子：以**太阳高度角**为键的颜色和强度曲线（因此一个风格可适配任意昼长或纬度）、云，以及来自 EV100 曲线的曝光——固定（时间跳变时没有眼睛适应延迟）或在其周围保持眼睛适应。阴天会使月亮变暗（`OvercastLightDimming`），在云自身阴影照不到的地方，太阳也会变暗：太阳光本身保持完整，而天空云渲染器的阴影负责把它从地面上遮挡掉，这样同一片云不会让它暗两次，但共享参数的主光（`DDW_MainLight`，材质和卡通角色在没有光照函数时读取的就是它）仍像以前一样被压暗。由引擎太阳光照亮的半透明材质也看不到光照函数（前向着色的半透明不采样它），因此在阴天它们会得到完整的太阳：项目中若半透明材质需要随天气变暗，可以使用无光照或自定义光照模型，改为用 `DDW_MainLight`（rgb 为方向，a 为照度，已按阴天压暗）和 `DDW_MainLightColor` 自行光照。

时钟运行时，光照会缓动过渡——读取主光的卡通渐变不会在阈值处闪烁——而时钟跳变时则直接切换。方向光只有在太阳移动 `LightRotationThreshold` 度之后才会转向（移动光源会使缓存的阴影失效）；夜间太阳被设为黑色而非隐藏，因此不产生开销，任何询问“太阳在哪里”的东西仍然能找到它。天黑之后由月光接管；当月亮落下时，一个位于太阳对面的替身维持主光（风格化默认，`bNightLightAlwaysUp`）。

<a id="sky-light"></a>

## 天空光照

天空光照的光来自实时捕捉的穹顶（`SkyLightSource`，默认），或仅在天空变化足够大时重新捕捉（`CaptureWhenChanged`，即 `bRealTimeSkyCapture` 关闭），或者——面向低端和移动端，完全不做捕捉——来自立方体贴图：`Cubemap` 固定的一张（`SkyLightCubemap`，未指定时用引擎的日光立方体贴图），强度为风格的天空光照强度，或 `TintedCubemap` 一张被天空环境光染色且亮度与之相同的立方体贴图（未指定时用 Setup 生成的纯白立方体，`T_DreamSkyWhiteCube`：中性立方体贴图最能接受染色），其下方地面为天空的环境地面；`SkyLightCubemapScale` 会缩放两者。`DreamSky.SkyLightSource 0..3` 会覆盖它（设备配置文件或质量设置）。

<a id="per-level"></a>

## 关卡级

该 Actor 的面板只显示值得设置的内容：风格、时钟、云，以及本关卡的**覆盖**，分为四组——云（覆盖度、缩放、底部高度、漂移、形成速度、小时的影响、侵蚀、细节、卷云、风暴变暗、可见度，以及写实和绘画外观的消光、辉光、基础辉光、绘画色调、边缘柔和度和地面阴影）、太阳与月亮（强度、光源角度、阴影距离和级联、接触阴影、体积散射、日轮月轮）、天空光照与雾（强度、雾密度、衰减、不透明度、起点、体积雾）和曝光（模式、补偿、眼睛的范围和速度）。勾选某项设置即可启用它；风格仍是其他关卡共享的预设。天空驱动的组件仍留在组件树中，尽管它每帧都会重写其中大部分内容。
