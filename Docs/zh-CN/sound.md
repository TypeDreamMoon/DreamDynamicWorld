---
title: 声音
description: 天气音色、雷声、墙壁与屋顶，以及环境音。
---

模块 `DreamWeatherAudio`（需要引擎的 MetaSound 插件）。`UDreamWeatherAudioSubsystem` 在天气运行的每一帧，于听者处播放天气声音——听者即世界被观察时所处的视角：

* **音色。** 风（风场在听者处的速度）、呼啸的阵风（强而带阵性的风）、小雨和大雨（随雨量交叉淡化）、屋顶上的雨、树叶上的雨、飘雪、扬尘。雨落在什么上面，来自雨滴下落路径在听者附近的终点（`FDreamWeatherFallPaths::GetSurfaceShares`）：命中带有 `DreamWeather.Leaves` 标签的物体（或绘制了植被）的是树叶，命中带有 `DreamWeather.Roof` 标签的物体、遮蔽盒，或视角上方一米处的任何表面的是屋顶，其余是地面。
* **雷声。** 每次 `OnLightningStrike` 都在其 `ThunderDelay` 之后被听到：近于 `ThunderNearDistance`（3 km）的是霹雳（`ThunderNear`），远至 `ThunderMaxDistance`（15 km）的是隆隆声（`ThunderFar`，或经过低通滤波的霹雳），随距离变得更轻更闷，并从雷击所在一侧传来。近处的霹雳会短暂压低风和雨（`ThunderDuckDb`，−4 dB，经 `ThunderDuckSeconds` 恢复，1.5 s；`bThunderDucking`），因此无论录音如何，雷声都能穿透；远处的雷不压低任何声音。
* **墙壁与屋顶。** 视角探测（`GetViewOcclusion`：围合程度、头顶是否有屋顶、每一侧的封闭程度）会闷住室外声音（在封闭房间内从 20 kHz 低通到 `MinCutoffHz`）、压低其音量（至 `InteriorMinVolume`），并把它移向敞开的一侧：在小屋里雨声发闷，在门口则从门的方向传来。听者头顶的屋顶不算室外——它以全音量敲击——而雨棚不算屋顶。**你自己的室外声音**（车流、河流）也一样：给它们声音类 `SC_DreamOutdoor`（或其子类）；子系统会推送一个声音混合，设置该类的音量和低通。天气播放的所有内容都在 `SC_DreamWeather` 中；把它挂到你的 SFX 类下。
* **环境音。** `UDreamAmbiencePreset` 指向一个 MetaSound，它根据时刻、天气、风和季节营造一个地点；子系统以 0..1 的值提供给它 `TimeOfDay`、`Day` / `Twilight` / `Night`、`Spring` / `Summer` / `Autumn` / `Winter`（在季节交替时混合；南半球由时钟的纬度决定）、`Year`、`Cloud`、`Rain`、`Snow`、`Fog`、`Dust`、`Lightning`、`Wind`、`Gust`、`Interior`，以及遮挡 `Left` / `Right` / `Muffle`。`SetAmbience(Preset, FadeSeconds)` 交叉淡化；否则播放 *Default Ambience*。插件附带 `MS_DreamAmbienceForest` / `DAP_DreamForest`：白天每隔几秒有一声随机的鸟鸣，夜里有虫鸣，林间有风声，下雨时都更轻。

<a id="sounds-are-slots"></a>

## 声音即插槽

*Project Settings ▸ Dream Weather Audio ▸ Sounds* 为每种音色提供一个插槽（`Wind`、`WindGust`、`RainLight`、`RainHeavy`、`RainOnRoof`、`RainOnLeaves`、`Snow`、`Dust`、`ThunderNear`、`ThunderFar`）以及环境音命名输入的映射（`Birds`、`Insects`、`TreeWindLight`、`TreeWindHeavy`）；`UDreamWeatherSoundSet` 资产（*Sound Set*，或运行时的 `SetSoundSet`）会覆盖它填写的插槽。**插件不附带任何录音**：在项目填入之前，每个插槽都是空的。一个插槽可放多个声音（循环只保留世界种子选中的那个，雷声每次雷击抽取一个）和一个音量。声音波通过 `MS_DreamWeatherVoice` 播放（循环它、平滑增益、对它低通）；你自己的 MetaSound 源按原样播放，并接收以下 0..1 的输入：`Left`、`Right`（经过墙壁和定位后的增益）、`Muffle`、`Intensity`（墙壁之前）、`Gust`、`Distance`（雷声）和 `MinCutoff`（Hz）；任何其他声音则获得组件的音量和低通。

即使没有音频设备（服务器、`-nosound`），这些数值也会计算出来：`GetVoiceMix`、`GetOutdoorOcclusion`、`GetPendingThunder` 和 `GetAmbienceParams` 可供玩法与测试使用。`SetMuted` 会将所有声音淡出再淡入。`DreamWorldPlaySetup`（[玩法展示关卡](tools/showcase.md#gameplay-showcase)）会构建图、预设和两个声音类。
