---
title: 天气
description: 通道、日程、区域、查询、遮蔽、闪电、雨和雪。
---

在关卡中放置一个 **`ADreamWeather`** 即可开启天气（没有它，天空会保持其风格）。

<a id="channels"></a>

## 通道

天气是一组命名的数值（`Dream.Weather.Channel.*` 游戏玩法标签）：云量与云暗度、降水量与降雪比例、雾、沙尘、风、闪电、温度偏移、湿度、积雪、冻雨。**冻雨**（`Dream.Weather.Channel.FreezingRain`）是降水中过冷雨水的占比，0..1：在接近冰点时，降水中除这一占比之外的全部都会变成雪，无论天气怎么设定，因此冻雨在冰点以下仍是雨（粒子和声音与任何雨一样）；它对地面造成的影响则归表面系统（它会让已冻结的表面结上薄冰）。降雪比例通道本身仍然优先：设定为雪的天气就会下雪。项目可以在 *Project Settings ▸ Dream Weather ▸ Custom Channels* 中添加自己的通道（灰烬、孢子、瘴气）；每个查询、预设、区域和修饰器都会像处理内置通道那样处理它们。每个通道都有自己的过渡时间和**提前量**：云和风在天气转变之前就开始变化，雨和闪电随后跟上，地面则滞后——天气的变化读起来像是正在到来。

<a id="schedule"></a>

## 日程

该 Actor 的 *Selector* 随时间选择天气——`Fixed`、`Sequence`（脚本化的循环）、`Random`（带持久性的加权）或 `Seasonal`（按季节的权重，两个半球皆可）。每个选择器都是世界时间和种子的纯函数：同一时刻在每台机器上、每次加载后、每次回放中都有相同的天气，而 `GetForecast` 只是提前求值的该函数。预设（`UDreamWeatherPreset`）保存通道值；插件自带 `WP_Clear / Cloudy / Overcast / Rain / Storm / Snow / Fog / Dust / Frost / FreezingRain / FreezingFog`。预设可以指定一个*天空修饰器*（见[天空修饰器](../sky/modifiers.md)）：只要该天气在视图所在处生效，天空就会接纳它，无论是经由日程的过渡、强制或推送的预设，还是区域，皆然，并按通道混合的规则加权（Override 按其权重把其下的内容拉回；其他混合则叠加各自的权重）。你自己的影响也可以通过重写 `GetWeatherInfluencePreset` 以同样的方式带来一个预设。

<a id="bending-it"></a>

## 改变天气

`PushModifier`（脚本化的暴风雨、带来降雨的法术：通道值或预设、Override / Add / Multiply / Max / Min、权重、优先级、实时淡入淡出）和 `ForceWeather(Preset)`（第二个强制会叠加在第一个之上混合，而第一个会保持到它抵达为止：日程绝不会在两者之间显露出来）。**区域**（`ADreamWeatherZone`，或在任何东西上使用 `UDreamWeatherZoneComponent`）让一个地区拥有自己的天气：盒形、圆形或多边形足迹、混合距离、优先级（相同优先级按固定顺序应用，绝不按注册顺序）。**多边形**是从上方看到的任意轮廓，在区域自身的坐标系中最多 64 个点（`Points`、`SetPolygonPoints`），或者是一条闭合的样条线：`ADreamWeatherOutlineZone` 从它的 `Outline` 样条线取得足迹，每 `OutlineSpacing` 取一个点（在运行时移动样条线之后调用 `UpdateFootprint`；标记为轮廓的样条线绝不会被当作暴风雨的路径）。混合从轮廓的最近边缘向外延伸，因此切出一个海湾的雪原会在这个海湾里保持无雪。**足迹是区域达到全强度的地方**：混合位于其外侧，在轮廓之外 `BlendDistance` 处衰减至无（在一半处为一半强度）。天气图、降水、声音、表面以及 `DreamWeather.MarkEdge` 都遵循它，因此雪区的雪会延伸到轮廓之外：只要有时间沉降，混合区内的积雪几乎和内部一样深。要让天气贴近轮廓，就缩短 `BlendDistance`。区域的云（云量和云的暗度）不管 `BlendDistance` 设多少，都至少在 2 km 上过渡；区域本身比这小的话，就按区域自己的尺寸（`DWX_ZoneCloudBlend`）。云在约 3 km 宽的单元里形成，云量在一个单元之内就从晴变阴的话，云会卷成钩子；而几米宽的雪原这种地面天气小块，它的云只留在自己身上。降水和它下面的地面仍按区域自己的混合距离。区域的通道与天气的通道相同，因此它的 **`Temperature` 是一个偏移**，作用于气候在该日期和时刻的温度之上，而不是一个温度：仲夏午后的雪原（约 25 °C）需要大约 −30 才能冻结，而 `DreamWeather.MarkEdge Air`（见下文）会在冻结处画出环线。其他任何东西都可以通过实现 `IDreamWeatherInfluence` 来改变其所在处的天气。

<a id="queries-and-events"></a>

## 查询与事件

`SampleWeather(Position)`——那里的每个通道、雨和雪（降水在接近冰点时转为雪，因此山顶下的是山谷的雨所对应的雪；冻雨的占比仍是雨）、温度（气候、季节、时刻、高度、天气的偏移）以及用于游戏玩法条件的 `Dream.Weather.State.*` 标签。事件：`OnWeatherChanged`、`OnPrecipitationStarted / Stopped`（带迟滞）、`OnWeatherTagsChanged`。修饰器保存在世界快照中；日程不需要保存任何东西。

<a id="what-it-drives"></a>

## 它驱动的内容

天空（云量、云下更灰更暗的天空、更多雾、曝光提升）、风速与阵风，以及共享集合（视图处的 `DDW_Weather0/1`）。区域还会由一个计算通道绘制到相机周围的**天气图**中（`RT_DreamWeatherMap`）；天空材质会在每个方向与云层相交处从中查找云，因此暴风雨区域的暗云能从远处显现。区域衰减是一个函数（`Shaders/Shared/DreamWeatherShared.h`），为天气图、表面图和 CPU 查询分别编译：天空在山谷上方显示的内容，正是地面变湿的地方，也是游戏玩法在那里读取到的内容。多边形的点跟随地图区域缓冲区中的区域记录。`DreamWeather.MarkEdge [channel] [radius m] [step m] [level] [post height m]` 会在视图周围点查询跨越某个通道的某一取值处的地面上放置红色立柱（`DreamWeather.MarkEdge off` 将它们移除），以便在云和地面旁边看到游戏玩法所感知的区域边缘。`Air` 通道是基准高度处的空气温度，而不是 `Temperature` 通道（对气候时刻的偏移）。在温暖的季节里，寒冷区域的雪会积在空气保持冰点以下的地方（`DreamWeather.MarkEdge Air 5000 40 0.5 150` 在展示关卡的雪原周围画出环线）；在四周都结冰的地方，雪会积在任何有雪落下的地方（表面测试关卡中的 `DreamWeather.MarkEdge Precipitation 40 0.5 0.03`）。在经过所有预设、修饰器和区域之后，雨、雪和闪电仍受云的允许范围限制（*Project Settings ▸ Dream Weather ▸ Clouds*）：云量低于 75% 时没有降水，从 90% 起为全量（`PrecipitationCloudCover`），而闪电只在阴暗、封闭的云层下出现（`LightningCloudDarkness` 0.45–0.75，`LightningCloudCover` 0.85–0.97）。因此，天气变化会在其云层散开之前先停止下雨，并且只有在云层聚拢之后才开始下雨。

<a id="shelter"></a>

## 遮蔽

每次查询都带有 *Exposure*（屋顶下为 0，露天为 1）和 `RainHere / SnowHere`，即真正落在此点的雨和雪。遮蔽物是盒体（`ADreamWeatherShelter`，或在房屋内、桥下、洞口处的 `UDreamWeatherShelterComponent`），或任何实现了 `IDreamWeatherShelterProvider` 的对象；关卡自身的屋顶也算，来自风的运行时地形图（或烘焙的地形图 `ADreamWindGlobal`，用于运行时地形图尚未覆盖的地方），被风吹斜的雨会进入迎风面的屋檐下。`IsSheltered(Position)` 用于玩法。

<a id="lightning"></a>

## 闪电

落雷来自 Lightning 通道——围绕视图，优先落在闪电最强的地方，因此远处的风暴会在地平线上闪光——以 `StrikesPerMinute` 的满强度实时落雷（真实时间，因此无论昼长如何，风暴看起来都一样），由世界种子决定（相同的帧给出相同的风暴）。`OnLightningStrike` 给出位置、强度、距离和雷声的延迟（`ThunderSecondsPerKm`，默认为声速）。一个 `UDreamLightningRodComponent`（避雷针、高举的剑、高树）会把落雷吸引到其触及范围内并报告 `OnStruck`。每次落雷会闪烁约一秒——几道明亮的闪电，然后是逐渐消退的余辉——出现在其上方云层、环境光和天空的闪光中（一道来自落雷的定向光，阴影可选）。闪光会随曝光增亮（`LightningExposureCompensation`），因此在正午也能看清。在视图 `BoltMaxDistance`（15 km）范围内，一道闪电会从云底（`BoltHeight`，地面上方 1.2 km）劈向落雷点（`NS_DreamLightningBolt`：一条锯齿状主通道和几条分支），并随闪光的闪烁而闪动，较旧的闪电逐渐淡出；*Project Settings ▸ Dream Weather Effects ▸ Lightning* 可关闭闪电（`bLightningBolts`）或改用另一个系统。`DreamWeather.Strike [metres ahead] [count] [interval]` 无论天气如何都会在视图前方落雷。

<a id="rain-and-snow"></a>

## 雨和雪

模块 `DreamWeatherFX`。围绕视图，每秒会追踪几百条 *下落路径* 的缓冲区（默认 1024 条）：每条路径从高处开始，向下并顺风下落，在撞到东西——地面、屋顶、树冠——或在穿过遮蔽物下方（`FDreamWeatherFallPaths`）时结束。效果（`NS_DreamRain`，来自 `DFX/Effects/NS_DreamRain.dfs`）通过随机挑选路径来绘制成千上万的雨滴（`DreamFallPath.dfm`）：雨滴沿其路径下落，从该路径自身的起点到终点，以追踪时所用的速度下落（追踪之后的阵风不会把它吹斜穿过屋顶），在落地处消失，并在落地的路径终点处溅开。没有雨滴查询碰撞，室内不会下雨，溅落点落在雨所落的地方。数量、下落速度、风偏移和路径都在 *Project Settings ▸ Dream Weather Effects* 中；效果仅在降水落下时存在。天气通过 `UDreamWeatherSubsystem::OnWeatherFrame` 把每一帧交给监听者。

控制台：`DreamWeather.Set <preset> [seconds]`、`DreamWeather.Clear`、`DreamWeather.Forecast [hours] [step]`、`DreamWeather.Dump`。
