---
title: 天空修饰器与条件
description: 游戏运行时来去的天空变化，以及按条件混合进来的后处理。
---

<a id="sky-modifiers"></a>

## 天空修饰器

天空修饰器（`UDreamSkyModifier`，一个数据资产）是游戏运行时来去的天空变化：洞穴的阴暗、被诅咒的红色天空、一场梦。勾选它所改变的内容：太阳和月亮的强度与色调、它们圆盘的亮度、天空光、环境色调、曝光（档）、雾的密度和颜色、雾霾、穹顶的色调和饱和度、星星，以及云的覆盖度、暗度和色调。强度为缩放，色调为相乘，曝光为偏移，覆盖度、暗度、雾霾和雾的颜色为趋近；部分程度（alpha 低于 1）时，各自走完该比例的路程。覆盖度和暗度在天气图同样给出时，也会到达天空云渲染器的云（`DDW_SkyModClouds`）。修饰器还可以携带一个后处理，随它一起混合。在 C++ 或蓝图中，在 `UDreamSkySubsystem` 上：`AddModifier(Modifier, FadeInSeconds)` 和 `RemoveModifier(Modifier, FadeOutSeconds)` 将其淡入淡出（负的时间则采用资产自身的时长，连同其缓动）；`SetModifierAlpha(Modifier, Alpha, Seconds)` 将其保持在由其他东西驱动的强度上（玩家到某地的距离）；`ClearModifiers`、`GetModifierAlpha`、`GetModifiers`。多个可以叠加：`Priority` 越高越晚生效。它们在缓动后的光照之上生效，在闪电闪光之前。该堆栈保存在世界快照（`FDreamWorldSnapshot`）中，因此存档会在淡入淡出中途恢复它。控制台：`DreamSky.Modifier.Add <asset path> [seconds]`、`.Remove`、`.Alpha <asset> <alpha> [seconds]`、`.Clear`、`.List`；`Gloom`、`Crimson` 或 `Clear` 不用路径，而是接收一个现成的来试用。天气预设也可以携带修饰器（其 *Sky Modifier*）：此时天空在视角处按该天气的权重保持它，与脚本堆栈相互独立，且不随其保存（天气会再次给出它）。播放一段时间的修饰器——任务完成、一段回忆、Boss 登场——即[天空时刻](moments.md)。

<a id="sun-ways"></a>

### 太阳的三路

修饰器的 *Sun Split* 把太阳分成三路，每一路可以跟着太阳、相对太阳偏移（转多少度、抬多少度），或单独钉在某处（相对正北或视线）：*Picture*（画面里的日轮和光晕、日晕和日柱、镜头光斑、日食，以及对面的彩虹和宝光）、*Scene Light*（阴影、地上的云影和云的光柱、Lumen、引擎的高度雾和体积雾、读取太阳的材质、告诉其他插件的太阳方向）、*Clouds and Fog*（云的受光和明暗、天空的颜色、远处空气里的霾、插件自己的地面雾和地形雾）。这样画面里可以摆着落日，光却仍从高处照下；也可以在正午的太阳下让云像黄昏那样发亮。月亮不分路。部分程度（alpha 低于 1）时，每一路只转该比例。什么都不分时，三路是同一个方向，逐位相同。`UDDWInterfaceSubsystem::GetSunDiskDirection` 把画面那一路告诉其他插件；它们读到的太阳方向仍是光的那一路。Dream World 面板的「时刻」页会写出每一路现在怎样，并在一个俯视罗盘上画出来（正北朝上，边缘是地平线）：方块是太阳所在的地方，每一路一个圆圈。`DreamSky.SunSplit.Picture`、`.SceneLight`、`.CloudsFog <方位角> <高度角>` 在修饰器之上偏移那一路，供查看和截图用，`off` 恢复。

<a id="by-condition"></a>

## 按条件

天空 Actor 的 *Post Processes* 列表按条件混合后处理（雪夜里的冷色调、黄昏时的暖色调、雾中的柔和泛光），其 *Conditional Modifiers* 列表也以同样方式保持天空修饰器。条件（`FDreamSkyCondition`）可以是以下任意一种：时间窗口（可以跨越午夜，两端淡出）、视角处的天气值处于带软边缘的范围内（云量、暗度、雨、雪、降水、雾、尘、风、闪电、温度），以及室内或室外（视角探测）；各部分相乘。每个条目的权重在其 *Blend Seconds* 内随其条件变化，时钟停止时也是如此，并在时钟跳变时直接切换（在电影级更新中每帧都如此）。`GetPostProcessWeight(Index)` 可读取一个；条件修饰器不保存在快照中（其条件会再次给出它）。`DreamSky.Conditions.Demo [Off]` 为关卡的天空给出雨天色调和蓝色夜晚，以便试用它们。
